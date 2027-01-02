#include "garmindevice.h"
#include "amazfishconfig.h"
#include "deviceinfoservice.h"
#include "hrmservice.h"
#include "services/garmin/communicator_v2.h"
#include "services/garmin/garminagpsfile.h"
#include "services/garmin/garmintypes.h"
#include "services/garmin/garminweathermessage.h"

#include "activitysummary.h"
#include "database.h"
#include "services/garmin/garminfitgpx.h"
#include "services/garmin/garminfitmonitor.h"
#include "services/garmin/garminfitsleep.h"
#include "services/garmin/garminfitsummary.h"

#include "services/garmin/garminfitmetrics.h"
#include "services/garmin/garminfitspo2.h"
#include "services/garmin/garminfitstress.h"
#include <QDomDocument>
#include <QStringList>

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QStandardPaths>
#include <QTextStream>
#include <QTimer>
#include <QWaitCondition>


const char* UUID_SERVICE_GARMIN_GFDI_V0 = "9b012401-bc30-ce9a-e111-0f67e491abde";
const char* UUID_CHARACTERISTIC_GARMIN_GFDI_V0_SEND = "df334c80-e6a7-d082-274a-78fc66f85e16";
const char* UUID_CHARACTERISTIC_GARMIN_GFDI_V0_RECEIVE = "4acbcd28-7425-868e-f447-915c8f00d0cb";

const char* UUID_SERVICE_GARMIN_GFDI_V1 = "6a4e2401-667b-11e3-949a-0800200c9a66";
const char* UUID_CHARACTERISTIC_GARMIN_GFDI_V1_SEND = "6a4e4c80-667b-11e3-949a-0800200c9a66";
const char* UUID_CHARACTERISTIC_GARMIN_GFDI_V1_RECEIVE = "6a4ecd28-667b-11e3-949a-0800200c9a66";

const char* UUID_SERVICE_GARMIN_ML_GFDI = "6a4e2800-667b-11e3-949a-0800200c9a66";


GarminDevice::GarminDevice(const QString &pairedName, QObject *parent) : AbstractDevice(pairedName, parent)
{
    qDebug() << Q_FUNC_INFO << pairedName;
    connect(this, &QBLEDevice::propertiesChanged, this, &GarminDevice::onPropertiesChanged, Qt::UniqueConnection);
    m_pairing= false;
}


Amazfish::Features GarminDevice::supportedFeatures() const
{

    //HRM and steps should be supported on all devices

    Amazfish::Features features = Amazfish::Feature::FEATURE_NONE
        | Amazfish::Feature::FEATURE_ACTIVITY
        | Amazfish::Feature::FEATURE_HRM
        | Amazfish::Feature::FEATURE_STEPS
        | Amazfish::Feature::FEATURE_ALERT
        | Amazfish::Feature::FEATURE_WEATHER
        | Amazfish::Feature::FEATURE_AGPS;

    // Sailfish OS posts x-nemo remote actions, so the reply is replayed to
    // the posting app. On Ubuntu Touch the daemon sends SMS replies through
    // lomiri-telephony-service itself, for SMS notifications only.
#if defined(MER_EDITION_SAILFISH) || defined(UUITK_EDITION)
    features |= Amazfish::Feature::FEATURE_NOTIFICATIONREPLIES;
#endif

    return features;
}


Amazfish::DataTypes GarminDevice::supportedDataTypes() const
{
    return Amazfish::DataType::TYPE_SPO2
        | Amazfish::DataType::TYPE_STRESS
        | Amazfish::DataType::TYPE_VO2MAX
        | Amazfish::DataType::TYPE_DAILY_CALORIES
        | Amazfish::DataType::TYPE_HRV
        | Amazfish::DataType::TYPE_HEART_RATE
        | Amazfish::DataType::TYPE_ACTIVITY
        | Amazfish::DataType::TYPE_SLEEP;
}

void GarminDevice::applyDeviceSetting(Amazfish::Settings s)
{
    qDebug() << Q_FUNC_INFO;
    if (!mCommunicator || !mRealtimeSettings) return;
    switch (s) {
    case Amazfish::Settings::SETTING_USER_PROFILE:
        if (mRealtimeSettings){
            mRealtimeSettings->requestScreen(ROOT_SCREEN);
            auto rootConnect = QSharedPointer<QMetaObject::Connection>::create();
            auto screenConnect = QSharedPointer<QMetaObject::Connection>::create();
            *rootConnect = connect(mRealtimeSettings.data(),&GarminRealtimeSettings::screenReceived, this,[=](const GarminSettingsResult& r)
            {
                if (r.id != ROOT_SCREEN) return;
                QObject::disconnect(*rootConnect);
                for (auto e: r.screenEntries)
                {
                    if (e.label.text == "User Profile")
                    {
                        quint32 id = e.sub;
                        mRealtimeSettings->requestScreen(id);
                        *screenConnect = connect(mRealtimeSettings.data(),&GarminRealtimeSettings::screenReceived, this,[=](const GarminSettingsResult& r)
                        {
                            if (r.id != id) return;
                            QObject::disconnect(*screenConnect);
                            applyUserProfileSettings(r);
                        });
                    }
                }
            });
        }
        break;
    default:
        break;
    }
}


