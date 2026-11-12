#ifndef GARMIN_DEVICE__H
#define GARMIN_DEVICE__H

#include "abstractdevice.h"
#include "services/garmin/communicator_v2.h"
#include "services/garmin/garminfithrv.h"
#include "services/garmin/garminfitmonitor.h"
#include "services/garmin/garminfitreader.h"
#include "services/garmin/garminfitsleep.h"
#include "services/garmin/garminnotificationhandler.h"
#include "services/garmin/protobufhandler.h"

#include "services/garmin/garminfitmetrics.h"
#include "services/garmin/garminfitspo2.h"
#include "services/garmin/garminfitstress.h"

#include <QObject>
#include <QSharedPointer>

class NotificationSpec;
class GarminNotificationHandler;
class ProtobufHandler;

class GarminDevice : public AbstractDevice
{
    Q_OBJECT
public:
    explicit GarminDevice(const QString &pairedName, QObject *parent = 0);
    QBLEService *drv_createService(const QString &uuid, const QString &path) override;

    Amazfish::Features supportedFeatures() const override;
    Amazfish::DataTypes supportedDataTypes() const override;
    QString deviceType() const override;
    void setPaired() {m_pairing = false;};
    bool isPairing() {return m_pairing;};
    void sendAlert(const Amazfish::WatchNotification &notification) override;
    void sendWeather(CurrentWeather* weather) override;
    void fetchData(Amazfish::DataTypes dataTypes) override;
    void rescanActivityFiles() override;
    void incomingCall(const QString &caller) override;
    void incomingCallEnded() override;
    void setMusicStatus(bool playing, const QString& title, const QString& artist, const QString& album, int duration = 0, int position = 0) override;

    AbstractFirmwareInfo *firmwareInfo(const QByteArray &bytes, const QString &path) override;
    Q_SLOT void authenticated(bool ready);

    QString information(Amazfish::Info i) const override;

public slots:

    void onPropertiesChanged(QString interface, QVariantMap map, QStringList list);
    void onAnswerCallEvent();
    void onRejectCallEvent();
    void onNotificationReplyRequested(qint32 notificationId, const QString& text);
    void onFindPhoneRequested();
    void onFindPhoneCancelled();
    void onMusicControlCommand(quint8 command);

signals:
    void sendAlertToDevice(NotificationSpec &note);

private:
    int mSteps = 0;

    void initialise();
    void onWeatherRequestReceived();
    void sendWeatherToWatch();
    void onFileParsed(quint8 type, quint8 subType, qint32 stamp, const QVector<GarminFitMessage>& messages);
    bool saveActivityMessages(const QVector<GarminFitMessage>& messages);
    // The rescan path passes replace=true. It re-parses files that were saved
    // before, so rows with the same timestamps are deleted first.
    bool saveSleepMessages(const QVector<GarminFitMessage>& messages, bool replace = false);
    bool saveSleepData(const QVector<GarminSleepSample>& samples, const QDateTime& assessmentStart, int score,
        bool replace = false);
    bool saveHrvMessages(const QVector<GarminFitMessage>& messages, bool replace = false);
    bool saveHrvData(const QVector<GarminHrvSample>& samples, bool replace = false);
    bool saveMonitorMessages(const QVector<GarminFitMessage>& messages, bool replace = false);
    bool saveMonitorData(const QVector<GarminMonitorSample>& samples, bool replace = false);
    bool saveSpo2Data(const QVector<GarminSpo2Sample>& samples, bool replace = false);
    bool saveStressData(const QVector<GarminStressSample>& samples, bool replace = false);
    bool saveDailyCaloriesData(const QVector<GarminDailyCaloriesSample>& samples);
    bool saveMetricsMessages(const QVector<GarminFitMessage>& messages, bool replace = false);
    bool saveVo2maxData(const QVector<GarminVo2maxSample>& samples, bool replace = false);
    void rescanNextFile();
    virtual void refreshInformation() override;

    QString mPreferredService;

    // Owned by DeviceInterface, so it outlives the device. Kept to answer the
    // watch's request and to serve the HttpService weather endpoints.
    CurrentWeather* mWeather = nullptr;
    // The watch asked before the phone had weather. sendWeather() answers then.
    bool mWeatherRequested = false;
    // Set once a connection asks the daemon for a weather refresh, so the watch
    // asking again every few seconds does not fetch again and again.
    bool mWeatherRefreshRequested = false;
    QSharedPointer<GarminNotificationHandler> mNotificationHandler;
    QSharedPointer<ProtobufHandler> mProtobufHandler;
    QSharedPointer<CommunicatorV2> mCommunicator;

    // Rescan state. Files wait in mRescanFiles and go one per event loop
    // turn so the daemon answers D-Bus in between. An empty list also means
    // "no rescan running".
    QStringList mRescanFiles;
    int mRescanTotal = 0;
    int mRescanScanned = 0;
    int mRescanSaved = 0;
};

#endif // GARMIN_DEVICE__H
