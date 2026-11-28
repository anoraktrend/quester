#ifndef AUDIOOUTPUTSELECTOR_H
#define AUDIOOUTPUTSELECTOR_H

#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <QAudioDevice>

class AudioOutputSelector : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList availableDevices READ availableDevices NOTIFY availableDevicesChanged)
    Q_PROPERTY(QString currentDeviceId READ currentDeviceId WRITE setCurrentDeviceId NOTIFY currentDeviceChanged)

public:
    explicit AudioOutputSelector(QObject *parent = nullptr);
    ~AudioOutputSelector() override = default;

    QVariantList availableDevices() const;
    QString currentDeviceId() const;

    Q_INVOKABLE void refreshDevices();
    Q_INVOKABLE void setCurrentDeviceId(const QString &deviceId);
    Q_INVOKABLE QString getDefaultDeviceId() const;

Q_SIGNALS:
    void availableDevicesChanged();
    void currentDeviceChanged(const QString &deviceId);
    void defaultDeviceChanged(const QString &deviceId);

private:
    void updateDevices();

    QVariantList m_devices;
    QString m_currentDeviceId;
};

#endif // AUDIOOUTPUTSELECTOR_H