void GarminDevice::applyUserProfileSettings(const GarminSettingsResult& r)
{
    // sets the user profile settings to the values configured in Amazfish
    // Note that Garmin devices have no way to reliably find a certain realtime setting
    // So we match on the settings label, which could be ambigious
    // Wake on gesture is not a general setting on garmin watchs, it is set differently for different situations (general use, during activity, etc)
    // Hence will not be set here. It can be set in the Garmin specific settings once implemented

    qDebug() << Q_FUNC_INFO << "Garmin: Setting User profile config";
    auto config = AmazfishConfig::instance();
    auto profileName = config->profileName();
    auto gender = config->profileGender();
    auto height = config->profileHeight();
    auto weight = config->profileWeight();
    auto dob = config->profileDOB().date();
    auto wearLocation = config->profileWearLocation();
    for (auto e: r.screenEntries)
    {
        if (e.label.text == "Gender")
        {
            qDebug() << Q_FUNC_INFO << "Garmin: Found gender settings screen id " << e.screenId << " entry " << e.id;
            QString g = (gender == AmazfishConfig::ProfileGenderMale) ? "Male" : "Female";
            int i = 0;
            for (auto s : e.target.selectionOptions.row) {
                if (s.title.text == g) {
                    QByteArray command = GarminRealtimeSettings::optionChangeRequest(e.screenId, e.id, i);
                    mCommunicator->sendProtobufRequest("REALTIME SETTINGS CHANGE", command);
                    break;
                }
                i++;
            }
        }
        if (e.label.text == "Height")
        {
            qDebug() << Q_FUNC_INFO << "Garmin: Found height settings screen id " <<e.screenId << " entry " << e.id;
            QByteArray command = GarminRealtimeSettings::heightChangeRequest(e.screenId, e.id, height);
            mCommunicator->sendProtobufRequest("REALTIME SETTINGS CHANGE", command);
        }
        if (e.label.text == "Weight")
        {
            qDebug() << Q_FUNC_INFO << "Garmin: Found weight settings screen id " << e.screenId << " entry " << e.id;
            QByteArray command = GarminRealtimeSettings::intChangeRequest(e.screenId, e.id, weight);
            mCommunicator->sendProtobufRequest("REALTIME SETTINGS CHANGE", command);
        }
        if (e.label.text == "Birthdate")
        {
            qDebug() << Q_FUNC_INFO << "Garmin: Found Date of Birth settings screen id " << e.screenId << " entry " << e.id;
            QByteArray command = GarminRealtimeSettings::dateChangeRequest(e.screenId, e.id, dob);
            mCommunicator->sendProtobufRequest("REALTIME SETTINGS CHANGE", command);
        }
        if (e.label.text == "Wrist")
        {
            qDebug() << Q_FUNC_INFO << "Garmin: Found wearing wrist settings screen id " << e.screenId << " entry " << e.id;
            QString w = (wearLocation == AmazfishConfig::WearLocation::WearLocationLeftWrist) ? "Left" : "Right";
            int i = 0;
            for (auto s : e.target.selectionOptions.row) {
                if (s.title.text == w) {
                    QByteArray command = GarminRealtimeSettings::optionChangeRequest(e.screenId, e.id, i);
                    mCommunicator->sendProtobufRequest("REALTIME SETTINGS CHANGE", command);
                    break;
                }
                i++;
            }
        }
    }
}

QVariantMap GarminDevice::supportedConfigItems()
{
    QVariantMap config;
    config["configPage"] = "Settings-garmin.qml";
    config["DownloadData"] = mConfig.downloadData;
    config["KeepDataOnDevice"] = mConfig.keepDataOnDevice;
    config["PreferReliable"] = mConfig.preferReliable;
    return config;
}

void GarminDevice::saveConfigItems(QVariantMap config)
{
    qDebug() << Q_FUNC_INFO << config;
    mConfig.downloadData = config["DownloadData"].toBool();
    mConfig.keepDataOnDevice = config["KeepDataOnDevice"].toBool();
    mConfig.preferReliable = config["PreferReliable"].toBool();
    saveConfiguration();

}
QString GarminDevice::deviceType() const
{
    return "garmin";
}

AbstractFirmwareInfo *GarminDevice::firmwareInfo(const QByteArray &bytes, const QString &path)
{
    Q_UNUSED(bytes);
    Q_UNUSED(path);
    qDebug() << Q_FUNC_INFO;
    return nullptr;
}

void GarminDevice::sendAlert(const Amazfish::WatchNotification &notification)
{
    qDebug() << Q_FUNC_INFO << "notification from " << notification.appName;
    if (mNotificationHandler)
    {
        NotificationSpec note;
        note.body = notification.body;
        note.sourceName = notification.appName;
        note.title = notification.summary;
        // Configure notification type based on Appname (small list so far, needs to be extended);
        if (notification.appName=="Whisperfish")
            note.notificationType=NotificationType::GenericSocial;
        else if (notification.appName=="Signal")
            note.notificationType=NotificationType::GenericSocial;
        // It seems for emails we don't see the app name but the sender address. Bug or feature?
        else if (notification.appName.contains('@'))
            note.notificationType=NotificationType::GenericEmail;
        else if (notification.appName=="Calendar")
            note.notificationType=NotificationType::GenericCalendar;
        else note.notificationType = NotificationType::Generic;
        note.canReply = notification.canReply;
        // Amazfish's own alerts get no actions at all.
        note.hasActions = notification.appId != QLatin1String("uk.co.piggz.amazfish");
        note.id=notification.id;
        mNotificationHandler->onNotification(note);
    }
    else qDebug() << Q_FUNC_INFO << "Garmin: No notification handler!";
}

void GarminDevice::incomingCall(const QString &caller)
{
    qDebug() << Q_FUNC_INFO << caller;
    if (mNotificationHandler)
    {
        CallSpec call;
        call.name = caller;
        call.command = CallCommand::Incoming;
        mNotificationHandler->onSetCallState(call);
    }
    else qDebug() << Q_FUNC_INFO << "Garmin: No notification handler!";
}

void GarminDevice::incomingCall(const QString &caller, const QString &number)
{
    qDebug() << Q_FUNC_INFO << caller;
    if (mNotificationHandler)
    {
        CallSpec call;
        call.name = caller;
        call.number = number;
        call.command = CallCommand::Incoming;
        mNotificationHandler->onSetCallState(call);
    }
    else qDebug() << Q_FUNC_INFO << "Garmin: No notification handler!";
}
void GarminDevice::incomingCallEnded()
{
    qDebug() << Q_FUNC_INFO;
    if (mNotificationHandler)
    {
        CallSpec call;
        call.command = CallCommand::End;
        mNotificationHandler->onSetCallState(call);
    }
    else qDebug() << Q_FUNC_INFO << "Garmin: No notification handler!";
}

