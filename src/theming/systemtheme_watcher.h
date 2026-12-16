#pragma once

#include <QObject>

// Live system-appearance change source. A platform backend that can hear the
// desktop change (PureDarwin's notify(3) distributed-notification name, the
// freedesktop portal's SettingChanged signal) returns a subclass of this from
// questerPlatformSchemeWatcher(); SystemTheme then re-reads the scheme when
// mightHaveChanged() fires. The object lives in the thread that created it and
// only emits there.
class QuesterSchemeWatcher : public QObject
{
    Q_OBJECT
public:
    explicit QuesterSchemeWatcher(QObject *parent = nullptr)
        : QObject(parent)
    {
    }

signals:
    void mightHaveChanged();

public slots:
    // Entry point for platforms that deliver their notification through a
    // string-based connection (the Linux portal's SettingChanged signal): it has
    // to exist in a metaobject, so it lives here rather than in each backend.
    void systemAppearanceMayHaveChanged()
    {
        emit mightHaveChanged();
    }
};
