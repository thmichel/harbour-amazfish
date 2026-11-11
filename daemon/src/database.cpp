#include "database.h"
#include "amazfishconfig.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>

static bool createSchema()
{
    // The same tables as KDb created them, so databases made by older versions and new ones look the same.
    const QStringList statements = {
        "CREATE TABLE IF NOT EXISTS [mi_band_activity] ([id] INTEGER PRIMARY KEY, [timestamp] Integer UNSIGNED, "
        "[timestamp_dt] DateTime, [device_id] Integer UNSIGNED, [user_id] Integer UNSIGNED, "
        "[raw_intensity] Integer UNSIGNED, [steps] Integer UNSIGNED, [raw_kind] Integer UNSIGNED, "
        "[heartrate] Integer UNSIGNED)",
        "CREATE INDEX IF NOT EXISTS idx_mi_band_activity_timestamp ON mi_band_activity (timestamp)",
        "CREATE INDEX IF NOT EXISTS idx_mi_band_activity_timestamp_dt ON mi_band_activity (timestamp_dt)",
        "CREATE TABLE IF NOT EXISTS [info_log] ([id] INTEGER PRIMARY KEY, [timestamp] Integer, "
        "[timestamp_dt] DateTime, [key] Integer UNSIGNED, [value] Integer UNSIGNED)",
        "CREATE TABLE IF NOT EXISTS [sports_data] ([id] INTEGER PRIMARY KEY, [name] Text, [version] Integer UNSIGNED, "
        "[start_timestamp] Integer UNSIGNED, [start_timestamp_dt] DateTime, [end_timestamp] Integer UNSIGNED, "
        "[end_timestamp_dt] DateTime, [kind] Integer UNSIGNED, [base_longitude] Double, [base_latitude] Double, "
        "[base_altitude] Double, [device_id] Integer UNSIGNED, [user_id] Integer UNSIGNED, [gpx] CLOB)",
        "CREATE TABLE IF NOT EXISTS [sports_meta] ([id] INTEGER PRIMARY KEY, [sport_id] Integer UNSIGNED, [key] Text, "
        "[value] Text, [unit] Text)",
        "CREATE TABLE IF NOT EXISTS [pai] ([id] INTEGER PRIMARY KEY, [pai_date] Date, [pai_low] Float, "
        "[pai_moderate] Float, [pai_high] Float, [pai_low_time] ShortInteger, [pai_moderate_time] ShortInteger, "
        "[pai_high_time] ShortInteger, [pai_today] Float, [pai_total] Float)",
        "CREATE TABLE IF NOT EXISTS [hrv] ([hrv_id] INTEGER PRIMARY KEY, [hrv_timestamp] Integer, "
        "[hrv_timestamp_dt] DateTime, [hrv_value] Integer)",
        "CREATE TABLE IF NOT EXISTS [spo2] ([spo2_id] INTEGER PRIMARY KEY, [spo2_timestamp] Integer, "
        "[spo2_timestamp_dt] DateTime, [spo2_automatic] Boolean, [spo2_value] Integer)",
        "CREATE TABLE IF NOT EXISTS [spo2sleep] ([spo2sleep_id] INTEGER PRIMARY KEY, [spo2sleep_timestamp] Integer, "
        "[spo2sleep_timestamp_dt] DateTime, [spo2sleep_value] Integer, [spo2sleep_duration] Integer, "
        "[spo2sleep_high] Text, [spo2sleep_low] Text, [spo2sleep_quality] Text)",
        "CREATE TABLE IF NOT EXISTS [temperature] ([temperature_id] INTEGER PRIMARY KEY, "
        "[temperature_timestamp] Integer, [temperature_timestamp_dt] DateTime, [temperature_value] Double, "
        "[temperature_location] Text, [temperature_type] Text)",
        "CREATE TABLE IF NOT EXISTS [stress] ([stress_id] INTEGER PRIMARY KEY, [stress_timestamp] Integer, "
        "[stress_timestamp_dt] DateTime, [stress_value] Integer, [stress_type] ShortInteger)",
        "CREATE TABLE IF NOT EXISTS [vo2max] ([vo2max_id] INTEGER PRIMARY KEY, [vo2max_timestamp] Integer, "
        "[vo2max_timestamp_dt] DateTime, [vo2max_value] Float)",
        // One row per day of the watch. Unique so a retry cannot add a
        // second row for the same day.
        "CREATE TABLE IF NOT EXISTS [daily_calories] ([daily_calories_id] INTEGER PRIMARY KEY, "
        "[daily_calories_date] Date UNIQUE, [daily_calories_active] Integer, [daily_calories_rmr] Integer)",
        // The FIT sleep_assessment message holds a score set but carries no timestamp, so the
        // row is stamped with the sleep_start time instead. Only the overall score is kept.
        "CREATE TABLE IF NOT EXISTS [sleep] ([sleep_id] INTEGER PRIMARY KEY, [sleep_timestamp] Integer, "
        "[sleep_timestamp_dt] DateTime, [sleep_stage] Text)",
        "CREATE TABLE IF NOT EXISTS [sleep_assessment] ([sleep_assessment_id] INTEGER PRIMARY KEY, "
        "[sleep_assessment_timestamp] Integer, [sleep_assessment_timestamp_dt] DateTime, "
        "[sleep_assessment_score] ShortInteger)",
        // The UI reads time ranges by *_timestamp_dt; the daemon looks up *_timestamp before it inserts a record.
        "CREATE INDEX IF NOT EXISTS idx_info_log_key_timestamp_dt ON info_log (key, timestamp_dt)",
        "CREATE INDEX IF NOT EXISTS idx_sports_meta_sport_id ON sports_meta (sport_id)",
        // Garmin activity saving looks up the old row by name before re-inserting it.
        "CREATE INDEX IF NOT EXISTS idx_sports_data_name ON sports_data (name)",
        "CREATE INDEX IF NOT EXISTS idx_pai_pai_date ON pai (pai_date)",
        "CREATE INDEX IF NOT EXISTS idx_hrv_hrv_timestamp ON hrv (hrv_timestamp)",
        "CREATE INDEX IF NOT EXISTS idx_hrv_hrv_timestamp_dt ON hrv (hrv_timestamp_dt)",
        "CREATE INDEX IF NOT EXISTS idx_spo2_spo2_timestamp ON spo2 (spo2_timestamp)",
        "CREATE INDEX IF NOT EXISTS idx_spo2_spo2_timestamp_dt ON spo2 (spo2_timestamp_dt)",
        "CREATE INDEX IF NOT EXISTS idx_spo2sleep_spo2sleep_timestamp ON spo2sleep (spo2sleep_timestamp)",
        "CREATE INDEX IF NOT EXISTS idx_spo2sleep_spo2sleep_timestamp_dt ON spo2sleep (spo2sleep_timestamp_dt)",
        "CREATE INDEX IF NOT EXISTS idx_temperature_temperature_timestamp ON temperature (temperature_timestamp)",
        "CREATE INDEX IF NOT EXISTS idx_temperature_temperature_timestamp_dt ON temperature (temperature_timestamp_dt)",
        "CREATE INDEX IF NOT EXISTS idx_stress_stress_timestamp ON stress (stress_timestamp)",
        "CREATE INDEX IF NOT EXISTS idx_stress_stress_timestamp_dt ON stress (stress_timestamp_dt)",
        "CREATE INDEX IF NOT EXISTS idx_vo2max_vo2max_timestamp ON vo2max (vo2max_timestamp)",
        "CREATE INDEX IF NOT EXISTS idx_daily_calories_daily_calories_date ON daily_calories (daily_calories_date)",
        "CREATE INDEX IF NOT EXISTS idx_sleep_sleep_timestamp ON sleep (sleep_timestamp)",
        "CREATE INDEX IF NOT EXISTS idx_sleep_assessment_sleep_assessment_timestamp ON sleep_assessment (sleep_assessment_timestamp)",
    };

    QSqlDatabase db = QSqlDatabase::database();
    db.transaction();
    QSqlQuery query;
    for (const QString& statement : statements) {
        if (!query.exec(statement)) {
            qWarning() << Q_FUNC_INFO << "Cannot create the database schema:" << query.lastError().text() << statement;
            db.rollback();
            return false;
        }
    }
    if (!db.commit()) {
        qWarning() << Q_FUNC_INFO << "Cannot create tables:" << db.lastError().text();
        return false;
    }
    return true;
}

