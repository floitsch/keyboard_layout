// Copyright (C) 2026 Florian Loitsch.
// SPDX-License-Identifier: Unlicense

// Exercise the actual event forwarding and output without grabbing any devices.
// Build from the repository root with -I. and the same flags as the proxy.
#define main proxy_main
#include "mouse-meta-toggle.c"
#undef main

#define EVENT(t, c, v) {.type = (t), .code = (c), .value = (v)}
#define SYNC EVENT(EV_SYN, SYN_REPORT, 0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static int expect_events(const char *label, FILE *output,
                         const struct input_event *expected, size_t count) {
  rewind(output);
  for (size_t i = 0; i < count; ++i) {
    struct input_event actual;
    if (fread(&actual, sizeof(actual), 1, output) != 1 ||
        actual.type != expected[i].type || actual.code != expected[i].code ||
        actual.value != expected[i].value) {
      fprintf(stderr, "%s: unexpected output at event %zu\n", label, i);
      return 1;
    }
  }
  if (fgetc(output) != EOF || ferror(output)) {
    fprintf(stderr, "%s: unexpected trailing output\n", label);
    return 1;
  }
  return 0;
}

static int check_sequence(const char *label,
                           const struct input_event *input, size_t input_count,
                           const struct input_event *mouse, size_t mouse_count,
                           const struct input_event *keyboard,
                           size_t keyboard_count) {
  FILE *mouse_output = tmpfile();
  FILE *keyboard_output = tmpfile();
  if (!mouse_output || !keyboard_output) {
    perror("tmpfile");
    exit(1);
  }
  struct proxy_state proxy = {
      .mice = {{.input_fd = 0, .mouse_fd = fileno(mouse_output)}},
      .keyboard_fd = fileno(keyboard_output),
      .back_input_fd = -1,
      .scroll_mouse_fd = -1,
      .threshold = 12,
  };
  int failed = 0;
  for (size_t i = 0; i < input_count; ++i) {
    if (process_event(&proxy, &proxy.mice[0], &input[i]) != READ_OK) {
      fprintf(stderr, "%s: failed to process event %zu\n", label, i);
      failed = 1;
      break;
    }
  }
  release_gesture(&proxy, fileno(mouse_output), fileno(keyboard_output));
  failed |= expect_events(label, mouse_output, mouse, mouse_count);
  failed |= expect_events(label, keyboard_output, keyboard, keyboard_count);
  fclose(mouse_output);
  fclose(keyboard_output);
  return failed;
}

static int check_cross_mouse_scroll(void) {
  FILE *first_mouse = tmpfile();
  FILE *second_mouse = tmpfile();
  FILE *keyboard = tmpfile();
  if (!first_mouse || !second_mouse || !keyboard) {
    perror("tmpfile");
    exit(1);
  }
  struct proxy_state proxy = {
      .mice = {
          {.input_fd = 0, .mouse_fd = fileno(first_mouse)},
          {.input_fd = 1, .mouse_fd = fileno(second_mouse)},
      },
      .keyboard_fd = fileno(keyboard),
      .back_input_fd = -1,
      .scroll_mouse_fd = -1,
      .threshold = 12,
  };
  const struct {
    unsigned mouse;
    struct input_event event;
  } input[] = {
      {0, EVENT(EV_KEY, BTN_SIDE, 1)},
      {1, EVENT(EV_REL, REL_X, 20)},
      {0, EVENT(EV_REL, REL_Y, 12)},
      {1, EVENT(EV_KEY, BTN_BACK, 1)},
      {0, EVENT(EV_KEY, BTN_SIDE, 0)},
      {1, EVENT(EV_KEY, BTN_BACK, 0)},
  };
  int failed = 0;
  for (size_t i = 0; i < COUNT(input); ++i) {
    if (process_event(&proxy, &proxy.mice[input[i].mouse], &input[i].event) != READ_OK) {
      fprintf(stderr, "cross-mouse scroll: failed to process event %zu\n", i);
      failed = 1;
      break;
    }
  }
  // The second mouse's motion passes through and its back button releases
  // the scroll button on the first mouse. Neither release toggles Meta.
  const struct input_event first[] = {
      EVENT(EV_KEY, BTN_TASK, 1), SYNC, EVENT(EV_REL, REL_Y, 12),
      EVENT(EV_KEY, BTN_TASK, 0), SYNC,
  };
  const struct input_event second[] = {EVENT(EV_REL, REL_X, 20)};
  failed |= expect_events("first mouse", first_mouse, first, COUNT(first));
  failed |= expect_events("second mouse", second_mouse, second, COUNT(second));
  failed |= expect_events("shared keyboard", keyboard, NULL, 0);
  fclose(first_mouse);
  fclose(second_mouse);
  fclose(keyboard);
  return failed;
}

