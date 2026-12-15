
#include <Arduino.h>
#include <math.h>
#include "SensorMAX6675.h"

SensorMAX6675::SensorMAX6675(uint8_t sck, uint8_t cs, uint8_t so)
    : Sensor(so),
      pinSCK(sck),
      pinCS(cs),
      temperaturaC(NAN),
      lecturaValida(false) {}

void SensorMAX6675::iniciar() {
    pinMode(pinSCK, OUTPUT);
    pinMode(pinCS, OUTPUT);
    pinMode(pinPrincipal, INPUT);

    digitalWrite(pinCS, HIGH);
    digitalWrite(pinSCK, LOW);

    disponible = true;
}

uint16_t SensorMAX6675::leerRegistro() {
    uint16_t raw = 0;

    digitalWrite(pinCS, LOW);
    delayMicroseconds(2);

    for (uint8_t i = 0; i < 16; i++) {
        digitalWrite(pinSCK, LOW);
        delayMicroseconds(1);

        raw <<= 1;

        if (digitalRead(pinPrincipal)) {
            raw |= 1;
        }

        digitalWrite(pinSCK, HIGH);
        delayMicroseconds(1);
    }

    digitalWrite(pinCS, HIGH);
    digitalWrite(pinSCK, LOW);

    return raw;
}

void SensorMAX6675::actualizar() {
    if (!disponible) {
        lecturaValida = false;
        temperaturaC = NAN;
        return;
    }

    uint16_t raw = leerRegistro();

    if (raw & 0x0004) {
        lecturaValida = false;
        temperaturaC = NAN;
        return;
    }

    temperaturaC = (float)(raw >> 3) * 0.25f;
    lecturaValida = true;
}

float SensorMAX6675::getValor() const {
    return temperaturaC;
}

bool SensorMAX6675::lecturaCorrecta() const {
    return lecturaValida;
}