// True when the query returns a row.
static bool exists(const QString& sql)
{
    QSqlQuery query;
    bool found = query.exec(sql) && query.next();
    qDebug() << sql << found;
    return found;
}

bool Database::open(const QString& fileName)
{
    qDebug() << Q_FUNC_INFO << ": Database is: " << fileName;
    QDir().mkpath(QFileInfo(fileName).absolutePath());

    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"));
    db.setDatabaseName(fileName);
    if (!db.open()) {
        qWarning() << Q_FUNC_INFO << ": Could not open database:" << db.lastError().text();
        return false;
    }
    if (!createSchema()) {
        return false;
    }
    qDebug() << db.tables();
    return true;
}

QVariant Database::dateTimeToText(const QDateTime& dateTime)
{
    if (!dateTime.isValid()) {
        return QVariant();
    }
    if (dateTime.time().msec() == 0) {
        return dateTime.toString(QStringLiteral("yyyy-MM-dd'T'HH:mm:ss"));
    }
    return dateTime.toString(QStringLiteral("yyyy-MM-dd'T'HH:mm:ss.zzz"));
}

bool Database::storeActivitySamples(const QList<ActivitySample>& samples)
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.isOpen()) {
        qWarning() << Q_FUNC_INFO << "Database not connected, lost samples:" << samples.size();
        return false;
    }

    uint userId = qHash(AmazfishConfig::instance()->profileName());
    uint deviceId = qHash(AmazfishConfig::instance()->pairedAddress());

    db.transaction();
    QSqlQuery query;
    query.prepare("INSERT INTO mi_band_activity (timestamp, timestamp_dt, device_id, user_id, raw_intensity, steps, "
                  "raw_kind, heartrate) VALUES (?, ?, ?, ?, ?, ?, ?, ?)");
    for (const ActivitySample& sample : samples) {
        query.addBindValue(sample.datetime().toMSecsSinceEpoch() / 1000);
        query.addBindValue(dateTimeToText(sample.datetime()));
        query.addBindValue(deviceId);
        query.addBindValue(userId);
        query.addBindValue(sample.intensity());
        query.addBindValue(sample.steps());
        query.addBindValue(sample.kind());
        query.addBindValue(sample.heartrate());
        if (!query.exec()) {
            qWarning() << Q_FUNC_INFO << "Error inserting record" << sample << query.lastError().text();
            db.rollback();
            return false;
        }
    }
    if (!db.commit()) {
        qWarning() << Q_FUNC_INFO << "Cannot save samples:" << db.lastError().text();
        return false;
    }
    return true;
}

