#!/bin/sh

set -eu

ARCH=$(uname -m)

echo "Installing package dependencies..."
echo "---------------------------------------------------------------"
pacman -Syu --noconfirm --needed \
	base-devel cmake ninja pkgconf git curl wget file patchelf python tar gzip \
	strace xorg-server-xvfb zsync desktop-file-utils \
	qt6-base qt6-svg qt6-wayland qt6-multimedia qt6-multimedia-ffmpeg qt6-tools \
	qt6ct kvantum lxqt-qtplugin \
	sqlcipher openssl botan llama-cpp tor

echo "Building MoodBoost and running Qt Test suites..."
echo "---------------------------------------------------------------"
git config --global --add safe.directory '*'
cmake -S . -B build -G Ninja \
	-DCMAKE_BUILD_TYPE=Release \
	-DCMAKE_INSTALL_PREFIX=/usr
cmake --build build --parallel "$(nproc)"
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure -V

echo "Installing MoodBoost to /usr..."
echo "---------------------------------------------------------------"
install -Dm755 build/moodboost /usr/bin/moodboost
install -Dm644 packaging/linux/io.moodboost.MoodBoost.desktop \
	/usr/share/applications/io.moodboost.MoodBoost.desktop
install -Dm644 resources/icons/app_logo.png \
	/usr/share/icons/hicolor/256x256/apps/moodboost.png
install -Dm644 packaging/linux/io.moodboost.MoodBoost.metainfo.xml \
	/usr/share/metainfo/io.moodboost.MoodBoost.metainfo.xml

echo "Installing debloated packages..."
echo "---------------------------------------------------------------"
get-debloated-pkgs --add-common --prefer-nano

# Write version to ~/version so appimagetool reads it automatically (per Anylinux AGENTS.md)
printf '%s\n' "${APP_VERSION:-2.0.0}" > ~/version
