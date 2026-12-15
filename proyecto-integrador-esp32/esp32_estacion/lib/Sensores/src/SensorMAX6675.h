
#ifndef SENSOR_MAX6675_H
#define SENSOR_MAX6675_H

#include "Sensor.h"

class SensorMAX6675 : public Sensor {
private:
    uint8_t pinSCK;
    uint8_t pinCS;
    float temperaturaC;
    bool lecturaValida;

    uint16_t leerRegistro();

public:
    SensorMAX6675(uint8_t sck, uint8_t cs, uint8_t so);

    void iniciar() override;
    void actualizar() override;
    float getValor() const override;

    bool lecturaCorrecta() const;
};

#endif