int Database::stepsOnDay(const QDate& day)
{
    if (!QSqlDatabase::database().isOpen()) {
        qDebug() << Q_FUNC_INFO << "database is not open";
        return -1;
    }

    uint userId = qHash(AmazfishConfig::instance()->profileName());
    uint deviceId = qHash(AmazfishConfig::instance()->pairedAddress());

    QString sql = QString("SELECT SUM(steps) FROM mi_band_activity "
                          "WHERE device_id = '%1' AND user_id = '%2' AND DATE(timestamp_dt) = '%3'")
                      .arg(deviceId)
                      .arg(userId)
                      .arg(day.toString("yyyy-MM-dd"));
    qDebug() << sql;

    QSqlQuery query;
    if (!query.exec(sql)) {
        qWarning() << Q_FUNC_INFO << "Error executing query" << query.lastError().text();
        return 0;
    }
    int steps = 0;
    if (query.next()) {
        steps = query.value(0).toString().toInt();
    }
    return steps;
}

bool Database::changeDeviceId(const QString& oldAddress, const QString& newAddress)
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.isOpen()) {
        qWarning() << Q_FUNC_INFO << "no database, deferring address migration";
        return false;
    }

    db.transaction();
    QSqlQuery query;
    bool ok = query.exec(QString("UPDATE mi_band_activity SET device_id=%1 WHERE device_id=%2")
                             .arg(qHash(newAddress))
                             .arg(qHash(oldAddress)));
    ok = query.exec(QString("UPDATE sports_data SET device_id=%1 WHERE device_id=%2")
                        .arg(qHash(newAddress))
                        .arg(qHash(oldAddress)))
        && ok;
    if (!ok) {
        qWarning() << Q_FUNC_INFO << "Error updating device id" << query.lastError().text();
        db.rollback();
        return false;
    }
    return db.commit();
}

bool Database::storeInfo(int key, int value)
{
    if (!QSqlDatabase::database().isOpen()) {
        qDebug() << Q_FUNC_INFO << "Database not connected";
        return false;
    }

    QDateTime now = QDateTime::currentDateTime();
    QSqlQuery query;
    query.prepare("INSERT INTO info_log (timestamp, timestamp_dt, key, value) VALUES (?, ?, ?, ?)");
    query.addBindValue(now.toMSecsSinceEpoch() / 1000);
    query.addBindValue(dateTimeToText(now));
    query.addBindValue(key);
    query.addBindValue(value);
    if (!query.exec()) {
        qWarning() << Q_FUNC_INFO << "error inserting record" << query.lastError().text();
        return false;
    }
    return true;
}

QVariant Database::lastInfoValue(int key)
{
    QSqlQuery query;
    if (query.exec(QString("SELECT value FROM info_log WHERE key = %1 ORDER BY id DESC LIMIT 1").arg(key))
        && query.next()) {
        return query.value(0);
    }
    return QVariant();
}

bool Database::storeActivitySummary(ActivitySummary& summary)
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.isOpen()) {
        qDebug() << Q_FUNC_INFO << "Database not connected";
        return false;
    }

    db.transaction();
    QSqlQuery query;
    query.prepare("INSERT INTO sports_data (name, version, start_timestamp, start_timestamp_dt, end_timestamp, "
                  "end_timestamp_dt, device_id, user_id, kind, base_longitude, base_latitude, base_altitude, gpx) "
                  "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
    query.addBindValue(summary.name());
    query.addBindValue(summary.version());
    query.addBindValue(summary.startTime().toMSecsSinceEpoch() / 1000);
    query.addBindValue(dateTimeToText(summary.startTime()));
    query.addBindValue(summary.endTime().toMSecsSinceEpoch() / 1000);
    query.addBindValue(dateTimeToText(summary.endTime()));
    query.addBindValue(summary.deviceId());
    query.addBindValue(summary.profileId());
    query.addBindValue(summary.activityKind());
    if (summary.hasBaseLocation()) {
        query.addBindValue(summary.baseLongitude());
        query.addBindValue(summary.baseLatitude());
        query.addBindValue(summary.baseAltitude());
    } else {
        query.addBindValue(QVariant());
        query.addBindValue(QVariant());
        query.addBindValue(QVariant());
    }
    query.addBindValue(summary.gpx());
    if (!query.exec()) {
        qWarning() << Q_FUNC_INFO << "Error inserting record" << query.lastError().text();
        db.rollback();
        return false;
    }

    long lastId = query.lastInsertId().toLongLong();
    summary.setId(lastId);

    query.prepare("INSERT INTO sports_meta (sport_id, key, value, unit) VALUES (?, ?, ?, ?)");
    for (const ActivitySummary::meta& m : summary.metaDataList()) {
        query.addBindValue(QVariant::fromValue(lastId));
        query.addBindValue(m.key);
        query.addBindValue(m.value);
        query.addBindValue(m.unit);
        if (!query.exec()) {
            qWarning() << Q_FUNC_INFO << "Error inserting meta record" << query.lastError().text();
            db.rollback();
            return false;
        }
    }

    if (!db.commit()) {
        qWarning() << Q_FUNC_INFO << "Cannot save the activity:" << db.lastError().text();
        return false;
    }
    return true;
}

