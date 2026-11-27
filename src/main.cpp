// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 Quester 2 Contributors

#include <QCommandLineParser>
#include <QDir>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QUrl>
#include <QVariantList>

#include <KAboutData>
#include <KLocalizedQmlContext>
#include <KLocalizedString>

#include "audioengine.h"
#include "mpris.h"
#include "playlistmodel.h"

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);

    KLocalizedString::setApplicationDomain("quester2");

    KAboutData aboutData(QStringLiteral("quester2"),
                         i18n("Quester 2"),
                         QStringLiteral("2.0.0"),
                         i18n("A lightweight native music player for the Plasma desktop"),
                         KAboutLicense::MIT);
    aboutData.addAuthor(i18n("The Quester 2 Contributors"));
    KAboutData::setApplicationData(aboutData);
    QGuiApplication::setDesktopFileName(QStringLiteral("org.kde.quester2"));
    QGuiApplication::setWindowIcon(QIcon::fromTheme(QStringLiteral("quester2")));

    QCommandLineParser parser;
    parser.setApplicationDescription(aboutData.shortDescription());
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("files"),
                                 i18n("Audio files to add to the playlist and play."),
                                 QStringLiteral("[files...]"));
    parser.process(app);

    QQmlApplicationEngine engine;

    // Make i18n() available inside QML.
    KLocalization::setupLocalizedContext(&engine);

    engine.loadFromModule("org.kde.quester2", "Main");
    if (engine.rootObjects().isEmpty()) {
        qCritical() << "Could not load the user interface.";
        return 1;
    }

    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    if (!window) {
        qCritical() << "The root element is not a window.";
        return 1;
    }

    // Expose the player on the session bus (media keys, Plasma media applet).
    if (AudioEngine *audioEngine = AudioEngine::instance()) {
        auto *mpris = new MprisService(window, audioEngine, audioEngine->playlist(), window);
        if (!mpris->registerOnBus()) {
            qWarning() << "Continuing without MPRIS D-Bus integration.";
        }
    }

    const QStringList fileArguments = parser.positionalArguments();
    if (!fileArguments.isEmpty()) {
        QVariantList urls;
        urls.reserve(fileArguments.size());
        for (const QString &file : fileArguments) {
            urls << QUrl::fromUserInput(file, QDir::currentPath(), QUrl::AssumeLocalFile);
        }
        QMetaObject::invokeMethod(window, "openFiles", Q_ARG(QVariant, QVariant::fromValue(urls)));
    }

    return app.exec();
}
