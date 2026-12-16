#include "realtime_proto.h"
#include "../protobuftools.h"

QList<GarminSettingsField> GarminSettingsFieldList(const QByteArray &message)
{
    QList<GarminSettingsField> list;
    int cursor = 0;
    while (cursor < message.size()) {
        GarminSettingsField f;
        int next;
        if (!parseField(message, cursor, f.num, f.type, f.data, next) || next <= cursor)
            break;
        list << f;
        cursor = next;
    }
    return list;
}

QByteArray getByteArray(const QByteArray &message, quint32 num)
{
    // returns  a byte array from message with field number num
    // Byte array can be another protobuf, string or anything else
    // only the first occurence is returned
    for (const GarminSettingsField &f : GarminSettingsFieldList(message)) {
        if (f.num == num)
            return f.data;
    }
    return QByteArray();
}

QList<QByteArray> getByteArrays(const QByteArray &message, quint32 num)
{
    // Like getByteArray, but return mutiple occurrences
    QList<QByteArray> bytes;
    for (const GarminSettingsField &f : GarminSettingsFieldList(message)) {
        if (f.num == num)
            bytes.append(f.data);
    }
    return bytes;
}
qint64 getInt(const QByteArray &message, quint32 num, qint64 fallback)
{
    // returns an integer from protobuf message with field number num
    for (const GarminSettingsField &f : GarminSettingsFieldList(message)) {
        if (f.num == num && f.type == 0) {
            quint64 v;
            int read;
            if (decodeVarint(f.data, v, read))
                return qint64(v);
        }
    }
    return fallback;
}


float getFloat(const QByteArray& message, quint32 num, float fallback)
{
    float f;
    QByteArray data = getByteArray(message,num);
    if (data.isEmpty() || data.size() < sizeof(f)) return fallback;
    memcpy(&f, data, sizeof(f));
    return f;
}

Date getDate(QByteArray& data) {
    Date d;
    d.month = getInt(data, 1);
    d.day = getInt(data, 2);
    d.year = getInt(data, 3);
    return d;
}

Label getLabel(QByteArray& data) {
    Label l;
    l.id = getByteArray(data, 1);
    l.text = getByteArray(data,2);
    return l;
}

Switch getSwitch(QByteArray& data) {
    Switch s;
    if (data.isEmpty()) {
        s.enabled = false;
        return s;
    }
    QByteArray tmp;
    s.enabled = getInt(data, 1, 0);
    tmp = getByteArray(data, 2);
    s.title = getLabel(tmp);
    return s;
}

ValueList getValueList(QByteArray& data) {
    ValueList v;
    v.index = getInt(data,1);
    return v;
}

ValueTimeOfDay getValueTimeOfDay(QByteArray& data) {
    ValueTimeOfDay v;
    v.seconds = getInt(data,1);
    QByteArray tmp = getByteArray(data,2);
    v.formatted = getLabel(tmp);
    v.timeFormat = getInt(data,3);
    return v;
}

ValueDuration getValueDuration(QByteArray& data) {
    ValueDuration v;
    v.seconds = getInt(data,1);
    QByteArray tmp = getByteArray(data,2);
    v.formatted = getLabel(tmp);
    tmp = getByteArray(data,3);
    v.title = getLabel(tmp);
    return v;
}

ValueFloat getValueFloat(QByteArray& data) {
    ValueFloat v;
    QByteArray tmp;
    v.value = getFloat(data,1);
    tmp = getByteArray(data, 2);
    v.formatted = getLabel(tmp);
    tmp = getByteArray(data, 3);
    v.title = getLabel(tmp);
    tmp = getByteArray(data, 4);
    v.uom = getLabel(tmp);
    return v;
}

ValueInteger getValueInteger(QByteArray& data) {
    ValueInteger v;
    QByteArray tmp;
    v.value = getInt(data,1);
    tmp = getByteArray(data, 2);
    v.formatted = getLabel(tmp);
    tmp = getByteArray(data, 3);
    v.title = getLabel(tmp);
    tmp = getByteArray(data, 4);
    v.unit = getLabel(tmp);
    return v;
}