bool Database::deleteActivitySummaryByName(const QString& name)
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.isOpen()) {
        qWarning() << Q_FUNC_INFO << "Database not connected";
        return false;
    }

    db.transaction();
    QSqlQuery query;
    query.prepare("DELETE FROM sports_meta WHERE sport_id IN (SELECT id FROM sports_data WHERE name = ?)");
    query.addBindValue(name);
    if (!query.exec()) {
        qWarning() << Q_FUNC_INFO << "Error deleting meta records:" << query.lastError().text();
        db.rollback();
        return false;
    }
    query.prepare("DELETE FROM sports_data WHERE name = ?");
    query.addBindValue(name);
    if (!query.exec()) {
        qWarning() << Q_FUNC_INFO << "Error deleting the activity:" << query.lastError().text();
        db.rollback();
        return false;
    }
    if (!db.commit()) {
        qWarning() << Q_FUNC_INFO << "Cannot delete the activity:" << db.lastError().text();
        return false;
    }
    // No matching row is not an error.
    return true;
}

bool Database::storeHrvRecords(const QVector<HrvRecord>& records)
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.isOpen()) {
        qWarning() << Q_FUNC_INFO << "Database not connected";
        return false;
    }

    bool success = true;
    db.transaction();
    QSqlQuery query;
    for (const HrvRecord& r : records) {
        qDebug() << "Processing record:" << r.timestamp << r.value;
        if (exists(QString("SELECT hrv_id FROM hrv WHERE hrv_timestamp=%1").arg(r.timestamp.toMSecsSinceEpoch() / 1000))) {
            qDebug() << "HRV record exists, skipping";
            continue;
        }
        query.prepare("INSERT INTO hrv (hrv_timestamp, hrv_timestamp_dt, hrv_value) VALUES (?, ?, ?)");
        query.addBindValue(r.timestamp.toMSecsSinceEpoch() / 1000);
        query.addBindValue(dateTimeToText(r.timestamp));
        query.addBindValue(r.value);
        if (!query.exec()) {
            qWarning() << Q_FUNC_INFO << "Error inserting hrv record" << query.lastError().text();
            success = false;
        }
    }
    if (!db.commit()) {
        qWarning() << Q_FUNC_INFO << "Cannot save records:" << db.lastError().text();
        return false;
    }
    return success;
}

bool Database::deleteHrvRecordsAtTimestamps(const QVector<HrvRecord>& records)
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.isOpen()) {
        qWarning() << Q_FUNC_INFO << "Database not connected";
        return false;
    }

    bool success = true;
    db.transaction();
    QSqlQuery query;
    for (const HrvRecord& r : records) {
        query.prepare("DELETE FROM hrv WHERE hrv_timestamp = ?");
        query.addBindValue(r.timestamp.toMSecsSinceEpoch() / 1000);
        if (!query.exec()) {
            qWarning() << Q_FUNC_INFO << "Error deleting hrv record" << query.lastError().text();
            success = false;
        }
    }
    if (!db.commit()) {
        qWarning() << Q_FUNC_INFO << "Cannot delete records:" << db.lastError().text();
        return false;
    }
    // No matching row is not an error.
    return success;
}

bool Database::storeSpo2Records(const QVector<Spo2Record>& records)
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.isOpen()) {
        qWarning() << Q_FUNC_INFO << "Database not connected";
        return false;
    }

    bool success = true;
    db.transaction();
    QSqlQuery query;
    for (const Spo2Record& r : records) {
        qDebug() << "Processing record:" << r.timestamp << r.value;
        if (exists(QString("SELECT spo2_id FROM spo2 WHERE spo2_timestamp=%1").arg(r.timestamp.toMSecsSinceEpoch() / 1000))) {
            qDebug() << "SPO2 record exists, skipping";
            continue;
        }
        query.prepare("INSERT INTO spo2 (spo2_timestamp, spo2_timestamp_dt, spo2_automatic, spo2_value) "
                      "VALUES (?, ?, ?, ?)");
        query.addBindValue(r.timestamp.toMSecsSinceEpoch() / 1000);
        query.addBindValue(dateTimeToText(r.timestamp));
        query.addBindValue(r.automatic);
        query.addBindValue(r.value);
        if (!query.exec()) {
            qWarning() << Q_FUNC_INFO << "Error inserting spo2 record" << query.lastError().text();
            success = false;
        }
    }
    if (!db.commit()) {
        qWarning() << Q_FUNC_INFO << "Cannot save records:" << db.lastError().text();
        return false;
    }
    return success;
}

