#ifndef GARMINREALTIMESETTINGS_H
#define GARMINREALTIMESETTINGS_H

#include "communicator_v2.h"
#include "protobuf/realtime_proto.h"

#include <QByteArray>
#include <QString>
#include <QList>
#include <QTimer>

const quint32 ROOT_SCREEN = 36352;

enum GarminSettingsResponse {
    INIT = 9,
    CHANGE_RESPONSE = 6,
    CHANGE_NOTIFICATION = 7,
    SCREENREQUEST = 2,
    STATE = 4
};

struct GarminSettingsScreenEntry
{
    quint32 screenId;
    quint32 id;
    quint32 row;
    Label label;
    Target target;
    qint32 sub;
    qint32 activity;

};

struct GarminSettingsStateEntry
{
    quint32 id;
    qint32 state;
    Switch swtch;
    Summary summary;
};

struct GarminSettingsMenuEntry {
    quint32 screenId;
    qint32 targetType;
    qint32 sub;
    Label label;
};

struct GarminSettingsResult {
    quint32 id;
    QList<GarminSettingsScreenEntry> screenEntries;
    QList<GarminSettingsMenuEntry> menuEntries;
    QList<GarminSettingsStateEntry> stateEntries;
    GarminSettingsResponse response;
};

class GarminRealtimeSettings : public QObject
{
    Q_OBJECT
public:
    GarminRealtimeSettings(CommunicatorV2 *com);
    // Focus mode screens of the menu (Settings -> Focus modes); entry 0 is the on/off switch of
    // the mode. The ids differ between models; 0 = not known for this watch.
    struct FocusModes {
        quint32 sleep;
        quint32 theater;
    };

    static QByteArray smart(const QByteArray &service);

    static FocusModes focusModes(const QString &deviceName);

    void initRequest();
    QByteArray definitionRequest(quint32 screenId);
    QByteArray stateRequest(quint32 screenId);
    static QByteArray switchChangeRequest(quint32 screenId, quint32 entryId, bool enabled);
    static QByteArray optionChangeRequest(quint32 screenId, quint32 entryId, quint32 option);
    static QByteArray heightChangeRequest(quint32 screenId, quint32 entryId, quint32 height, quint32 unit = 0);
    static QByteArray intChangeRequest(quint32 screenId, quint32 entryId, quint32 option);
    static QByteArray dateChangeRequest(quint32 screenId, quint32 entryId, QDate date);
    GarminSettingsResult describe(const QByteArray &service);
    void requestScreen(quint32 screen);
    void requestState(quint32 state);
    void requestNextScreen();
    void discoverScreens();
    bool findSettingById(quint32& screenId, quint32& entryId, QString setting);
    bool findSettingByLabel(quint32& screenId, quint32& entryId, QString label, QString screenLabel = "");
    QList<QString> getOptions(quint32 screenId, quint32 entryId);

signals:
    void screenReceived(const GarminSettingsResult& r);
    void stateReceived(const GarminSettingsResult& r);
    void errorReceived(const QString r);

private:
    QList<quint32> mQueue;
    QList<quint32> mRequested;
    QList<GarminSettingsScreenEntry> mScreenEntries;
    QList<GarminSettingsMenuEntry> mMenuEntries;
    QList<GarminSettingsStateEntry> mStateEntries;
    bool mConnected = false;
    bool mCommandRetried = false;
    bool mIsDiscovering  = false;
    bool mStateReceived;
    bool mScreenReceived;
    CommunicatorV2*  mCommunicator;
    };

#endif
