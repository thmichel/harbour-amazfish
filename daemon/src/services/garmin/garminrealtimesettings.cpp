#include "garminrealtimesettings.h"
#include "protobuftools.h"
#include "protobuf/realtime_proto.h"

#include <QDir>
#include <QFile>
#include <QFileSystemWatcher>
#include <QTextStream>

//#define LOGGING_ENABLED

const quint32 SMART_REALTIME_SETTINGS = 42;
const char *LOCALE = "en_US";
const int MAX_SCREENS = 300;

const char *LOG_FILE = "/tmp/amazfish-rts.txt";


void log(const QString &line)
{
    QFile file(QString::fromLatin1(LOG_FILE));
    if (file.open(QIODevice::Append | QIODevice::Text)) {
        QTextStream out(&file);
        out.setCodec("UTF-8");
        out << line << "\n";
    }
}


QByteArray GarminRealtimeSettings::smart(const QByteArray &service)
{
    QByteArray s;
    addByteArray(s, SMART_REALTIME_SETTINGS, service);
    return s;
}


GarminRealtimeSettings::GarminRealtimeSettings(CommunicatorV2 *com)
    : QObject(com), mCommunicator(com)
{
}

// Read with GarminSettingsTool. deviceName is the Bluetooth name ("fenix 8 - 47mm"); the name in
// the device information is only "fenix". The sleep and theater modes are the 8th and 10th mode
// on both watches ((index << 16) | base), but the base differs, so the ids are kept per model.
GarminRealtimeSettings::FocusModes GarminRealtimeSettings::focusModes(const QString &deviceName)
{
    if (deviceName.startsWith(QLatin1String("fenix 8"), Qt::CaseInsensitive))
        return {527445, 658517};
    if (deviceName.startsWith(QLatin1String("Forerunner 170"), Qt::CaseInsensitive))
        return {527152, 658224};
    return {0, 0};
}

// InitRequest (service field 8): language 1, region 2.
void GarminRealtimeSettings::initRequest()
{
    QByteArray init;
    addByteArray(init, 1, QByteArray(LOCALE));
    addByteArray(init, 2, QByteArray("us"));
    QByteArray service;
    addByteArray(service, 8, init);
    mCommunicator->sendProtobufRequest(QStringLiteral("REALTIME SETTINGS INIT"), smart(service));
}

// ScreenDefinitionRequest (service field 1): screenId 1, unk2 2, locale 3.
QByteArray GarminRealtimeSettings::definitionRequest(quint32 screenId)
{
    QByteArray request;
    addVarint(request, 1, screenId);
    addVarint(request, 2, 0);
    addByteArray(request, 3, QByteArray(LOCALE));
    QByteArray service;
    addByteArray(service, 1, request);
    return smart(service);
}

// ScreenStateRequest (service field 3): screenId 1.
QByteArray GarminRealtimeSettings::stateRequest(quint32 screenId)
{
    QByteArray request;
    addVarint(request, 1, screenId);
    QByteArray service;
    addByteArray(service, 3, request);
    return smart(service);
}

// ChangeRequest (service field 5): screenId 1, entryId 2, switch 3 { value 1 }.
QByteArray GarminRealtimeSettings::switchChangeRequest(quint32 screenId, quint32 entryId, bool enabled)
{
    QByteArray request;
    addVarint(request, 1, screenId);
    addVarint(request, 2, entryId);
    QByteArray sw;
    addVarint(sw, 1, enabled ? 1 : 0);    addByteArray(request, 3, sw);
    QByteArray service;
    addByteArray(service, 5, request);
    return smart(service);
}

QByteArray GarminRealtimeSettings::optionChangeRequest(quint32 screenId, quint32 entryId, quint32 value)
{

    QByteArray request;
    addVarint(request, 1, screenId);
    addVarint(request, 2, entryId);
    QByteArray sw;
    addVarint(sw,1,value);
    addByteArray(request, 4, sw);
    QByteArray service;
    addByteArray(service, 5, request);
    return smart(service);
}

