#include "settingswrapper.h"

SettingsWrapper::SettingsWrapper(QObject *parent)
    : QObject(parent)
    , m_settings(new QSettings("Quester", "Quester", this))
{
}

SettingsWrapper::~SettingsWrapper()
{
}

QVariant SettingsWrapper::value(const QString &key, const QVariant &defaultValue) const
{
    return m_settings->value(key, defaultValue);
}

void SettingsWrapper::setValue(const QString &key, const QVariant &value)
{
    m_settings->setValue(key, value);
}

bool SettingsWrapper::contains(const QString &key) const
{
    return m_settings->contains(key);
}

void SettingsWrapper::remove(const QString &key)
{
    m_settings->remove(key);
}