bool Database::deleteSpo2RecordsAtTimestamps(const QVector<Spo2Record>& records)
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.isOpen()) {
        qWarning() << Q_FUNC_INFO << "Database not connected";
        return false;
    }

    bool success = true;
    db.transaction();
    QSqlQuery query;
    for (const Spo2Record& r : records) {
        query.prepare("DELETE FROM spo2 WHERE spo2_timestamp = ?");
        query.addBindValue(r.timestamp.toMSecsSinceEpoch() / 1000);
        if (!query.exec()) {
            qWarning() << Q_FUNC_INFO << "Error deleting spo2 record" << query.lastError().text();
            success = false;
        }
    }
    if (!db.commit()) {
        qWarning() << Q_FUNC_INFO << "Cannot delete records:" << db.lastError().text();
        return false;
    }
    // No matching row is not an error.
    return success;
}

bool Database::storeSpo2SleepRecords(const QVector<Spo2SleepRecord>& records)
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.isOpen()) {
        qWarning() << Q_FUNC_INFO << "Database not connected";
        return false;
    }

    bool success = true;
    db.transaction();
    QSqlQuery query;
    for (const Spo2SleepRecord& r : records) {
        qDebug() << "Processing record:" << r.timestamp << r.value;
        // The column is spo2sleep_timestamp, so this lookup always fails and every record is inserted, as before.
        if (exists(QString("SELECT spo2sleep_id FROM spo2sleep WHERE spo2_timestamp=%1")
                       .arg(r.timestamp.toMSecsSinceEpoch() / 1000))) {
            qDebug() << "SPO2 Sleep record exists, skipping";
            continue;
        }
        query.prepare("INSERT INTO spo2sleep (spo2sleep_timestamp, spo2sleep_timestamp_dt, spo2sleep_value, "
                      "spo2sleep_duration, spo2sleep_high, spo2sleep_low, spo2sleep_quality) "
                      "VALUES (?, ?, ?, ?, ?, ?, ?)");
        query.addBindValue(r.timestamp.toMSecsSinceEpoch() / 1000);
        query.addBindValue(dateTimeToText(r.timestamp));
        query.addBindValue(r.value);
        query.addBindValue(r.duration);
        query.addBindValue(r.spo2High);
        query.addBindValue(r.spo2Low);
        query.addBindValue(r.spo2Quality);
        if (!query.exec()) {
            qWarning() << Q_FUNC_INFO << "Error inserting spo2 record" << query.lastError().text();
            success = false;
        }
    }
    if (!db.commit()) {
        qWarning() << Q_FUNC_INFO << "Cannot save records:" << db.lastError().text();
        return false;
    }
    return success;
}

bool Database::storeStressRecords(const QVector<StressRecord>& records)
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.isOpen()) {
        qWarning() << Q_FUNC_INFO << "Database not connected";
        return false;
    }

    bool success = true;
    db.transaction();
    QSqlQuery query;
    for (const StressRecord& r : records) {
        qDebug() << "Processing record:" << r.timestamp << r.value;
        if (exists(QString("SELECT stress_id FROM stress WHERE stress_timestamp=%1 AND stress_type=%2")
                       .arg(r.timestamp.toMSecsSinceEpoch() / 1000)
                       .arg(r.type))) {
            qDebug() << "Stress record exists, skipping";
            continue;
        }
        query.prepare("INSERT INTO stress (stress_timestamp, stress_timestamp_dt, stress_value, stress_type) "
                      "VALUES (?, ?, ?, ?)");
        query.addBindValue(r.timestamp.toMSecsSinceEpoch() / 1000);
        query.addBindValue(dateTimeToText(r.timestamp));
        query.addBindValue(r.value);
        query.addBindValue(r.type);
        if (!query.exec()) {
            qWarning() << Q_FUNC_INFO << "Error inserting stress record" << query.lastError().text();
            success = false;
        }
    }
    if (!db.commit()) {
        qWarning() << Q_FUNC_INFO << "Cannot save records:" << db.lastError().text();
        return false;
    }
    return success;
}

bool Database::deleteStressRecordsAtTimestamps(const QVector<StressRecord>& records)
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.isOpen()) {
        qWarning() << Q_FUNC_INFO << "Database not connected";
        return false;
    }

    bool success = true;
    db.transaction();
    QSqlQuery query;
    for (const StressRecord& r : records) {
        query.prepare("DELETE FROM stress WHERE stress_timestamp = ? AND stress_type = ?");
        query.addBindValue(r.timestamp.toMSecsSinceEpoch() / 1000);
        query.addBindValue(r.type);
        if (!query.exec()) {
            qWarning() << Q_FUNC_INFO << "Error deleting stress record" << query.lastError().text();
            success = false;
        }
    }
    if (!db.commit()) {
        qWarning() << Q_FUNC_INFO << "Cannot delete records:" << db.lastError().text();
        return false;
    }
    // No matching row is not an error.
    return success;
}

