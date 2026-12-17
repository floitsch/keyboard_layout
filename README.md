# Customized keyboard layouts and mouse gestures

This repository contains shifted US and Dvorak keyboard layouts for Linux and
Android, device-specific Linux keyboard remaps, and a mouse gesture service for
KDE Wayland.

Both layouts put `!@#$%^&*<>` on the digit row without Shift and `1234567890`
with Shift. Shift-comma and Shift-period produce parentheses.

## Linux installation (Arch Linux)

From the repository root, build and install the package as a regular user
(with `base-devel` installed):

```sh
makepkg -si
```

The package installs:

- The `us_shifted` and `dv_shifted` XKB layouts and their XML fragments under
  `/usr/share/xkeyboard-config-2/`.
- The Carbon, Dell and Kinesis keyboard hwdb files under `/etc/udev/hwdb.d/`
  and the USB keyboard rule under `/usr/lib/udev/rules.d/`.
- The mouse proxy at `/usr/lib/shift_layout/mouse-meta-toggle` and the system
  unit `shift-layout-mouse.service`.

The install hook rebuilds the hardware database, reapplies input-device rules,
and **enables and starts the mouse service automatically**. Upgrades restart
it. Layout selection and KDE button-scrolling configuration are separate steps
below.

## Linux installation (Debian and Ubuntu)

The Debian packages target Ubuntu 26.04 / xkb-data 2.46 or newer and Plasma 6.
The main Debian package contains the keyboard layouts and udev rules. The mouse
proxy is a separate optional package. Build and install them from the repository
root:

```sh
sudo apt install debhelper
dpkg-buildpackage --no-sign --build=binary
sudo apt install ../shift-layout_1.0.0-6_all.deb
# Optional mouse gesture proxy:
sudo apt install ../shift-layout-mouse_1.0.0-6_*.deb
```

Installing through the package keeps all copied files tracked by `dpkg`. The
post-install hook rebuilds the hardware database and reapplies the input-device
rules automatically. The optional mouse package installs an enabled root system
service because exclusive input-device and `/dev/uinput` access cannot be
provided safely by a user service.

Layouts are installed under `/usr/share/xkeyboard-config-2/`. The old
`/usr/share/X11/xkb` path is now a compatibility symlink owned by `xkb-data`;
shipping files there blocked the operating-system upgrade's symlink migration.

## Linux keyboard layouts (XKB)

For the current X11 session, select either layout:

```sh
setxkbmap us_shifted
# Or:
setxkbmap dv_shifted
```

For example, configure shifted US with standard Dvorak as a second layout in the
system X11 defaults:

```sh
sudo localectl --no-convert set-x11-keymap us_shifted,us dell101 ,dvorak
```

Use `dv_shifted` as the first layout for a global Dvorak setup with the
device-specific Dvorak remaps disabled.
`--no-convert` leaves the console keymap unchanged.

`setxkbmap` is for X11. Configure the layout in the compositor for Wayland.
The package installs separate XML fragments but does not merge them into the
main XKB layout registry, so the layouts may not appear in KDE's layout picker.

For either per-keyboard setup below, configure the shared `us_shifted` layout
in Plasma 6 Wayland and reload its keyboard configuration:

```sh
kwriteconfig6 --file kxkbrc --group Layout --key LayoutList --notify us_shifted
kwriteconfig6 --file kxkbrc --group Layout --key VariantList --notify ''
kwriteconfig6 --file kxkbrc --group Layout --key Use --type bool --notify true
kwriteconfig6 --file kxkbrc --group Layout --key Model --notify pc105
```

The `--notify` option tells current KWin versions to reload immediately when a
value changes. Log out and in if the configuration was already saved without
notification.

### Automatic layouts for the two USB keyboards

Select `us_shifted` as the desktop layout. Udev matches the Kinesis Advantage2
keyboard interface by USB ID `29ea:0102` at boot and on every connection. It
translates that keyboard's keycodes so the shared desktop layout produces the
same characters as `dv_shifted`. The original Kinesis (`05f3:0007`) uses
`us_shifted` directly. Both keyboards can be used at the same time.

