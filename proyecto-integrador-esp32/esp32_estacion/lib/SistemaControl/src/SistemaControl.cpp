
#include <math.h>
#include "SistemaControl.h"

SistemaControl::SistemaControl(
    Actuador* calefactorRef,
    Actuador* motorRef,
    Actuador* ventiladorRef,
    float temperaturaMaximaRef
)
    : calefactor(calefactorRef),
      motor(motorRef),
      ventilador(ventiladorRef),
      temperaturaMaxima(temperaturaMaximaRef),
      condicionSegura(false) {}

void SistemaControl::iniciar() {
    if (calefactor) calefactor->iniciar();
    if (motor) motor->iniciar();
    if (ventilador) ventilador->iniciar();

    apagarTodo();
}

bool SistemaControl::aplicarSalidas(
    bool calefactorSolicitado,
    bool motorSolicitado,
    bool ventiladorSolicitado,
    float temperatura,
    bool temperaturaValida
) {
    condicionSegura =
        temperaturaValida &&
        !isnan(temperatura) &&
        temperatura < temperaturaMaxima;

    bool activarCalefactor =
        calefactorSolicitado && condicionSegura;

    if (calefactor) {
        if (activarCalefactor)
            calefactor->encender();
        else
            calefactor->apagar();
    }

    if (motor) {
        if (motorSolicitado)
            motor->encender();
        else
            motor->apagar();
    }

    if (ventilador) {
        if (ventiladorSolicitado)
            ventilador->encender();
        else
            ventilador->apagar();
    }

    return condicionSegura;
}

void SistemaControl::apagarTodo() {
    if (calefactor) calefactor->apagar();
    if (motor) motor->apagar();
    if (ventilador) ventilador->apagar();
}

bool SistemaControl::estaEnCondicionSegura() const {
    return condicionSegura;
}
