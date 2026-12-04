#include "trayicon.h"

#include "player/mediaplayermanager.h"

#include <QQuickWindow>
#include <QMenu>
#include <QAction>
#include <QIcon>
#include <KStatusNotifierItem>

TrayIcon::TrayIcon(QQuickWindow *window, MediaPlayerManager *player, QObject *parent)
    : QObject(parent)
    , m_window(window)
    , m_player(player)
{
    m_sni = new KStatusNotifierItem(this);
    const QIcon appIcon(QStringLiteral(":/Quester.svg"));
    m_sni->setIconByPixmap(appIcon);
    m_sni->setTitle(QStringLiteral("Quester"));
    m_sni->setStatus(KStatusNotifierItem::Active);
    m_sni->setToolTip(appIcon, QStringLiteral("Quester"), QStringLiteral("Music Player"));

    auto *menu = new QMenu();
    auto *toggleAction = menu->addAction(
        QIcon::fromTheme(QStringLiteral("window-new"), QIcon(QStringLiteral(":/icons/window.svg"))),
        tr("Show/Hide"));
    m_playPauseAction = menu->addAction(
        QIcon::fromTheme(QStringLiteral("media-playback-start"), QIcon(QStringLiteral(":/icons/play.svg"))),
        tr("Play/Pause"));
    auto *nextAction = menu->addAction(
        QIcon::fromTheme(QStringLiteral("media-skip-forward"), QIcon(QStringLiteral(":/icons/next.svg"))),
        tr("Next"));
    auto *prevAction = menu->addAction(
        QIcon::fromTheme(QStringLiteral("media-skip-backward"), QIcon(QStringLiteral(":/icons/previous.svg"))),
        tr("Previous"));
    menu->addSeparator();
    auto *quitAction = menu->addAction(
        QIcon::fromTheme(QStringLiteral("application-exit"), QIcon(QStringLiteral(":/icons/quit.svg"))),
        tr("Quit"));
    m_sni->setStandardActionsEnabled(false);
    m_sni->setContextMenu(menu);

    connect(toggleAction, &QAction::triggered, this, &TrayIcon::toggleWindow);
    connect(m_playPauseAction, &QAction::triggered, this, [this]() {
        if (!m_player)
            return;
        if (m_player->state() == MediaPlayerManager::PlaybackState::Playing) {
            m_player->pause();
        } else {
            m_player->play();
        }
    });
    if (m_player) {
        connect(nextAction, &QAction::triggered, m_player, &MediaPlayerManager::next);
        connect(prevAction, &QAction::triggered, m_player, &MediaPlayerManager::previous);
        connect(m_player, &MediaPlayerManager::stateChanged, this, &TrayIcon::updatePlayPauseIcon);
    }
    connect(quitAction, &QAction::triggered, QCoreApplication::instance(), &QCoreApplication::quit);

    // Left-click activation toggles the window (standard media player behaviour)
    connect(m_sni, &KStatusNotifierItem::activateRequested, this, [this](bool, const QPoint &) {
        toggleWindow();
    });

    updatePlayPauseIcon();
}

TrayIcon::~TrayIcon() = default;

void TrayIcon::toggleWindow()
{
    if (!m_window)
        return;
    if (m_window->isVisible()) {
        m_window->hide();
    } else {
        m_window->show();
        m_window->raise();
        m_window->requestActivate();
    }
}

void TrayIcon::updatePlayPauseIcon()
{
    if (!m_playPauseAction || !m_player)
        return;
    const bool playing = m_player->state() == MediaPlayerManager::PlaybackState::Playing;
    m_playPauseAction->setIcon(QIcon::fromTheme(playing ? QStringLiteral("media-playback-paused-symbolic")
                                                        : QStringLiteral("media-playback-playing-symbolic"),
                                                    QIcon(playing ? QStringLiteral(":/icons/pause.svg")
                                                                  : QStringLiteral(":/icons/play.svg"))));
}