Keep the Advantage2 firmware in QWERTY mode. The translation expects QWERTY
keycodes and the shared `us_shifted` XKB layout. To disable the translation,
mask the packaged rule and reconnect the Advantage2 to reset its kernel
keymap:

```sh
sudo ln -s /dev/null /etc/udev/rules.d/70-shift-layout-usb-keyboard.rules
sudo udevadm control --reload
```

### Shifted Dvorak on the Dell Precision 5490

Install the optional internal-keyboard translation package:

```sh
sudo apt install ../shift-layout-dell-dvorak_1.0.0-6_all.deb
```

This package translates the Dell's internal keycodes to Dvorak before the
compositor processes them. The internal keyboard produces shifted Dvorak with
the Dell modifier remaps. External keyboards follow the USB rules above. To
select Dvorak in XKB again, remove the optional package and reboot so the kernel
discards its previous scan-code mappings. Use `us_shifted` in any X11
configuration for a keyboard with an active Dvorak device remap.
The hardware remap also affects the internal keyboard at the login screen and
console (the shifted punctuation still requires the desktop XKB layout).

### SDDM login screen with device-specific Dvorak

SDDM can run its own X server even when Plasma uses Wayland. To use the same
layout there, install the shared X11 rule from the repository root:

```sh
sudo install -Dm644 99-shift-layout-dell-dvorak.conf \
  /etc/X11/xorg.conf.d/99-shift-layout-dell-dvorak.conf
```

This rule selects `us_shifted` for every keyboard and overrides earlier
device-specific rules such as `90-keyboard-layouts.conf`. The active hardware
remaps then supply Dvorak for the Dell and Advantage2. If you use a global XKB
layout instead, remove this rule so SDDM uses your system X11 defaults.

If you use a left-handed pointer in Plasma, this X11 rule applies that setting
at the login screen:

```sh
sudo install -Dm644 99-shift-layout-mouse-left-handed.conf \
  /etc/X11/xorg.conf.d/99-shift-layout-mouse-left-handed.conf
```

The rules take effect the next time SDDM starts its X server.

Check both keyboard mappings without modifying devices with
`python3 tests/check-keyboards.py` (requires libxkbcommon, xkb-data and Linux
input headers). It compares the Dell and Advantage2 translations against
`dv_shifted` at both Shift levels and checks shifted US punctuation and letters.

### References

