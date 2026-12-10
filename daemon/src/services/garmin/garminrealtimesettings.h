#ifndef GARMINREALTIMESETTINGS_H
#define GARMINREALTIMESETTINGS_H

#include "communicator_v2.h"

#include <QByteArray>
#include <QString>
#include <QList>
#include <QTimer>

// Smart.realtime_settings_service (field 42; Gadgetbridge's gdi_realtime_settings.proto): the
// phone can read and change the watch's settings menu. Amazfish itself only turns focus modes on
// and off; GarminSettingsTool reads the menu.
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
    static FocusModes focusModes(const QString &deviceName);

    static QByteArray initRequest();
    static QByteArray definitionRequest(quint32 screenId);
    static QByteArray stateRequest(quint32 screenId);
    static QByteArray switchChangeRequest(quint32 screenId, quint32 entryId, bool enabled);
    void requestScreens(const QList<quint32> &screens);
    void sendNextScreen();
    void received(const QByteArray &service);
    void sendScreen(quint32 screen);
    QList<quint32> describe(const QByteArray &service);
private:
    QList<quint32> mRequested;
    QList<quint32> mQueue;
    QTimer *mTimer;
    bool mConnected = false;
    bool mCommandRetried = false;
    CommunicatorV2*  mCommunicator;
};

#endif
