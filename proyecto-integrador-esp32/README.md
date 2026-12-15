# Proyecto integrador: Sistema de tostado con ESP32

Sistema de instrumentación y control para el tostado de semillas y café. Está formado por una estación autónoma basada en ESP32-S3, un ESP32 como puente de comunicación y una interfaz HMI para computadora desarrollada en Python.

El proyecto integra programación orientada a objetos en C++, adquisición de variables físicas, control mediante relevadores, comunicación TCP y supervisión desde una interfaz gráfica.

## Estructura del repositorio

```text
proyecto-integrador-esp32/
├── esp32_estacion/          # Firmware autónomo ESP32-S3
│   ├── include/             # Configuración de hardware y secretos
│   ├── lib/                 # Sensores, actuadores y sistema de control
│   ├── src/main.cpp
│   └── platformio.ini
├── esp32_tostador/          # Firmware puente ESP32
│   ├── include/             # Configuración y secretos
│   ├── src/main.cpp
│   └── platformio.ini
├── interfaz_pc/             # Interfaz HMI en Python
│   ├── src/
│   └── requirements.txt
├── diagrams/                # Diagramas del diseño
└── docs/                    # Documentación técnica
```

## Arquitectura general

El sistema está dividido en tres componentes principales:

- **Estación (ESP32-S3):** ejecuta localmente el proceso de tostado, realiza las lecturas de los sensores, controla los relevadores, conserva el estado del proceso y presenta información en pantalla.
- **Puente (ESP32):** comunica la Estación con la computadora mediante TCP. Su función es transmitir información y comandos entre ambos dispositivos.
- **Interfaz HMI (PC):** aplicación de escritorio desarrollada con Python, Tkinter y CustomTkinter. Permite visualizar las variables del sistema y gestionar las funciones del proceso disponibles.

La Estación está diseñada para mantener la ejecución autónoma aunque se pierda la comunicación con la computadora o el puente.

**Puertos TCP configurados:**

| Comunicación | Puerto |
|---|---:|
| Estación ESP32-S3 | 4210 |
| PC – Puente ESP32 | 4211 |

## Organización orientada a objetos

### Firmware de la Estación

El firmware utiliza programación orientada a objetos para organizar las funciones del sistema.

- `ControladorEstacion`: coordina el funcionamiento general del firmware.
- `Sensor`: clase abstracta base para los sensores.
- `SensorMAX6675`: implementación concreta para la lectura de temperatura del café o semillas.
- `SensorDHT22`: implementación concreta para la medición de temperatura y humedad ambiental.
- `Actuador`: clase abstracta base para los actuadores.
- `Relevador`: implementación concreta para controlar las salidas físicas.
- `SistemaControl`: aplica las salidas solicitadas mediante referencias de tipo `Actuador*`.

El arreglo `Sensor* sensores[2]` permite iniciar y actualizar los sensores mediante punteros a la clase base y métodos virtuales.

Asimismo, `SistemaControl` utiliza punteros a la clase base `Actuador` para ejecutar los métodos de los actuadores, aplicando el concepto de polimorfismo.

### Firmware del puente

- `ControladorPuente`: encapsula la comunicación entre la Estación y la computadora.
- Gestiona la conexión TCP entre los dispositivos.
- Transmite los datos de telemetría y los comandos correspondientes.

### Interfaz HMI

- `DashboardHMI`: organiza los elementos de la interfaz gráfica.
- `ComunicacionTostador`: gestiona la conexión TCP con el puente.
- Utiliza un hilo secundario para recibir información sin bloquear la interfaz principal de Tkinter.

## Hardware principal

Los componentes principales utilizados son:

| Componente | Función |
|---|---|
| ESP32-S3 | Control autónomo de la Estación |
| ESP32 | Puente de comunicación |
| MAX6675 con termopar | Medición de temperatura del café o semillas |
| DHT22 | Medición de temperatura y humedad ambiental |
| Relevador | Control del calefactor |
| Relevador | Control del motor |
| Relevador | Control del ventilador |
| Pantalla LCD | Visualización local del estado del sistema |

Los pines y la lógica de los relevadores se encuentran configurados en:

`esp32_estacion/include/ConfigHardware.h`

Antes de cargar el firmware, se debe verificar que la configuración coincida con el cableado físico del prototipo.

## Funcionamiento del sistema

El sistema permite ejecutar perfiles de tostado de manera autónoma desde la Estación ESP32-S3.

El funcionamiento general es el siguiente:

1. La Estación inicia los sensores, actuadores, pantalla y comunicación.
2. La interfaz HMI permite seleccionar y enviar los perfiles de tostado.
3. La Estación recibe la configuración e inicia el proceso cuando se confirma desde la interfaz.
4. Durante el proceso se actualizan las lecturas de temperatura y humedad.
5. El sistema controla el calefactor y el motor de acuerdo con la etapa configurada.
6. Al finalizar las etapas de tostado se ejecuta el enfriamiento.
7. La interfaz recibe información del proceso y muestra su estado.

La ejecución del proceso no depende permanentemente de la computadora. Si se pierde la comunicación, la Estación conserva el control local del proceso.

