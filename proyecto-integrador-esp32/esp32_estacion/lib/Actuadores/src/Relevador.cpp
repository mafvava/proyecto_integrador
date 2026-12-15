
#include "Relevador.h"

Relevador::Relevador(
    uint8_t pinRelevador,
    bool activoEnBajo
)
    : Actuador(pinRelevador),
      nivelActivo(activoEnBajo) {}

void Relevador::iniciar() {
    pinMode(pin, OUTPUT);
    apagar();
}

void Relevador::encender() {
    digitalWrite(pin, nivelActivo ? LOW : HIGH);
    estado = true;
}

void Relevador::apagar() {
    digitalWrite(pin, nivelActivo ? HIGH : LOW);
    estado = false;
}
