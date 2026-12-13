#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#endif

#include <QAbstractNativeEventFilter>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QIcon>
#include <QFont>
#include <QDebug>
#include <iostream>

#include "DownloadManager.h"
#include "DownloadQueueModel.h"
#include "UrlAnalyzer.h"
#include "FFmpegProcessor.h"
#include "MediaInfo.h"
#include "VideoBackgroundItem.h"
#include "UpdateManager.h"
#include "ProxyManager.h"
#include "TrayManager.h"

void consoleHandler(QtMsgType type, const QMessageLogContext &context, const QString &msg) {
    Q_UNUSED(type);
    Q_UNUSED(context);
    std::cout << msg.toStdString() << std::endl;
    std::cout.flush();
}

#ifdef _WIN32
class FramelessSnapEventFilter : public QAbstractNativeEventFilter {
public:
    HWND targetHwnd = nullptr;
    QQuickWindow *win = nullptr;
    TrayManager *tray = nullptr;

    bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result) override {
        if (!targetHwnd || eventType != "windows_generic_MSG") return false;
        auto *msg = static_cast<MSG *>(message);
        if (!msg || msg->hwnd != targetHwnd) return false;

        switch (msg->message) {
        case WM_NCCALCSIZE: {
            if (msg->wParam == TRUE) {
                auto *ncp = reinterpret_cast<NCCALCSIZE_PARAMS *>(msg->lParam);
                if (IsZoomed(targetHwnd)) {
                    HMONITOR hMon = MonitorFromWindow(targetHwnd, MONITOR_DEFAULTTONEAREST);
                    MONITORINFO mi{};
                    mi.cbSize = sizeof(MONITORINFO);
                    if (hMon && GetMonitorInfoW(hMon, &mi)) {
                        ncp->rgrc[0] = mi.rcWork;
                    }
                }
            }
            if (result) *result = 0;
            return true;
        }

        case WM_NCACTIVATE: {
            if (result) *result = DefWindowProcW(msg->hwnd, msg->message, msg->wParam, -1);
            return true;
        }

        case WM_GETMINMAXINFO: {
            auto *mmi = reinterpret_cast<MINMAXINFO *>(msg->lParam);
            HMONITOR hMon = MonitorFromWindow(targetHwnd, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi{};
            mi.cbSize = sizeof(MONITORINFO);
            if (hMon && GetMonitorInfoW(hMon, &mi)) {
                mmi->ptMaxPosition.x = mi.rcWork.left - mi.rcMonitor.left;
                mmi->ptMaxPosition.y = mi.rcWork.top - mi.rcMonitor.top;
                mmi->ptMaxSize.x = mi.rcWork.right - mi.rcWork.left;
                mmi->ptMaxSize.y = mi.rcWork.bottom - mi.rcWork.top;
            }
            const double dpr = win ? win->devicePixelRatio() : 1.0;
            mmi->ptMinTrackSize.x = static_cast<LONG>(840 * dpr);
            mmi->ptMinTrackSize.y = static_cast<LONG>(560 * dpr);
            if (result) *result = 0;
            return true;
        }

        case WM_NCHITTEST: {
            POINT pt = { GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam) };
            ScreenToClient(targetHwnd, &pt);

            RECT rc{};
            GetClientRect(targetHwnd, &rc);
            const int w = rc.right - rc.left;
            const int h = rc.bottom - rc.top;
            const double dpr = win ? win->devicePixelRatio() : 1.0;

            const bool zoomed = (IsZoomed(targetHwnd) != FALSE);
            const int border = zoomed ? 0 : static_cast<int>(6 * dpr);
            const int titleBarH = static_cast<int>(32 * dpr);
            const int rightButtonsW = static_cast<int>(138 * dpr); // 3 x 46px

            if (!zoomed) {
                const bool onLeft   = (pt.x >= 0 && pt.x < border);
                const bool onRight  = (pt.x <= w && pt.x > w - border);
                const bool onTop    = (pt.y >= 0 && pt.y < border);
                const bool onBottom = (pt.y <= h && pt.y > h - border);

                if (onTop && onLeft)     { if (result) *result = HTTOPLEFT;     return true; }
                if (onTop && onRight)    { if (result) *result = HTTOPRIGHT;    return true; }
                if (onBottom && onLeft)  { if (result) *result = HTBOTTOMLEFT;  return true; }
                if (onBottom && onRight) { if (result) *result = HTBOTTOMRIGHT; return true; }
                if (onLeft)              { if (result) *result = HTLEFT;        return true; }
                if (onRight)             { if (result) *result = HTRIGHT;       return true; }
                if (onTop)               { if (result) *result = HTTOP;         return true; }
                if (onBottom)            { if (result) *result = HTBOTTOM;      return true; }
            }

            if (pt.y >= border && pt.y < titleBarH && pt.x >= border && pt.x < (w - rightButtonsW)) {
                if (result) *result = HTCAPTION;
                return true;
            }

            if (result) *result = HTCLIENT;
            return true;
        }

        case WM_SIZE: {
            if (msg->wParam == SIZE_MAXIMIZED || msg->wParam == SIZE_RESTORED) {
                const bool maxNow = (msg->wParam == SIZE_MAXIMIZED) || (IsZoomed(targetHwnd) != FALSE);
                if (tray) {
                    tray->syncNativeZoomState(maxNow);
                }
            }
            break;
        }
        default:
            break;
        }
        return false;
    }
};
#endif