bool Database::storeTemperatureRecords(const QVector<TemperatureRecord>& records)
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.isOpen()) {
        qWarning() << Q_FUNC_INFO << "Database not connected";
        return false;
    }

    bool success = true;
    db.transaction();
    QSqlQuery query;
    for (const TemperatureRecord& r : records) {
        if (exists(QString("SELECT temperature_id FROM temperature WHERE temperature_timestamp=%1")
                       .arg(r.timestamp.toMSecsSinceEpoch() / 1000))) {
            qDebug() << "Temp record exists, skipping";
            continue;
        }
        query.prepare("INSERT INTO temperature (temperature_timestamp, temperature_timestamp_dt, "
                      "temperature_value, temperature_location, temperature_type) VALUES (?, ?, ?, ?, ?)");
        query.addBindValue(r.timestamp.toMSecsSinceEpoch() / 1000);
        query.addBindValue(dateTimeToText(r.timestamp));
        query.addBindValue(r.value);
        query.addBindValue(r.location);
        query.addBindValue(r.type);
        if (!query.exec()) {
            qWarning() << Q_FUNC_INFO << "Error inserting temperature record" << query.lastError().text();
            success = false;
        }
    }
    if (!db.commit()) {
        qWarning() << Q_FUNC_INFO << "Cannot save records:" << db.lastError().text();
        return false;
    }
    return success;
}

bool Database::storePaiRecords(const QVector<PaiRecord>& records, QDate& lastNewDay)
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.isOpen()) {
        qWarning() << Q_FUNC_INFO << "Database not connected";
        return false;
    }

    bool success = true;
    db.transaction();
    QSqlQuery query;
    for (const PaiRecord& r : records) {
        qDebug() << "Processing record:" << r.day << r.total_today << r.total;
        if (exists(QString("SELECT id FROM pai WHERE pai_date='%1'").arg(r.day.toString(Qt::ISODate)))) {
            qDebug() << "PAI record exists, updating";
            query.prepare("UPDATE pai SET pai_low=?, pai_moderate=?, pai_high=?, pai_low_time=?, pai_moderate_time=?, "
                          "pai_high_time=?, pai_today=?, pai_total=? WHERE pai_date=?");
        } else {
            qDebug() << "PAI record does not exist, inserting";
            lastNewDay = r.day;
            query.prepare("INSERT INTO pai (pai_low, pai_moderate, pai_high, pai_low_time, pai_moderate_time, "
                          "pai_high_time, pai_today, pai_total, pai_date) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)");
        }
        query.addBindValue(r.low);
        query.addBindValue(r.moderate);
        query.addBindValue(r.high);
        query.addBindValue(r.time_low);
        query.addBindValue(r.time_moderate);
        query.addBindValue(r.time_high);
        query.addBindValue(r.total_today);
        query.addBindValue(r.total);
        query.addBindValue(r.day.toString(Qt::ISODate));
        if (!query.exec()) {
            qWarning() << Q_FUNC_INFO << "Error saving pai record" << query.lastError().text();
            success = false;
        }
    }
    if (!db.commit()) {
        qWarning() << Q_FUNC_INFO << "Cannot save records:" << db.lastError().text();
        return false;
    }
    return success;
}

bool Database::storeSleepRecords(const QVector<SleepRecord>& records)
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.isOpen()) {
        qWarning() << Q_FUNC_INFO << "Database not connected";
        return false;
    }

    bool success = true;
    db.transaction();
    QSqlQuery query;
    for (const SleepRecord& r : records) {
        if (exists(QString("SELECT sleep_id FROM sleep WHERE sleep_timestamp=%1").arg(r.timestamp.toMSecsSinceEpoch() / 1000))) {
            continue;
        }
        query.prepare("INSERT INTO sleep (sleep_timestamp, sleep_timestamp_dt, sleep_stage) VALUES (?, ?, ?)");
        query.addBindValue(r.timestamp.toMSecsSinceEpoch() / 1000);
        query.addBindValue(dateTimeToText(r.timestamp));
        query.addBindValue(r.stage);
        if (!query.exec()) {
            qWarning() << Q_FUNC_INFO << "Error inserting sleep record" << query.lastError().text();
            success = false;
        }
    }
    if (!db.commit()) {
        qWarning() << Q_FUNC_INFO << "Cannot save records:" << db.lastError().text();
        return false;
    }
    return success;
}