QByteArray GarminRealtimeSettings::heightChangeRequest(quint32 screenId, quint32 entryId, quint32 height, quint32 unit) {
    QByteArray request;
    addVarint(request, 1, screenId);
    addVarint(request, 2, entryId);
    QByteArray sw;
    addVarint(sw,1,height);
    addVarint(sw,2,unit);
    addByteArray(request, 15, sw);
    QByteArray service;
    addByteArray(service, 5, request);
    return smart(service);
}

 QByteArray GarminRealtimeSettings::intChangeRequest(quint32 screenId, quint32 entryId, quint32 option) {
    QByteArray request;
    addVarint(request, 1, screenId);
    addVarint(request, 2, entryId);
    QByteArray sw;
    addVarint(sw,1,option);
    addByteArray(request, 8, sw);
    QByteArray service;
    addByteArray(service, 5, request);
    return smart(service);
}

 QByteArray GarminRealtimeSettings::dateChangeRequest(quint32 screenId, quint32 entryId, QDate option) {
    QByteArray request;
    addVarint(request, 1, screenId);
    addVarint(request, 2, entryId);
    QByteArray dt;
    addVarint(dt,1,option.month());
    addVarint(dt,2,option.day());
    addVarint(dt,3,option.year());
    QByteArray sw;
    addByteArray(sw,1,dt);
    addByteArray(request, 12, sw);
    QByteArray service;
    addByteArray(service, 5, request);
    return smart(service);
}

