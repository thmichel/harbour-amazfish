#include "garminrealtimesettings.h"
#include "protobuftools.h"


namespace {
const quint32 SMART_REALTIME_SETTINGS = 42;
const char *LOCALE = "en_US";
const int MAX_SCREENS = 150;
const quint32 ROOT_SCREEN = 36352;

struct Field {
    quint32 num;
    quint8 type;
    QByteArray data;
};

QList<Field> fields(const QByteArray &message)
{
    QList<Field> list;
    int cursor = 0;
    while (cursor < message.size()) {
        Field f;
        int next;
        if (!parseField(message, cursor, f.num, f.type, f.data, next) || next <= cursor)
            break;
        list << f;
        cursor = next;
    }
    return list;
}

QByteArray first(const QByteArray &message, quint32 num)
{
    for (const Field &f : fields(message)) {
        if (f.num == num)
            return f.data;
    }
    return QByteArray();
}

qint64 number(const QByteArray &message, quint32 num, qint64 fallback = -1)
{
    for (const Field &f : fields(message)) {
        if (f.num == num && f.type == 0) {
            quint64 v;
            int read;
            if (decodeVarint(f.data, v, read))
                return qint64(v);
        }
    }
    return fallback;
}

// Label: id 1, text 2
QString label(const QByteArray &l)
{
    const QString text = QString::fromUtf8(first(l, 2));
    const QString id = QString::fromUtf8(first(l, 1));
    return id.isEmpty() ? text : text + " [" + id + "]";
}

QByteArray smart(const QByteArray &service)
{
    QByteArray s;
    addByteArray(s, SMART_REALTIME_SETTINGS, service);
    return s;
}
}

