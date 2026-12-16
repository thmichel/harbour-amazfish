#ifndef REALTIME_PROTO_H
#define REALTIME_PROTO_H

#include <QByteArray>
#include <QList>

struct GarminSettingsField {
    quint32 num;
    quint8 type;
    QByteArray data;
};

enum TargetType {
    TYPE_SUBSCREEN = 0,
    TYPE_LIST = 1,
    TYPE_DURATION = 2,
    TYPE_TIME_OF_DAY = 3,
    TYPE_FLOAT = 4,
    TYPE_INTEGER = 5,
    TYPE_ACTIVITY = 6,
    TYPE_HIDDEN = 7,
    TYPE_UNK_8 = 8,
    TYPE_SUBSCREEN_OPTIONS = 9,
    TYPE_DATE = 10,
    TYPE_UNK_11 = 11,
    TYPE_CONNECT_IQ_STORE = 12,
    TYPE_HEIGHT = 13,
    TYPE_UNK_14 = 14,
    SELECT_AND_CONFIRM = 15

};

enum TargetActivity {
    ACTIVITY_UNK_0 = 0,
    ACTIVITY_WIFI_SETUP = 1,
    ACTIVITY_GARMIN_PAY = 2,
    ACTIVITY_TEXT_RESPONSE = 7,
    ACTIVITY_MUSIC_PROVIDERS = 8,
    ACTIVITY_SAFETY_SETUP = 9,
    ACTIVITY_STRIDE_LENGTH = 10,
    ACTIVITY_GOAL_STEPS = 13,
    ACTIVITY_GOAL_FLOORS = 14,
    ACTIVITY_GOAL_MINUTES = 15,
    ACTIVITY_LIVE_TRACK = 16,
    ACTIVITY_SOLAR_INTENSITY = 17,
    ACTIVITY_LIVE_EVENT_SHARING = 28,
    ACTIVITY_ECG_SETUP = 29,
    ACTIVITY_ECG = 30,
    ACTIVITY_UNK_31 = 31,
    ACTIVITY_SET_PASSCODE = 32,
    ACTIVITY_CHANGE_PASSCODE = 33,
    ACTIVITY_UNK_34 = 34
};

enum RowType {
    ROW_NOTICE = 0,
    ROW_CATEGORY = 1,
    ROW_SPACE = 2,
    ROW_SWITCH = 3,
    ROW_SINGLE_LINE = 4,
    ROW_DOUBLE_LINE = 5,
    ROW_UNK_6 = 6,
    ROW_ACTION = 7,
    ROW_DEVICE = 8,
    ROW_FINISH_SETUP = 9,
    ROW_FIND_MY_DEVICE = 10,
    ROW_PREFERRED_ACTIVITY_TRACKER = 11,
    ROW_ALERT_VOLUME = 12,
    ROW_HELP_AND_INFO = 13,
    ROW_SORTABLE_AND_DELETABLE = 15,
    ROW_TEXT = 16,
    ROW_ICON = 17,
    ROW_SINGLE_ACTION = 18,
    ROW_EMPTY = 19,
    ROW_MULTI_SELECTION_ITEM = 21,
    ROW_AVAILABLE_ACCESSORIES = 24
};

struct DurationOptions {
    quint32 minSeconds = 0;
    quint32 maxSeconds = 0;
    quint32 stepSize = 0;
};

struct FloatOptions {
    float minValue = 0.0;
    float maxValue = 0.0;
    float stepSize = 0.0;
};

struct IntegerOptions {
    quint32 minValue = 0;
    quint32 maxValue = 0;
    quint32 stepSize = 0;
};

struct Label { //now FormattableString
    QString id; //1
    QString text; //2
    // Fields 3 and 4 are for formatting, not used yed
};

struct MenuItem {
    quint32 type; //1
    bool showOnBar; //2
    Label title; //3
    qint32 menuId;  //4
    //Target target; //5 circular option, to check
    bool destructiveAction; //6
    quint32 itemPosition; // 7
};

struct SelectionItem {
    quint32 id; //1
    quint32 row; //2
    Label title; //3
    Label subtext; //4
    //Target target; //5 - need to check on this as it leads to circular struct definition
    // Other ooptions not yet implemented
};

struct SelectionOptions {
    QList<SelectionItem> row; //1
    QList<MenuItem> menuItem; // 2
    bool exitOnTap; //3
    Label title;//4
};


struct Target {  // Now LinkOptions
    quint32 type; //1
    quint32 subscreen; //2
    quint32 activity; // 3 Now External Link Destination
    SelectionOptions selectionOptions; //4
    DurationOptions durationOptions; // 5 Now Timepicker
    FloatOptions floatOptions; //7
    IntegerOptions integerOptions;  //8
};

struct Switch {
    bool enabled = false;
    Label title;
};

struct Date {
  quint32 month = 1; // 1;
  quint32 day = 1; // 2;
  quint32 year = 1980; // 3;
};


struct ValueList {
  quint32 index = 0;  // 1;
};

struct ValueTimeOfDay {
  quint32 seconds = 0; // = 1;
  Label formatted; // 2;
  quint32 timeFormat = 1; // 3; // 0 12h, 1 24h
};

struct ValueDuration {
  quint32 seconds = 0; // 1;
  Label formatted; // 2;
  Label title; // 3;
};

struct ValueFloat {
  float value = 0.0; // 1;
  Label formatted; // 2;
  Label title; // 3;
  Label uom; // 4;
};

struct ValueInteger {
  quint32 value = 0; // 1;
  Label formatted; // 2;
  Label title; // 3;
  Label unit; // 4;
};

struct ValueDate {
  Label subtitle; // 1;
  Date currentDate; // 2;
  Date minDate; // 3;
  Date maxDate; //4;
};

struct ValueHeight {
  Label subtitle; // 1;
  quint32 value = 0; // 2;
  quint32 unit = 0; //3; // 0 cm
};

struct Summary {
    Label title; // 1;
    ValueList valueList; // 2;
    ValueDuration valueDuration; // 3;
    ValueTimeOfDay valueTimeOfDay; // 4;
    ValueFloat valueFloat; // 5;
    ValueInteger valueInteger; // 6;
    ValueDate valueDate; // 8;
    ValueHeight valueHeight; // 10;

};

QList<GarminSettingsField> GarminSettingsFieldList(const QByteArray &message);
QByteArray getByteArray(const QByteArray &message, quint32 num);
QList<QByteArray> getByteArrays(const QByteArray &message, quint32 num);
qint64 getInt(const QByteArray &message, quint32 num, qint64 fallback = -1);
float getFloat(const QByteArray& message, quint32 num, float fallback = -1);
Date getDate(QByteArray& data);
Label getLabel(QByteArray& data);
Switch getSwitch(QByteArray& data);
ValueList getValueList(QByteArray& data);
ValueTimeOfDay getValueTimeOfDay(QByteArray& data);
ValueDuration getValueDuration(QByteArray& data);
ValueFloat getValueFloat(QByteArray& data);
ValueInteger getValueInteger(QByteArray& data);
ValueDate getValueDate(QByteArray& data);
ValueHeight getValueHeight(QByteArray& data);
Summary getSummary(QByteArray& data);
MenuItem getMenuItem(QByteArray& data);
SelectionItem getSelectionItem(QByteArray& data);
SelectionOptions getSelectionOptions(QByteArray& data);
Target getTarget(QByteArray& data);

#endif // REALTIME_PROTO_H
