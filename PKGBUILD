# Maintainer: Florian Loitsch <florian@toit.io>
pkgname=shift_layout
pkgver=1.0.0
pkgrel=14
pkgdesc="Customized keyboard layout shifting digits"
arch=('x86_64')
url="https://github.com/floitsch/keyboard_layout"
license=('Unlicense')
depends=('systemd' 'xkeyboard-config')
makedepends=()
optdepends=('plasma-workspace: Mouse Mode Indicator panel widget'
            'plasma5support: Plasma 6 widget status reader')
provides=('us_shift_layout')
conflicts=('us_shift_layout')
replaces=('us_shift_layout')
install=shift_layout.install
source=(
  "us_shifted"
  "evdev_us_shifted.xml"
  "dv_shifted"
  "evdev_dv_shifted.xml"
  "90-custom-keyboard.hwdb"
  "90-shift-layout-dell-precision-5490.hwdb"
  "91-shift-layout-kinesis-dvorak.hwdb"
  "70-shift-layout-usb-keyboard.rules"
  "90-shift-layout-mouse.conf"
  "mouse-meta-toggle.c"
  "check-mouse-proxy.c::file://$startdir/tests/check-mouse-proxy.c"
  "shift-layout-mouse.service"
  "metadata.json::file://$startdir/plasma/org.floitsch.shiftlayout.status/metadata.json"
  "main.qml::file://$startdir/plasma/org.floitsch.shiftlayout.status/contents/ui/main.qml"
  "configGeneral.qml::file://$startdir/plasma/org.floitsch.shiftlayout.status/contents/ui/configGeneral.qml"
  "main.xml::file://$startdir/plasma/org.floitsch.shiftlayout.status/contents/config/main.xml"
  "config.qml::file://$startdir/plasma/org.floitsch.shiftlayout.status/contents/config/config.qml"
  )
noextract=()
md5sums=('4cfa726b4f987f3f5877419faa5b2f9c'
         '340790b137f5fea2452a646d7c00be91'
         '7af99ffd1f0422cf4c37bcc88b79987e'
         '20258133f4319699fc37cab174f27830'
         'f60bb08fb582050c9e15f13f63cf283d'
         '431a0ce00ca6603746a5e26f29d0c590'
         'd0d30db2a56f4d1d6cff6c6aecad4192'
         'c349853f1684f008ef2da88db5a14e92'
         '9f459a678a66fcaa12120f875ccd3963'
         '56e3169a95a90d6f1777e9fef42c3e11'
         '75eb4c174e11b99d5aea0707d6651d1a'
         'c8897dee7bf32536ee1bbf9d43a03a81'
         '8ae91623f4198bab84bc867eda5d6c02'
         'b510919fbe5996740f9a8b68f13443b6'
         '10f9c5f6a5ee09dcdbe42e9b9f78c98b'
         '1f33ec0eb6986f92322c8439b8484b46'
         '55ba386ce9d563fd7eda6a9d6dbf1c75')

build() {
	cc $CPPFLAGS $CFLAGS -std=c11 -Wall -Wextra -Werror \
		-o mouse-meta-toggle "$srcdir/mouse-meta-toggle.c" $LDFLAGS
}

check() {
	./mouse-meta-toggle --self-test
	cc $CPPFLAGS $CFLAGS -std=c11 -Wall -Wextra -Werror -I"$srcdir" \
		-o check-mouse-proxy "$srcdir/check-mouse-proxy.c" $LDFLAGS
	./check-mouse-proxy
}

package() {
	install -Dm644 "$srcdir/us_shifted" \
		"$pkgdir/usr/share/xkeyboard-config-2/symbols/us_shifted"
	install -Dm644 "$srcdir/dv_shifted" \
		"$pkgdir/usr/share/xkeyboard-config-2/symbols/dv_shifted"
	install -Dm644 "$srcdir/evdev_us_shifted.xml" \
		"$pkgdir/usr/share/xkeyboard-config-2/rules/evdev_us_shifted.xml"
	install -Dm644 "$srcdir/evdev_dv_shifted.xml" \
		"$pkgdir/usr/share/xkeyboard-config-2/rules/evdev_dv_shifted.xml"
	install -Dm644 "$srcdir/90-custom-keyboard.hwdb" \
		"$pkgdir/etc/udev/hwdb.d/90-custom-keyboard.hwdb"
	install -Dm644 "$srcdir/90-shift-layout-dell-precision-5490.hwdb" \
		"$pkgdir/etc/udev/hwdb.d/90-shift-layout-dell-precision-5490.hwdb"
	install -Dm644 "$srcdir/91-shift-layout-kinesis-dvorak.hwdb" \
		"$pkgdir/etc/udev/hwdb.d/91-shift-layout-kinesis-dvorak.hwdb"
	install -Dm644 "$srcdir/70-shift-layout-usb-keyboard.rules" \
		"$pkgdir/usr/lib/udev/rules.d/70-shift-layout-usb-keyboard.rules"
	install -Dm644 "$srcdir/90-shift-layout-mouse.conf" \
		"$pkgdir/usr/share/X11/xorg.conf.d/90-shift-layout-mouse.conf"
	install -Dm755 mouse-meta-toggle \
		"$pkgdir/usr/lib/shift_layout/mouse-meta-toggle"
	install -Dm644 "$srcdir/shift-layout-mouse.service" \
		"$pkgdir/usr/lib/systemd/system/shift-layout-mouse.service"

	# makepkg copies local sources into srcdir using their base names.
	install -Dm644 "$srcdir/metadata.json" \
		"$pkgdir/usr/share/plasma/plasmoids/org.floitsch.shiftlayout.status/metadata.json"
	install -Dm644 "$srcdir/main.qml" \
		"$pkgdir/usr/share/plasma/plasmoids/org.floitsch.shiftlayout.status/contents/ui/main.qml"
	install -Dm644 "$srcdir/configGeneral.qml" \
		"$pkgdir/usr/share/plasma/plasmoids/org.floitsch.shiftlayout.status/contents/ui/configGeneral.qml"
	install -Dm644 "$srcdir/main.xml" \
		"$pkgdir/usr/share/plasma/plasmoids/org.floitsch.shiftlayout.status/contents/config/main.xml"
	install -Dm644 "$srcdir/config.qml" \
		"$pkgdir/usr/share/plasma/plasmoids/org.floitsch.shiftlayout.status/contents/config/config.qml"
}
