#ifndef SETTINGSWRAPPER_H
#define SETTINGSWRAPPER_H

#include <QObject>
#include <QSettings>

class SettingsWrapper : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QObject* settings READ settings CONSTANT)

public:
    explicit SettingsWrapper(QObject *parent = nullptr);
    ~SettingsWrapper() override;

    QObject* settings() const { return m_settings; }

    Q_INVOKABLE QVariant value(const QString &key, const QVariant &defaultValue = QVariant()) const;
    Q_INVOKABLE void setValue(const QString &key, const QVariant &value);
    Q_INVOKABLE bool contains(const QString &key) const;
    Q_INVOKABLE void remove(const QString &key);

private:
    QSettings *m_settings;
};

#endif // SETTINGSWRAPPER_H