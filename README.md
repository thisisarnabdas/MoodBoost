# MoodBoost

[![Build & Package](https://github.com/thisisarnabdas/MoodBoost/actions/workflows/build-and-release.yml/badge.svg)](https://github.com/thisisarnabdas/MoodBoost/actions/workflows/build-and-release.yml)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg)](LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C.svg)](CMakeLists.txt)
[![Qt 6 Widgets](https://img.shields.io/badge/Qt-6%20Widgets%20(100%25%20QSS--Free)-41CD52.svg)](CMakeLists.txt)
[![Platforms](https://img.shields.io/badge/Platforms-Windows%20x64%20%7C%20Linux%20AppImage-lightgrey.svg)](.github/workflows/build-and-release.yml)

**Privacy-first, offline-capable desktop wellness companion app built with Modern C++20 and native Qt 6 Widgets.**

MoodBoost combines an encrypted local mood journal, custom analytics, a 100% Internet Archive wellness library with automatic mood-based suggestions on the Home screen, 8 built-in mindfulness tools & games, a Pomodoro task manager, an optional 100% local AI companion (`llama.cpp`), and an optional Tor-routed anonymous peer group chat — all wrapped in a clean, fast, KeePassXC-inspired native desktop interface.

---

## Highlights & Features

### 1. Encrypted Local Vault (SQLCipher 4 + Botan Argon2id)
- **AES-256 Encrypted SQLite Vault (`moodboost.db`):** Powered by **SQLCipher 4.x** (256-bit AES + per-page HMAC) keyed directly via a raw 256-bit key derived with **Botan 3 Argon2id** (`128 MiB`, `t = 3`, `p = 1`, 16-byte CSPRNG salt).
- **Strict Encryption Gate:** Mandatory `PRAGMA cipher_version;` self-check on startup refuses to run if unencrypted SQLite is ever linked.
- **Zero Plaintext Leaks:** Zero `QSettings`, zero `QNetworkDiskCache`, zero disk thumbnail/media caching, and zero user-content logging.
- **Vault Security Controls:**
  - Crash-safe two-phase master passphrase rotation (`PRAGMA rekey` + atomic `QSaveFile` metadata promotion).
  - Encrypted `.mbbackup` export & integrity-verified import (`sqlcipher_export` + `PRAGMA cipher_integrity_check`).
  - Configurable inactivity auto-lock (1–60 minutes), optional lock-on-minimize, and Secure Wipe.

### 2. 100% Native Interface
- **Zero Stylesheets (0 `.qss` files):** Styled exclusively with native Qt 6 Fusion + `QProxyStyle` and native OS typography (`Segoe UI` / system UI font).
- **KeePassXC-Style Ergonomics:** Classic menu bar (`Vault`, `View → Theme`, `Tools`, `Help`), Automatic / Light / Dark palettes, resizable `QSplitter` workspace, and a clean boxed Unlock & Vault Setup experience.
- **Multi-Language Ready:** Ships with Qt Linguist translations (`English`, `Español`, `বাংলা`) and live text scaling (85%–150%).

### 3. Mood Journal, Streaks & Custom `QPainter` Analytics
- **12 Emotions with Numeric Valence:** 5 primary + 7 secondary moods (`−2` to `+2`) with timezone/DST-safe UTC + offset timestamps.
- **Native Custom Charts (No `QtCharts` / No WebView):**
  - Antialiased Donut Distribution chart (`MoodPieChartWidget`)
  - 7-day Catmull-Rom Spline Valence Trend chart (`MoodTrendChartWidget`) with interactive hover tooltips and best-day highlights
- **Streaks & Gentle Reminders:** Milestone badges (`3, 7, 14, 30, 60, 100, 365` days), daily generic system-tray / in-app check-in reminders, and supportive check-in prompts.

### 4. Internet Archive Wellness Library & Automatic Mood-Based Suggestions
- **Automatic Home Screen Suggestions:** Whenever an internet connection is available, MoodBoost automatically suggests open-license books, quotes, songs, motivational speeches, and calming videos from **Internet Archive (`archive.org`)** tailored to your latest logged mood. Click any suggestion to read or play it right away.
- **100% Internet Archive Library:** Browse by category (`Stress Relief`, `Anxiety`, `Motivation`, `Mindfulness`, `Quotes & Wisdom`) and format (`Books & Quotes`, `Songs & Audio`, `Speeches & Talks`, `Videos`), read book/text excerpts directly inside the app, stream audio/video via `QMediaPlayer` (FFmpeg), and save favorites to your encrypted vault.
- **Built-In Essentials:** 300 unique mood-grouped daily affirmations, 60 gratitude journal prompts, and a 12-country crisis & support helpline directory.

### 5. Mindfulness Tools & 8 Built-In Native `QPainter` Games
- **Mindfulness:** Animated **Box (`4-4-4-4`)** & **`4-7-8` Breathing Exercise**, plus an encrypted **Gratitude Journal**.
- **6 Classic Offline Games:** **Snake**, **Tic Tac Toe** (Easy / Medium / Unbeatable Minimax), **Memory Match**, **2048** (with Undo), **Minesweeper** (9×9, 16×16, 30×16), and **Tetris** (SRS wall-kicks) — complete with mood-aware pacing and sound effects.

### 6. To-Do List & Pomodoro Focus Timer
- Organize tasks across **Inbox/All**, **Today**, **Upcoming**, and **Completed** with priorities, tags, due dates, drag-and-drop manual ordering, and a built-in **25 / 5 / 15-minute Pomodoro timer**.

### 7. Optional 100% Local AI Companion (`llama.cpp` + SmolLM)
- **Strictly Manual Opt-In (Off by Default):** Hidden from navigation until enabled in **Profile & Settings**.
- **Verified Local Weights:** One-time resumable HTTPS download from Hugging Face (`SmolLM3-3B` Standard or `SmolLM2-1.7B-Instruct` Lite GGUF) with automatic **SHA-256 verification** against pinned hashes, or import a verified local `.gguf` file.
- **Offline CPU Inference:** Runs 100% locally on a dedicated worker thread with multi-ISA `ggml-cpu` backends, streaming token output, optional RAM-only chat mode, and a built-in multilingual **`SafetyFilter`** for crisis detection.

### 8. Optional Tor-Based Anonymous Fixed Group Chat (`#moodboost-community`)
- **Strictly Manual Opt-In (Off by Default):** Hidden from navigation until enabled in **Profile & Settings**.
- **1-Click Tor Setup (Always Latest Release):**
  - Windows installer and Linux AppImage bundle the latest official **Tor Expert Bundle** out of the box.
  - One-click **Setup / Update Tor** dynamically resolves the latest official release from `aus1.torproject.org`, verifies its **SHA-256** against Tor Project's official `sha256sums-signed-build.txt`, extracts it cleanly, and launches a loopback `ClientOnly 1` Tor daemon with live `Bootstrapped 0% → 100%` progress.
- **Fail-Closed Tor `.onion` Routing:** Forces SOCKS5h (`HostNameLookupCapability`) with zero clearnet fallback and zero local DNS leaks, auto-joining all enabled users into the fixed **`#moodboost-community`** room over OFTC's official v3 `.onion` hidden service.
- **Ephemeral Privacy:** Generates random Botan CSPRNG anonymous aliases (e.g., `CalmOwl482`) unrelated to your vault identity, ignores CTCP probes & DMs, and wipes all RAM-only chat messages & shuts down managed Tor immediately on disconnect or **Vault Lock**.

---

## Downloads & Installation

Prebuilt packages are automatically built via GitHub Actions on every push and published to **GitHub Releases** on version tags (`v*`):

| Platform | Package | Included Runtime |
| --- | --- | --- |
| **Windows (x64)** | `MoodBoost-<version>-Windows-x64-Setup.exe` | Full NSIS installer (no admin UAC required) with Qt 6, SQLCipher, Botan, FFmpeg, all `ggml-cpu` backends, and bundled Tor |
| **Linux (x86_64)** | `MoodBoost-<version>-x86_64.AppImage` | Portable self-contained AppImage with Qt 6, SQLCipher, Botan, `llama.cpp`, and bundled Tor |

### Linux AppImage Usage
```bash
chmod +x MoodBoost-*-x86_64.AppImage
./MoodBoost-*-x86_64.AppImage
```

---

## Building from Source

### Prerequisites
- **C++20 compiler** (GCC 13+, Clang 16+, or MinGW-w64 UCRT64)
- **CMake ≥ 3.21** and **Ninja**
- **Qt ≥ 6.5 LTS**: `Core`, `Gui`, `Widgets`, `Network`, `Multimedia`, `MultimediaWidgets`, `Concurrent`, `LinguistTools`, `Test`
- **SQLCipher 4.x**, **OpenSSL 3**, **Botan 3.x**
- `SQLiteCpp` and `llama.cpp` (fetched automatically via CMake `FetchContent` if not pre-installed)

### Windows (MSYS2 UCRT64)
```powershell
$env:PATH = "C:\msys64\ucrt64\bin;C:\msys64\usr\bin;$env:PATH"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 8
ctest --test-dir build --output-on-failure
```

To build the NSIS Windows installer locally (requires `mingw-w64-ucrt-x86_64-nsis`):
```powershell
makensis.exe packaging\windows\moodboost.nsi
```

### Linux (Ubuntu 24.04 / Debian)
```bash
sudo apt-get update
sudo apt-get install -y build-essential cmake ninja-build pkg-config git \
  qt6-base-dev qt6-multimedia-dev qt6-l10n-tools qt6-tools-dev-tools \
  libsqlcipher-dev libssl-dev libbotan-3-dev libgl1-mesa-dev

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel "$(nproc)"
QT_QPA_PLATFORM=offscreen ctest --test-dir build --output-on-failure
```

### CMake Options

| Option | Default | Purpose |
| --- | --- | --- |
| `MOODBOOST_IA_COLLECTION` | `"moodboost_wellness"` | Curated Internet Archive collection identifier |
| `MOODBOOST_FEEDBACK_EMAIL` | `"feedback@moodboost.example.org"` | Recipient address for user-reviewed `mailto:` feedback |
| `MOODBOOST_TOR_CHAT_HOST` | OFTC v3 `.onion` | Default Tor v3 `.onion` IRC relay host |
| `MOODBOOST_TOR_CHAT_PORT` | `6667` | Default Tor `.onion` relay port |
| `MOODBOOST_TOR_CHAT_CHANNEL` | `"moodboost-community"` | Fixed anonymous group chat channel (without leading `#`) |
| `MOODBOOST_LLAMA_VULKAN` | `OFF` | Enable Vulkan GPU backend when building `llama.cpp` |
| `MOODBOOST_BUILD_TESTS` | `ON` | Build all 5 Qt Test suites (`tst_security`, `tst_services_and_streaks`, `tst_games`, `tst_ai`, `tst_tor_chat`) |

---

## Security & Architecture Guarantees
- **No forbidden Qt modules:** Strictly zero `QtSql`, `QtWebEngine`, `QtCharts`, or QML.
- **No external telemetry or tracking:** 100% offline by default; Internet Archive, AI model download, and Tor Anonymous Chat are all explicit manual opt-ins.
- **Automated Test Suites (5/5):** Security & crypto downgrade checks, streaks & services, games engine, AI prompt/safety filter, and Tor `.onion` fail-closed + mock relay auto-join tests run on every CI build.

---

## License

Copyright (C) 2026 MoodBoost Contributors.  
Distributed under the **GNU General Public License v3.0 or later (`GPL-3.0-or-later`)** — see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