ValueDate getValueDate(QByteArray& data) {
    ValueDate v;
    QByteArray tmp;
    tmp = getByteArray(data, 1);
    v.subtitle = getLabel(tmp);
    tmp = getByteArray(data, 2);
    v.currentDate = getDate(tmp);
    tmp = getByteArray(data, 3);
    v.minDate = getDate(tmp);
    tmp = getByteArray(data, 4);
    v.maxDate = getDate(tmp);
    return v;
}

ValueHeight getValueHeight(QByteArray& data) {
    ValueHeight v;
    QByteArray tmp;
    tmp = getByteArray(data, 1);
    v.subtitle = getLabel(tmp);
    v.value = getInt(data, 2);
    v.unit = getInt(data, 3);
    return v;
}

Summary getSummary(QByteArray& data) {
    Summary s;
    QByteArray tmp = getByteArray(data,1);
    s.title = getLabel(tmp);
    // Now find optional values
    tmp = getByteArray(data, 2);
    s.valueList = getValueList(tmp);
    tmp = getByteArray(data, 3);
    s.valueDuration = getValueDuration(tmp);
    tmp = getByteArray(data, 4);
    s.valueTimeOfDay = getValueTimeOfDay(tmp);
    tmp = getByteArray(data, 5);
    s.valueFloat = getValueFloat(tmp);
    tmp = getByteArray(data, 6);
    s.valueInteger = getValueInteger(tmp);
    tmp = getByteArray(data, 8);
    s.valueDate = getValueDate(tmp);
    tmp = getByteArray(data, 10);
    s.valueHeight = getValueHeight(tmp);
    return s;
}

MenuItem getMenuItem(QByteArray& data) {
    MenuItem m;
    m.type = getInt(data, 1);
    m.showOnBar = (bool)getInt(data, 2);
    QByteArray opt = getByteArray(data, 3);
    m.title = getLabel(opt);
    m.menuId = getInt(data, 4);
    m.destructiveAction = (bool) getInt(data, 6);
    m.itemPosition = getInt(data, 7);
    return m;
}

SelectionItem getSelectionItem(QByteArray& data) {
    SelectionItem s;
    s.id = getInt(data, 1);
    s.row = getInt(data, 2);
    QByteArray opt = getByteArray(data,3 );
    s.title = getLabel(opt);
    opt = getByteArray(data, 4);
    s.subtext = getLabel(opt);
    return s;
}

SelectionOptions getSelectionOptions(QByteArray& data) {
    SelectionOptions s;
    QList<QByteArray> items = getByteArrays(data, 1);
    for (QByteArray i : items) {
        s.row.append(getSelectionItem(i));
    }
    items = getByteArrays(data, 2);
    for (QByteArray i : items) {
        s.menuItem.append(getMenuItem(i));
    }
    s.exitOnTap = (bool)getInt(data, 3);
    QByteArray opt = getByteArray(data, 4);
    s.title = getLabel(opt);
    return s;
}

Target getTarget(QByteArray& data) {
    Target target;
    target.type = getInt(data, 1);
    target.subscreen = getInt(data,2);
    target.activity = getInt(data,3);
    QByteArray opt = getByteArray(data,4); //selectionOptions
    target.selectionOptions = getSelectionOptions(opt);
    QByteArray m = getByteArray(opt,2); //MenuItem
    opt = getByteArray(data,5);
    target.durationOptions.minSeconds = getInt(opt,1);
    target.durationOptions.maxSeconds = getInt(opt,2);
    target.durationOptions.stepSize = getInt(opt,3);
    opt = getByteArray(data,7);
    float f;
    QByteArray tmp = getByteArray(opt,1);
    if (tmp.size() >= (int)sizeof(float))
    {
        memcpy(&f,tmp,sizeof (f));
        target.floatOptions.minValue = f;
    }
    tmp = getByteArray(opt,2);
    if (tmp.size() >= (int)sizeof(float))
    {
        memcpy(&f,tmp,sizeof (f));
        target.floatOptions.maxValue = f;
    }
    tmp = getByteArray(opt,3);
    if (tmp.size() >= (int)sizeof(float))
    {
        memcpy(&f,tmp,sizeof (f));
        target.floatOptions.stepSize = f;
    }
    opt = getByteArray(data,8);
    target.integerOptions.minValue = getInt(opt,1);
    target.integerOptions.maxValue = getInt(opt,2);
    target.integerOptions.stepSize = getInt(opt,3);
    return target;
}