GarminSettingsResult GarminRealtimeSettings::describe(const QByteArray &service)
{
    QList<GarminSettingsStateEntry> stateEntries;
    QList<GarminSettingsScreenEntry> screenEntries;
    QList<GarminSettingsMenuEntry> menuEntries;
    GarminSettingsResponse responseType = GarminSettingsResponse::SCREENREQUEST;

    for (const GarminSettingsField &f : GarminSettingsFieldList(service)) {
        if (f.num == 9) { // InitResponse
            qDebug() << Q_FUNC_INFO << QStringLiteral("Garmin: INIT %1 %2").arg(QString::fromUtf8(getByteArray(f.data, 1)), QString::fromUtf8(getByteArray(f.data, 2)));
            responseType = GarminSettingsResponse::INIT;
            if (mIsDiscovering)  requestScreen(ROOT_SCREEN);

        } else if (f.num == 2) {
            // ScreenDefinitionResponse: status 1, definition 2
            responseType = GarminSettingsResponse::SCREENREQUEST;
            const QByteArray def = getByteArray(f.data, 2);
            quint32 screenId = getInt(def, 1);
            QByteArray data = getByteArray(def,4);
            Label label = getLabel(data);
            qDebug() << Q_FUNC_INFO << QStringLiteral("Garmin: SCREEN %1 status %2 \"%3\" ").arg(getInt(def, 1)).arg(getInt(f.data, 1, 0)).arg(label.text);
#ifdef LOGGING_ENABLED
            log(QStringLiteral("SCREEN %1 status %2 \"%3\"[%4]").arg(getInt(def, 1)).arg(getInt(f.data, 1, 0)).arg(label.text).arg(label.id));
#endif
            for (const GarminSettingsField &e : GarminSettingsFieldList(def)) {
                if (e.num == 5) {
                    // ScreenEntry:
                    // id 1, rowType 2, title 3, target 9
                    // Action 10, SortOptions 12, TextOption 13 (not implemented yet)
                    const QByteArray target = getByteArray(e.data, 9);
                    const qint64 sub = getInt(target, 2);
                    data = getByteArray(e.data, 3);
                    label = getLabel(data);
#ifdef LOGGING_ENABLED
                    log( QStringLiteral("  entry %1 row %2 \"%3\" [%4] target type %5 sub %6 activity %7")
                         .arg(getInt(e.data, 1)).arg(getInt(e.data, 2)).arg(label.text).arg(label.id)
                         .arg(getInt(target, 1)).arg(sub).arg(getInt(target, 3)));
#endif
                    if (getInt(target,1) > 0)  // if target type < 0, nothing to do
                    {
                        GarminSettingsScreenEntry screen;
                        screen.screenId = screenId;
                        screen.id = getInt(e.data, 1);
                        screen.row = getInt(e.data, 2);
                        screen.label = label;
                        screen.target.type = getInt(target, 1);
                        screen.target.activity = getInt(target,3);
                        QByteArray opt = getByteArray(target,5);
                        screen.target.durationOptions.minSeconds = getInt(opt,1);
                        screen.target.durationOptions.maxSeconds = getInt(opt,2);
                        screen.target.durationOptions.stepSize = getInt(opt,3);
                        opt = getByteArray(target,7);
                        float f;
                        memcpy(&f,getByteArray(opt,1),sizeof (f));
                        screen.target.floatOptions.minValue = f;
                        memcpy(&f,getByteArray(opt,2),sizeof (f));
                        screen.target.floatOptions.maxValue = f;
                        memcpy(&f,getByteArray(opt,4),sizeof (f));
                        screen.target.floatOptions.stepSize = f;
                        opt = getByteArray(target,5);
                        screen.target.integerOptions.minValue = getInt(opt,1);
                        screen.target.integerOptions.maxValue = getInt(opt,2);
                        screen.target.integerOptions.stepSize = getInt(opt,3);
                        screen.sub = sub;
                        screenEntries.append(screen);
                    }
                } else if (e.num == 6) { // MenuEntry: label 3, target 5
                    // those are probably not needed, but added just incase
                    const QByteArray target = getByteArray(e.data, 5);
                    const qint64 sub = getInt(target, 2);
                    qDebug() << Q_FUNC_INFO <<  QStringLiteral("  menu \"%1\" target type %2 sub %3")
                            .arg(label.text).arg(getInt(target, 1)).arg(sub);
                    if (sub > 0){
                        GarminSettingsMenuEntry menu;
                        menu.screenId = screenId;
                        menu.sub = sub;
                        menu.targetType = getInt(target, 1);
                        data = getByteArray(e.data, 3);
                        menu.label = getLabel(data);
                        menuEntries.append(menu);
                   }
                }
            }
        } else if (f.num == 4) {
            // ScreenStateResponse, state is field 2
            // f.data is ScreenStateResponse
            QByteArray data;
            responseType = GarminSettingsResponse::STATE;
            // Field 2 contains ScreenState
            const QByteArray st = getByteArray(f.data, 2);
#ifdef LOGGING_ENABLED
            log(QStringLiteral("STATE %1").arg(getInt(st, 1)));
#endif
            for (const GarminSettingsField &e : GarminSettingsFieldList(st)) {
                //Field number 4 in ScreenState is an EntryState
                if (e.num != 4) // This is an EntryState, id =1 , state = 2, switch = 3, summary = 4
                    continue;
                //e.data holds the EntryState now
                GarminSettingsStateEntry state;
                state.id = getInt(e.data, 1);
                state.state = getInt(e.data, 2);
                QByteArray sw = getByteArray(e.data, 3);
                state.swtch = getSwitch(sw);
                QByteArray summary = getByteArray(e.data, 4);
                state.summary = getSummary(summary);
                stateEntries.append(state);
#ifdef LOGGING_ENABLED
                log(QStringLiteral(" Id %1 State %2 switch %3 label %4 summary label %5 Integer %6 List %7 Height %8")
                        .arg(state.id).arg(state.state)
                        .arg(state.swtch.enabled).arg(state.swtch.title.text)
                        .arg(state.summary.title.text)
                        .arg(state.summary.valueInteger.value)
                        .arg(state.summary.valueList.index)
                        .arg(state.summary.valueHeight.value));
#endif
            }
        } else if (f.num == 6) {
            qDebug() << Q_FUNC_INFO << QStringLiteral("Garmin: CHANGE RESPONSE %1").arg(QString::fromLatin1(f.data.toHex()));
            responseType = GarminSettingsResponse::CHANGE_RESPONSE;
        } else if (f.num == 7) {
            qDebug() << Q_FUNC_INFO <<  QStringLiteral("Garmin: CHANGE NOTIFICATION");
            responseType = GarminSettingsResponse::CHANGE_NOTIFICATION;
        } else {
            qDebug() << Q_FUNC_INFO << QStringLiteral("Garmin: FIELD %1 %2").arg(f.num).arg(QString::fromLatin1(f.data.toHex()));
        }
    }
    GarminSettingsResult result;
    result.menuEntries = menuEntries;
    result.screenEntries = screenEntries;
    result.stateEntries = stateEntries;
    result.response = responseType;
    if (mIsDiscovering) {
        // add all entries to the list
        mScreenEntries << screenEntries;
        mMenuEntries << menuEntries;
        mStateEntries << stateEntries;
        //loop through next screens
        for (GarminSettingsScreenEntry s : screenEntries)
        {
            if (!mRequested.contains(s.id) && mRequested.size() < MAX_SCREENS) {
                mRequested << s.id;
                mQueue << s.id;
            }
        }
        QTimer::singleShot(150, this, &GarminRealtimeSettings::requestNextScreen);
    }
    return result;
}



