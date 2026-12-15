
#ifndef SENSOR_H
#define SENSOR_H

#include <Arduino.h>

class Sensor {
protected:
    uint8_t pinPrincipal;
    bool disponible;

public:
    explicit Sensor(uint8_t pin);
    virtual ~Sensor() = default;

    virtual void iniciar() = 0;
    virtual void actualizar() = 0;
    virtual float getValor() const = 0;

    bool estaDisponible() const;
};

#endif
