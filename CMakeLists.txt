# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.21)

project(MoodBoost
    VERSION 2.0.0
    DESCRIPTION "Privacy-first offline-capable desktop wellness companion"
    LANGUAGES C CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# Documented CMake cache options (§4.6, §4.9, §4.12, §7)
set(MOODBOOST_IA_COLLECTION "moodboost_wellness" CACHE STRING "Internet Archive curated wellness collection identifier")
set(MOODBOOST_FEEDBACK_EMAIL "feedback@moodboost.example.org" CACHE STRING "Recipient email address for user-reviewed mailto feedback")
set(MOODBOOST_TOR_CHAT_HOST "oftcnet6xg6roj6d7id4y4cu6dchysacqj2ldgea73qzdagufflqxrid.onion" CACHE STRING "Default Tor v3 .onion IRC relay host for anonymous group chat")
set(MOODBOOST_TOR_CHAT_PORT 6667 CACHE STRING "Default Tor v3 .onion IRC relay port")
set(MOODBOOST_TOR_CHAT_CHANNEL "moodboost-community" CACHE STRING "Fixed anonymous group chat channel name (without leading #) auto-joined by all users")
option(MOODBOOST_LLAMA_VULKAN "Enable Vulkan GPU backend when building llama.cpp from source" OFF)
option(MOODBOOST_BUILD_TESTS "Build MoodBoost Qt Test verification suites" ON)

# Qt 6 modules (§1 — strictly NO QtSql, QtWebEngine, QtCharts/Graphs, or QML)
find_package(Qt6 6.5 REQUIRED COMPONENTS
    Core
    Gui
    Widgets
    Svg
    Network
    Multimedia
    MultimediaWidgets
    Concurrent
    LinguistTools
)

# 1. SQLCipher (strictly enforced — never links plain sqlite3, §2.1)
find_package(SQLCipher REQUIRED)

if(NOT APPLE)
    find_package(OpenSSL 3.0 REQUIRED)
endif()

# 2. Botan 3.x (Argon2id, System_RNG, secure_vector, §1.1, §2.2)
find_package(Botan 3.0 QUIET CONFIG)
if(TARGET Botan::Botan)
    set(MOODBOOST_BOTAN_TARGET Botan::Botan)
elseif(TARGET Botan::Botan-static)
    set(MOODBOOST_BOTAN_TARGET Botan::Botan-static)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(BOTAN3 REQUIRED IMPORTED_TARGET botan-3)
    set(MOODBOOST_BOTAN_TARGET PkgConfig::BOTAN3)
endif()

# 3. SQLiteCpp via FetchContent linked strictly to libsqlcipher (§2.1, §7)
include(FetchContent)

set(SQLITECPP_INTERNAL_SQLITE OFF CACHE BOOL "Never build bundled sqlite3; use SQLCipher" FORCE)
set(SQLITE_HAS_CODEC ON CACHE BOOL "Enable SQLCipher codec APIs in SQLiteCpp" FORCE)
set(SQLITE_ENABLE_COLUMN_METADATA OFF CACHE BOOL "" FORCE)
set(SQLITECPP_RUN_CPPLINT OFF CACHE BOOL "" FORCE)
set(SQLITECPP_RUN_CPPCHECK OFF CACHE BOOL "" FORCE)
set(SQLITECPP_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SQLITECPP_BUILD_TESTS OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    SQLiteCpp
    GIT_REPOSITORY https://github.com/SRombauts/SQLiteCpp.git
    GIT_TAG        3.3.2
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(SQLiteCpp)

set_target_properties(SQLiteCpp PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
target_include_directories(SQLiteCpp BEFORE PUBLIC "${SQLCipher_INCLUDE_DIR}")
target_compile_definitions(SQLiteCpp PUBLIC SQLITE_HAS_CODEC=1)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(SQLiteCpp PUBLIC "$<$<COMPILE_LANGUAGE:CXX>:-include;cstdint>")
endif()

# 4. llama.cpp (system CMake package when pre-installed, or FetchContent at pinned release tag, §4.12, §7)
find_package(llama QUIET CONFIG)
if(NOT TARGET llama)
    set(LLAMA_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(LLAMA_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(LLAMA_BUILD_SERVER OFF CACHE BOOL "" FORCE)
    set(GGML_VULKAN ${MOODBOOST_LLAMA_VULKAN} CACHE BOOL "" FORCE)
    if(APPLE)
        set(GGML_METAL ON CACHE BOOL "" FORCE)
    endif()
    FetchContent_Declare(
        llama_cpp
        GIT_REPOSITORY https://github.com/ggml-org/llama.cpp.git
        GIT_TAG        b5092
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(llama_cpp)
endif()

# Embedded Qt resources compiled as an OBJECT library so static archive linking never strips qrc registration
add_library(moodboost_resources OBJECT resources/resources.qrc)
target_link_libraries(moodboost_resources PRIVATE Qt6::Core)

# Core static library shared between main desktop executable and Qt Test suites
set(MOODBOOST_LIB_SOURCES
    src/core/Types.h
    src/core/SecureBuffer.h
    src/core/SecureBuffer.cpp
    src/core/KeyDerivation.h
    src/core/KeyDerivation.cpp
    src/core/Database.h
    src/core/Database.cpp
    src/core/Migrations.h
    src/core/Migrations.cpp
    src/core/VaultService.h
    src/core/VaultService.cpp

    src/repositories/MoodRepository.h
    src/repositories/MoodRepository.cpp
    src/repositories/TaskRepository.h
    src/repositories/TaskRepository.cpp
    src/repositories/GratitudeRepository.h
    src/repositories/GratitudeRepository.cpp
    src/repositories/FeedbackRepository.h
    src/repositories/FeedbackRepository.cpp
    src/repositories/ContentRepository.h
    src/repositories/ContentRepository.cpp
    src/repositories/GameStatsRepository.h
    src/repositories/GameStatsRepository.cpp
    src/repositories/AchievementRepository.h
    src/repositories/AchievementRepository.cpp
    src/repositories/SettingsRepository.h
    src/repositories/SettingsRepository.cpp
    src/repositories/AIChatRepository.h
    src/repositories/AIChatRepository.cpp

    src/models/MoodListModel.h
    src/models/MoodListModel.cpp
    src/models/TaskModel.h
    src/models/TaskModel.cpp
    src/models/ContentResultsModel.h
    src/models/ContentResultsModel.cpp

    src/services/ArchiveService.h
    src/services/ArchiveService.cpp
    src/services/RecommendationService.h
    src/services/RecommendationService.cpp
    src/services/AffirmationService.h
    src/services/AffirmationService.cpp
    src/services/StreakService.h
    src/services/StreakService.cpp
    src/services/ReminderService.h
    src/services/ReminderService.cpp
    src/services/IdleLockService.h
    src/services/IdleLockService.cpp
    src/services/ThemeService.h
    src/services/ThemeService.cpp
    src/services/TorDaemonManager.h
    src/services/TorDaemonManager.cpp
    src/services/TorChatService.h
    src/services/TorChatService.cpp

    src/ai/SafetyFilter.h
    src/ai/SafetyFilter.cpp
    src/ai/PromptBuilder.h
    src/ai/PromptBuilder.cpp
    src/ai/ModelManager.h
    src/ai/ModelManager.cpp
    src/ai/AIService.h
    src/ai/AIService.cpp

    src/charts/MoodPieChartWidget.h
    src/charts/MoodPieChartWidget.cpp
    src/charts/MoodTrendChartWidget.h
    src/charts/MoodTrendChartWidget.cpp

    src/games/GameAudio.h
    src/games/GameAudio.cpp
    src/games/SnakeGameWidget.h
    src/games/SnakeGameWidget.cpp
    src/games/TicTacToeWidget.h
    src/games/TicTacToeWidget.cpp
    src/games/MemoryMatchWidget.h
    src/games/MemoryMatchWidget.cpp
    src/games/Game2048Widget.h
    src/games/Game2048Widget.cpp
    src/games/MinesweeperWidget.h
    src/games/MinesweeperWidget.cpp
    src/games/TetrisWidget.h
    src/games/TetrisWidget.cpp
    src/games/GratitudeJournalWidget.h
    src/games/GratitudeJournalWidget.cpp
    src/games/BreathingExerciseWidget.h
    src/games/BreathingExerciseWidget.cpp
    src/games/GamesWidget.h
    src/games/GamesWidget.cpp

    src/ui/PassphraseInputWidget.h
    src/ui/PassphraseInputWidget.cpp
    src/ui/SplashWidget.h
    src/ui/SplashWidget.cpp
    src/ui/WelcomeWidget.h
    src/ui/WelcomeWidget.cpp
    src/ui/VaultSetupWidget.h
    src/ui/VaultSetupWidget.cpp
    src/ui/UnlockWidget.h
    src/ui/UnlockWidget.cpp
    src/ui/HomeWidget.h
    src/ui/HomeWidget.cpp
    src/ui/MoodJournalWidget.h
    src/ui/MoodJournalWidget.cpp
    src/ui/AnalyticsWidget.h
    src/ui/AnalyticsWidget.cpp
    src/ui/PlayerWidget.h
    src/ui/PlayerWidget.cpp
    src/ui/LibraryWidget.h
    src/ui/LibraryWidget.cpp
    src/ui/TasksWidget.h
    src/ui/TasksWidget.cpp
    src/ui/CompanionWidget.h
    src/ui/CompanionWidget.cpp
    src/ui/TorChatWidget.h
    src/ui/TorChatWidget.cpp
    src/ui/ProfileWidget.h
    src/ui/ProfileWidget.cpp
    src/ui/FeedbackDialog.h
    src/ui/FeedbackDialog.cpp
    src/ui/SupportWidget.h
    src/ui/SupportWidget.cpp

    src/app/SingleInstanceGuard.h
    src/app/SingleInstanceGuard.cpp
    src/app/MainWindow.h
    src/app/MainWindow.cpp
)

add_library(moodboost_lib STATIC ${MOODBOOST_LIB_SOURCES})
target_sources(moodboost_lib INTERFACE $<TARGET_OBJECTS:moodboost_resources>)

target_include_directories(moodboost_lib BEFORE PUBLIC
    "${SQLCipher_INCLUDE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_compile_definitions(moodboost_lib PUBLIC
    SQLITE_HAS_CODEC=1
    QT_NO_CAST_FROM_BYTEARRAY
    MOODBOOST_VERSION="${PROJECT_VERSION}"
    MOODBOOST_IA_COLLECTION="${MOODBOOST_IA_COLLECTION}"
    MOODBOOST_FEEDBACK_EMAIL="${MOODBOOST_FEEDBACK_EMAIL}"
    MOODBOOST_TOR_CHAT_HOST="${MOODBOOST_TOR_CHAT_HOST}"
    MOODBOOST_TOR_CHAT_PORT=${MOODBOOST_TOR_CHAT_PORT}
    MOODBOOST_TOR_CHAT_CHANNEL="${MOODBOOST_TOR_CHAT_CHANNEL}"
)

target_link_libraries(moodboost_lib PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Svg
    Qt6::Network
    Qt6::Multimedia
    Qt6::MultimediaWidgets
    Qt6::Concurrent
    SQLiteCpp
    SQLCipher::SQLCipher
    ${MOODBOOST_BOTAN_TARGET}
    llama
)

if(NOT APPLE AND TARGET OpenSSL::Crypto)
    target_link_libraries(moodboost_lib PUBLIC OpenSSL::Crypto)
endif()

# Main Desktop Executable
set(MOODBOOST_EXE_SOURCES
    src/app/main.cpp
)
if(WIN32)
    list(APPEND MOODBOOST_EXE_SOURCES resources/app_icon.rc)
endif()

qt_add_executable(moodboost
    WIN32
    MACOSX_BUNDLE
    ${MOODBOOST_EXE_SOURCES}
)

target_link_libraries(moodboost PRIVATE moodboost_lib)

# Translations (§3: QTranslator with .ts files via qt_add_translations)
qt_add_translations(moodboost
    TS_FILES
        translations/moodboost_en.ts
        translations/moodboost_es.ts
        translations/moodboost_bn.ts
    RESOURCE_PREFIX "/i18n"
)

# Qt Test Suites (§7)
if(MOODBOOST_BUILD_TESTS)
    enable_testing()
    find_package(Qt6 REQUIRED COMPONENTS Test)

    set(MOODBOOST_TESTS
        tst_security
        tst_services_and_streaks
        tst_games
        tst_ai
        tst_tor_chat
    )

    foreach(test_name IN LISTS MOODBOOST_TESTS)
        add_executable(${test_name} "tests/${test_name}.cpp")
        target_compile_definitions(${test_name} PRIVATE
            MOODBOOST_TEST_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures"
        )
        target_link_libraries(${test_name} PRIVATE moodboost_lib Qt6::Test)
        add_test(NAME ${test_name} COMMAND ${test_name})
    endforeach()
endif()
