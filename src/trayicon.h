#ifndef TRAYICON_H
#define TRAYICON_H

#include <QObject>

class QQuickWindow;
class MediaPlayerManager;
class KStatusNotifierItem;
class QAction;

// System tray presence based on KStatusNotifierItem (freedesktop SNI spec).
// Provides Show/Hide, Play/Pause, Next, Previous and Quit actions for the
// Qt Multimedia playback backend.
class TrayIcon : public QObject
{
    Q_OBJECT

public:
    explicit TrayIcon(QQuickWindow *window, MediaPlayerManager *player, QObject *parent = nullptr);
    ~TrayIcon() override;

    // The QML window is created after the engine loads; set it when available
    void setWindow(QQuickWindow *window) { m_window = window; }

    TrayIcon(const TrayIcon&) = delete;
    TrayIcon& operator=(const TrayIcon&) = delete;
    TrayIcon(TrayIcon&&) = delete;
    TrayIcon& operator=(TrayIcon&&) = delete;

private:
    void toggleWindow();
    void updatePlayPauseIcon();

    QQuickWindow *m_window = nullptr;
    MediaPlayerManager *m_player = nullptr;
    KStatusNotifierItem *m_sni = nullptr;
    QAction *m_playPauseAction = nullptr;
};

#endif // TRAYICON_H
