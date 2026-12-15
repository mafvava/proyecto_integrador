
#ifndef SENSOR_DHT22_H
#define SENSOR_DHT22_H

#include <DHT.h>
#include "Sensor.h"

class SensorDHT22 : public Sensor {
private:
    DHT sensor;

    float temperaturaC;
    float humedad;

    uint32_t intervaloLecturaMs;
    uint32_t ultimaLecturaMs;

    bool lecturaValida;

public:
    explicit SensorDHT22(
        uint8_t pin,
        uint8_t tipo = DHT22,
        uint32_t intervaloMs = 2500
    );

    void iniciar() override;
    void actualizar() override;
    float getValor() const override;

    float getTemperatura() const;
    float getHumedad() const;
    bool lecturaCorrecta() const;
};

#endif
