# Proyecto integrador: sistema de tostado con ESP32

Sistema de instrumentación y control para el tostado de semillas/café. Está formado por una estación autónoma basada en ESP32-S3, un ESP32 puente de comunicación y una interfaz HMI para PC.

## Estructura del repositorio

```text
proyecto-integrador-esp32/
├── esp32_estacion/          # Firmware autónomo ESP32-S3
│   ├── include/             # Configuración de hardware y plantilla de secretos
│   ├── lib/                 # Sensores, actuadores y sistema de control
│   ├── src/main.cpp
│   └── platformio.ini
├── esp32_tostador/          # Firmware puente ESP32
│   ├── include/             # Plantilla de secretos
│   ├── src/main.cpp
│   └── platformio.ini
├── interfaz_pc/             # Interfaz HMI en Python
│   ├── src/
│   └── requirements.txt
├── diagrams/                 # Diagramas del diseño
└── docs/                     # Documentación técnica
```

## Arquitectura general

- **Estación (ESP32-S3):** ejecuta localmente el proceso, lee los sensores, controla los relevadores, conserva el estado del proceso y presenta información en pantalla.
- **Puente (ESP32):** comunica la Estación con la computadora mediante TCP. La Estación conserva la ejecución autónoma si la PC o el puente se desconectan.
- **Interfaz HMI (PC):** aplicación de escritorio desarrollada con Tkinter y CustomTkinter. Se comunica con el puente mediante TCP y presenta las variables y controles de proceso disponibles.

Puertos TCP configurados: Estación `4210`; conexión PC–Puente `4211`.

## Organización orientada a objetos

### Firmware de la Estación

- `ControladorEstacion`: coordina el funcionamiento general del firmware.
- `Sensor`: clase abstracta base para los sensores.
- `SensorMAX6675` y `SensorDHT22`: implementaciones concretas de sensores.
- `Actuador`: clase abstracta base para los actuadores.
- `Relevador`: implementación concreta de actuador.
- `SistemaControl`: aplica las salidas solicitadas mediante referencias de tipo `Actuador*`.
- El arreglo `Sensor* sensores[2]` permite iniciar y actualizar los sensores mediante punteros a la clase base y métodos virtuales.

### Firmware puente e interfaz

- `ControladorPuente`: encapsula la comunicación entre la Estación y la PC.
- `DashboardHMI`: organiza la interfaz gráfica.
- `ComunicacionTostador`: gestiona la conexión TCP y la recepción en un hilo secundario para no bloquear la interfaz.

## Hardware principal

- ESP32-S3 para la Estación.
- ESP32 para el Puente.
- MAX6675 con termopar para medir la temperatura del café/semillas.
- DHT22 para temperatura y humedad ambiental.
- Relevadores para calefactor, motor y ventilador.
- Pantalla LCD configurada en `esp32_estacion/include/ConfigHardware.h`.

Los pines y la lógica de relevadores se encuentran en `ConfigHardware.h`. Verifica que coincidan con el cableado físico antes de cargar el firmware.

## Configuración privada

Las credenciales no se guardan en el repositorio. En cada firmware:

1. Copia `include/Secrets.example.h` con el nombre `include/Secrets.h`.
2. Edita `Secrets.h` y coloca los datos de tu red. En la Estación también configura los datos de Telegram si se utiliza esa función.
3. No agregues ni compartas `Secrets.h`; está excluido mediante `.gitignore`.

En el Puente, revisa también `ESTACION_IP` en `esp32_tostador/src/main.cpp` y configura la dirección IP que tenga la Estación en tu red.

**Importante:** si alguna credencial real estuvo incluida en una versión anterior del proyecto o se compartió en un ZIP, cámbiala o revócala antes de publicar y volver a utilizar el sistema.

## Compilar y cargar los firmware

Se utiliza PlatformIO con framework Arduino. Los dos firmware son proyectos independientes y se compilan por separado.

### Estación ESP32-S3

Abre una terminal en `esp32_estacion/`:

```powershell
pio run
pio run -t upload
pio device monitor -b 115200
```

### Puente ESP32

Abre una terminal en `esp32_tostador/`:

```powershell
pio run
pio run -t upload
pio device monitor -b 115200
```

## Ejecutar la interfaz de PC

Abre una terminal en `interfaz_pc/`:

```powershell
py -3.12 -m venv .venv
.venv\Scripts\Activate.ps1
pip install -r requirements.txt
python src\main.py
```

La computadora debe poder comunicarse por red con el ESP32 Puente. Configura en la interfaz la dirección correspondiente a ese dispositivo.