namespace {
// One MusicControlEntityUpdate (5049) record: [len][entityId][ordinal][0][utf8 value].
// len counts its own byte plus the three header bytes; a value is at most 252 bytes.
constexpr quint8 MUSIC_ENTITY_PLAYER = 0;
constexpr quint8 MUSIC_ENTITY_TRACK = 2;
constexpr quint8 PLAYER_PLAYBACK_INFO = 1;
constexpr quint8 TRACK_ARTIST = 0;
constexpr quint8 TRACK_ALBUM = 1;
constexpr quint8 TRACK_TITLE = 2;
constexpr quint8 TRACK_DURATION = 3;

// MusicControl command ordinals, same list as sent in the capabilities reply.
constexpr quint8 MUSIC_CMD_PLAYPAUSE = 0;
constexpr quint8 MUSIC_CMD_NEXT = 1;
constexpr quint8 MUSIC_CMD_PREV = 2;
constexpr quint8 MUSIC_CMD_VOLUP = 3;
constexpr quint8 MUSIC_CMD_VOLDOWN = 4;

void appendMusicEntityRecord(QByteArray& payload, quint8 entityId, quint8 ordinal, const QString& value)
{
    QString text = value;
    QByteArray bytes = text.toUtf8();
    while (bytes.size() > 252) {
        text.chop(1);
        bytes = text.toUtf8();
    }
    payload.append(char(bytes.size() + 3));
    payload.append(char(entityId));
    payload.append(char(ordinal));
    payload.append(char(0)); // 4th byte, purpose unknown, Gadgetbridge sends 0
    payload.append(bytes);
}
}

void GarminDevice::setMusicStatus(bool playing, const QString& title, const QString& artist, const QString& album, int duration, int position)
{
    qDebug() << Q_FUNC_INFO << playing << artist << album << title;
    if (!mCommunicator) {
        return;
    }
    QByteArray payload;
    appendMusicEntityRecord(payload, MUSIC_ENTITY_TRACK, TRACK_ARTIST, artist);
    appendMusicEntityRecord(payload, MUSIC_ENTITY_TRACK, TRACK_ALBUM, album);
    appendMusicEntityRecord(payload, MUSIC_ENTITY_TRACK, TRACK_TITLE, title);
    appendMusicEntityRecord(payload, MUSIC_ENTITY_TRACK, TRACK_DURATION, QString::number(duration));
    // PLAYER.PLAYBACK_INFO is "playing,rate,position"; the rate stays 1.0 while playing.
    appendMusicEntityRecord(payload, MUSIC_ENTITY_PLAYER, PLAYER_PLAYBACK_INFO,
        QString(playing ? "1,1.0," : "0,0.0,") + QString::number(position));
    mCommunicator->sendMessage("MUSIC UPDATE", wrapInGfdiEnvelope(MessageId::MusicControlEntityUpdate, payload));
}

void GarminDevice::onPropertiesChanged(QString interface, QVariantMap map, QStringList list)
{
    qDebug() << Q_FUNC_INFO << interface << map << list;

    if (interface == "org.bluez.Device1") {
        // Captured before initialise(): on a first connect that call creates the communicator and
        // its constructor talks to the watch. Only a reconnect has nothing created and needs a re-run.
        CommunicatorV2* svc = mCommunicator.data();
        if (deviceProperty("ServicesResolved").toBool() ) {
            initialise();
            if (svc) {
                qDebug() << Q_FUNC_INFO << "Garmin: Communicator already exists, re-initialising";
                svc->onConnectionStateChange(true);
                // drv_createService() set this state on the first connect and is not reached again.
                setConnectionState("authenticated");
            }
        }
        if (map.contains("Connected")) {
            bool value = map["Connected"].toBool();
            if (!value) {
                // A weather request from this connection must not be answered on the next one.
                mWeatherRequested = false;
                mWeatherRefreshRequested = false;
                setConnectionState("disconnected");
                if (svc)
                {
                    qDebug() << Q_FUNC_INFO << "Garmin: Communicator already exists, sending disconnect";
                    svc->onConnectionStateChange(false);
                }
            } else {
                setConnectionState("connected");
            }
        }
    }
}
void GarminDevice::onAnswerCallEvent() {
    emit deviceEvent(AbstractDevice::EVENT_ANSWER_CALL);
}

void GarminDevice::onRejectCallEvent(){
    emit deviceEvent(AbstractDevice::EVENT_DECLINE_CALL);
}

void GarminDevice::onNotificationReplyRequested(qint32 notificationId, const QString& text)
{
    qDebug() << Q_FUNC_INFO << "Garmin: Reply requested for notification" << notificationId;
    emit notificationReplyRequested(notificationId, text);
}

void GarminDevice::onFindPhoneRequested()
{
    emit deviceEvent(AbstractDevice::EVENT_FIND_PHONE);
}

void GarminDevice::onFindPhoneCancelled()
{
    emit deviceEvent(AbstractDevice::EVENT_CANCEL_FIND_PHONE);
}

void GarminDevice::onMusicControlCommand(quint8 command)
{
    switch (command) {
    case MUSIC_CMD_PLAYPAUSE:
        emit deviceEvent(AbstractDevice::EVENT_MUSIC_PLAYPAUSE);
        break;
    case MUSIC_CMD_NEXT:
        emit deviceEvent(AbstractDevice::EVENT_MUSIC_NEXT);
        break;
    case MUSIC_CMD_PREV:
        emit deviceEvent(AbstractDevice::EVENT_MUSIC_PREV);
        break;
    case MUSIC_CMD_VOLUP:
        emit deviceEvent(AbstractDevice::EVENT_MUSIC_VOLUP);
        break;
    case MUSIC_CMD_VOLDOWN:
        emit deviceEvent(AbstractDevice::EVENT_MUSIC_VOLDOWN);
        break;
    default:
        qDebug() << Q_FUNC_INFO << "Garmin: Unknown music command" << command;
    }
}

