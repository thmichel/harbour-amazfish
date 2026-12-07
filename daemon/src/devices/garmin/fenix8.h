#ifndef FENIX8_DEVICE__H
#define FENIX8_DEVICE__H

#include <QObject>
#include "garmindevice.h"



class Fenix8Device : public GarminDevice

{
    Q_OBJECT
public:
    explicit Fenix8Device (const QString &pairedName, QObject *parent = 0);

    Amazfish::Features supportedFeatures() const override;
    Amazfish::DataTypes supportedDataTypes() const override;
    QString deviceType() const override;

};

#endif // FENIX8_DEVICE__H