int main(void) {
  unsetenv("RUNTIME_DIRECTORY");
  int failed = 0;
  const struct input_event meta_click[] = {
      EVENT(EV_KEY, KEY_LEFTMETA, 1), SYNC,
      EVENT(EV_KEY, KEY_LEFTMETA, 0), SYNC,
  };
  // All supported representations of physical Back are consumed, including
  // the old hwdb Meta remap identified by its scan code.
  const unsigned back_codes[] = {BTN_SIDE, BTN_BACK, KEY_LEFTMETA};
  for (size_t i = 0; i < COUNT(back_codes); ++i) {
    struct input_event input[] = {
        EVENT(EV_MSC, MSC_SCAN, i == 2 ? BACK_SCAN_CODE : 0),
        EVENT(EV_KEY, back_codes[i], 1), SYNC,
        EVENT(EV_MSC, MSC_SCAN, i == 2 ? BACK_SCAN_CODE : 0),
        EVENT(EV_KEY, back_codes[i], 0), SYNC,
    };
    const struct input_event mouse[] = {SYNC, SYNC};
    failed |= check_sequence("Meta click", input, COUNT(input),
                             mouse, COUNT(mouse), meta_click, COUNT(meta_click));
  }
  const struct input_event input[] = {
      EVENT(EV_KEY, BTN_SIDE, 1), SYNC,
      EVENT(EV_REL, REL_X, 12), SYNC,
      EVENT(EV_KEY, BTN_SIDE, 0), SYNC,
      // Cancel immediately, with no more motion. libinput can replay the
      // synthetic scrolling button as a click in this case.
      EVENT(EV_KEY, BTN_SIDE, 1), SYNC,
      EVENT(EV_KEY, BTN_SIDE, 0), SYNC,
  };
  const struct input_event mouse[] = {
      SYNC,
      EVENT(EV_KEY, BTN_TASK, 1), SYNC,
      EVENT(EV_REL, REL_X, 12), SYNC, SYNC,
      EVENT(EV_KEY, BTN_TASK, 0), SYNC, SYNC, SYNC,
  };
  failed |= check_sequence("cancel before scrolling", input, COUNT(input),
                           mouse, COUNT(mouse), NULL, 0);
  const struct input_event disconnect_mouse[] = {
      SYNC,
      EVENT(EV_KEY, BTN_TASK, 1), SYNC,
      EVENT(EV_REL, REL_X, 12), SYNC,
      EVENT(EV_KEY, BTN_TASK, 0), SYNC,
  };
  failed |= check_sequence("disconnect during scrolling", input, 4,
                           disconnect_mouse, COUNT(disconnect_mouse), NULL, 0);
  // Below-threshold jitter still toggles Meta, never a mouse button.
  const struct input_event jitter[] = {
      EVENT(EV_KEY, BTN_SIDE, 1),
      EVENT(EV_REL, REL_Y, -11), SYNC,
      EVENT(EV_KEY, BTN_SIDE, 0), SYNC,
  };
  const struct input_event jitter_mouse[] = {
      EVENT(EV_REL, REL_Y, -11), SYNC, SYNC,
  };
  failed |= check_sequence("jitter", jitter, COUNT(jitter),
                           jitter_mouse, COUNT(jitter_mouse),
                           meta_click, COUNT(meta_click));
  const struct input_event passthrough[] = {
      EVENT(EV_KEY, BTN_EXTRA, 1), SYNC,
      EVENT(EV_KEY, BTN_EXTRA, 0), SYNC,
      EVENT(EV_KEY, BTN_LEFT, 1), SYNC,
      EVENT(EV_KEY, BTN_LEFT, 0), SYNC,
      EVENT(EV_REL, REL_X, -20), EVENT(EV_REL, REL_Y, 5), SYNC,
      EVENT(EV_REL, REL_WHEEL, -1), SYNC,
  };
  failed |= check_sequence("ordinary mouse input", passthrough,
                           COUNT(passthrough), passthrough, COUNT(passthrough),
                           NULL, 0);
  failed |= check_cross_mouse_scroll();
  if (!failed) puts("mouse proxy event tests passed");
  return failed;
}
