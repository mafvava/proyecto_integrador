
#ifndef ACTUADOR_H
#define ACTUADOR_H

#include <Arduino.h>

class Actuador {
protected:
    uint8_t pin;
    bool estado;

public:
    explicit Actuador(uint8_t pinActuador);
    virtual ~Actuador() = default;

    virtual void iniciar() = 0;
    virtual void encender() = 0;
    virtual void apagar() = 0;

    bool getEstado() const;
};

#endif
