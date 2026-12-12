// Android-only translation unit: JNI bridge between QuesterVisualizer.java
// (output-mix FFT) and AudioVisualizer. Every Java call is exception-checked.

#include "audiovisualizer.h"

#include <QDebug>
#include <QJniEnvironment>
#include <QJniObject>
#include <QMetaObject>
#include <QPointer>
#include <utility>

namespace {

QPointer<AndroidVisualizerInput> g_input;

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

// Same check for a JNIEnv handed to a native method (the audio-effect thread).
// Returns true when an exception was pending and has been cleared.
bool clearException(JNIEnv *env, const char *what)
{
    if (!env || !env->ExceptionCheck())
        return false;
    env->ExceptionClear();
    qWarning("quester: JNI exception while doing %s — ignored", what);
    return true;
}

// Called on the audio-effect thread. Copy the frame, then hand it to the Qt
// thread through the input object's context (Qt drops the functor if the
// input has already been destroyed).
void onFftNative(JNIEnv *env, jclass, jbyteArray fft, jint sampleRate)
{
    AndroidVisualizerInput *input = g_input;
    if (!input || !fft)
        return;
    const jsize length = env->GetArrayLength(fft);
    if (clearException(env, "GetArrayLength") || length <= 0)
        return;
    QByteArray data(static_cast<int>(length), Qt::Uninitialized);
    env->GetByteArrayRegion(fft, 0, length, reinterpret_cast<jbyte *>(data.data()));
    if (clearException(env, "GetByteArrayRegion"))
        return;
    QMetaObject::invokeMethod(
        input,
        [input, data = std::move(data), sampleRate]() {
            Q_EMIT input->fftReady(data, static_cast<int>(sampleRate));
        },
        Qt::QueuedConnection);
}

void registerNatives()
{
    static bool done = false;
    if (done)
        return;
    QJniEnvironment env;
    jclass cls = env->FindClass("org/qtproject/example/quester/QuesterVisualizer");
    if (!cls) {
        clearException("FindClass QuesterVisualizer");
        return;
    }
    static const JNINativeMethod methods[] = {
        {"nativeFft", "([BI)V", reinterpret_cast<void *>(&onFftNative)},
    };
    if (env->RegisterNatives(cls, methods, 1) != JNI_OK) {
        clearException("RegisterNatives QuesterVisualizer");
    } else {
        // Only latch success: a failed registration is retried by the next
        // start() instead of leaving nativeFft unbound for the process.
        done = true;
    }
    env->DeleteLocalRef(cls);
}

} // namespace

AndroidVisualizerInput::AndroidVisualizerInput(QObject *parent)
    : AudioInput(parent)
{
}

AndroidVisualizerInput::~AndroidVisualizerInput()
{
    stop();
}

void AndroidVisualizerInput::start()
{
    registerNatives();
    g_input = this;
    const QJniObject activity = androidActivity();
    if (!activity.isValid()) {
        clearException("activity");
        Q_EMIT error(QStringLiteral("No Android activity"));
        return;
    }
    QJniObject::callStaticMethod<jboolean>(
        "org/qtproject/example/quester/QuesterVisualizer", "start",
        "(Landroid/app/Activity;)Z", activity.object<jobject>());
    clearException("QuesterVisualizer.start");
}

void AndroidVisualizerInput::stop()
{
    if (g_input == this)
        g_input = nullptr;
    QJniObject::callStaticMethod<void>(
        "org/qtproject/example/quester/QuesterVisualizer", "stop", "()V");
    clearException("QuesterVisualizer.stop");
}
