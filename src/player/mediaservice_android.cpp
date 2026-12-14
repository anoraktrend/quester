// Android-only translation unit (CMake adds it when ANDROID is set).
// JNI glue to PlaybackService (foreground media-playback service) and the
// native callback channel for media-button actions (notification buttons,
// lock screen, headset) -> MediaPlayerManager.

#include "mediaservice.h"

#include <QDebug>
#include <QJniEnvironment>
#include <QJniObject>
#include <QMetaObject>
#include <QObject>
#include <QVariant>

namespace {

QObject *g_player = nullptr;

QJniObject androidActivity()
{
    return QJniObject::callStaticObjectMethod("org/qtproject/qt/android/QtNative",
                                              "activity", "()Landroid/app/Activity;");
}

void clearException(const char *what)
{
    QJniEnvironment env;
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        qWarning("quester: JNI exception while doing %s — ignored", what);
    }
}

// MediaSession callback -> MediaPlayerManager. Runs on a service/binder
// thread, so hop to the player's thread with a queued invocation.
void onMediaActionNative(JNIEnv *, jobject, jint action)
{
    QObject *player = g_player;
    if (!player)
        return;
    QMetaObject::invokeMethod(
        player,
        [player, action]() {
            const int state = player->property("state").toInt(); // 0=Stopped 1=Playing 2=Paused
            qInfo("QuesterPlayer: media session action=%d state=%d", action, state);
            switch (action) {
            case 0: // toggle
                QMetaObject::invokeMethod(player, state == 1 ? "pause" : "play");
                break;
            case 1:
                QMetaObject::invokeMethod(player, "next");
                break;
            case 2:
                QMetaObject::invokeMethod(player, "previous");
                break;
            case 3:
                QMetaObject::invokeMethod(player, "stop");
                break;
            case 4: // explicit play (media session callback)
                QMetaObject::invokeMethod(player, "play");
                break;
            case 5: // explicit pause (media session callback)
                QMetaObject::invokeMethod(player, "pause");
                break;
            default:
                break;
            }
        },
        Qt::QueuedConnection);
}

void registerNatives()
{
    static bool done = false;
    if (done)
        return;
    done = true;
    QJniEnvironment env;
    jclass cls = env->FindClass("org/qtproject/example/quester/NativeBridge");
    if (!cls) {
        clearException("FindClass NativeBridge");
        return;
    }
    static const JNINativeMethod methods[] = {
        {"onMediaAction", "(I)V", reinterpret_cast<void *>(&onMediaActionNative)},
    };
    if (env->RegisterNatives(cls, methods, 1) != JNI_OK)
        clearException("RegisterNatives");
    env->DeleteLocalRef(cls);
}

// Android 13+ needs POST_NOTIFICATIONS at runtime for the FGS notification.
void requestNotificationPermission(const QJniObject &activity)
{
    const jint sdk = QJniObject::getStaticField<jint>("android/os/Build$VERSION", "SDK_INT");
    clearException("SDK_INT");
    if (sdk < 33)
        return;
    QJniEnvironment env;
    jclass stringCls = env->FindClass("java/lang/String");
    jobjectArray arr = env->NewObjectArray(1, stringCls, nullptr);
    env->SetObjectArrayElement(arr, 0, env->NewStringUTF("android.permission.POST_NOTIFICATIONS"));
    activity.callMethod<void>("requestPermissions", "([Ljava/lang/String;I)V", arr, 0);
    env->DeleteLocalRef(arr);
    if (stringCls)
        env->DeleteLocalRef(stringCls);
    clearException("requestPermissions");
}

} // namespace

void questerMediaServiceSetTarget(QObject *player)
{
    g_player = player;
    registerNatives();
}

void questerMediaServiceUpdate(bool playing, const QString &title, const QString &artist)
{
    registerNatives();
    const QJniObject activity = androidActivity();
    if (!activity.isValid()) {
        clearException("activity");
        return;
    }
    if (playing)
        requestNotificationPermission(activity);
    QJniObject::callStaticMethod<void>(
        "org/qtproject/example/quester/PlaybackService", "start",
        "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;Z)V",
        activity.object<jobject>(), QJniObject::fromString(title).object<jobject>(),
        QJniObject::fromString(artist).object<jobject>(), static_cast<jboolean>(playing));
    clearException("PlaybackService.start");
}

void questerMediaServiceStop()
{
    const QJniObject activity = androidActivity();
    if (!activity.isValid()) {
        clearException("activity");
        return;
    }
    QJniObject::callStaticMethod<void>("org/qtproject/example/quester/PlaybackService", "stop",
                                       "(Landroid/content/Context;)V", activity.object<jobject>());
    clearException("PlaybackService.stop");
}
