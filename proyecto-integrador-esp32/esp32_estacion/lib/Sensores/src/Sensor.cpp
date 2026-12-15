
#include "Sensor.h"

Sensor::Sensor(uint8_t pin)
    : pinPrincipal(pin), disponible(false) {}

bool Sensor::estaDisponible() const {
    return disponible;
}