QBLEService *GarminDevice::drv_createService(const QString &uuid, const QString &path)
{
    qDebug() << Q_FUNC_INFO << "Creating Communicator service for Garmin";
    // Only the preferred GFDI generation gets a CommunicatorV2.
    if (uuid != mPreferredService) {
        return nullptr;
    }

    readConfiguration();
    QSharedPointer<CommunicatorV2> com = QSharedPointer<CommunicatorV2>::create(path, this);
    if (com) {
        mCommunicator = com;
        connect(com.data(), &CommunicatorV2::informationChanged, this, &GarminDevice::informationChanged, Qt::UniqueConnection);
        // add notification handler
        qDebug() << Q_FUNC_INFO << "Garmin: Adding notification handler";
        if (!mNotificationHandler)
            mNotificationHandler = QSharedPointer<GarminNotificationHandler>::create(mCommunicator);
        connect(com.data(), &CommunicatorV2::NotificationDataRequested, mNotificationHandler.data(), &GarminNotificationHandler::onNotificationDataRequested);
        connect(com.data(), &CommunicatorV2::NotificationPerformAction, mNotificationHandler.data(), &GarminNotificationHandler::onNotificationPerformAction);
        connect(mNotificationHandler.data(), &GarminNotificationHandler::acceptIncomingCall, this, &GarminDevice::onAnswerCallEvent);
        connect(mNotificationHandler.data(), &GarminNotificationHandler::rejectIncomingCall, this, &GarminDevice::onRejectCallEvent);
        connect(mNotificationHandler.data(), &GarminNotificationHandler::notificationReplyRequested, this, &GarminDevice::onNotificationReplyRequested);
        connect(com.data(), &CommunicatorV2::weatherRequestReceived, this, &GarminDevice::onWeatherRequestReceived, Qt::UniqueConnection);
        connect(com.data(), &CommunicatorV2::findPhoneRequested, this, &GarminDevice::onFindPhoneRequested, Qt::UniqueConnection);
        connect(com.data(), &CommunicatorV2::findPhoneCancelled, this, &GarminDevice::onFindPhoneCancelled, Qt::UniqueConnection);
        connect(com.data(), &CommunicatorV2::musicControlCommand, this, &GarminDevice::onMusicControlCommand, Qt::UniqueConnection);
        connect(com.data(), &CommunicatorV2::gfdiReady, this, &GarminDevice::onGfdiReady, Qt::UniqueConnection);
        if (!mRealtimeSettings)
        {
            mRealtimeSettings = QSharedPointer<GarminRealtimeSettings>(new GarminRealtimeSettings(com.data()));
            connect (mRealtimeSettings.data(), &GarminRealtimeSettings::errorReceived, this, &GarminDevice::message);
        }
        // A fresh communicator knows nothing about weather yet. Hand it what
        // we already have, so HttpService requests are answered right away.
        if (mWeather) {
            com->setWeatherCache(mWeather);
        }
        setConnectionState("authenticated");
        return com.data();
    }
    // if we are here, no Garmin device was detected or serice already created
    return nullptr;
}

void GarminDevice::initialise()
{
    qDebug() << Q_FUNC_INFO;
    // A watch can advertise more than one GFDI generation. Use the newest one available.
    // The last case is unconditional: if BlueZ reports no UUIDs, the V0 link is still the
    // safest guess.
    const QStringList advertised = deviceProperty("UUIDs").toStringList();
    if (advertised.contains(UUID_SERVICE_GARMIN_ML_GFDI)) {
        mPreferredService = UUID_SERVICE_GARMIN_ML_GFDI;
    } else if (advertised.contains(UUID_SERVICE_GARMIN_GFDI_V1)) {
        mPreferredService = UUID_SERVICE_GARMIN_GFDI_V1;
    } else {
        mPreferredService = UUID_SERVICE_GARMIN_GFDI_V0;
    }
    parseServices();
}

void GarminDevice::sendWeather(CurrentWeather* weather)
{
    mWeather = weather;
    // Keep the communicator's copy current for the HttpService weather
    // endpoints the watch fetches on its own.
    if (mCommunicator) {
        mCommunicator->setWeatherCache(weather);
    }
    // Answer a request the watch sent while we had no data. A Lily 2 fetches
    // weather over HttpService itself, so never push unasked. Keep the request
    // pending when the update carries no usable current values.
    if (mWeatherRequested && weather && weather->hasCurrentData()) {
        mWeatherRequested = false;
        sendWeatherToWatch();
    }
}

void GarminDevice::onWeatherRequestReceived()
{
    if (!mWeather || !mWeather->hasCurrentData()) {
        mWeatherRequested = true;
        if (!mWeatherRefreshRequested) {
            // The next scheduled fetch can be an hour away, so ask for one now. Once per
            // connection: the watch asks again every few seconds while it has nothing.
            mWeatherRefreshRequested = true;
            emit weatherRequested();
        }
        qDebug() << Q_FUNC_INFO << "Garmin: No weather data yet, answering when the next update arrives";
        return;
    }
    sendWeatherToWatch();
}

void GarminDevice::readConfiguration() {
    auto config = AmazfishConfig::instance();
    QString devName = QFileInfo(devicePath()).fileName(); // not really a File, but quickest way to get the device name part

    mConfig.preferReliable = config->value(devName + "/PreferReliable").toBool();
    mConfig.downloadData = config->value(devName + "/DownloadData").toBool();
    mConfig.keepDataOnDevice = config->value(devName + "/KeepDataOnDevice").toBool();
}

void GarminDevice::saveConfiguration() {
    // For simplicity, we save all device configurations, not only the changed one
    auto config = AmazfishConfig::instance();
    QString devName = QFileInfo(devicePath()).fileName(); // not really a File, but quickest way to get the device name part
    config->setValue(devName + "/PreferReliable" , mConfig.preferReliable);
    config->setValue(devName + "/DownloadData" , mConfig.downloadData);
    config->setValue(devName + "/KeepDataOnDevice" , mConfig.keepDataOnDevice);
}

void GarminDevice::sendWeatherToWatch()
{
    if (!mCommunicator || !mWeather || !mWeather->hasCurrentData()) {
        return;
    }
    if (mCommunicator->httpWeatherSeen()) {
        qWarning() << Q_FUNC_INFO << "Garmin: Watch fetches weather over HTTP, FIT records not sent";
        return;
    }
    const FitWeatherFrames frames = GarminWeatherMessage::encodeWeather(mWeather);
    mCommunicator->sendWeatherFrames(frames.fitDefinition, frames.fitData);
}

