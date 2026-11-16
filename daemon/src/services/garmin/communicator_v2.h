#ifndef COMMUNICATORV2__H
#define COMMUNICATORV2__H

#include <QtCore/QByteArray>
#include <QtCore/QEventLoop>
#include <QtCore/QHash>
#include <QtCore/QMutex>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QSharedPointer>
#include <QtCore/QString>
#include <QtCore/QTimer>

#include <QtCore/QFile>
#include <QtCore/QVector>

#include "cobscodec.h"
#include "garmin/garmindevice.h"
#include "garminfitreader.h"
#include "garminmlr.h"
#include "garminprotobufmessage.h"
#include "garmintypes.h"
#include "weather/currentweather.h"

#include <qbledevice.h>
#include <qbleservice.h>

#include <optional>

//forward declarations
class ProtobufHandler;

// =============================================================================
// Constants
// =============================================================================
static constexpr const char* BASE_UUID_FORMAT = "6A4E%04X-667B-11E3-949A-0800200C9A66";
static constexpr quint64 AMAZFISH_CLIENT_ID = 2;

// Directory entry type and subtype of the file categories this service
// downloads. FIT activities, sleep files, HRV status files, monitoring files
// and metrics files are all in directory type 128.
const quint8 DIR_TYPE_FIT = 128;
const quint8 DIR_SUBTYPE_ACTIVITY = 4;
const quint8 DIR_SUBTYPE_SLEEP = 49;
const quint8 DIR_SUBTYPE_HRV = 68;
const quint8 DIR_SUBTYPE_MONITOR = 32;
const quint8 DIR_SUBTYPE_METRICS = 44;
// Config keys of the saved stamp per category, in seconds on the watch's own
// epoch. Written by GarminDevice::onFileParsed() after a file was processed.
extern const char* STAMP_ACTIVITY;
extern const char* STAMP_SLEEP;
extern const char* STAMP_HRV;
extern const char* STAMP_MONITOR;
extern const char* STAMP_METRICS;
struct deviceInfo {

    QString softwareRevision;
    QString serialNumber;
    QString systemId;
    QString deviceName;
    QString deviceModel;
    QString deviceManufacturer;
};

struct DeviceInformationMessage {
    quint16 protocolVersion{};
    quint16 productNumber{};
    quint32 unitNumber{};
    quint16 softwareVersion{};
    quint16 maxPacketSize{};
    QString bluetoothFriendlyName;
    QString deviceName;
    QString deviceModel;
};



// =============================================================================
// Internal state
// =============================================================================


struct CommunicatorState {
    QSharedPointer<QBLECharacteristic> characteristicSend;
    QSharedPointer<QBLECharacteristic> characteristicReceive;

    QString UUIDSend;
    QString UUIDReceive;

    QMap<quint8, Service> serviceByHandle;
    QMap<Service, quint8> handleByService;

    QMap<Service, QSharedPointer<ServiceCallback>> serviceCallbacks;
    QMap<quint8, QSharedPointer<MlrCommunicator>> mlrCommunicators;
    int maxWriteSize {20};
    CobsCoDec *cobsCodec=nullptr;
    static QSharedPointer<CommunicatorState> create() {
        return QSharedPointer<CommunicatorState>(new CommunicatorState());
    }
};




// =============================================================================
// CommunicatorV2 - Garmin Service
// =============================================================================

class CommunicatorV2 : public QBLEService {
    Q_OBJECT
public:
    static QSharedPointer<CommunicatorV2> create(const QString &path, QObject* parent=nullptr) {
        return QSharedPointer<CommunicatorV2>(new CommunicatorV2(path,parent));
    }
    explicit CommunicatorV2(const QString &path, QObject* parent=nullptr);


    static const char* BASE_UUID;//                   = "6a4e%1-667b-11e3-949a-0800200c9a66";
    static const char* UUID_SERVICE_GARMIN_ML_GFDI;//  = "6a4e2800-667b-11e3-949a-0800200c9a66";
    static const char* UUID_SERVICE_GARMIN_V0_SEND;// = "df334c80-e6a7-d082-274d-78fc66f85e16";
    static const char* UUID_SERVICE_GARMIN_V0_RECV;// = "4acbcd28-7425-868e-f447-915c8f00d0cb";
    static const char* UUID_SERVICE_GARMIN_V1_SEND;// = "6a4e4c80-667b-11e3-949a-0800200c9a66";
    static const char* UUID_SERVICE_GARMIN_V1_RECV;// = "6a4ecd28-667b-11e3-949a-0800200c9a66";

    static QString baseUuid(quint16 shortId); // helper for BASE_UUID_FORMAT

    // register_service_callback / unregister_service_callback
    void registerServiceCallback(Service service, QSharedPointer<ServiceCallback> cb);
    QSharedPointer<ServiceCallback> unregisterServiceCallback(Service service);