int main(int argc, char *argv[]) {
    qInstallMessageHandler(consoleHandler);

    // Enable High DPI scaling
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(
        Qt::HighDpiScaleFactorRoundingPolicy::PassThrough
    );

    QGuiApplication app(argc, argv);
    app.setApplicationName("YuYuInstaller");
    app.setOrganizationName("YuYuDev");
    app.setApplicationVersion("1.3.0");

    QFont defaultFont("Segoe UI", 10);
    defaultFont.setStyleHint(QFont::SansSerif);
    defaultFont.setFamilies({"Segoe UI", "Segoe UI Variable Text", "Arial", "Roboto", "Noto Sans"});
    app.setFont(defaultFont);

    QIcon appIcon;
    const QStringList iconCandidates = {
        ":/qt/qml/YuYuInstaller/assets/logo.png",
        QCoreApplication::applicationDirPath() + "/assets/logo.png",
        QCoreApplication::applicationDirPath() + "/assets/app.ico"
    };
    for (const auto &c : iconCandidates) {
        QIcon ic(c);
        if (!ic.isNull()) {
            appIcon = ic;
            break;
        }
    }
    if (!appIcon.isNull()) {
        app.setWindowIcon(appIcon);
    }

    // Modern dark controls style
    QQuickStyle::setStyle("Basic");

    // Register custom types for QML
    qmlRegisterUncreatableType<MediaInfo>("YuYuInstaller", 1, 0, "MediaInfo", "MediaInfo is created by UrlAnalyzer");
    qmlRegisterType<VideoBackgroundItem>("YuYuInstaller", 1, 0, "VideoBackground");
    qRegisterMetaType<MediaStreamOption>("MediaStreamOption");

    DownloadManager downloadManager;
    UpdateManager updateManager;

    QQmlApplicationEngine engine;

    // Connect to warnings to log all QML runtime messages
    QObject::connect(&engine, &QQmlApplicationEngine::warnings, [](const QList<QQmlError> &warnings) {
        for (const auto &w : warnings) {
            std::cout << "[QML WARNING] " << w.toString().toStdString() << std::endl;
            std::cout.flush();
        }
    });

    // Inject core singletons into QML context
    QQmlContext *rootCtx = engine.rootContext();
    rootCtx->setContextProperty("downloadManager", &downloadManager);
    rootCtx->setContextProperty("queueModel", downloadManager.queueModel());
    rootCtx->setContextProperty("urlAnalyzer", downloadManager.urlAnalyzer());
    rootCtx->setContextProperty("ffmpegProcessor", downloadManager.ffmpegProcessor());
    rootCtx->setContextProperty("updateManager", &updateManager);
    ProxyManager proxyManager;
    rootCtx->setContextProperty("proxyManager", &proxyManager);
    TrayManager trayManager;
    rootCtx->setContextProperty("trayManager", &trayManager);
    trayManager.showTrayIcon();

    auto updateTrayTip = [&trayManager, &downloadManager]() {
        int count = downloadManager.countActiveDownloads();
        if (count > 0) {
            trayManager.updateToolTip(QString("YuYuInstaller - %1 aktif indirme").arg(count));
        } else {
            trayManager.updateToolTip("YuYuInstaller - Hazır");
        }
    };
    QObject::connect(&downloadManager, &DownloadManager::activeDownloadsChanged, &app, updateTrayTip);
    QObject::connect(&trayManager, &TrayManager::requestQuit, &downloadManager, &DownloadManager::pauseAllAndQuit);
    updateTrayTip();

    // Silent update check 3 seconds after application launch
    QTimer::singleShot(3000, &updateManager, [&updateManager]() {
        updateManager.checkForUpdates(true);
    });

    // Load Main QML resource path
    const QUrl url(u"qrc:/qt/qml/YuYuInstaller/qml/Main.qml"_qs);

#ifdef _WIN32
    static FramelessSnapEventFilter snapFilter;
#endif

    QObject::connect(&engine, &QQmlApplicationEngine::objectCreated,
                     &app, [&app, &engine, &trayManager, url, appIcon](QObject *obj, const QUrl &objUrl) {
        if (!obj && url == objUrl) {
            std::cerr << ">>> [FATAL] Failed to load root QML object: " << objUrl.toString().toStdString() << std::endl;
            std::cerr.flush();
            QCoreApplication::exit(-1);
        } else if (auto win = qobject_cast<QQuickWindow*>(obj)) {
#ifdef _WIN32
            HWND hwnd = reinterpret_cast<HWND>(win->winId());
            if (hwnd) {
                snapFilter.targetHwnd = hwnd;
                snapFilter.win = win;
                snapFilter.tray = &trayManager;
                app.installNativeEventFilter(&snapFilter);

                RECT initRc{};
                GetWindowRect(hwnd, &initRc);
                const int initW = initRc.right - initRc.left;
                const int initH = initRc.bottom - initRc.top;

                // Native Aero Snap styles WITHOUT WS_SYSMENU (zero duplicate DWM caption glyphs)
                LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
                style &= ~(WS_POPUP | WS_SYSMENU);
                style |= (WS_OVERLAPPED | WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
                SetWindowLongPtrW(hwnd, GWL_STYLE, style);
                SetWindowPos(hwnd, nullptr, initRc.left, initRc.top, initW, initH,
                             SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);

                const MARGINS zeroMargins = {0, 0, 0, 0};
                DwmExtendFrameIntoClientArea(hwnd, &zeroMargins);

                BOOL darkMode = TRUE;
                DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &darkMode, sizeof(darkMode));

                DWORD cornerPreference = 2; // DWMWCP_ROUND
                DwmSetWindowAttribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &cornerPreference, sizeof(cornerPreference));
            }
#endif
            trayManager.setTargetWindow(win);

            // Release unused GPU textures & QML component cache when minimized or hidden to tray
            QObject::connect(win, &QWindow::visibilityChanged, &engine, [win, &engine](QWindow::Visibility v) {
                if (v == QWindow::Minimized || v == QWindow::Hidden) {
                    win->releaseResources();
                    engine.trimComponentCache();
                }
            });

            if (!appIcon.isNull()) {
                win->setIcon(appIcon);
            }
            win->show();
            win->raise();
            win->requestActivate();
        }
    }, Qt::QueuedConnection);

    engine.load(url);

    const int exitCode = app.exec();
#ifdef _WIN32
    app.removeNativeEventFilter(&snapFilter);
#endif
    return exitCode;
}