void GarminDevice::onRealtimeSettingsReceived(QByteArray& settings) {
    // Response to a  realtime setting request has been sent from the watch
    qDebug() << Q_FUNC_INFO << "Received Realtime settings response";
    GarminSettingsResult result = mRealtimeSettings->describe(settings);
    qDebug() << Q_FUNC_INFO << "Garmin: Got Realtime Settings " << result.response;
    return;
    //Following code is preparaten for requesting single screen, e.g. from settings page;
    switch (result.response) {
        case GarminSettingsResponse::INIT:
            {
                qDebug() << Q_FUNC_INFO << "Garmin: Realtime settings initialized ";
                break;
            }
        case GarminSettingsResponse::SCREENREQUEST:
            {
                qDebug() << Q_FUNC_INFO << "Garmin: Got screen response for Realtime Settings ";

                for (GarminSettingsScreenEntry entry : result.screenEntries)
                {
                    // In here we fill the settings for a QML page - each menu entry should be a button that fetches the next screen
                    qDebug() << Q_FUNC_INFO << QStringLiteral("Garmin: Screen Id %1. label %2, labelId %3").arg(entry.id).arg(entry.label.text).arg(entry.label.id);
                }
                for (GarminSettingsMenuEntry entry : result.menuEntries)
                {
                    // In here we fill the settings for a QML page - each menu entry should be a button that fetches the next screen
                    qDebug() << Q_FUNC_INFO << QStringLiteral("Garmin: Menu Sub %1. label %2, labelId %3").arg(entry.sub).arg(entry.label.text).arg(entry.label.id);
                }
                break;
            }
        case GarminSettingsResponse::STATE:
            {
            for (GarminSettingsStateEntry entry : result.stateEntries)
                {
                    // In here we fill the settings for a QML page - each menu entry should be a button that fetches the next screen
                }
            break;
            }
        case GarminSettingsResponse::CHANGE_NOTIFICATION:
            qDebug() << Q_FUNC_INFO << "Garmin: Realtime Change Notification received";
            break;
        case GarminSettingsResponse::CHANGE_RESPONSE:
            qDebug() << Q_FUNC_INFO << "Garmin: Realtime Change Response received";
            break;
    }
}

void GarminDevice::onGfdiReady() {
    // Gfdi Service is ready, do any additional initializations now
    //if (mRealtimeSettings) mRealtimeSettings->discoverScreens();
    if (mRealtimeSettings) mRealtimeSettings->initRequest();
}

QVariantList GarminDevice::requestScreenWithState(int screenId) {
    //Requests realtime settings for a given screen ID
    QList<QVariantMap> screenItems;
    QVariantList finalItems;
    auto screenConnect = QSharedPointer<QMetaObject::Connection>::create();
    auto stateConnect = QSharedPointer<QMetaObject::Connection>::create();
    QEventLoop loop;
    QTimer::singleShot(3000, &loop, &QEventLoop::quit);
    if (mRealtimeSettings){
        mRealtimeSettings->requestScreen(screenId);
        *screenConnect = connect(mRealtimeSettings.data(),&GarminRealtimeSettings::screenReceived, this,[&](const GarminSettingsResult& r)
        {
            if (r.id != (quint32)screenId) return;
            QObject::disconnect(*screenConnect);
            for (auto e: r.screenEntries)
            {
                QVariantMap i;
                i["Screen"] = screenId;
                i["Id"] = e.id;
                i["Sub"] = e.sub;
                if (e.row == RowType::ROW_SINGLE_LINE && e.target.type == TargetType::TYPE_SUBSCREEN) {
                    i["Type"] = QString("Menu");
                    i["Label"] = e.label.text;
                    screenItems.append(i);
                }
                if (e.row == RowType::ROW_DOUBLE_LINE && e.target.type == TargetType::TYPE_SUBSCREEN) {
                    i["Type"] = QString("MenuWithState");
                    i["Label"] = e.label.text;
                    screenItems.append(i);
                }
                else if (e.row == RowType::ROW_SWITCH) {
                    i["Type"] = QString("Switch");
                    i["Label"] = e.label.text;
                    screenItems.append(i);
                }
                else if (e.row == RowType::ROW_DOUBLE_LINE && e.target.type == TargetType::TYPE_LIST) {
                    i["Type"] = QString("Listbox");
                    i["Label"] = e.label.text;
                    QStringList options;
                    for (auto s : e.target.selectionOptions.row) {
                        options.append(s.title.text);
                    }
                    i["Options"] = options;
                    screenItems.append(i);
                }
                else if (e.row == RowType::ROW_DOUBLE_LINE && e.target.type == TargetType::TYPE_DATE) {
                    i["Type"] = QString("Date");
                    i["Label"] = e.label.text;
                    screenItems.append(i);
                }
            }

            // Now reqest states
            mRealtimeSettings->requestState(screenId);
            *stateConnect = connect(mRealtimeSettings.data(),&GarminRealtimeSettings::stateReceived, this,[&](const GarminSettingsResult& s)
            {
                if (s.id != (quint32)screenId) return;
                QObject::disconnect(*stateConnect);
                for (QVariantMap m : screenItems)
                {
                    // for each screen entry find state entry, check for type and add necessary values
                    for (auto i : s.stateEntries)
                    {

                        if (m["Id"] == i.id )
                        {
                            if (i.state == 1) // hidden
                                break;
                            if (m["Type"] == "Switch")
                            {
                                m["Value"] = i.swtch.enabled;
                                finalItems.append(m);
                            }
                            else if (m["Type"] == "Listbox") {
                                m["Value"] = i.summary.valueList.index;
                                finalItems.append(m);
                            }
                            else if (m["Type"] == "Date") {
                                m["ValueDay"] = i.summary.valueDate.currentDate.day;
                                m["ValueMonth"] = i.summary.valueDate.currentDate.month;
                                m["ValueYear"] = i.summary.valueDate.currentDate.year;
                                finalItems.append(m);
                            }
                            else if (m["Type"] == "Menu") {
                                finalItems.append(m);
                            }
                            else if (m["Type"] == "MenuWithState") {
                                m["SubLabel"] = i.summary.title.text;
                                finalItems.append(m);
                            }
                            break;
                        }
                    }
               }
               loop.quit();
            });
        });
        loop.exec();
    }
    // in case we ran into a timeout, disconnect the connections
    QObject::disconnect(*screenConnect);
    QObject::disconnect(*stateConnect);
    return finalItems;
}