/*
void GarminRealtimeSettings::command()
{
    if (!mConnected)
        return;
    QFile file(QString::fromLatin1(COMMAND_FILE));
    if (!file.exists() || !file.open(QIODevice::ReadOnly))
        return;
    const QStringList words = QString::fromUtf8(file.readAll()).simplified().split(' ', QString::SkipEmptyParts);
    file.close();
    if (words.isEmpty() && !mCommandRetried) {
        // Created but not yet written (echo > komento): read once more shortly.
        mCommandRetried = true;
        QTimer::singleShot(200, this, &GarminSettingsTool::command);
        return;
    }
    mCommandRetried = false;
    file.remove();
    if (words.isEmpty())
        return;
    log(QStringLiteral("COMMAND %1").arg(words.join(' ')));
    if (words.at(0) == QLatin1String("crawl")) {
        mRequested.clear();
        mQueue.clear();
        requestScreens({ROOT_SCREEN});
    } else if (words.at(0) == QLatin1String("read") && words.size() >= 2) {
        sendScreen(words.at(1).toUInt());
    } else if (words.at(0) == QLatin1String("change") && words.size() >= 4) {
        mCommunicator->sendProtobufRequest(QStringLiteral("REALTIME SETTINGS CHANGE"),
                GarminRealtimeSettings::switchChangeRequest(words.at(1).toUInt(), words.at(2).toUInt(),
                                                            words.at(3) == QLatin1String("1")));
    } else {
        log(QStringLiteral("UNKNOWN COMMAND"));
    }
}
*/


void GarminRealtimeSettings::requestScreen(quint32 screen)
{
    qDebug() << Q_FUNC_INFO << "Garmin: Requesting settings screen " << screen;
    mCommunicator->sendProtobufRequest(QStringLiteral("REALTIME SETTINGS SCREEN"), definitionRequest(screen));
    mCommunicator->sendProtobufRequest(QStringLiteral("REALTIME SETTINGS STATE"), stateRequest(screen));
}

void GarminRealtimeSettings::requestNextScreen()
{
    if (mQueue.isEmpty())
    {
        //mIsDiscovering = false;
        return;
    }
    requestScreen(mQueue.takeFirst());
    //mCommunicator->sendProtobufRequest(QStringLiteral("REALTIME SETTINGS SCREEN"), definitionRequest(screen));
    //mCommunicator->sendProtobufRequest(QStringLiteral("REALTIME SETTINGS STATE"), stateRequest(screen));
}

void GarminRealtimeSettings::discoverScreens()
{
    if (mIsDiscovering)
    {
        //already in progress
        return;
    }
    mScreenEntries.clear();
    mMenuEntries.clear();
    mStateEntries.clear();
    mIsDiscovering = true;
    initRequest();
}

bool GarminRealtimeSettings::findSettingById(quint32& screenId, quint32& entryId, QString setting)
{
    for (GarminSettingsScreenEntry s: mScreenEntries)
        if (s.label.id == setting)
        {
            screenId = s.screenId;
            entryId = s.id;
            return true;
        }
    return false;
}

bool GarminRealtimeSettings::findSettingByLabel(quint32& screenId, quint32& entryId, QString label, QString screenLabel)
{
    for (GarminSettingsScreenEntry s: mScreenEntries)
    {
        if (s.label.text == label)
        {
            if (screenLabel.isEmpty())
            {
                //return first value found
                screenId = s.screenId;
                entryId = s.id;
                return true;
            }
            //check for screen label
            for (GarminSettingsScreenEntry m : mScreenEntries)
            {
                if (m.label.text == screenLabel)
                {
                    screenId = s.screenId;
                    entryId = s.id;
                    return true;
                }
            }
        }
    }
    return false;
}

