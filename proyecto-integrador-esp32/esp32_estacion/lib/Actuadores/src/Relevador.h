
#ifndef RELEVADOR_H
#define RELEVADOR_H

#include "Actuador.h"

class Relevador : public Actuador {
private:
    bool nivelActivo;

public:
    explicit Relevador(
        uint8_t pinRelevador,
        bool activoEnBajo = true
    );

    void iniciar() override;
    void encender() override;
    void apagar() override;
};

#endif
