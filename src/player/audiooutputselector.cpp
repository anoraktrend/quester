#include "audiooutputselector.h"
#include <QMediaDevices>
#include <QSettings>
#include <QDebug>
#include <QTimer>

AudioOutputSelector::AudioOutputSelector(QObject *parent)
    : QObject(parent)
{
    refreshDevices();

    // Listen for device changes using a timer (QMediaDevices signals are tricky to connect)
    QTimer *deviceTimer = new QTimer(this);
    deviceTimer->setInterval(5000); // Check every 5 seconds
    connect(deviceTimer, &QTimer::timeout, this, &AudioOutputSelector::updateDevices);
    deviceTimer->start();

    // Load saved device
    QSettings settings("Quester", "Quester");
    m_currentDeviceId = settings.value("audio/outputDevice", "default").toString();
    emit currentDeviceChanged(m_currentDeviceId);
}

QVariantList AudioOutputSelector::availableDevices() const
{
    return m_devices;
}

QString AudioOutputSelector::currentDeviceId() const
{
    return m_currentDeviceId;
}

void AudioOutputSelector::refreshDevices()
{
    updateDevices();
}

void AudioOutputSelector::setCurrentDeviceId(const QString &deviceId)
{
    if (m_currentDeviceId == deviceId) return;

    m_currentDeviceId = deviceId;

    QSettings settings("Quester", "Quester");
    settings.setValue("audio/outputDevice", deviceId);

    emit currentDeviceChanged(deviceId);
}

QString AudioOutputSelector::getDefaultDeviceId() const
{
    auto defaultDevice = QMediaDevices::defaultAudioOutput();
    return defaultDevice.isNull() ? "default" : defaultDevice.id();
}

void AudioOutputSelector::updateDevices()
{
    QVariantList devices;
    QVariantMap defaultDevice;
    defaultDevice["id"] = "default";
    defaultDevice["name"] = tr("Default");
    defaultDevice["isDefault"] = true;
    devices.append(defaultDevice);

    auto defaultOutput = QMediaDevices::defaultAudioOutput();
    for (const QAudioDevice &device : QMediaDevices::audioOutputs()) {
        QVariantMap map;
        map["id"] = device.id();
        map["name"] = device.description();
        map["isDefault"] = (device == defaultOutput);
        devices.append(map);
    }

    m_devices = devices;
    emit availableDevicesChanged();
}