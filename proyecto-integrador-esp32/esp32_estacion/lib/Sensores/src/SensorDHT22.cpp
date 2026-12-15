#include "SensorDHT22.h"
#include <math.h>

SensorDHT22::SensorDHT22(
    uint8_t pin,
    uint8_t tipo,
    uint32_t intervaloMs
)
    : Sensor(pin),
      sensor(pin, tipo),
      temperaturaC(NAN),
      humedad(NAN),
      intervaloLecturaMs(intervaloMs),
      ultimaLecturaMs(0),
      lecturaValida(false) {
}

void SensorDHT22::iniciar() {
    sensor.begin();
    disponible = true;
}

void SensorDHT22::actualizar() {
    uint32_t ahora = millis();

    if (ahora - ultimaLecturaMs < intervaloLecturaMs) {
        return;
    }

    ultimaLecturaMs = ahora;

    float nuevaTemperatura = sensor.readTemperature();
    float nuevaHumedad = sensor.readHumidity();

    if (isnan(nuevaTemperatura) ||
        isnan(nuevaHumedad) ||
        nuevaTemperatura < -40.0f ||
        nuevaTemperatura > 80.0f ||
        nuevaHumedad < 0.0f ||
        nuevaHumedad > 100.0f) {

        lecturaValida = false;
        disponible = false;
        return;
    }

    temperaturaC = nuevaTemperatura;
    humedad = nuevaHumedad;

    lecturaValida = true;
    disponible = true;
}

float SensorDHT22::getValor() const {
    return temperaturaC;
}

float SensorDHT22::getTemperatura() const {
    return temperaturaC;
}

float SensorDHT22::getHumedad() const {
    return humedad;
}

bool SensorDHT22::lecturaCorrecta() const {
    return lecturaValida;
}