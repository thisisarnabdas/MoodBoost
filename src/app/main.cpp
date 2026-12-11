// SPDX-License-Identifier: GPL-3.0-or-later
#include "app/MainWindow.h"
#include "app/SingleInstanceGuard.h"
#include "core/SecureBuffer.h"
#include "core/VaultService.h"
#include "services/ThemeService.h"

#include <QApplication>
#include <QIcon>
#include <cstdio>
#include <cstdlib>

namespace {

// §2.8: Disable file logging and strip potential user-entered content from Qt diagnostic output.
void privacySafeMessageHandler(QtMsgType type, const QMessageLogContext& context, const QString&)
{
    const char* level = "info";
    switch (type) {
    case QtDebugMsg:
#ifdef NDEBUG
        return;
#else
        level = "debug";
        break;
#endif
    case QtInfoMsg:
        level = "info";
        break;
    case QtWarningMsg:
        level = "warning";
        break;
    case QtCriticalMsg:
        level = "critical";
        break;
    case QtFatalMsg:
        level = "fatal";
        break;
    }

    const char* category = (context.category && context.category[0] != '\0') ? context.category : "moodboost";
    std::fprintf(stderr, "[MoodBoost:%s] (%s:%d)\n", level, category, context.line);
    if (type == QtFatalMsg) {
        std::abort();
    }
}

} // namespace

int main(int argc, char* argv[])
{
    moodboost::hardenProcessSecurity();
    qInstallMessageHandler(privacySafeMessageHandler);

#if defined(Q_OS_LINUX)
    // Prefer native Wayland whenever a Wayland compositor is present, with X11 fallback only if needed.
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM") && !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")) {
        qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("wayland;xcb"));
    }
#endif

    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("MoodBoost"));
    app.setApplicationDisplayName(QStringLiteral("Moodboost"));
    app.setApplicationVersion(QStringLiteral("2.0.1"));
    app.setOrganizationName(QStringLiteral("MoodBoost"));
    app.setDesktopFileName(QStringLiteral("io.moodboost.MoodBoost"));
    app.setWindowIcon(QIcon(QStringLiteral(":/icons/app_logo.png")));

    moodboost::SingleInstanceGuard guard;
    if (!guard.tryAcquireOrNotifyExisting()) {
        return 0;
    }

    moodboost::VaultService vaultService;
    moodboost::ThemeService themeService;
    themeService.initializeFonts();
    themeService.applyUiPrefs(vaultService.readUiPrefs());

    moodboost::MainWindow window(&vaultService, &themeService);
    QObject::connect(&guard, &moodboost::SingleInstanceGuard::raiseRequested,
                     &window, &moodboost::MainWindow::bringToFront);

    if (!window.initializeStartupFlow()) {
        return 1;
    }

    window.show();
    return app.exec();
}