- [Adding a custom XKB layout](https://medium.com/@damko/a-simple-humble-but-comprehensive-guide-to-xkb-for-linux-6f1ad5e13450)
- [User-specific XKB configuration](http://who-t.blogspot.com/2020/09/user-specific-xkb-configuration-putting.html)
- [Custom keyboard layouts in X11 and Wayland](https://meesha.blog/2021/custom-keyboard-layout-in-x11-and-wayland.html)
- [From xmodmap to XKB on Wayland](https://blog.stigok.com/2020/10/27/from-x11-xmodmap-to-wayland-xkb-custom-keyboard-layout.html)

## Linux physical-key remaps (udev hwdb)

`90-custom-keyboard.hwdb` retains the original Carbon X1 remap. Its legacy
input-device match is also reported by other AT keyboards, so
`90-shift-layout-dell-precision-5490.hwdb` provides a later, DMI-scoped override
for the Dell Precision 5490. Both files can be installed safely: the Dell rule
does not match the Carbon, and it overrides every Carbon scan-code assumption
that differs on the Dell.

| Physical key | Carbon X1 result | Dell Precision 5490 result |
| --- | --- | --- |
| Escape | Caps Lock | Caps Lock |
| Backtick | Escape | Escape |
| Tab | Left Control | Left Control |
| Caps Lock | `=`/`+` in Dvorak | `=`/`+` in Dvorak |
| Fn | Backtick/tilde | Firmware-managed; no standalone event |
| Left Control | Left Meta | Backtick/tilde |
| Left Meta/Windows | Left Alt | Left Alt |
| Left Alt | Tab | Tab |
| Equals/plus | Backslash/pipe | Backslash/pipe |

The mouse entry matches USB `1ea7:0066` and restores the back button to
`BTN_SIDE`, replacing the direct Meta mapping used by older package versions.
The service now handles the mouse gestures.

Package installation applies these rules automatically. To install them
manually, or reapply them after editing:

```sh
sudo install -Dm644 90-custom-keyboard.hwdb /etc/udev/hwdb.d/90-custom-keyboard.hwdb
sudo install -Dm644 90-shift-layout-dell-precision-5490.hwdb \
  /etc/udev/hwdb.d/90-shift-layout-dell-precision-5490.hwdb
sudo systemd-hwdb update
sudo udevadm trigger --subsystem-match=input
```

Use `sudo evtest` to inspect a device's scan codes and key events before adapting
the keyboard match and mappings for another keyboard. See the
[ArchWiki scancode remapping guide](https://wiki.archlinux.org/title/Map_scancodes_to_keycodes#Remap_specific_device).

## Mouse gestures on KDE Wayland

The `shift-layout-mouse` system service proxies the `1ea7:0066` 2.4G Mouse and
the `18f8:1286` Instant USB Gaming Mouse through virtual input devices. Each
mouse provides these back-button gestures:

- Click with little or no movement to toggle Left Meta (held until toggled off).
- Hold and move to the motion threshold to lock system-wide scrolling. Meta is
  released automatically when scrolling starts; releasing the button keeps
  scrolling active.
- Click again to leave scrolling mode.

The forward button and ordinary pointer, wheel, and button input pass through.
When both mice are connected, they share the Meta lock and either back button
can cancel scrolling. Scrolling follows the mouse that started it. Both
virtual pointers use the original proxy's Plasma mouse settings. The service
retries disconnected devices and releases its exclusive grabs when it stops.
If a configured event node lacks pointer motion, the service looks for a
motion-capable node from the same physical interface.

### Install and start the service

On Arch Linux, `makepkg -si` installs and starts the service as described above.
To re-enable an already installed service:

```sh
sudo systemctl enable --now shift-layout-mouse.service
```

For a manual service-only installation on a Linux system with systemd, a C
compiler, and Linux input/uinput headers, run these commands from the repository
root:

```sh
build_dir=$(mktemp -d)
cc -std=c11 -Wall -Wextra -Werror -o "$build_dir/mouse-meta-toggle" mouse-meta-toggle.c
"$build_dir/mouse-meta-toggle" --self-test
sudo install -Dm755 "$build_dir/mouse-meta-toggle" /usr/lib/shift_layout/mouse-meta-toggle
sudo install -Dm644 shift-layout-mouse.service /etc/systemd/system/shift-layout-mouse.service
rm -r "$build_dir"
sudo systemctl daemon-reload
sudo systemctl enable --now shift-layout-mouse.service
```

If upgrading from the old direct-Meta mouse remap, also install and refresh the
hwdb file using the commands above. The service runs as root to access the
physical input device and `/dev/uinput`; it is a system unit, so do not use
`systemctl --user` for it. If the journal reports that `/dev/uinput` is missing,
load the module with `sudo modprobe uinput` and restart the service.

### Enable scrolling in KDE

The proxy holds `BTN_TASK` (Linux input button 279, X11 button 12) to request
scrolling. KWin must be configured to turn that button into scrolling on the
virtual pointer. This is a separate extra button: libinput can replay the scroll
button as an ordinary click when a gesture ends before any scrolling occurs.
Using the physical Back button (`BTN_SIDE`) for this signal caused accidental
Back navigation. Physical Back clicks are consumed by the proxy.

After upgrading from a version that used button 275, reapply the settings below
to the virtual pointer. On Wayland, scrolling settings are saved per device name.

#### X11

The packages install `90-shift-layout-mouse.conf`, which configures button 12
scrolling for the virtual `Shift Layout Mouse Proxy` on the next X server
start. To configure the current session without logging out, find the proxy
device ID in `xinput list` and set its libinput properties directly. Repeat for
each connected proxy:

```sh
xinput list --short
pointer=12 # Replace with the device ID from xinput list.
xinput set-prop "$pointer" "libinput Scroll Method Enabled" 0 0 1
xinput set-prop "$pointer" "libinput Button Scrolling Button" 12
```

#### Wayland

The settings below use [KWin's input-device D-Bus properties](https://github.com/KDE/kwin/blob/master/src/backends/libinput/device.h).
Run these commands as your desktop user after the service is running and the
mouse is connected.

First list the pointer devices:

```sh
qdbus6 org.kde.KWin /org/kde/KWin/InputDevice \
  org.kde.KWin.InputDeviceManager.ListPointers
```

For a candidate event node, inspect its name and kernel path:

```sh
pointer=/org/kde/KWin/InputDevice/event9 # Replace event9 with a current event node.
busctl --user get-property org.kde.KWin "$pointer" org.kde.KWin.InputDevice name
udevadm info --query=path --name=/dev/input/"${pointer##*/}"
```

Choose `Shift Layout Mouse Proxy`; its kernel path also contains
`/devices/virtual/input/`. Configure each connected virtual pointer:

```sh
busctl --user set-property org.kde.KWin "$pointer" \
  org.kde.KWin.InputDevice scrollButton u 279
busctl --user set-property org.kde.KWin "$pointer" \
  org.kde.KWin.InputDevice scrollOnButtonDown b true
busctl --user set-property org.kde.KWin "$pointer" \
  org.kde.KWin.InputDevice scrollButtonLock b false
```

For left-handed buttons, select **Shift Layout Mouse Proxy** in KDE's Mouse
settings, or set the same property directly:

```sh
busctl --user set-property org.kde.KWin "$pointer" \
  org.kde.KWin.InputDevice leftHanded b true
```

KWin persists these properties in `~/.config/kcminputrc`. Event numbers can
change after reboot or a service restart; rediscover the node before running
these commands again.

### Thin panel indicator (Plasma 5 and 6)

The **Mouse Mode Indicator** widget displays a small rectangular strip for the
mouse service: orange for locked Meta, blue for locked scrolling, dim gray when
inactive, and red when the mouse or service is unavailable. Hover for the status.
It updates as soon as the service changes mode, without polling, reading
keyboard input or requiring desktop administrator privileges.

After installing the updated mouse service, install the widget for your desktop:

```sh
sh plasma/install-widget.sh
```

The installer detects Plasma using the available `kpackagetool6` or
`kpackagetool5`; pass `--plasma-version 5` or `--plasma-version 6` to override.
Plasma 6 requires its `plasma5support` executable data engine.
The Arch and Debian packages include the Plasma 6 widget. After upgrading from
Plasma 5, run the installer above to replace any old user-installed copy: it
takes precedence over the system package. Use `--plasma-version 6` explicitly if
both package tools are installed. Restart `plasma-plasmashell.service` with
`systemctl --user restart plasma-plasmashell.service` to reload an existing panel
widget after upgrading its files.

Enter panel edit mode, add **Mouse Mode Indicator**, and drag it to the very top
of your left panel. In its configuration, adjust **Strip thickness** from 1 to
64 pixels (default 6). On vertical panels this sets its height, and the strip
fills the available panel width. On horizontal panels it sets the width instead.
Measurements follow desktop scaling; the panel theme may add surrounding spacing.
The strip keeps its space when inactive so other widgets do not move.

The service publishes its PID and mode atomically in
`/run/shift-layout-mouse/state`. Its runtime directory is readable by the desktop
and writable only by the root service; systemd removes it when the service stops.
The widget runs `mouse-meta-toggle --watch MODE` as the desktop user, which waits
with inotify and a pidfd until the published mode differs from `MODE` or the
publishing process exits, then prints the new mode. Restart the updated service
to enable status publishing; an older service shows red.

### Configuration and troubleshooting

With no arguments, the executable looks for both supported mice using their
`/dev/input/by-id/` paths. It defaults to a threshold of 12 accumulated raw
motion units across both axes. A larger value requires more movement to enter
scrolling mode.

To choose one explicit device and optionally change its threshold, create a
systemd override:

```sh
sudo systemctl edit shift-layout-mouse.service
```

For example, set the threshold to 20 with:

```ini
[Service]
ExecStart=
ExecStart=/usr/lib/shift_layout/mouse-meta-toggle /dev/input/by-id/usb-1ea7_2.4G_Mouse-if01-event-mouse 20
```

Apply the change and inspect the service and its Meta/scroll state transitions:

```sh
sudo systemctl daemon-reload
sudo systemctl restart shift-layout-mouse.service
systemctl status shift-layout-mouse.service
journalctl -u shift-layout-mouse.service -b
```

An active service can still be waiting for the mouse. Look for the `proxying`
message in the journal to confirm it opened the device. If clicks toggle Meta
but movement does not scroll, check the KWin settings on the virtual pointer.

To stop the proxy and keep it disabled across reboots:

```sh
sudo systemctl disable --now shift-layout-mouse.service
```

A package upgrade enables and starts it again through the install hook.

## Android physical keyboard

The `android` directory builds a tiny, permission-free Android package that
provides two selectable physical-keyboard layouts:

- **US shifted + laptop key remaps**
- **Dvorak shifted + laptop key remaps**

The package uses Android's native Key Character Map overlay mechanism (the same
mechanism used by ExKeyMo). It is not an input method, has no user interface,
and does not run in the background. One overlay handles both layers: it maps the
physical keys first and then maps key/modifier combinations to characters.
The layouts intentionally omit Android's locale and layout-type hints so newer
Android versions offer both choices for every enabled input-method language.

### Build and install

Java 17 or newer, an Android SDK with platform 36, and `adb` are required.
Set `ANDROID_HOME` to the SDK directory or set `sdk.dir` in
`android/local.properties`. From this repository:

```sh
cd android
./gradlew assembleDebug
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

The debug APK is self-signed and installable. On the Android device, connect the
Bluetooth keyboard and open **Settings → System → Keyboard → Physical keyboard**
(the path varies by vendor). Select the keyboard. On newer Android versions,
first select the active input-method language row, open **Layouts**, scroll past
the built-in layouts, and choose one of the entries from **Shifted layouts**.

The mappings reproduce the final effect of `90-custom-keyboard.hwdb` followed by
`us_shifted` or `dv_shifted`:

| Physical key | Android result |
| --- | --- |
| Escape | Caps Lock |
| Backtick | Escape |
| Tab | Left Control |
| Caps Lock | `]`/`}` in US, `=`/`+` in Dvorak |
| Fn, if reported as `KEY_FN` | Backtick/tilde |
| Left Control | Left Meta |
| Left Meta/Windows | Left Alt |
| Left Alt | Tab |
| Right bracket | Backslash/bar |

The digit row produces `!@#$%^&*<>` without Shift and `1234567890` with Shift.
Shift-comma and Shift-period produce parentheses.

### Check the Bluetooth keyboard's scan codes

Standard evdev scan codes are used for all ordinary keys. Fn keys are special:
Bluetooth keyboard firmware often consumes Fn and sends only the modified key,
so Android may never see a standalone Fn press. With USB debugging enabled, use
this while pressing Fn and the other remapped keys:

```sh
adb shell getevent -lt
```

The supplied layout maps evdev `KEY_FN` (decimal scan code 464) to backtick. If
Fn produces no event, that mapping cannot be implemented in an Android layout;
choose another physical key for `GRAVE`. If it produces a different `EV_KEY`
code, replace `464` in both `.kcm` files with that code converted from
hexadecimal to decimal, rebuild, and reinstall the APK.

The Android sources are in:

- `android/app/src/main/res/raw/us_shifted.kcm`
- `android/app/src/main/res/raw/dvorak_shifted.kcm`
- `android/app/src/main/res/xml/keyboard_layouts.xml`
