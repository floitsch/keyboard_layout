// Copyright (C) 2026 Florian Loitsch.
// SPDX-License-Identifier: Unlicense

#define _GNU_SOURCE

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/pidfd.h>
#include <sys/stat.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>

#define DEFAULT_DEVICE "/dev/input/by-id/usb-1ea7_2.4G_Mouse-if01-event-mouse"
#define INSTANT_DEVICE "/dev/input/by-id/usb-INSTANT_USB_GAMING_MOUSE-event-mouse"
#define DEFAULT_MOTION_THRESHOLD 12U
#define BACK_SCAN_CODE 0x90004U
// libinput can replay a scroll button as a click when scrolling is cancelled.
// Use an extra button with no navigation meaning, never Back or Forward.
#define SCROLL_BUTTON BTN_TASK
#define STATUS_DIRECTORY "/run/shift-layout-mouse"
#define BITS_PER_LONG (sizeof(unsigned long) * 8U)
#define NBITS(max) (((max) / BITS_PER_LONG) + 1U)

static volatile sig_atomic_t stop_requested;

// Optional status output: systemd provides a writable runtime directory.
// Atomic replacement keeps readers from seeing a partial state transition.
static void publish_status(const char *status) {
  const char *directory = getenv("RUNTIME_DIRECTORY");
  if (!directory || !*directory) return;
  char path[4096], temporary[4096];
  if (snprintf(path, sizeof(path), "%s/state", directory) >= (int)sizeof(path) ||
      snprintf(temporary, sizeof(temporary), "%s/state.tmp", directory) >=
          (int)sizeof(temporary)) return;
  int fd = open(temporary, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
  if (fd < 0) { perror("open status"); return; }
  bool ok = fchmod(fd, 0644) == 0 &&
      dprintf(fd, "%ld %s\n", (long)getpid(), status) > 0;
  if (close(fd) < 0) ok = false;
  if (!ok || rename(temporary, path) < 0) {
    perror("publish status");
    unlink(temporary);
  }
}

// Reads the published mode into |mode|, or "unavailable" when the publishing
// process is gone. On success |*pidfd| refers to the publisher.
static void read_status(char *mode, size_t size, int *pidfd) {
  char buffer[64] = {0};
  *pidfd = -1;
  snprintf(mode, size, "unavailable");
  int fd = open(STATUS_DIRECTORY "/state", O_RDONLY | O_CLOEXEC);
  if (fd < 0) return;
  ssize_t length = read(fd, buffer, sizeof(buffer) - 1);
  close(fd);
  if (length <= 0) return;

  char *end = NULL;
  long pid = strtol(buffer, &end, 10);
  if (end == buffer || *end != ' ' || pid <= 0) return;
  char *word = end + 1;
  size_t word_length = strspn(word, "abcdefghijklmnopqrstuvwxyz");
  if (word_length == 0 || word_length >= size || word[word_length] != '\n') {
    return;
  }
  // A readable pidfd means the publisher exited but was not yet reaped.
  int process = pidfd_open((pid_t)pid, 0);
  struct pollfd exited = {.fd = process, .events = POLLIN};
  if (process < 0 || poll(&exited, 1, 0) != 0) {
    if (process >= 0) close(process);
    return;
  }
  memcpy(mode, word, word_length);
  mode[word_length] = '\0';
  *pidfd = process;
}

// Status client for the panel widget: blocks until the published mode differs
// from |known|, prints it, and exits. The service publishes by atomic rename,
// so inotify on the runtime directory, plus the publisher's pidfd for crashes,
// report every change without polling.
static int watch_status(const char *known) {
  int notify_fd = inotify_init1(IN_CLOEXEC);
  if (notify_fd < 0) {
    perror("inotify_init1");
    return 1;
  }
  while (true) {
    // Watch before reading so no change slips in between.
    if (inotify_add_watch(notify_fd, STATUS_DIRECTORY,
                          IN_MOVED_TO | IN_CLOSE_WRITE | IN_DELETE_SELF |
                              IN_MOVE_SELF | IN_ONLYDIR) < 0) {
      // systemd creates the directory when the service starts.
      if (errno != ENOENT ||
          inotify_add_watch(notify_fd, "/run",
                            IN_CREATE | IN_MOVED_TO | IN_ONLYDIR) < 0) {
        perror("inotify_add_watch");
        return 1;
      }
    }
    char mode[32];
    int pidfd;
    read_status(mode, sizeof(mode), &pidfd);
    if (strcmp(mode, known) != 0) {
      if (pidfd >= 0) close(pidfd);
      printf("%s\n", mode);
      return fflush(stdout) == 0 ? 0 : 1;
    }

    // Standard output reports POLLERR once the widget stops reading.
    struct pollfd fds[] = {
        {.fd = notify_fd, .events = POLLIN},
        {.fd = STDOUT_FILENO, .events = 0},
        {.fd = pidfd, .events = POLLIN},
    };
    int result;
    do {
      result = poll(fds, pidfd >= 0 ? 3 : 2, -1);
    } while (result < 0 && errno == EINTR);
    if (pidfd >= 0) close(pidfd);
    if (result < 0) {
      perror("poll");
      return 1;
    }
    if (fds[1].revents & (POLLERR | POLLHUP)) return 0;
    if (fds[0].revents & POLLIN) {
      char events[4096]
          __attribute__((aligned(__alignof__(struct inotify_event))));
      if (read(notify_fd, events, sizeof(events)) < 0 && errno != EINTR) {
        perror("read inotify");
        return 1;
      }
    }
  }
}

enum back_gesture {
  BACK_IDLE,
  BACK_PENDING,
  BACK_STARTED_SCROLL,
  BACK_EXITING_SCROLL,
};

struct gesture_state {
  enum back_gesture back;
  bool meta_locked;
  bool scroll_locked;
  uint64_t motion;
};

struct mouse_proxy {
  const char *device;
  int input_fd;
  int mouse_fd;
  uint32_t last_scan;
};

struct proxy_state {
  struct mouse_proxy mice[2];
  struct gesture_state gesture;
  int keyboard_fd;
  int back_input_fd;
  int scroll_mouse_fd;
  unsigned threshold;
};

struct actions {
  int meta;
  int scroll;
};

static struct actions no_actions(void) {
  return (struct actions){.meta = -1, .scroll = -1};
}

static struct actions handle_back(struct gesture_state *state, int value) {
  struct actions actions = no_actions();

  if (value == 1) {
    state->motion = 0;
    if (state->scroll_locked) {
      state->scroll_locked = false;
      state->back = BACK_EXITING_SCROLL;
      actions.scroll = 0;
    } else {
      state->back = BACK_PENDING;
    }
  } else if (value == 0) {
    if (state->back == BACK_PENDING) {
      state->meta_locked = !state->meta_locked;
      actions.meta = state->meta_locked;
    }
    state->back = BACK_IDLE;
    state->motion = 0;
  }

  return actions;
}

static struct actions handle_motion(
    struct gesture_state *state, int value, unsigned threshold) {
  struct actions actions = no_actions();
  if (state->back != BACK_PENDING) return actions;

  int64_t signed_value = value;
  state->motion += signed_value < 0 ? (uint64_t)-signed_value
                                    : (uint64_t)signed_value;
  if (state->motion < threshold) return actions;

  if (state->meta_locked) {
    state->meta_locked = false;
    actions.meta = 0;
  }
  state->scroll_locked = true;
  state->back = BACK_STARTED_SCROLL;
  actions.scroll = 1;
  return actions;
}

static int expect_actions(
    const char *label, struct actions actual, int meta, int scroll) {
  if (actual.meta == meta && actual.scroll == scroll) return 0;
  fprintf(stderr,
          "self-test %s failed: got meta=%d scroll=%d, expected meta=%d "
          "scroll=%d\n",
          label, actual.meta, actual.scroll, meta, scroll);
  return -1;
}

static int self_test(void) {
  struct gesture_state state = {0};
  struct actions actions;

  actions = handle_back(&state, 1);
  if (expect_actions("tap-down", actions, -1, -1) < 0) return 1;
  actions = handle_back(&state, 0);
  if (expect_actions("tap-locks-meta", actions, 1, -1) < 0) return 1;

  handle_back(&state, 1);
  actions = handle_motion(&state, 11, 12);
  if (expect_actions("motion-below-threshold", actions, -1, -1) < 0) return 1;
  actions = handle_motion(&state, -1, 12);
  if (expect_actions("motion-starts-scroll", actions, 0, 1) < 0) return 1;
  actions = handle_back(&state, 0);
  if (expect_actions("release-keeps-scroll", actions, -1, -1) < 0) return 1;

  actions = handle_back(&state, 1);
  if (expect_actions("click-stops-scroll", actions, -1, 0) < 0) return 1;
  actions = handle_back(&state, 0);
  if (expect_actions("stop-click-release", actions, -1, -1) < 0) return 1;

  handle_back(&state, 1);
  handle_motion(&state, 3, 12);
  actions = handle_back(&state, 0);
  if (expect_actions("jitter-is-still-tap", actions, 1, -1) < 0) return 1;
  handle_back(&state, 1);
  actions = handle_back(&state, 0);
  if (expect_actions("second-tap-unlocks-meta", actions, 0, -1) < 0) return 1;

  puts("mouse-meta-toggle self-test passed");
  return 0;
}

static bool bit_is_set(const unsigned long *bits, unsigned bit) {
  return (bits[bit / BITS_PER_LONG] & (1UL << (bit % BITS_PER_LONG))) != 0;
}

static int write_event(int fd, unsigned type, unsigned code, int value) {
  struct input_event event = {.type = type, .code = code, .value = value};
  const char *data = (const char *)&event;
  size_t remaining = sizeof(event);
  while (remaining > 0) {
    ssize_t written = write(fd, data, remaining);
    if (written < 0) {
      if (errno == EINTR) continue;
      return -1;
    }
    data += written;
    remaining -= (size_t)written;
  }
  return 0;
}

static int emit_key(int fd, unsigned code, int value) {
  if (write_event(fd, EV_KEY, code, value) < 0) return -1;
  return write_event(fd, EV_SYN, SYN_REPORT, 0);
}

static int apply_actions(struct proxy_state *proxy, struct mouse_proxy *mouse,
                         const struct actions *actions) {
  if (actions->meta >= 0) {
    if (emit_key(proxy->keyboard_fd, KEY_LEFTMETA, actions->meta) < 0) return -1;
    fprintf(stderr, "Meta %s\n", actions->meta ? "locked" : "released");
  }
  if (actions->scroll >= 0) {
    if (actions->scroll == 1) proxy->scroll_mouse_fd = mouse->mouse_fd;
    if (emit_key(proxy->scroll_mouse_fd, SCROLL_BUTTON, actions->scroll) < 0) return -1;
    if (actions->scroll == 0) proxy->scroll_mouse_fd = -1;
    fprintf(stderr, "scroll %s\n", actions->scroll ? "locked" : "released");
    publish_status(actions->scroll ? "scroll" : "idle");
  } else if (actions->meta >= 0) {
    publish_status(actions->meta ? "meta" : "idle");
  }
  return 0;
}

static int open_uinput(void) {
  int fd = open("/dev/uinput", O_WRONLY | O_CLOEXEC);
  if (fd < 0) perror("open /dev/uinput");
  return fd;
}

static int create_virtual_mouse(int input_fd) {
  unsigned long key_bits[NBITS(KEY_MAX)] = {0};
  unsigned long rel_bits[NBITS(REL_MAX)] = {0};
  unsigned long prop_bits[NBITS(INPUT_PROP_MAX)] = {0};
  struct input_id id = {0};
  int fd = -1;

  if (ioctl(input_fd, EVIOCGID, &id) < 0) {
    perror("EVIOCGID");
    return -1;
  }
  if (ioctl(input_fd, EVIOCGBIT(EV_KEY, sizeof(key_bits)), key_bits) < 0 ||
      ioctl(input_fd, EVIOCGBIT(EV_REL, sizeof(rel_bits)), rel_bits) < 0) {
    perror("EVIOCGBIT");
    return -1;
  }
  if (ioctl(input_fd, EVIOCGPROP(sizeof(prop_bits)), prop_bits) < 0) {
    memset(prop_bits, 0, sizeof(prop_bits));
  }

  fd = open_uinput();
  if (fd < 0) return -1;
  if (ioctl(fd, UI_SET_EVBIT, EV_KEY) < 0 ||
      ioctl(fd, UI_SET_EVBIT, EV_REL) < 0) {
    perror("UI_SET_EVBIT");
    goto error;
  }

  for (unsigned code = BTN_MISC; code <= KEY_MAX; ++code) {
    if (code == BTN_SIDE || code == BTN_BACK) continue;
    if (bit_is_set(key_bits, code) && ioctl(fd, UI_SET_KEYBIT, code) < 0) {
      perror("UI_SET_KEYBIT");
      goto error;
    }
  }
  if (ioctl(fd, UI_SET_KEYBIT, SCROLL_BUTTON) < 0 ||
      ioctl(fd, UI_SET_KEYBIT, BTN_EXTRA) < 0) {
    perror("UI_SET_KEYBIT scroll and forward buttons");
    goto error;
  }
  for (unsigned code = 0; code <= REL_MAX; ++code) {
    if (bit_is_set(rel_bits, code) && ioctl(fd, UI_SET_RELBIT, code) < 0) {
      perror("UI_SET_RELBIT");
      goto error;
    }
  }
  for (unsigned code = 0; code <= INPUT_PROP_MAX; ++code) {
    if (bit_is_set(prop_bits, code) && ioctl(fd, UI_SET_PROPBIT, code) < 0) {
      perror("UI_SET_PROPBIT");
      goto error;
    }
  }

  struct uinput_setup setup = {.id = id};
  // KWin keys pointer settings by vendor, product and name. Give the supported
  // Instant mouse the original proxy's identity so both use those settings.
  if (id.bustype == BUS_USB && id.vendor == 0x18f8 && id.product == 0x1286) {
    setup.id.vendor = 0x1ea7;
    setup.id.product = 0x0066;
  }
  snprintf(setup.name, sizeof(setup.name), "Shift Layout Mouse Proxy");
  if (ioctl(fd, UI_DEV_SETUP, &setup) < 0 ||
      ioctl(fd, UI_DEV_CREATE) < 0) {
    perror("create virtual mouse");
    goto error;
  }
  return fd;

error:
  close(fd);
  return -1;
}

static int create_virtual_keyboard(const struct input_id *mouse_id) {
  int fd = open_uinput();
  if (fd < 0) return -1;
  if (ioctl(fd, UI_SET_EVBIT, EV_KEY) < 0 ||
      ioctl(fd, UI_SET_KEYBIT, KEY_LEFTMETA) < 0) {
    perror("configure virtual keyboard");
    close(fd);
    return -1;
  }

  struct uinput_setup setup = {.id = *mouse_id};
  snprintf(setup.name, sizeof(setup.name), "2.4G Mouse Meta Toggle");
  if (ioctl(fd, UI_DEV_SETUP, &setup) < 0 ||
      ioctl(fd, UI_DEV_CREATE) < 0) {
    perror("create virtual keyboard");
    close(fd);
    return -1;
  }
  return fd;
}

static void destroy_virtual_device(int fd) {
  if (fd < 0) return;
  if (ioctl(fd, UI_DEV_DESTROY) < 0 && errno != ENODEV) {
    perror("UI_DEV_DESTROY");
  }
  close(fd);
}

static bool has_pointer_motion(int fd) {
  unsigned long rel_bits[NBITS(REL_MAX)] = {0};

  if (ioctl(fd, EVIOCGBIT(EV_REL, sizeof(rel_bits)), rel_bits) < 0) {
    return false;
  }
  return bit_is_set(rel_bits, REL_X) && bit_is_set(rel_bits, REL_Y);
}

static bool same_physical_device(
    int fd, const struct input_id *expected_id, const char *expected_phys) {
  struct input_id id = {0};
  char phys[256] = {0};

  if (ioctl(fd, EVIOCGID, &id) < 0 ||
      ioctl(fd, EVIOCGPHYS(sizeof(phys)), phys) < 0) {
    return false;
  }
  return id.bustype == expected_id->bustype &&
         id.vendor == expected_id->vendor &&
         id.product == expected_id->product &&
         id.version == expected_id->version &&
         strcmp(phys, expected_phys) == 0;
}

static int find_pointer_sibling(int reference_fd) {
  struct input_id reference_id = {0};
  char reference_phys[256] = {0};
  DIR *directory = NULL;
  int result = -1;

  if (ioctl(reference_fd, EVIOCGID, &reference_id) < 0 ||
      ioctl(reference_fd, EVIOCGPHYS(sizeof(reference_phys)),
            reference_phys) < 0 ||
      reference_phys[0] == '\0') {
    return -1;
  }

  directory = opendir("/dev/input");
  if (!directory) return -1;

  for (struct dirent *entry = readdir(directory); entry;
       entry = readdir(directory)) {
    char path[sizeof("/dev/input/") + sizeof(entry->d_name)];
    char *end = NULL;

    if (strncmp(entry->d_name, "event", 5) != 0) continue;
    (void)strtoul(entry->d_name + 5, &end, 10);
    if (end == entry->d_name + 5 || *end != '\0') continue;

    snprintf(path, sizeof(path), "/dev/input/%s", entry->d_name);
    int candidate = open(path, O_RDONLY | O_CLOEXEC);
    if (candidate < 0) continue;
    if (has_pointer_motion(candidate) &&
        same_physical_device(candidate, &reference_id, reference_phys)) {
      fprintf(stderr, "using motion-capable sibling %s\n", path);
      result = candidate;
      break;
    }
    close(candidate);
  }

  closedir(directory);
  return result;
}

static int open_mouse_device(const char *device) {
  int reference_fd = open(device, O_RDONLY | O_CLOEXEC);
  if (reference_fd < 0) return -1;
  if (has_pointer_motion(reference_fd)) return reference_fd;

  fprintf(stderr, "%s has no pointer motion; checking sibling event nodes\n",
          device);
  int pointer_fd = find_pointer_sibling(reference_fd);
  close(reference_fd);
  if (pointer_fd < 0) errno = ENODEV;
  return pointer_fd;
}

static void release_gesture(struct proxy_state *proxy, int mouse_fd,
                            int keyboard_fd) {
  if (keyboard_fd >= 0 && proxy->gesture.meta_locked) {
    emit_key(keyboard_fd, KEY_LEFTMETA, 0);
    proxy->gesture.meta_locked = false;
  }
  if (mouse_fd >= 0 && proxy->scroll_mouse_fd == mouse_fd) {
    emit_key(mouse_fd, SCROLL_BUTTON, 0);
    proxy->scroll_mouse_fd = -1;
    proxy->gesture.scroll_locked = false;
  }
}

static void disconnect_mouse(struct proxy_state *proxy,
                             struct mouse_proxy *mouse) {
  if (mouse->mouse_fd >= 0 && proxy->scroll_mouse_fd == mouse->mouse_fd) {
    release_gesture(proxy, mouse->mouse_fd, -1);
    usleep(20000);
    publish_status("idle");
  }
  destroy_virtual_device(mouse->mouse_fd);
  mouse->mouse_fd = -1;

  if (mouse->input_fd < 0) return;
  if (proxy->back_input_fd == mouse->input_fd) {
    proxy->back_input_fd = -1;
    proxy->gesture.back = BACK_IDLE;
    proxy->gesture.motion = 0;
  }
  ioctl(mouse->input_fd, EVIOCGRAB, 0);
  close(mouse->input_fd);
  mouse->input_fd = -1;
  mouse->last_scan = 0;
}

static void disconnect_keyboard(struct proxy_state *proxy) {
  if (proxy->keyboard_fd < 0) return;
  if (proxy->gesture.meta_locked) {
    release_gesture(proxy, -1, proxy->keyboard_fd);
    usleep(20000);
  }
  destroy_virtual_device(proxy->keyboard_fd);
  proxy->keyboard_fd = -1;
  proxy->gesture = (struct gesture_state){0};
  publish_status("waiting");
}

static void connect_mouse(struct proxy_state *proxy, struct mouse_proxy *mouse) {
  mouse->input_fd = open_mouse_device(mouse->device);
  if (mouse->input_fd < 0) return;

  if (ioctl(mouse->input_fd, EVIOCGRAB, 1) < 0) {
    perror("EVIOCGRAB");
    goto error;
  }
  mouse->mouse_fd = create_virtual_mouse(mouse->input_fd);
  if (mouse->mouse_fd < 0) goto error;

  bool first_mouse = proxy->keyboard_fd < 0;
  if (first_mouse) {
    struct input_id id;
    if (ioctl(mouse->input_fd, EVIOCGID, &id) < 0) {
      perror("EVIOCGID");
      goto error;
    }
    proxy->keyboard_fd = create_virtual_keyboard(&id);
    if (proxy->keyboard_fd < 0) goto error;
  }
  usleep(100000);

  fprintf(stderr, "proxying %s with motion threshold %u\n",
          mouse->device, proxy->threshold);
  if (first_mouse) publish_status("idle");
  return;

error:
  disconnect_mouse(proxy, mouse);
}

enum read_result {
  READ_OK,
  READ_DISCONNECTED,
  READ_ERROR,
};

static enum read_result process_event(struct proxy_state *proxy,
                                      struct mouse_proxy *mouse,
                                      const struct input_event *event) {
  if (event->type == EV_MSC && event->code == MSC_SCAN) {
    mouse->last_scan = (uint32_t)event->value;
    return READ_OK;
  }
  if (event->type == EV_SYN && event->code == SYN_DROPPED) {
    fprintf(stderr, "input event buffer overrun; reconnecting %s\n", mouse->device);
    return READ_DISCONNECTED;
  }
  if (event->type == EV_KEY) {
    bool is_back = event->code == BTN_SIDE || event->code == BTN_BACK ||
                   mouse->last_scan == BACK_SCAN_CODE;
    mouse->last_scan = 0;
    if (is_back) {
      // Keep a pending gesture on its originating mouse. Once scrolling is
      // locked, either back button can cancel it, even before the first release.
      if (event->value == 1 &&
          (proxy->back_input_fd < 0 || proxy->gesture.scroll_locked)) {
        proxy->back_input_fd = mouse->input_fd;
      }
      if (proxy->back_input_fd != mouse->input_fd) return READ_OK;

      struct actions actions = handle_back(&proxy->gesture, event->value);
      if (event->value == 0) proxy->back_input_fd = -1;
      return apply_actions(proxy, mouse, &actions) < 0 ? READ_ERROR : READ_OK;
    }
  }
  if (event->type == EV_REL && (event->code == REL_X || event->code == REL_Y) &&
      proxy->back_input_fd == mouse->input_fd) {
    struct actions actions = handle_motion(
        &proxy->gesture, event->value, proxy->threshold);
    if (apply_actions(proxy, mouse, &actions) < 0) return READ_ERROR;
  }
  if (event->type == EV_MSC) return READ_OK;
  if (write(mouse->mouse_fd, event, sizeof(*event)) != (ssize_t)sizeof(*event)) {
    perror("forward mouse event");
    return READ_DISCONNECTED;
  }
  if (event->type == EV_SYN) mouse->last_scan = 0;
  return READ_OK;
}

static enum read_result read_mouse_events(struct proxy_state *proxy,
                                          struct mouse_proxy *mouse) {
  struct input_event events[64];
  ssize_t size = read(mouse->input_fd, events, sizeof(events));
  if (size < 0) {
    if (errno == EINTR) return READ_OK;
    if (errno != ENODEV) perror("read mouse events");
    return READ_DISCONNECTED;
  }
  if (size == 0) return READ_DISCONNECTED;
  if ((size_t)size % sizeof(events[0]) != 0) {
    fprintf(stderr, "short mouse event read\n");
    return READ_DISCONNECTED;
  }

  size_t count = (size_t)size / sizeof(events[0]);
  for (size_t i = 0; i < count; ++i) {
    enum read_result result = process_event(proxy, mouse, &events[i]);
    if (result != READ_OK) return result;
  }
  return READ_OK;
}

static void handle_signal(int signal_number) {
  (void)signal_number;
  stop_requested = 1;
}

static int run_proxies(const char *device, unsigned threshold) {
  struct proxy_state proxy = {
      .mice = {
          {.device = device ? device : DEFAULT_DEVICE, .input_fd = -1, .mouse_fd = -1},
          {.device = device ? NULL : INSTANT_DEVICE, .input_fd = -1, .mouse_fd = -1},
      },
      .keyboard_fd = -1,
      .back_input_fd = -1,
      .scroll_mouse_fd = -1,
      .threshold = threshold,
  };
  size_t count = sizeof(proxy.mice) / sizeof(proxy.mice[0]);
  struct pollfd fds[1 + sizeof(proxy.mice) / sizeof(proxy.mice[0])];
  int result = 1;

  // Retry missing devices even while another mouse is continuously sending events.
  int retry_fd = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC);
  struct itimerspec retry = {.it_value = {.tv_nsec = 1}, .it_interval = {.tv_sec = 1}};
  if (retry_fd < 0 || timerfd_settime(retry_fd, 0, &retry, NULL) < 0) {
    perror("set device retry timer");
    if (retry_fd >= 0) close(retry_fd);
    return result;
  }

  fds[0] = (struct pollfd){.fd = retry_fd, .events = POLLIN};
  publish_status("waiting");
  while (!stop_requested) {
    for (size_t i = 0; i < count; ++i) {
      fds[i + 1] = (struct pollfd){.fd = proxy.mice[i].input_fd, .events = POLLIN};
    }

    if (poll(fds, count + 1, -1) < 0) {
      if (errno == EINTR) continue;
      perror("poll mouse devices");
      goto cleanup;
    }

    bool connected = false;
    for (size_t i = 0; i < count; ++i) {
      struct mouse_proxy *mouse = &proxy.mice[i];
      if (fds[i + 1].revents != 0) {
        enum read_result read_result = read_mouse_events(&proxy, mouse);
        if (read_result == READ_ERROR) {
          perror("emit gesture action");
          goto cleanup;
        }
        if (read_result == READ_DISCONNECTED) disconnect_mouse(&proxy, mouse);
      }
      if (mouse->input_fd >= 0) connected = true;
    }
    if (!connected) disconnect_keyboard(&proxy);

    if (fds[0].revents & POLLIN) {
      uint64_t expirations;
      if (read(retry_fd, &expirations, sizeof(expirations)) < 0) {
        if (errno == EINTR) continue;
        perror("read device retry timer");
        goto cleanup;
      }
      for (size_t i = 0; i < count; ++i) {
        struct mouse_proxy *mouse = &proxy.mice[i];
        if (mouse->device && mouse->input_fd < 0) connect_mouse(&proxy, mouse);
      }
    }
  }
  result = 0;

cleanup:
  for (size_t i = 0; i < count; ++i) disconnect_mouse(&proxy, &proxy.mice[i]);
  disconnect_keyboard(&proxy);
  close(retry_fd);
  publish_status("stopped");
  return result;
}

int main(int argc, char **argv) {
  const char *device = NULL;
  unsigned threshold = DEFAULT_MOTION_THRESHOLD;

  if (argc == 2 && strcmp(argv[1], "--self-test") == 0) return self_test();
  if (argc == 3 && strcmp(argv[1], "--watch") == 0) {
    return watch_status(argv[2]);
  }
  if (argc > 3) {
    fprintf(stderr,
            "usage: %s [device [motion-threshold]]\n"
            "       %s --watch known-mode\n",
            argv[0], argv[0]);
    return 2;
  }
  if (argc >= 2) device = argv[1];
  if (argc == 3) {
    char *end = NULL;
    unsigned long parsed = strtoul(argv[2], &end, 10);
    if (*argv[2] == '\0' || *end != '\0' || parsed == 0 || parsed > 10000) {
      fprintf(stderr, "invalid motion threshold: %s\n", argv[2]);
      return 2;
    }
    threshold = (unsigned)parsed;
  }

  struct sigaction action = {.sa_handler = handle_signal};
  sigemptyset(&action.sa_mask);
  sigaction(SIGINT, &action, NULL);
  sigaction(SIGTERM, &action, NULL);

  return run_proxies(device, threshold);
}
