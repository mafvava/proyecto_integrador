# Estado de adaptación a la entrega final

## Estructura del proyecto

- Firmware de la Estación ESP32-S3 y firmware del Puente ESP32 separados como proyectos PlatformIO independientes.
- La lógica principal de cada firmware está encapsulada en `ControladorEstacion` y `ControladorPuente`.
- `setup()` y `loop()` delegan el trabajo en las clases controladoras.
- Los pines de la Estación están centralizados en `include/ConfigHardware.h`.
- La interfaz de PC está separada en `DashboardHMI.py`, `ComunicacionTostador.py` y `configuracion.py`.
- La comunicación TCP de la interfaz se atiende mediante un hilo secundario.

## Programación orientada a objetos y polimorfismo

- `Sensor` es una clase abstracta con métodos virtuales.
- `SensorMAX6675` y `SensorDHT22` derivan de `Sensor` e implementan sus métodos.
- El arreglo `Sensor* sensores[2]` almacena referencias a los sensores concretos.
- La inicialización y actualización de los sensores se realiza mediante punteros a `Sensor`.
- `Actuador` es una clase abstracta.
- `Relevador` deriva de `Actuador` e implementa el comportamiento de sus salidas.
- `SistemaControl` recibe punteros `Actuador*` para controlar calefactor, motor y ventilador mediante la interfaz base.

## Configuración y publicación

- Cada firmware incluye `Secrets.example.h` como plantilla.
- Los archivos `Secrets.h` con credenciales locales están excluidos mediante `.gitignore`.
- Los directorios `.pio`, entornos virtuales, cachés y archivos temporales no forman parte del repositorio.
- La dirección IP de la Estación debe coincidir con la configuración de la red donde se realice la demostración.

## Verificaciones reportadas

- El usuario confirmó que el prototipo físico funciona.
- El usuario confirmó que la interfaz HMI abre correctamente.
- La versión de trabajo de la Estación reportó compilación exitosa con PlatformIO.

Estas verificaciones se refieren a la versión de trabajo indicada y no constituyen una certificación independiente del montaje ni de todos los escenarios de comunicación.

## Pendiente para completar la entrega académica

- Elaborar el reporte técnico consolidado en PDF.
- Incorporar fotografías propias del prototipo y del montaje.
- Preparar la demostración oral y mostrar el polimorfismo, la adquisición de sensores y el control de actuadores.
- Confirmar que las credenciales privadas estén actualizadas y que `Secrets.h` no se agregue al repositorio.
