#!/bin/sh

set -eu

ARCH=$(uname -m)
export ARCH
export OUTPATH=./dist
export OUTNAME="MoodBoost-${APP_VERSION:-2.0.0}-anylinux-${ARCH}.AppImage"
export ADD_HOOKS="self-updater.hook"
export UPINFO="gh-releases-zsync|${GITHUB_REPOSITORY%/*}|${GITHUB_REPOSITORY#*/}|latest|*${ARCH}.AppImage.zsync"
export ICON=/usr/share/icons/hicolor/256x256/apps/moodboost.png
export DESKTOP=/usr/share/applications/io.moodboost.MoodBoost.desktop
export MAIN_BIN=moodboost
export DEPLOY_OPENGL=1

# Deploy MoodBoost, native Qt 6 Wayland + SVG plugins, bundled Tor binary + GeoIP data, and llama.cpp/GGML backends via sharun
quick-sharun \
	/usr/bin/moodboost \
	/usr/bin/tor \
	/usr/share/tor \
	/usr/lib/libggml*.so* \
	/usr/lib/qt6/plugins/iconengines \
	/usr/lib/qt6/plugins/imageformats/libqsvg.so \
	/usr/lib/qt6/plugins/platforms/libqwayland*.so \
	/usr/lib/qt6/plugins/wayland-shell-integration \
	/usr/lib/qt6/plugins/wayland-decoration-client \
	/usr/lib/qt6/plugins/wayland-graphics-integration-client

# Verify native Wayland + SVG QPA/icon plugins were bundled into AppDir
if ! find ./AppDir -name 'libqwayland*.so' | grep -q .; then
	echo "ERROR: Native Qt 6 Wayland platform plugin (libqwayland*.so) missing from AppDir!" >&2
	exit 1
fi
if ! find ./AppDir -name 'libqsvgicon.so' | grep -q .; then
	echo "ERROR: Qt 6 SVG icon plugin (libqsvgicon.so) missing from AppDir!" >&2
	exit 1
fi
echo "Verified native Qt 6 Wayland & SVG plugins in AppDir:"
find ./AppDir \( -name '*wayland*.so' -o -name '*svg*.so' \) | sort

# Turn AppDir into DwarFS + uruntime portable Anylinux AppImage
quick-sharun --make-appimage

# Smoke-test the produced AppImage inside xvfb-run
quick-sharun --test ./dist/*.AppImage

ls -lh ./dist
(
	cd ./dist
	sha256sum "$OUTNAME" > "${OUTNAME}.sha256"
)