void GarminDevice::setRealtimeValue(QVariantMap value)
{
    QByteArray command;
    QString type = value["Type"].toString();
    if (type == "Switch")
        command = mRealtimeSettings->switchChangeRequest(value["Screen"].toInt(), value["Id"].toInt(), value["Value"].toBool());
    else if (type == "Listbox")
        command = mRealtimeSettings->optionChangeRequest(value["Screen"].toInt(), value["Id"].toInt(), value["Value"].toInt());
    else if (type == "Date")
    {
        QDate d;
        d.setDate(value["ValueYear"].toInt(),value["ValueMonth"].toInt(),value["ValueDay"].toInt());
        command = mRealtimeSettings->dateChangeRequest(value["Screen"].toInt(), value["Id"].toInt(), d);
    }
    mCommunicator->sendProtobufRequest("REALTIME SETTINGS CHANGE", command);
}

void GarminDevice::fetchData(Amazfish::DataTypes dataTypes)
{
    Q_UNUSED(dataTypes)
    if (!mCommunicator) return;
    // The watch answers with a file list; the newest activity is what we want from it.
    if (!mCommunicator->fetchData()) {
        emit message(tr("An operation is currently running, please try later"));
    }
}

bool GarminDevice::saveActivityMessages(const QVector<GarminFitMessage>& messages)
{
    ActivitySummary summary;
    if (!buildGarminFitSummary(messages, summary)) {
        qDebug() << Q_FUNC_INFO << "Garmin: no session in the activity file, not saving";
        return false;
    }

    auto config = AmazfishConfig::instance();
    summary.setProfileId(qHash(config->profileName()));
    summary.setDeviceId(qHash(config->pairedAddress()));

    // A rescan replaces the row for the same activity, because the new parse
    // may know more than the old one. The name is derived from the file
    // contents, so it identifies the activity across rescans.
    if (!Database::deleteActivitySummaryByName(summary.name())) {
        qWarning() << Q_FUNC_INFO << "Garmin: cannot delete the stored row for" << summary.name();
    }

    QDir laufhelden(QDir::homePath() + "/Laufhelden/");
    const QString gpxDir = laufhelden.exists() ? laufhelden.absolutePath()
                                               : QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QFile gpxFile(gpxDir + "/" + summary.name() + ".gpx");
    if (gpxFile.open(QIODevice::WriteOnly)) {
        QTextStream stream(&gpxFile);
        stream << garminFitGpxText(messages);
        gpxFile.close();
        summary.setGPX(gpxFile.fileName());
    } else {
        qDebug() << Q_FUNC_INFO << "Garmin: cannot write" << gpxFile.fileName();
    }

    if (Database::storeActivitySummary(summary)) {
        qDebug() << Q_FUNC_INFO << "Garmin: saved activity" << summary.name();
        return true;
    }
    qDebug() << Q_FUNC_INFO << "Garmin: could not save activity" << summary.name();
    return false;
}

bool GarminDevice::saveSleepMessages(const QVector<GarminFitMessage>& messages, bool replace)
{
    QVector<GarminSleepSample> samples;
    buildGarminSleepSamples(messages, samples);
    QDateTime assessmentStart;
    int score = 0;
    buildGarminSleepAssessment(messages, assessmentStart, score);
    return saveSleepData(samples, assessmentStart, score, replace);
}

bool GarminDevice::saveSleepData(const QVector<GarminSleepSample>& samples, const QDateTime& assessmentStart, int score,
    bool replace)
{
    // The builders leave samples empty when there was no real sleep, and an
    // invalid start when there was no score.
    const bool hasSamples = !samples.isEmpty();
    const bool hasAssessment = assessmentStart.isValid();

    if (!hasSamples && !hasAssessment) {
        return false;
    }

    QVector<Database::SleepRecord> records;
    for (const GarminSleepSample& sample : samples) {
        Database::SleepRecord record;
        record.timestamp = sample.timestamp;
        record.stage = sample.stage;
        records.append(record);
    }
    if (replace && !Database::deleteSleepRecordsAtTimestamps(records)) {
        qWarning() << Q_FUNC_INFO << "Garmin: cannot delete stored sleep stages";
    }
    bool saved = Database::storeSleepRecords(records);
    if (!saved) {
        qDebug() << Q_FUNC_INFO << "Garmin: error saving sleep stages";
    }

    if (hasAssessment) {
        QVector<Database::SleepAssessmentRecord> assessments;
        Database::SleepAssessmentRecord assessment;
        assessment.timestamp = assessmentStart;
        assessment.score = score;
        assessments.append(assessment);
        if (replace && !Database::deleteSleepAssessmentRecordsAtTimestamps(assessments)) {
            qWarning() << Q_FUNC_INFO << "Garmin: cannot delete stored sleep score";
        }
        if (!Database::storeSleepAssessmentRecords(assessments)) {
            qDebug() << Q_FUNC_INFO << "Garmin: error saving sleep score";
            saved = false;
        }
    }
    if (!saved) {
        return false;
    }

    qDebug() << Q_FUNC_INFO << "Garmin: saved" << samples.size() << "sleep stages"
             << (hasAssessment ? QStringLiteral("and score %1").arg(score) : QString());
    return true;
}

bool GarminDevice::saveHrvMessages(const QVector<GarminFitMessage>& messages, bool replace)
{
    QVector<GarminHrvSample> samples;
    if (!buildGarminHrvSamples(messages, samples)) {
        return false;
    }
    return saveHrvData(samples, replace);
}