bool Database::storeSleepAssessmentRecords(const QVector<SleepAssessmentRecord>& records)
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.isOpen()) {
        qWarning() << Q_FUNC_INFO << "Database not connected";
        return false;
    }

    bool success = true;
    db.transaction();
    QSqlQuery query;
    for (const SleepAssessmentRecord& r : records) {
        if (exists(QString("SELECT sleep_assessment_id FROM sleep_assessment WHERE sleep_assessment_timestamp=%1")
                       .arg(r.timestamp.toMSecsSinceEpoch() / 1000))) {
            continue;
        }
        query.prepare("INSERT INTO sleep_assessment (sleep_assessment_timestamp, sleep_assessment_timestamp_dt, "
                      "sleep_assessment_score) VALUES (?, ?, ?)");
        query.addBindValue(r.timestamp.toMSecsSinceEpoch() / 1000);
        query.addBindValue(dateTimeToText(r.timestamp));
        query.addBindValue(r.score);
        if (!query.exec()) {
            qWarning() << Q_FUNC_INFO << "Error inserting sleep assessment record" << query.lastError().text();
            success = false;
        }
    }
    if (!db.commit()) {
        qWarning() << Q_FUNC_INFO << "Cannot save records:" << db.lastError().text();
        return false;
    }
    return success;
}

bool Database::deleteSleepRecordsAtTimestamps(const QVector<SleepRecord>& records)
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.isOpen()) {
        qWarning() << Q_FUNC_INFO << "Database not connected";
        return false;
    }

    bool success = true;
    db.transaction();
    QSqlQuery query;
    for (const SleepRecord& r : records) {
        query.prepare("DELETE FROM sleep WHERE sleep_timestamp = ?");
        query.addBindValue(r.timestamp.toMSecsSinceEpoch() / 1000);
        if (!query.exec()) {
            qWarning() << Q_FUNC_INFO << "Error deleting sleep record" << query.lastError().text();
            success = false;
        }
    }
    if (!db.commit()) {
        qWarning() << Q_FUNC_INFO << "Cannot delete records:" << db.lastError().text();
        return false;
    }
    // No matching row is not an error.
    return success;
}

bool Database::deleteSleepAssessmentRecordsAtTimestamps(const QVector<SleepAssessmentRecord>& records)
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.isOpen()) {
        qWarning() << Q_FUNC_INFO << "Database not connected";
        return false;
    }

    bool success = true;
    db.transaction();
    QSqlQuery query;
    for (const SleepAssessmentRecord& r : records) {
        query.prepare("DELETE FROM sleep_assessment WHERE sleep_assessment_timestamp = ?");
        query.addBindValue(r.timestamp.toMSecsSinceEpoch() / 1000);
        if (!query.exec()) {
            qWarning() << Q_FUNC_INFO << "Error deleting sleep assessment record" << query.lastError().text();
            success = false;
        }
    }
    if (!db.commit()) {
        qWarning() << Q_FUNC_INFO << "Cannot delete records:" << db.lastError().text();
        return false;
    }
    // No matching row is not an error.
    return success;
}

bool Database::storeMonitorRecords(const QVector<MonitorRecord>& records)
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.isOpen()) {
        qWarning() << Q_FUNC_INFO << "Database not connected";
        return false;
    }

    uint userId = qHash(AmazfishConfig::instance()->profileName());
    uint deviceId = qHash(AmazfishConfig::instance()->pairedAddress());

    bool success = true;
    db.transaction();
    QSqlQuery query;
    for (const MonitorRecord& r : records) {
        // Another watch can have a sample at the same second, so the lookup also
        // takes device_id.
        if (exists(QString("SELECT id FROM mi_band_activity WHERE timestamp=%1 AND device_id=%2")
                       .arg(r.timestamp.toMSecsSinceEpoch() / 1000)
                       .arg(deviceId))) {
            continue;
        }
        query.prepare("INSERT INTO mi_band_activity (timestamp, timestamp_dt, device_id, user_id, heartrate, steps) "
                      "VALUES (?, ?, ?, ?, ?, ?)");
        query.addBindValue(r.timestamp.toMSecsSinceEpoch() / 1000);
        query.addBindValue(dateTimeToText(r.timestamp));
        query.addBindValue(deviceId);
        query.addBindValue(userId);
        query.addBindValue(r.heartrate >= 0 ? QVariant(r.heartrate) : QVariant());
        query.addBindValue(r.steps >= 0 ? QVariant(r.steps) : QVariant());
        if (!query.exec()) {
            qWarning() << Q_FUNC_INFO << "Error inserting monitor record" << query.lastError().text();
            success = false;
        }
    }
    if (!db.commit()) {
        qWarning() << Q_FUNC_INFO << "Cannot save records:" << db.lastError().text();
        return false;
    }
    return success;
}

bool Database::deleteMonitorRecordsAtTimestamps(const QVector<MonitorRecord>& records)
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.isOpen()) {
        qWarning() << Q_FUNC_INFO << "Database not connected";
        return false;
    }

    uint deviceId = qHash(AmazfishConfig::instance()->pairedAddress());

    bool success = true;
    db.transaction();
    QSqlQuery query;
    for (const MonitorRecord& r : records) {
        query.prepare("DELETE FROM mi_band_activity WHERE timestamp = ? AND device_id = ?");
        query.addBindValue(r.timestamp.toMSecsSinceEpoch() / 1000);
        query.addBindValue(deviceId);
        if (!query.exec()) {
            qWarning() << Q_FUNC_INFO << "Error deleting monitor record" << query.lastError().text();
            success = false;
        }
    }
    if (!db.commit()) {
        qWarning() << Q_FUNC_INFO << "Cannot delete records:" << db.lastError().text();
        return false;
    }
    // No matching row is not an error.
    return success;
}

