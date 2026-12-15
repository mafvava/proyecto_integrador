
#include "Actuador.h"

Actuador::Actuador(uint8_t pinActuador)
    : pin(pinActuador), estado(false) {}

bool Actuador::getEstado() const {
    return estado;
}