bool GarminDevice::saveHrvData(const QVector<GarminHrvSample>& samples, bool replace)
{
    if (samples.isEmpty()) {
        return false;
    }

    QVector<Database::HrvRecord> records;
    for (const GarminHrvSample& sample : samples) {
        Database::HrvRecord record;
        record.timestamp = sample.timestamp;
        record.value = sample.valueMs;
        records.append(record);
    }
    if (replace && !Database::deleteHrvRecordsAtTimestamps(records)) {
        qWarning() << Q_FUNC_INFO << "Garmin: cannot delete stored hrv values";
    }
    if (!Database::storeHrvRecords(records)) {
        qDebug() << Q_FUNC_INFO << "Garmin: error saving hrv values";
        return false;
    }

    qDebug() << Q_FUNC_INFO << "Garmin: saved" << samples.size() << "hrv values";
    return true;
}

bool GarminDevice::saveMonitorMessages(const QVector<GarminFitMessage>& messages, bool replace)
{
    QVector<GarminMonitorSample> samples;
    if (!buildGarminMonitorSamples(messages, samples)) {
        return false;
    }
    bool saved = !samples.isEmpty() && saveMonitorData(samples, replace);

    QVector<GarminSpo2Sample> spo2Samples;
    if (buildGarminSpo2Samples(messages, spo2Samples)) {
        saved = saveSpo2Data(spo2Samples, replace) || saved;
    }

    QVector<GarminStressSample> stressSamples;
    if (buildGarminStressSamples(messages, stressSamples)) {
        saved = saveStressData(stressSamples, replace) || saved;
    }

    QVector<GarminDailyCaloriesSample> caloriesSamples;
    if (buildGarminDailyCaloriesSamples(messages, caloriesSamples)) {
        saved = saveDailyCaloriesData(caloriesSamples) || saved;
    }
    return saved;
}

bool GarminDevice::saveMonitorData(const QVector<GarminMonitorSample>& samples, bool replace)
{
    if (samples.isEmpty()) {
        return false;
    }

    QVector<Database::MonitorRecord> records;
    for (const GarminMonitorSample& sample : samples) {
        Database::MonitorRecord record;
        record.timestamp = sample.timestamp;
        record.heartrate = sample.heartrate;
        record.steps = sample.steps;
        records.append(record);
    }
    if (replace && !Database::deleteMonitorRecordsAtTimestamps(records)) {
        qWarning() << Q_FUNC_INFO << "Garmin: cannot delete stored monitor samples";
    }
    if (!Database::storeMonitorRecords(records)) {
        qDebug() << Q_FUNC_INFO << "Garmin: error saving monitor samples";
        return false;
    }

    qDebug() << Q_FUNC_INFO << "Garmin: saved" << samples.size() << "monitor samples";
    return true;
}

bool GarminDevice::saveSpo2Data(const QVector<GarminSpo2Sample>& samples, bool replace)
{
    if (samples.isEmpty()) {
        return false;
    }

    QVector<Database::Spo2Record> records;
    for (const GarminSpo2Sample& sample : samples) {
        Database::Spo2Record record;
        record.timestamp = sample.timestamp;
        record.automatic = sample.automatic;
        record.value = sample.value;
        records.append(record);
    }
    if (replace && !Database::deleteSpo2RecordsAtTimestamps(records)) {
        qWarning() << Q_FUNC_INFO << "Garmin: cannot delete stored spo2 readings";
    }
    if (!Database::storeSpo2Records(records)) {
        qDebug() << Q_FUNC_INFO << "Garmin: error saving spo2 readings";
        return false;
    }

    qDebug() << Q_FUNC_INFO << "Garmin: saved" << samples.size() << "spo2 readings";
    return true;
}

bool GarminDevice::saveStressData(const QVector<GarminStressSample>& samples, bool replace)
{
    if (samples.isEmpty()) {
        return false;
    }

    QVector<Database::StressRecord> records;
    for (const GarminStressSample& sample : samples) {
        Database::StressRecord record;
        record.timestamp = sample.timestamp;
        record.value = sample.value;
        record.type = 1; // stress_type 1: automatic, what StressAuto filters for
        records.append(record);
    }
    if (replace && !Database::deleteStressRecordsAtTimestamps(records)) {
        qWarning() << Q_FUNC_INFO << "Garmin: cannot delete stored stress readings";
    }
    if (!Database::storeStressRecords(records)) {
        qDebug() << Q_FUNC_INFO << "Garmin: error saving stress readings";
        return false;
    }

    qDebug() << Q_FUNC_INFO << "Garmin: saved" << samples.size() << "stress readings";
    return true;
}

bool GarminDevice::saveDailyCaloriesData(const QVector<GarminDailyCaloriesSample>& samples)
{
    if (samples.isEmpty()) {
        return false;
    }

    QVector<Database::DailyCaloriesRecord> records;
    for (const GarminDailyCaloriesSample& sample : samples) {
        Database::DailyCaloriesRecord record;
        record.day = sample.day;
        record.activeCalories = sample.activeCalories;
        record.restingMetabolicRate = sample.restingMetabolicRate;
        records.append(record);
    }
    if (!Database::storeDailyCaloriesRecords(records)) {
        qDebug() << Q_FUNC_INFO << "Garmin: error saving daily calories";
        return false;
    }

    qDebug() << Q_FUNC_INFO << "Garmin: saved" << samples.size() << "daily calories rows";
    return true;
}

bool GarminDevice::saveMetricsMessages(const QVector<GarminFitMessage>& messages, bool replace)
{
    QVector<GarminVo2maxSample> samples;
    if (!buildGarminVo2maxSamples(messages, samples)) {
        return false;
    }
    return !samples.isEmpty() && saveVo2maxData(samples, replace);
}