GarminRealtimeSettings::GarminRealtimeSettings(CommunicatorV2 *com)
    : QObject(com), mCommunicator(com), mTimer(new QTimer(this))
{
    // One screen at a time: the watch drops requests sent at once.
    mTimer->setSingleShot(true);
    connect(mTimer, &QTimer::timeout, this, [this]() {
        qDebug() << Q_FUNC_INFO << QStringLiteral("Gaermin: Timeout reading realtime settings");
        sendNextScreen();
    });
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
QByteArray GarminRealtimeSettings::initRequest()
{
    QByteArray init;
    addByteArray(init, 1, QByteArray(LOCALE));
    addByteArray(init, 2, QByteArray("us"));
    QByteArray service;
    addByteArray(service, 8, init);
    return smart(service);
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
    QByteArray sw;
    addVarint(sw, 1, enabled ? 1 : 0);
    QByteArray request;
    addVarint(request, 1, screenId);
    addVarint(request, 2, entryId);
    addByteArray(request, 3, sw);
    QByteArray service;
    addByteArray(service, 5, request);
    return smart(service);
}


QList<quint32> GarminRealtimeSettings::describe(const QByteArray &service)
{
    QList<quint32> subscreens;
    for (const Field &f : fields(service)) {
        if (f.num == 9) { // InitResponse
            qDebug() << Q_FUNC_INFO << QStringLiteral("Garmin: INIT %1 %2").arg(QString::fromUtf8(first(f.data, 1)), QString::fromUtf8(first(f.data, 2)));
        } else if (f.num == 2) { // ScreenDefinitionResponse: status 1, definition 2
            const QByteArray def = first(f.data, 2);
            qDebug() << Q_FUNC_INFO << QStringLiteral("Garmin: SCREEN %1 status %2 \"%3\"").arg(number(def, 1)).arg(number(f.data, 1, 0)).arg(label(first(def, 4)));
            for (const Field &e : fields(def)) {
                if (e.num == 5) { // ScreenEntry: id 1, rowType 2, title 3, target 9
                    const QByteArray target = first(e.data, 9);
                    const qint64 sub = number(target, 2);
                    qDebug() << Q_FUNC_INFO <<  QStringLiteral("  entry %1 row %2 \"%3\" target type %4 sub %5 activity %6")
                            .arg(number(e.data, 1)).arg(number(e.data, 2)).arg(label(first(e.data, 3)))
                            .arg(number(target, 1)).arg(sub).arg(number(target, 3));
                    if (sub > 0)
                        subscreens << quint32(sub);
                } else if (e.num == 6) { // MenuEntry: label 3, target 5
                    const QByteArray target = first(e.data, 5);
                    const qint64 sub = number(target, 2);
                    qDebug() << Q_FUNC_INFO <<  QStringLiteral("  menu \"%1\" target type %2 sub %3")
                            .arg(label(first(e.data, 3))).arg(number(target, 1)).arg(sub);
                    if (sub > 0)
                        subscreens << quint32(sub);
                }
            }
        } else if (f.num == 4) { // ScreenStateResponse: state 2
            const QByteArray state = first(f.data, 2);
            qDebug() << Q_FUNC_INFO << QStringLiteral("Garmin: STATE %1").arg(number(state, 1));
            for (const Field &e : fields(state)) {
                if (e.num != 4) // EntryState: id 1, state 2, switch 3, summary 4
                    continue;
                const QByteArray sw = first(e.data, 3);
                const QByteArray summary = first(e.data, 4);
                QString value;
                for (const Field &v : fields(summary)) {
                    if (v.num >= 2) {
                        const QString formatted = label(first(v.data, 2));
                        value = formatted.isEmpty() ? QStringLiteral("(%1)").arg(number(v.data, 1)) : formatted;
                    }
                }
                qDebug() << Q_FUNC_INFO <<  QStringLiteral("Garmin: State %1 value %2 switch %3 \"%4\" summary \"%5\" = %6")
                        .arg(number(e.data, 1)).arg(number(e.data, 2))
                        .arg(sw.isEmpty() ? -1 : number(sw, 1, 0)).arg(label(first(sw, 2)))
                        .arg(label(first(summary, 1))).arg(value);
            }
        } else if (f.num == 6) {
            qDebug() << Q_FUNC_INFO << QStringLiteral("Garmin: CHANGE RESPONSE %1").arg(QString::fromLatin1(f.data.toHex()));
        } else if (f.num == 7) {
            qDebug() << Q_FUNC_INFO <<  QStringLiteral("Garmin: CHANGE NOTIFICATION");
        } else {
            qDebug() << Q_FUNC_INFO << QStringLiteral("Garmin: FIELD %1 %2").arg(f.num).arg(QString::fromLatin1(f.data.toHex()));
        }
    }
    return subscreens;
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
void GarminRealtimeSettings::requestScreens(const QList<quint32> &screens)
{
    for (quint32 screen : screens) {
        if (mRequested.contains(screen) || mRequested.size() >= MAX_SCREENS)
            continue;
        mRequested << screen;
        mQueue << screen;
    }
    if (!mTimer->isActive())
        sendNextScreen();
}

void GarminRealtimeSettings::sendNextScreen()
{
    if (mQueue.isEmpty()) {
        if (!mRequested.isEmpty())
            qDebug() << Q_FUNC_INFO << QStringLiteral("DONE %1 screens").arg(mRequested.size());
        return;
    }
    sendScreen(mQueue.takeFirst());
    mTimer->start(8000);
}

void GarminRealtimeSettings::sendScreen(quint32 screen)
{
    mCommunicator->sendProtobufRequest(QStringLiteral("REALTIME SETTINGS SCREEN"), GarminRealtimeSettings::definitionRequest(screen));
    mCommunicator->sendProtobufRequest(QStringLiteral("REALTIME SETTINGS STATE"), GarminRealtimeSettings::stateRequest(screen));
}

void GarminRealtimeSettings::received(const QByteArray &service)
{
    const QList<quint32> subscreens = describe(service);
    if (!mTimer->isActive())
        return; // not crawling
    for (quint32 screen : subscreens) {
        if (!mRequested.contains(screen) && mRequested.size() < MAX_SCREENS) {
            mRequested << screen;
            mQueue << screen;
        }
    }
    // The definition carries the subscreens: then the next screen (the state may come before it).
    for (const Field &f : fields(service)) {
        if (f.num == 2) {
            mTimer->stop();
            QTimer::singleShot(300, this, &GarminRealtimeSettings::sendNextScreen);
            break;
        }
    }
}