    //  get_receive_characteristic_uuid
    std::optional<QString> getReceiveCharacteristicUuid() const;

    //  on_mtu_changed / on_device_max_packet_size
    void onMtuChanged(int mtu);
    void onDeviceMaxPacketSize(quint16 deviceMaxPacketSize);

    //  initialize_device
    bool initializeDevice();

    //  send_messages
    void sendRawBytes(const QString &label, const QByteArray &bytes);
    void processSendQueue();
    bool sendMessage(const QString& taskName, const QByteArray& message);
    // Wrap a Smart protobuf payload into a ProtobufResponse (chunked when it is
    // bigger than the chunk size; continuation chunks are driven by the watch's
    // protobuf status messages) and queue it for sending.
    void sendProtobufResponse(const QByteArray& protobufPayload, quint16 requestId);

    // Starts a weather exchange: the definitions first, then the records once
    // the watch has applied them. Both payloads come from the device layer.
    bool sendWeatherFrames(const QByteArray& definitionPayload, const QByteArray& dataPayload);
    // Reports the watch's answer to a FIT message we sent.
    void onFitStatusReceived(MessageId messageId, quint8 status, quint8 subStatus);

    // Ask the watch for its root directory. Everything else in a file transfer follows from the
    // listing, so this is also where a phone-initiated fetch starts.
    // Returns false when a file transfer is already running.
    bool requestDirectoryListing();
    // Directory that debug downloads are saved to. Public so the device can
    // rescan the files it kept.
    QString garminFileDir();

    //  register_service / close_service
    void registerService(Service service, bool reliable);
    void closeService(Service service);

    //  register_handle / dispose
    void registerHandle(Service service, quint8 handle);
    void dispose();

    // Complete pairing
    bool completePairing();

    void onConnectionStateChange(bool connected);

    //handle incoming GFDI  messages
    void onDeviceInformationReceived(DeviceInformationMessage &message);
    void onConfigurationReceived();
    void onNotificationDataRequested(const NotificationControlMessage& msg);
    void onNotificationPerformAction(const NotificationControlMessage& msg);
    void onSynchronizationReceived(const SynchronizationMessage& msg);
    void onFilterStatusReceived(const FilterStatusMessage& msg);
    void onDownloadRequestStatus(quint8 status, quint8 downloadStatus, qint32 fileSize);
    void onFileTransferDataReceived(const FileTransferDataChunk& chunk);
    void onWeatherRequestReceived(const WeatherRequestMessage& msg);
    void onProtobufMessageReceived(const QByteArray& data);
    void onProtobufStatusMessageReceived(const QByteArray& data);
    void onFindPhoneRequest();
    void onFindPhoneCancel();
    void onMusicControl(quint8 command);

    // return data
    quint32 steps() {return mSteps;};
    quint32 stepsGoal() {return mStepsGoal;};
    quint32 heartRate() {return mHeartRate;};
    quint16 HRV() {return mHRV;};
    quint8 spo2() {return mSpo2;};
    struct deviceInfo deviceInfo() {return mDeviceInfo;};

    // Ephemeris-Age header of the watch's last request, for the debug screen.
    void noteEphemerisAge(bool constellations, qint64 age);
    QString watchEphemerisAges() const;
    quint8 batteryLevel() {return mBatteryLevel;};
    bool isConnected() {return mConnected;};
    bool handshakeComplete() {return !isFirstConnect;};

    // Weather for the endpoints the watch fetches through the HttpService
    // tunnel. GarminDevice owns the CurrentWeather, this only borrows it.
    void setWeatherCache(const CurrentWeather* weather) { mWeatherCache = weather; }
    const CurrentWeather* weatherCache() const { return mWeatherCache; }
    // A weather endpoint came in while we had no data: ask the device layer
    // for an update. The watch asks again a few seconds later, and by then a
    // fresh fetch has often arrived.
    void requestWeather() { emit weatherRequestReceived(); }
    // Set once this connection asked for weather through the HttpService tunnel.
    // Such a watch reads the JSON answers, not FIT weather records.
    void noteHttpWeatherRequest() { mHttpWeatherSeen = true; }
    bool httpWeatherSeen() const { return mHttpWeatherSeen; }

signals:
    void logDebug(const QString& msg);
    void logInfo(const QString& msg);
    void logWarn(const QString& msg);
    void logError(const QString& msg);
    void mlrConnected();
    void pairingComplete();
    void stepsChanged(quint32 &steps);
    void heartRateChanged(quint8 &hr);
    void informationChanged(Amazfish::Info infoKey, const QString& infoValue);
    void NotificationDataRequested(const NotificationControlMessage& msg);
    void NotificationPerformAction(const NotificationControlMessage& msg);
    // The watch asked for weather. Amazfish answers with the city the user
    // picked in the UI, not with the coordinates in the request, so the
    // request itself is not passed on.
    void weatherRequestReceived();
    // A downloaded file was parsed. fileStamp is the file time from the watch's
    // directory entry, used to remember what was saved already. The type and
    // subtype say which category the file came from.
    void fileParsed(quint8 dataType, quint8 subType, qint32 fileStamp, const QVector<GarminFitMessage>& messages);
    // The watch asked the paired phone to make a sound, or to stop.
    void findPhoneRequested();
    void findPhoneCancelled();
    void musicControlCommand(quint8 command);