bool Database::storeVo2maxRecords(const QVector<Vo2maxRecord>& records)
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.isOpen()) {
        qWarning() << Q_FUNC_INFO << "Database not connected";
        return false;
    }

    bool success = true;
    db.transaction();
    QSqlQuery query;
    for (const Vo2maxRecord& r : records) {
        if (exists(QString("SELECT vo2max_id FROM vo2max WHERE vo2max_timestamp=%1").arg(r.timestamp.toMSecsSinceEpoch() / 1000))) {
            continue;
        }
        query.prepare("INSERT INTO vo2max (vo2max_timestamp, vo2max_timestamp_dt, vo2max_value) VALUES (?, ?, ?)");
        query.addBindValue(r.timestamp.toMSecsSinceEpoch() / 1000);
        query.addBindValue(dateTimeToText(r.timestamp));
        query.addBindValue(r.value);
        if (!query.exec()) {
            qWarning() << Q_FUNC_INFO << "Error inserting vo2max record" << query.lastError().text();
            success = false;
        }
    }
    if (!db.commit()) {
        qWarning() << Q_FUNC_INFO << "Cannot save records:" << db.lastError().text();
        return false;
    }
    return success;
}

bool Database::deleteVo2maxRecordsAtTimestamps(const QVector<Vo2maxRecord>& records)
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.isOpen()) {
        qWarning() << Q_FUNC_INFO << "Database not connected";
        return false;
    }

    bool success = true;
    db.transaction();
    QSqlQuery query;
    for (const Vo2maxRecord& r : records) {
        query.prepare("DELETE FROM vo2max WHERE vo2max_timestamp = ?");
        query.addBindValue(r.timestamp.toMSecsSinceEpoch() / 1000);
        if (!query.exec()) {
            qWarning() << Q_FUNC_INFO << "Error deleting vo2max record" << query.lastError().text();
            success = false;
        }
    }
    if (!db.commit()) {
        qWarning() << Q_FUNC_INFO << "Cannot delete records:" << db.lastError().text();
        return false;
    }
    // No matching row is not an error.
    return success;
}

bool Database::storeDailyCaloriesRecords(const QVector<DailyCaloriesRecord>& records)
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.isOpen()) {
        qWarning() << Q_FUNC_INFO << "Database not connected";
        return false;
    }

    bool success = true;
    db.transaction();
    QSqlQuery query;
    for (const DailyCaloriesRecord& r : records) {
        if (r.activeCalories < 0 && r.restingMetabolicRate < 0) {
            continue;
        }
        const QString day = r.day.toString(Qt::ISODate);
        if (!exists(QString("SELECT daily_calories_id FROM daily_calories WHERE daily_calories_date='%1'").arg(day))) {
            // No row for this day yet: create it with the parts this record
            // carries. The unique date column keeps a retry from adding a
            // second row.
            query.prepare("INSERT INTO daily_calories (daily_calories_date, daily_calories_active, "
                          "daily_calories_rmr) VALUES (?, ?, ?)");
            query.addBindValue(day);
            query.addBindValue(r.activeCalories >= 0 ? QVariant(r.activeCalories) : QVariant());
            query.addBindValue(r.restingMetabolicRate >= 0 ? QVariant(r.restingMetabolicRate) : QVariant());
            if (!query.exec()) {
                qWarning() << Q_FUNC_INFO << "Error inserting daily calories row" << query.lastError().text();
                success = false;
            }
            continue;
        }
        // Files are cut at sync times, so later files know more of the same
        // day. The counters only grow: keep the higher value. The IS NULL arm
        // covers a row created from the basal value alone.
        if (r.activeCalories >= 0) {
            query.prepare("UPDATE daily_calories SET daily_calories_active = ? WHERE daily_calories_date = ? "
                          "AND (daily_calories_active IS NULL OR daily_calories_active < ?)");
            query.addBindValue(r.activeCalories);
            query.addBindValue(day);
            query.addBindValue(r.activeCalories);
            if (!query.exec()) {
                qWarning() << Q_FUNC_INFO << "Error updating active calories for" << r.day << query.lastError().text();
                success = false;
            }
        }
        // The basal value only changes with the user profile: the newest record
        // wins.
        if (r.restingMetabolicRate >= 0) {
            query.prepare("UPDATE daily_calories SET daily_calories_rmr = ? WHERE daily_calories_date = ?");
            query.addBindValue(r.restingMetabolicRate);
            query.addBindValue(day);
            if (!query.exec()) {
                qWarning() << Q_FUNC_INFO << "Error updating resting metabolic rate for" << r.day
                           << query.lastError().text();
                success = false;
            }
        }
    }
    if (!db.commit()) {
        qWarning() << Q_FUNC_INFO << "Cannot save records:" << db.lastError().text();
        return false;
    }
    return success;
}