bool GarminDevice::saveVo2maxData(const QVector<GarminVo2maxSample>& samples, bool replace)
{
    if (samples.isEmpty()) {
        return false;
    }

    QVector<Database::Vo2maxRecord> records;
    for (const GarminVo2maxSample& sample : samples) {
        Database::Vo2maxRecord record;
        record.timestamp = sample.timestamp;
        record.value = sample.value;
        records.append(record);
    }
    if (replace && !Database::deleteVo2maxRecordsAtTimestamps(records)) {
        qWarning() << Q_FUNC_INFO << "Garmin: cannot delete stored vo2max readings";
    }
    if (!Database::storeVo2maxRecords(records)) {
        qDebug() << Q_FUNC_INFO << "Garmin: error saving vo2max readings";
        return false;
    }

    qDebug() << Q_FUNC_INFO << "Garmin: saved" << samples.size() << "vo2max readings";
    return true;
}

void GarminDevice::rescanActivityFiles()
{
    if (!mCommunicator) {
        qDebug() << Q_FUNC_INFO << "Garmin: no Communicator, nothing to rescan";
        return;
    }

    const QString dir = mCommunicator->garminFileDir();
    if (dir.isEmpty()) {
        return;
    }
    if (!mRescanFiles.isEmpty()) {
        qDebug() << Q_FUNC_INFO << "Garmin: rescan already running";
        return;
    }

    QDirIterator it(dir, QStringList() << QStringLiteral("*.fit"), QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        mRescanFiles.append(it.next());
    }
    mRescanTotal = mRescanFiles.size();
    mRescanScanned = 0;
    mRescanSaved = 0;
    qDebug() << Q_FUNC_INFO << "Garmin: rescanning" << mRescanTotal << "files from" << dir;

    // One file per event loop turn. Importing a few hundred files in one go
    // kept the D-Bus call unanswered long enough for the UI to be killed as
    // not responding.
    rescanNextFile();
}

void GarminDevice::rescanNextFile()
{
    if (!mRescanFiles.isEmpty()) {
        const QString path = mRescanFiles.takeFirst();
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            qDebug() << Q_FUNC_INFO << "Garmin: cannot read" << path;
        } else {
            const QByteArray bytes = file.readAll();
            file.close();

            QString error;
            QVector<GarminFitMessage> messages;
            if (!parseGarminFitFile(bytes, messages, error)) {
                qDebug() << Q_FUNC_INFO << "Garmin: cannot parse" << path << error;
            } else {
                ++mRescanScanned;
                // Sleep and HRV files hold no session, so the activity save refuses them.
                if (saveActivityMessages(messages)) {
                    ++mRescanSaved;
                } else if (saveSleepMessages(messages, true)) {
                    ++mRescanSaved;
                } else if (saveHrvMessages(messages, true)) {
                    ++mRescanSaved;
                } else if (saveMonitorMessages(messages, true)) {
                    ++mRescanSaved;
                } else if (saveMetricsMessages(messages, true)) {
                    ++mRescanSaved;
                }
                else qDebug() << Q_FUNC_INFO << "Garmin:" << path << " contains no monitoring or sleep data.";
            }
        }
        const int done = mRescanTotal - mRescanFiles.size();
        emit downloadProgress(done * 100 / mRescanTotal);
        QTimer::singleShot(0, this, &GarminDevice::rescanNextFile);
        return;
    }

    qDebug() << Q_FUNC_INFO << "Garmin: rescanned" << mRescanTotal << "files:" << mRescanSaved
             << "saved," << mRescanScanned << "parsed";
    emit message(tr("Rescanned activity files: %1 of %2 saved").arg(mRescanSaved).arg(mRescanScanned));
}

void GarminDevice::refreshInformation()
{
    // The UI asks for this when it starts. The values are sent only when they change, so send the latest ones.
    CommunicatorV2* com = mCommunicator.data();
    if (!com)
        return;
    // 0 means that the watch has not sent the value yet, so the battery and heart rate are left out then.
    if (com->batteryLevel() > 0)
        emit informationChanged(Amazfish::Info::INFO_BATTERY, QString::number(com->batteryLevel()));
    emit informationChanged(Amazfish::Info::INFO_STEPS, QString::number(com->steps()));
    if (com->heartRate() > 0)
        emit informationChanged(Amazfish::Info::INFO_HEARTRATE, QString::number(com->heartRate()));
    if (com->handshakeComplete())
        com->getBatteryLevel();
}

QString GarminDevice::settingsPage()
{
    return (QString("Settings-garmin.qml"));
}

QString GarminDevice::information(Amazfish::Info i) const
{

    if (!mCommunicator.data()) {
        qDebug() << Q_FUNC_INFO << "No communicator found!";
        return QString();
    }

    struct deviceInfo info=mCommunicator.data()->deviceInfo();
    switch(i) {
    case Amazfish::Info::INFO_SWVER:
        return info.softwareRevision;
        break;
    case Amazfish::Info::INFO_SERIAL:
        return info.serialNumber;
        break;
    case Amazfish::Info::INFO_BATTERY:
        return QString::number(mCommunicator.data()->batteryLevel());
        break;
    case Amazfish::Info::INFO_MODEL:
        return info.deviceModel;
        break;
    case Amazfish::Info::INFO_MANUFACTURER:
        return info.deviceManufacturer;
    case Amazfish::Info::INFO_STEPS:
        qDebug() << Q_FUNC_INFO << "Steps: " << mCommunicator.data()->steps();
        return QString::number(mCommunicator.data()->steps());
        break;
    case Amazfish::Info::INFO_HEARTRATE:
        qDebug() << Q_FUNC_INFO << "Heart rate: " << mCommunicator.data()->heartRate();
        return QString::number(mCommunicator.data()->heartRate());
        break;
    case Amazfish::Info::INFO_AGPS_7DAYS:
        return GarminAgpsFile::describe(GarminAgpsFile::Kind::RxNetworks);
        break;
    case Amazfish::Info::INFO_AGPS_CONSTELLATIONS:
        return GarminAgpsFile::describe(GarminAgpsFile::Kind::Constellations);
        break;
    case Amazfish::Info::INFO_AGPS_WATCH_AGE:
        return mCommunicator.data()->watchEphemerisAges();
        break;
    default:
        return QString("");
    }
    return QString();
}

void GarminDevice::authenticated(bool ready)
{
    qDebug() << Q_FUNC_INFO << ready;

    if (ready) {
        setConnectionState("authenticated");
    } else {
        setConnectionState("authfailed");
    }
}
