#include "epixpro.h"
#include "services/garmin/communicator_v2.h"
//#include "services/garmin/garminnotification.h"
#include "hrmservice.h"
#include "deviceinfoservice.h"
#include "amazfishconfig.h"



EpixProDevice::EpixProDevice(const QString &pairedName, QObject *parent) : GarminDevice(pairedName, parent)
{
    qDebug() << Q_FUNC_INFO << pairedName;
    connect(this, &QBLEDevice::propertiesChanged, this, &GarminDevice::onPropertiesChanged, Qt::UniqueConnection);
}

Amazfish::Features EpixProDevice::supportedFeatures() const
{
    Amazfish::Features features = Amazfish::Feature::FEATURE_NONE
        | Amazfish::Feature::FEATURE_ACTIVITY
        | Amazfish::Feature::FEATURE_HRM
        | Amazfish::Feature::FEATURE_STEPS
        | Amazfish::Feature::FEATURE_ALERT
        | Amazfish::Feature::FEATURE_WEATHER
        | Amazfish::Feature::FEATURE_SPO2
        | Amazfish::Feature::FEATURE_MUSIC_CONTROL
        | Amazfish::Feature::FEATURE_DEVICESETTINGS
        | Amazfish::Feature::FEATURE_AGPS;

    // Sailfish OS posts x-nemo remote actions, so the reply is replayed to
    // the posting app. On Ubuntu Touch the daemon sends SMS replies through
    // lomiri-telephony-service itself, for SMS notifications only.
#if defined(MER_EDITION_SAILFISH) || defined(UUITK_EDITION)
    features |= Amazfish::Feature::FEATURE_NOTIFICATIONREPLIES;
#endif
    return features;
}


Amazfish::DataTypes EpixProDevice::supportedDataTypes() const
{
    return Amazfish::DataType::TYPE_SPO2
            | Amazfish::DataType::TYPE_STRESS
            | Amazfish::DataType::TYPE_DAILY_CALORIES
            | Amazfish::DataType::TYPE_HRV
            | Amazfish::DataType::TYPE_HEART_RATE
            | Amazfish::DataType::TYPE_ACTIVITY
            | Amazfish::DataType::TYPE_PAI
            | Amazfish::DataType::TYPE_SLEEP
            ;

}

QString EpixProDevice::deviceType() const
{
    return "Garmin Epix Pro";
}

