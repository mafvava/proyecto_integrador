
#ifndef SISTEMA_CONTROL_H
#define SISTEMA_CONTROL_H

#include <Arduino.h>
#include "Actuador.h"

class SistemaControl {
private:
    Actuador* calefactor;
    Actuador* motor;
    Actuador* ventilador;

    float temperaturaMaxima;
    bool condicionSegura;

public:
    SistemaControl(
        Actuador* calefactor,
        Actuador* motor,
        Actuador* ventilador,
        float temperaturaMaxima
    );

    void iniciar();

    bool aplicarSalidas(
        bool calefactorSolicitado,
        bool motorSolicitado,
        bool ventiladorSolicitado,
        float temperatura,
        bool temperaturaValida
    );

    void apagarTodo();

    bool estaEnCondicionSegura() const;
};

#endif
