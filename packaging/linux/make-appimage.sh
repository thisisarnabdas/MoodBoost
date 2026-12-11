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

# Deploy MoodBoost, bundled Tor binary + GeoIP data, and llama.cpp/GGML backends via sharun
quick-sharun /usr/bin/moodboost /usr/bin/tor /usr/share/tor /usr/lib/libggml*.so*

# Turn AppDir into DwarFS + uruntime portable Anylinux AppImage
quick-sharun --make-appimage

# Smoke-test the produced AppImage inside xvfb-run
quick-sharun --test ./dist/*.AppImage

ls -lh ./dist
(
	cd ./dist
	sha256sum "$OUTNAME" > "${OUTNAME}.sha256"
)