    void gfdiMessageReceived(const QByteArray& gfdiMessage);

public slots:
    void characteristicRead(const QString &c, const QByteArray &value);
    void onCharacteristicChanged(const QString &characteristic, const QByteArray& data);

    void setSteps(quint32 val);
    void setStepsGoal(quint32);
    void setHeartRate(quint8 val);
    void setHRV(quint16 val);
    void setSpo2(quint8 val);
    void setBatteryLevel(quint8 val);

    // Register services
    void registerServices();
    void getBatteryLevel();

private:
    //  process_handle_management
    void processHandleManagement(const QByteArray& message);
    void processRegisterMlResp(const QByteArray& payload);
    void processCloseHandleResp(const QByteArray& payload);
    void processCloseAllResp();

    //handle non Mlr Messages
    void handleNonMlrMessage(const QByteArray& data);

    //handle non reliable GFDI Messages
    void handleIncomingGfdiMessage(const QByteArray& data);
    //  handle MLR decoded_message
    void handleDecodedMessage(const QByteArray& decodedWithHandle);

    // create messages
    QByteArray createCloseAllServicesMessage() const;
    QByteArray createRegisterServiceMessage(Service service, bool reliable) const;
    QByteArray createCloseServiceMessage(Service service, quint8 handle) const;

    // cleanup
    void cleanup();

    void saveHRVRecord();
    void saveSpo2Record();

    void resetWeatherTransfer();
    void onWeatherTransferTimeout();

    quint32 mSteps=0;
    quint32 mStepsGoal=10000;
    quint8 mHeartRate=0;
    quint8 mHRV=0;
    quint8 mSpo2=0;
    quint8 mBatteryLevel;

    struct deviceInfo mDeviceInfo;

    QSharedPointer<CommunicatorState> mState;
    QSharedPointer<ProtobufHandler> mProtobufHandler;
    QString m_Path;
    QObject *m_device = nullptr;
    bool isFirstConnect=true;
    bool mConnected=false;
    bool mServicesResolved = false;
    bool mIsMlProtocol = false;
    bool mIsReliable = false;
    QTimer* mBatteryTimer = nullptr;
    bool mBatteryRequestPending = false;

    // A weather exchange is driven by the watch: records follow the
    // definitions only after the watch has applied them.
    enum class WeatherTransferState {
        Idle,
        WaitingDefinitionAck,
        WaitingDataAck
    };
    WeatherTransferState mWeatherState = WeatherTransferState::Idle;
    QByteArray mWeatherDataPayload;
    QTimer* mWeatherTimeout = nullptr;

    // Borrowed: GarminDevice::mWeather, owned by DeviceInterface.
    const CurrentWeather* mWeatherCache = nullptr;
    bool mHttpWeatherSeen = false;

    // Last Synchronization (5037) the watch sent; decides what a download may ask for.
    quint8 mSynchronizationType = 0;
    quint64 mFileTypeBitmask = 0;

    // Classic GFDI file download. Files are buffered in RAM, so a size cap keeps the transfer
    // safe. deviceGarminSaveDownloads keeps a copy of the raw bytes for re-parsing.
    enum class FileTransferState {
        Idle,
        WaitingDirStatus,
        ReceivingDir,
        WaitingFileStatus,
        ReceivingFile
    };
    FileTransferState mFileTransferState = FileTransferState::Idle;
    QByteArray mFileBytes;
    qint32 mFileExpectedSize = 0;
    quint16 mFileRunningCrc = 0;
    QFile mFileOut;
    QString mFileTransferPath;
    QVector<DirectoryEntry> mDirectory;
    qint64 mEphemerisAge7days = -1;
    qint64 mEphemerisAgeConstellations = -1;
    // One queue per file category on the watch. A category is one directory
    // type and subtype, with its own config stamp for the last saved file.
    struct FileCategory {
        quint8 dataType;
        quint8 subType;
        const char* name; // used in logs and debug file names
        const char* stampKey;
        QVector<DirectoryEntry> pending;
    };
    QVector<FileCategory> mFileCategories;
    DirectoryEntry mRequestedEntry;
    int mRequestedCategory = -1;

    void openDebugFile(const QString& name);
    void logDirectoryEntries();
    const char* categoryName(int index) const;
    void clearPendingFiles();
    void startFileDownloads();
    void requestNextFile();
    QQueue<QPair<QByteArray, QString>> mSendQueue;
    bool  mSendInProgress = false;
    int mSendRetries = 0;
};

#endif //_COMMUNICATOR__H
