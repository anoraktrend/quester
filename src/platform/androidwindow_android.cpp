// Android-only translation unit (CMake adds it when ANDROID is set; the desktop
// build never compiles this file). See androidwindow.h for why.
//
// Everything here is best-effort JNI: if any step of the walk fails we simply
// leave Qt's geometry alone, which is the current (broken only for startup
// rotations) behaviour, never worse.

#include "androidwindow.h"

#include <QDebug>
#include <QJniEnvironment>
#include <QJniObject>

#include <QGuiApplication>
#include <QScreen>

namespace {

// android.R.id.content is a public framework constant but its value is not
// guaranteed, so it is read from the runtime rather than hardcoded.
jint contentviewId()
{
    static jint id = QJniObject::getStaticField<jint>("android/R$id", "content");
    return id;
}

void clearException(const char *what)
{
    QJniEnvironment env;
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        qWarning("quester: JNI error while %s — window size left as is", what);
    }
}

QString className(const QJniObject &obj)
{
    if (!obj.isValid())
        return {};
    const QJniObject clazz = obj.callObjectMethod("getClass", "()Ljava/lang/Class;");
    const QString name = clazz.callObjectMethod("getName", "()Ljava/lang/String;").toString();
    clearException("reading View.getClass().getName()");
    return name;
}

QSize viewSize(const QJniObject &view)
{
    const jint w = view.callMethod<jint>("getWidth", "()I");
    const jint h = view.callMethod<jint>("getHeight", "()I");
    clearException("reading View.getWidth()/getHeight()");
    return QSize(w, h);
}

// The view whose onSizeChanged() feeds Qt's plugin is QtRootLayout, installed as
// the single child of android.R.id.content. Walk down looking for it by name and
// accept the deepest Qt view as a fallback (class names have moved between Qt
// versions, e.g. QtLayout / QtNativeLayout).
QJniObject findQtLayoutView(const QJniObject &activity, QString *viewClass)
{
    QJniObject view = activity.callObjectMethod("findViewById", "(I)Landroid/view/View;",
                                                contentviewId());
    clearException("looking up the activity content view");

    QJniObject fallback;
    for (int depth = 0; view.isValid() && depth < 8; ++depth) {
        const QString name = className(view);
        if (name.contains(QLatin1String("QtRootLayout"))) {
            *viewClass = name;
            return view;
        }
        if (name.startsWith(QLatin1String("org.qtproject.")) && viewSize(view).isValid()) {
            fallback = view;
            *viewClass = name;
        }
        // getChildCount()/getChildAt() live on ViewGroup; JNI resolves them on the
        // object's runtime class, which is a ViewGroup for every container here.
        const jint children = view.callMethod<jint>("getChildCount", "()I");
        clearException("reading View.getChildCount()");
        if (children <= 0)
            break;
        view = view.callObjectMethod("getChildAt", "(I)Landroid/view/View;", 0);
        clearException("reading View.getChildAt()");
    }
    return fallback.isValid() ? fallback : QJniObject();
}

} // namespace

void questerReconcileAndroidWindowSize()
{
    const QJniObject activity = QJniObject::callStaticObjectMethod(
        "org/qtproject/qt/android/QtNative", "activity", "()Landroid/app/Activity;");
    if (!activity.isValid())
        return; // no activity (yet) — nothing trustworthy to compare against

    QString viewClass;
    const QJniObject layout = findQtLayoutView(activity, &viewClass);
    if (!layout.isValid()) {
        qInfo("quester: no Qt layout view found — cannot check the window size");
        return;
    }

    const QSize nativeSize = viewSize(layout);
    if (nativeSize.width() <= 0 || nativeSize.height() <= 0)
        return; // not laid out yet; a later call will catch it

    QScreen *screen = QGuiApplication::primaryScreen();
    const qreal dpr = screen ? screen->devicePixelRatio() : 1.0;
    const QRect avail = screen ? screen->availableGeometry() : QRect();
    const QPoint qtPx(qRound(avail.width() * dpr), qRound(avail.height() * dpr));

    // Fractional densities round both ways; only a real orientation-sized
    // difference is worth pushing.
    if (qAbs(qtPx.x() - nativeSize.width()) <= 2 && qAbs(qtPx.y() - nativeSize.height()) <= 2)
        return;

    qInfo("quester: window size stale — layout view %s is %dx%d px, Qt thinks %dx%d. "
          "Re-pushing to the platform screen.",
          qPrintable(viewClass), nativeSize.width(), nativeSize.height(), qtPx.x(), qtPx.y());

    // QtRootLayout's own entry point into the plugin (androidjnimain.cpp's
    // handleLayoutSizeChanged). It is package-private in Java, which JNI method
    // lookup does not enforce, and it is idempotent: the screen returns early
    // when the geometry is unchanged.
    QJniObject::callStaticMethod<void>("org/qtproject/qt/android/QtDisplayManager",
                                       "handleLayoutSizeChanged", "(II)V",
                                       nativeSize.width(), nativeSize.height());
    clearException("calling QtDisplayManager.handleLayoutSizeChanged");
}