## Seguridad y recuperación

El firmware incorpora mecanismos para evitar condiciones de operación inseguras:

- Supervisión de la temperatura máxima configurada.
- Apagado de las salidas ante condiciones de falla.
- Control de los relevadores desde el sistema de control.
- Guardado del estado del proceso en memoria no volátil.
- Recuperación de procesos interrumpidos después de un reinicio.

Cuando se reinicia la Estación durante un proceso activo, este se recupera en estado de pausa y con los relevadores apagados. Esto permite revisar las condiciones del sistema antes de reanudar la operación.

## Interfaz HMI

La interfaz está desarrollada en Python con Tkinter, CustomTkinter y Matplotlib.

Sus funciones principales son:

- Visualización de temperatura en tiempo real.
- Gráfica de temperatura durante el proceso.
- Consulta de variables y estados del sistema.
- Selección y ejecución de perfiles de tostado.
- Pausa, reanudación y detención del proceso.
- Comunicación TCP con el puente ESP32.
- Recepción de información mediante un hilo secundario para evitar bloqueos en la interfaz.

## Configuración privada

Las credenciales no deben guardarse directamente en el repositorio.

En cada firmware:

1. Copia el archivo `include/Secrets.example.h` con el nombre `include/Secrets.h`.
2. Edita `Secrets.h` y coloca los datos de tu red.
3. En la Estación configura también los datos de Telegram, si se utiliza esa función.
4. No agregues ni compartas `Secrets.h`; debe estar excluido mediante `.gitignore`.

En el Puente, revisa también `ESTACION_IP` en:

`esp32_tostador/src/main.cpp`

Configura la dirección IP correspondiente a la Estación dentro de tu red.

**Importante:** si alguna credencial real estuvo incluida en una versión anterior del proyecto o se compartió en un archivo ZIP, cámbiala o revócala antes de publicar y volver a utilizar el sistema.

## Compilación y carga de los firmware

Se utiliza PlatformIO con framework Arduino. Los dos firmware son proyectos independientes y se compilan por separado.

### Estación ESP32-S3

Abre una terminal dentro de la carpeta `esp32_estacion/`:

```powershell
pio run
pio run -t upload
pio device monitor -b 115200
```

### Puente ESP32

Abre una terminal dentro de la carpeta `esp32_tostador/`:

```powershell
pio run
pio run -t upload
pio device monitor -b 115200
```

## Ejecución de la interfaz de PC

Abre una terminal dentro de la carpeta `interfaz_pc/`.

Crea y activa un entorno virtual:

```powershell
py -3.12 -m venv .venv
.venv\Scripts\Activate.ps1
```

Instala las dependencias:

```powershell
pip install -r requirements.txt
```

Ejecuta la interfaz:

```powershell
python src\main.py
```

La computadora debe poder comunicarse por red con el ESP32 Puente. Verifica que la dirección IP configurada en la interfaz corresponda al dispositivo y que ambos se encuentren en la misma red.

## Resultados de integración

Se realizó la compilación del firmware de la Estación ESP32-S3 mediante PlatformIO.

Resultados reportados por PlatformIO:

| Recurso | Uso |
|---|---:|
| RAM | 46,492 bytes (14.2 %) |
| Flash | 943,229 bytes (28.2 %) |

También se verificó la apertura de la interfaz gráfica y el funcionamiento del prototipo durante las pruebas de integración.

## Documentación técnica

El reporte técnico consolidado contiene la descripción del diseño, arquitectura, hardware, programación orientada a objetos, comunicación, funcionamiento y resultados del proyecto.

**Reporte técnico en PDF:**

`docs/Reporte_Tecnico_Integrador_Tostador_ESP32.pdf`

[Consultar el repositorio y su documentación](https://github.com/mafvava/proyecto_integrador)

## Evidencia del proyecto

En esta sección se agregarán fotografías y capturas que documenten la integración del sistema:

- Fotografía general del prototipo físico.
- Fotografía de la conexión de los sensores.
- Fotografía de los relevadores y actuadores.
- Fotografía de la pantalla de la Estación.
- Captura de la interfaz HMI.
- Captura de la gráfica de temperatura durante el proceso.

## Consideraciones y limitaciones

- La medición del MAX6675 corresponde a la temperatura detectada en el punto de contacto del termopar.
- El sistema utiliza relevadores para el control de los actuadores.
- La interfaz permite gestionar los perfiles y el proceso, pero no incorpora control manual individual de los actuadores.
- El funcionamiento autónomo de la Estación está diseñado para conservar el control local ante pérdidas de comunicación.

## Conclusión

El proyecto integra un sistema de instrumentación y control basado en ESP32, con adquisición de variables físicas, control de actuadores, comunicación TCP e interfaz gráfica de supervisión.

La organización mediante clases, herencia, abstracción y polimorfismo permite estructurar el firmware de manera modular. Además, la separación entre la Estación autónoma, el puente de comunicación y la interfaz HMI permite distribuir las funciones del sistema y mantener la ejecución local del proceso.

## Autores

Proyecto desarrollado como parte de la formación académica en Instrumentación Electrónica.