#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <WiFiServer.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <Arduino_GFX_Library.h>
#include "ConfigHardware.h"
#include "SensorMAX6675.h"
#include "SensorDHT22.h"
#include "Relevador.h"
#include "SistemaControl.h"

#if __has_include("Secrets.h")
#include "Secrets.h"
#else
#define SECRET_WIFI_SSID "CAMBIA_TU_WIFI"
#define SECRET_WIFI_PASSWORD "CAMBIA_TU_PASSWORD"
#define SECRET_TELEGRAM_BOT_TOKEN ""
#define SECRET_TELEGRAM_CHAT_ID ""
#endif

class ControladorEstacion {
private:

// ============================================================
// CONFIGURACION: COMPLETAR ANTES DE CARGAR
// ============================================================

const char* WIFI_SSID = SECRET_WIFI_SSID;
const char* WIFI_PASSWORD = SECRET_WIFI_PASSWORD;
const char* TELEGRAM_BOT_TOKEN = SECRET_TELEGRAM_BOT_TOKEN;
const char* TELEGRAM_CHAT_ID = SECRET_TELEGRAM_CHAT_ID;


static const uint16_t TCP_PORT = 4210;

// ============================================================
// PARAMETROS DEL PROCESO
// ============================================================

static constexpr float MAX_SAFE_TEMP_C = 190.0f;
static constexpr uint32_t SENSOR_INTERVAL_MS = 500;
static constexpr uint32_t DHT_INTERVAL_MS = 2500;
static constexpr uint32_t TELEMETRY_INTERVAL_MS = 1000;
static constexpr uint32_t UI_INTERVAL_MS = 500;
static constexpr uint32_t PERSIST_INTERVAL_MS = 2000;
static constexpr uint32_t WIFI_RETRY_MS = 10000;

static constexpr uint8_t MAX_PROFILES = 5;
static constexpr uint8_t MAX_STAGES = 5;
static constexpr uint8_t MAX_TELEGRAM_QUEUE = 8;

// ============================================================
// PANTALLA
// ============================================================

Arduino_DataBus *bus = new Arduino_ESP32SPI(
    LCD_DC, LCD_CS, LCD_SCK, LCD_MOSI
);

Arduino_GFX *gfx = new Arduino_ST7789(
    bus, LCD_RST, 4, false,
    172, 320,
    34, 0, 34, 0
);

// BLACK, WHITE, BLUE, GREEN, RED, YELLOW, ORANGE y CYAN
// ya estan definidos por Arduino_GFX.
#define GREY        0x7BEF
#define DARK_BLUE   0x0841

// ============================================================
// DATOS Y ESTADOS
// ============================================================

struct RoastStage {
    uint32_t durationSec = 0;
};

struct RoastProfile {
    String id;
    String name;
    uint8_t stageCount = 0;
    RoastStage stages[MAX_STAGES];
};

enum ProcessState {
    STATE_IDLE,
    STATE_HEATING,
    STATE_HOLDING,
    STATE_COOLING,
    STATE_PAUSED,
    STATE_FINISHED,
    STATE_STOPPED,
    STATE_FAULT
};

RoastProfile profiles[MAX_PROFILES];
uint8_t profileCount = 0;
int selectedProfile = -1;

// Secuencia de perfiles de una misma carga de cafe.
String sequenceProfileIds[MAX_PROFILES];
uint8_t sequenceCount = 0;
uint8_t sequenceIndex = 0;
uint32_t coolingDurationMs = 0;
uint32_t coolingRemainingMs = 0;

ProcessState processState = STATE_IDLE;
String processId = "";
String errorCode = "";
String lastEvent = "";

uint8_t currentStage = 0;
uint32_t stageRemainingMs = 0;
uint32_t processElapsedMs = 0;
bool stageHolding = false;
// true únicamente cuando el proceso se recuperó después de reiniciar la ESP.
// En esa condición, una pausa recuperada mantiene TODOS los relevadores apagados.
bool recoveredAfterRestart = false;

float temperatureC = NAN;
bool temperatureValid = false;

// Sensores y actuadores organizados mediante clases.
// SensorMAX6675 recibe: SCK, CS y SO.
SensorMAX6675 sensorCafe{MAX6675_SCK, MAX6675_CS, MAX6675_SO};
SensorDHT22 sensorAmbiente{DHT_PIN, DHT_TYPE, DHT_INTERVAL_MS};

// Arreglo de punteros a la clase base Sensor.
Sensor* sensores[2] = {
    &sensorCafe,
    &sensorAmbiente
};

Relevador actuadorCalefactor{RELAY_HEATER, RELAY_ACTIVE_LOW};
Relevador actuadorMotor{RELAY_MOTOR, RELAY_ACTIVE_LOW};
Relevador actuadorVentilador{RELAY_FAN, RELAY_ACTIVE_LOW};

// SistemaControl recibe punteros a la clase base Actuador.
SistemaControl sistemaControl{
    &actuadorCalefactor,
    &actuadorMotor,
    &actuadorVentilador,
    MAX_SAFE_TEMP_C
};

float ambientTemperatureC = NAN;
float humidityPercent = NAN;
bool dhtValid = false;
bool heaterOn = false;
bool motorOn = false;
bool fanOn = false;
bool fanCooldownActive = false;
uint32_t fanCooldownStartedMs = 0;
static constexpr uint32_t FAN_COOLDOWN_MS = 10000UL;

uint32_t lastGoodTemperatureMs = 0;
uint32_t stageStartedMs = 0;
uint32_t lastProcessTickMs = 0;
uint32_t lastTelemetryMs = 0;
uint32_t lastUiMs = 0;
uint32_t lastPersistMs = 0;
uint32_t lastWifiAttemptMs = 0;
uint32_t lastTelegramAttemptMs = 0;

bool serverStarted = false;
bool wifiWasConnected = false;
bool telegramStartupNotificationQueued = false;

WiFiServer tcpServer{TCP_PORT};
WiFiClient remoteClient;
String remoteRxBuffer;
String serialRxBuffer;
static constexpr size_t RX_BUFFER_CAPACITY = 1024;

Preferences preferences;

String telegramQueue[MAX_TELEGRAM_QUEUE];
uint8_t telegramQueueCount = 0;

// ============================================================
// UTILIDADES
// ============================================================

String stateName(ProcessState state) {
    switch (state) {
        case STATE_HEATING:
        case STATE_HOLDING: return "EN PROCESO";
        case STATE_COOLING: return "ENFRIAMIENTO";
        case STATE_PAUSED: return "PAUSADO";
        case STATE_FINISHED: return "FINALIZADO";
        case STATE_STOPPED: return "DETENIDO";
        case STATE_FAULT: return "FALLA";
        default: return "LISTO";
    }
}

bool processRunning() {
    return processState == STATE_HEATING || processState == STATE_HOLDING || processState == STATE_COOLING;
}

bool processActiveOrPaused() {
    return processRunning() || processState == STATE_PAUSED;
}

void logLine(const String& message) {
    Serial.print("LOG=");
    Serial.println(message);
}

String cleanField(String value) {
    value.replace("|", "_");
    value.replace(";", "_");
    value.replace("\r", "");
    value.replace("\n", "");
    return value;
}

String takeField(String& source, char separator) {
    int pos = source.indexOf(separator);
    if (pos < 0) {
        String result = source;
        source = "";
        return result;
    }
    String result = source.substring(0, pos);
    source = source.substring(pos + 1);
    return result;
}

String selectedProfileName() {
    if (selectedProfile < 0 || selectedProfile >= profileCount) return "SIN PERFIL";
    return profiles[selectedProfile].name;
}


uint32_t profileRemainingMs(int index, uint8_t fromStage, uint32_t firstRemaining) {
    if (index < 0 || index >= profileCount) return 0;
    RoastProfile &p = profiles[index];
    if (fromStage >= p.stageCount) return 0;
    uint64_t total = firstRemaining;
    for (uint8_t i = fromStage + 1; i < p.stageCount; ++i)
        total += (uint64_t)p.stages[i].durationSec * 1000ULL;
    return total > 0xFFFFFFFFULL ? 0xFFFFFFFFUL : (uint32_t)total;
}

uint32_t totalRemainingMs() {
    if (!(processRunning() || processState == STATE_PAUSED)) return 0;
    if (sequenceCount == 0) {
        if (selectedProfile < 0 || selectedProfile >= profileCount) return 0;
        return profileRemainingMs(selectedProfile, currentStage, stageRemainingMs);
    }
    if (sequenceIndex >= sequenceCount) return 0;
    uint64_t total = 0;
    int currentIdx = findProfileById(sequenceProfileIds[sequenceIndex]);
    bool coolingPhase = processState == STATE_COOLING ||
        (processState == STATE_PAUSED && stageRemainingMs == 0 && coolingRemainingMs > 0);
    if (coolingPhase) {
        total += coolingRemainingMs;
    } else if (currentIdx >= 0) {
        total += profileRemainingMs(currentIdx, currentStage, stageRemainingMs);
        total += coolingDurationMs;
    }
    for (uint8_t n = sequenceIndex + 1; n < sequenceCount; ++n) {
        int pi = findProfileById(sequenceProfileIds[n]);
        if (pi >= 0) {
            RoastProfile &pr = profiles[pi];
            for (uint8_t st = 0; st < pr.stageCount; ++st)
                total += (uint64_t)pr.stages[st].durationSec * 1000ULL;
        }
        total += coolingDurationMs;
    }
    return total > 0xFFFFFFFFULL ? 0xFFFFFFFFUL : (uint32_t)total;
}

String formatTime(uint32_t milliseconds) {
    uint32_t seconds = milliseconds / 1000UL;
    char buffer[16];
    snprintf(buffer, sizeof(buffer), "%02lu:%02lu",
             (unsigned long)(seconds / 60UL),
             (unsigned long)(seconds % 60UL));
    return String(buffer);
}

// ============================================================
// ACTUADORES Y SENSORES
// ============================================================

void writeRelay(uint8_t pin, bool on) {
    uint8_t level;
    if (RELAY_ACTIVE_LOW) level = on ? LOW : HIGH;
    else level = on ? HIGH : LOW;
    digitalWrite(pin, level);
}

void startFanCooldown() {
    fanCooldownActive = true;
    fanCooldownStartedMs = millis();
}

void applyActuators() {
    bool roasting = processState == STATE_HEATING || processState == STATE_HOLDING;
    bool cooling = processState == STATE_COOLING;

    // El sistema aplica las salidas a traves de punteros Actuador.
    sistemaControl.aplicarSalidas(
        roasting,
        roasting || cooling,
        cooling,
        temperatureC,
        temperatureValid && !isnan(temperatureC)
    );

    heaterOn = actuadorCalefactor.getEstado();
    motorOn = actuadorMotor.getEstado();
    fanOn = actuadorVentilador.getEstado();
    writeRelay(RELAY_SPARE, false);
}

void allActuatorsOff() {
    fanCooldownActive = false;
    sistemaControl.apagarTodo();

    heaterOn = actuadorCalefactor.getEstado();
    motorOn = actuadorMotor.getEstado();
    fanOn = actuadorVentilador.getEstado();
    writeRelay(RELAY_SPARE, false);
}

void updateDHT() {
    sensores[1]->actualizar();

    if (!sensorAmbiente.lecturaCorrecta()) {
        dhtValid = false;
        return;
    }

    float humidity = sensorAmbiente.getHumedad();
    float ambient = sensorAmbiente.getTemperatura();

    if (isnan(humidity) || isnan(ambient) ||
        humidity < 0.0f || humidity > 100.0f ||
        ambient < -40.0f || ambient > 80.0f) {
        dhtValid = false;
        return;
    }

    humidityPercent = humidity;
    ambientTemperatureC = ambient;
    dhtValid = true;
}

void updateTemperature() {
   sensores[0]->actualizar();
    float reading = sensorCafe.getValor();

    if (!sensorCafe.lecturaCorrecta() || isnan(reading) ||
        reading < 0.0f || reading > 1024.0f) {
        temperatureValid = false;
        return;
    }

    temperatureC = reading;
    temperatureValid = true;
    lastGoodTemperatureMs = millis();
}

// ============================================================
// PERFILES: ALMACENAMIENTO Y RECEPCION
// Formato remoto nuevo:
// PROFILE|id|nombre|segundos|segundos|...
// Compatibilidad: tambien acepta el formato anterior temperatura,segundos,
// ignorando el primer valor de cada etapa.
// ============================================================

int findProfileById(const String& id) {
    for (uint8_t i = 0; i < profileCount; i++) {
        if (profiles[i].id == id) return i;
    }
    return -1;
}

void saveProfiles() {
    preferences.putUChar("profileCount", profileCount);

    for (uint8_t i = 0; i < MAX_PROFILES; i++) {
        String key = "p" + String(i);

        if (i >= profileCount) {
            preferences.remove(key.c_str());
            continue;
        }

        RoastProfile &p = profiles[i];
        String raw = p.id + "|" + p.name;

        for (uint8_t s = 0; s < p.stageCount; s++) {
            raw += "|" + String(p.stages[s].durationSec);
        }

        preferences.putString(key.c_str(), raw);
    }
}

void loadProfiles() {
    profileCount = preferences.getUChar("profileCount", 0);
    if (profileCount > MAX_PROFILES) profileCount = MAX_PROFILES;

    for (uint8_t i = 0; i < profileCount; i++) {
        String key = "p" + String(i);
        String raw = preferences.getString(key.c_str(), "");
        if (raw.length() == 0) continue;

        RoastProfile p;
        p.id = takeField(raw, '|');
        p.name = takeField(raw, '|');

        while (raw.length() && p.stageCount < MAX_STAGES) {
            String stage = takeField(raw, '|');
            int comma = stage.indexOf(',');

            // Los perfiles guardados anteriormente tenian "temperatura,segundos".
            // Se conserva solamente la duracion; los perfiles nuevos guardan "segundos".
            uint32_t duration = (uint32_t)(
                comma >= 0 ? stage.substring(comma + 1).toInt() : stage.toInt()
            );

            if (duration == 0 || duration > 86400UL) continue;

            p.stages[p.stageCount].durationSec = duration;
            p.stageCount++;
        }

        if (p.id.length() && p.stageCount) profiles[i] = p;
    }

    // Compactar posibles espacios vacios.
    uint8_t valid = 0;
    for (uint8_t i = 0; i < profileCount; i++) {
        if (profiles[i].id.length() && profiles[i].stageCount) {
            if (valid != i) profiles[valid] = profiles[i];
            valid++;
        }
    }
    profileCount = valid;
}

bool receiveProfile(String line) {
    // PROFILE|id|name|seconds|... (tambien acepta temp,seconds antiguo)
    String rest = line.substring(8);
    RoastProfile p;

    p.id = takeField(rest, '|');
    p.name = takeField(rest, '|');

    if (!p.id.length() || !p.name.length()) return false;

    while (rest.length() && p.stageCount < MAX_STAGES) {
        String stage = takeField(rest, '|');
        int comma = stage.indexOf(',');

        // Acepta duraciones nuevas ("15") y el formato anterior ("50,15").
        // Si llega el formato anterior, ignora la temperatura y conserva segundos.
        uint32_t duration = (uint32_t)(
            comma >= 0 ? stage.substring(comma + 1).toInt() : stage.toInt()
        );

        if (duration == 0 || duration > 86400UL) {
            return false;
        }

        p.stages[p.stageCount].durationSec = duration;
        p.stageCount++;
    }

    if (p.stageCount == 0 || rest.length() > 0) return false;

    // Evitar separadores que rompan el protocolo o el almacenamiento.
    p.id = cleanField(p.id);
    p.name = cleanField(p.name);
    if (!p.id.length() || !p.name.length()) return false;

    int index = findProfileById(p.id);
    if (index < 0) {
        if (profileCount >= MAX_PROFILES) return false;
        index = profileCount++;
    }

    profiles[index] = p;
    selectedProfile = index;
    preferences.putString("selectedProfile", p.id);
    saveProfiles();

    logLine("Perfil recibido y guardado: " + p.name);
    return true;
}

bool selectProfileById(const String& id) {
    if (processActiveOrPaused()) {
        logLine("No se cambia el perfil durante un proceso");
        return false;
    }

    int index = findProfileById(id);
    if (index < 0) {
        logLine("Perfil no encontrado: " + id);
        return false;
    }

    selectedProfile = index;
    preferences.putString("selectedProfile", id);
    logLine("Perfil seleccionado: " + profiles[index].name);
    return true;
}

// ============================================================
// PERSISTENCIA DEL PROCESO
// Al reiniciar la estacion, un proceso activo se recupera PAUSADO.
// Nunca se reactivan automaticamente los relevadores; tampoco el ventilador.
// ============================================================

// Guarda el estado completo en UNA sola entrada NVS. Esto reduce las escrituras
// frente a guardar cada variable por separado y evita mezclar campos de ciclos distintos.
// Se conserva lectura compatible con la versión anterior del programa.
void saveProcess() {
    String profileId = (selectedProfile >= 0 && selectedProfile < profileCount)
        ? profiles[selectedProfile].id : "";
    String ids;
    for (uint8_t i = 0; i < sequenceCount; ++i) {
        if (i) ids += "~";
        ids += cleanField(sequenceProfileIds[i]);
    }
    String snapshot;
    snapshot.reserve(420);
    snapshot = cleanField(processId);
    snapshot += "|" + stateName(processState);
    snapshot += "|" + cleanField(profileId);
    snapshot += "|" + String(currentStage);
    snapshot += "|" + String(stageRemainingMs);
    snapshot += "|" + String(processElapsedMs);
    snapshot += "|" + String(stageHolding ? 1 : 0);
    snapshot += "|" + cleanField(errorCode);
    snapshot += "|" + String(sequenceCount);
    snapshot += "|" + ids;
    snapshot += "|" + String(sequenceIndex);
    snapshot += "|" + String(coolingDurationMs);
    snapshot += "|" + String(coolingRemainingMs);
    preferences.putString("procSnap", snapshot);
    lastPersistMs = millis();
}

void restoreProcess() {
    String savedState = "LISTO", profileId = "";
    String snapshot = preferences.getString("procSnap", "");
    sequenceCount = 0; sequenceIndex = 0;
    coolingDurationMs = 0; coolingRemainingMs = 0;
    if (snapshot.length()) {
        String rest = snapshot;
        processId = takeField(rest, '|');
        savedState = takeField(rest, '|');
        profileId = takeField(rest, '|');
        currentStage = (uint8_t)takeField(rest, '|').toInt();
        stageRemainingMs = (uint32_t)strtoul(takeField(rest, '|').c_str(), nullptr, 10);
        processElapsedMs = (uint32_t)strtoul(takeField(rest, '|').c_str(), nullptr, 10);
        stageHolding = takeField(rest, '|') == "1";
        errorCode = takeField(rest, '|');
        if (rest.length()) {
            uint8_t savedCount = (uint8_t)takeField(rest, '|').toInt();
            String ids = takeField(rest, '|');
            sequenceCount = 0;
            while (ids.length() && sequenceCount < MAX_PROFILES && sequenceCount < savedCount) {
                String id = takeField(ids, '~');
                if (id.length()) sequenceProfileIds[sequenceCount++] = id;
            }
            sequenceIndex = (uint8_t)takeField(rest, '|').toInt();
            coolingDurationMs = (uint32_t)strtoul(takeField(rest, '|').c_str(), nullptr, 10);
            coolingRemainingMs = (uint32_t)strtoul(rest.c_str(), nullptr, 10);
        }
    } else {
        processId = preferences.getString("processId", "");
        savedState = preferences.getString("processState", "LISTO");
        profileId = preferences.getString("processProfile", "");
        currentStage = preferences.getUChar("stage", 0);
        stageRemainingMs = preferences.getUInt("stageRemain", 0);
        processElapsedMs = preferences.getUInt("elapsed", 0);
        stageHolding = preferences.getBool("stageHolding", false);
        errorCode = preferences.getString("errorCode", "");
    }
    selectedProfile = findProfileById(profileId);
    if (sequenceCount == 0 && selectedProfile >= 0) {
        sequenceCount = 1;
        sequenceProfileIds[0] = profiles[selectedProfile].id;
        sequenceIndex = 0;
    }
    recoveredAfterRestart = false;
    bool resumableState = savedState == "CALENTANDO" || savedState == "MANTENIENDO" ||
        savedState == "EN PROCESO" || savedState == "ENFRIAMIENTO" || savedState == "PAUSADO";
    if (resumableState) {
        bool valid = sequenceCount > 0 && sequenceCount <= MAX_PROFILES && sequenceIndex < sequenceCount;
        int idx = valid ? findProfileById(sequenceProfileIds[sequenceIndex]) : -1;
        if (idx >= 0 && (savedState == "ENFRIAMIENTO" || currentStage < profiles[idx].stageCount || (stageRemainingMs == 0 && coolingRemainingMs > 0))) {
            selectedProfile = idx;
            processState = STATE_PAUSED;
            recoveredAfterRestart = true;
            errorCode = "RECUPERADO_PAUSADO";
            logLine("Proceso recuperado en PAUSA; salidas apagadas. Reanudar manualmente.");
        } else {
            processState = STATE_FAULT;
            errorCode = "PERFIL_NO_RECUPERABLE";
        }
    } else if (savedState == "FINALIZADO") processState = STATE_FINISHED;
    else if (savedState == "DETENIDO") processState = STATE_STOPPED;
    else if (savedState == "FALLA") processState = STATE_FAULT;
    else processState = STATE_IDLE;

    String selectedId = preferences.getString("selectedProfile", "");
    if (!processActiveOrPaused() && selectedId.length()) {
        int idx = findProfileById(selectedId); if (idx >= 0) selectedProfile = idx;
    }
    fanCooldownActive = false;
    allActuatorsOff();
    saveProcess();
}



// ============================================================
// TELEGRAM: HTTPS DIRECTO. setInsecure() facilita el prototipo; validar certificado para despliegue.
// ============================================================

String urlEncode(const String& value) {
    const char *hex = "0123456789ABCDEF";
    String encoded;
    encoded.reserve(value.length() * 3);
    for (size_t i = 0; i < value.length(); i++) {
        uint8_t c = (uint8_t)value[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~') {
            encoded += (char)c;
        } else if (c == ' ') {
            encoded += "%20";
        } else {
            encoded += '%';
            encoded += hex[c >> 4];
            encoded += hex[c & 0x0F];
        }
    }
    return encoded;
}

bool telegramConfigured() {
    return strlen(TELEGRAM_BOT_TOKEN) > 20 &&
           strlen(TELEGRAM_CHAT_ID) > 3 &&
           String(TELEGRAM_BOT_TOKEN).indexOf("PON_AQUI") < 0 &&
           String(TELEGRAM_CHAT_ID).indexOf("PON_AQUI") < 0;
}

void saveTelegramQueue() {
    String raw;
    for (uint8_t i = 0; i < telegramQueueCount; i++) {
        if (i) raw += "~";
        raw += telegramQueue[i];
    }
    preferences.putString("tgQueue", raw);
}

void loadTelegramQueue() {
    String raw = preferences.getString("tgQueue", "");
    while (raw.length() && telegramQueueCount < MAX_TELEGRAM_QUEUE) {
        telegramQueue[telegramQueueCount++] = takeField(raw, '~');
    }
}

void queueTelegram(const String& message) {
    if (!telegramConfigured()) return;

    if (telegramQueueCount >= MAX_TELEGRAM_QUEUE) {
        for (uint8_t i = 1; i < MAX_TELEGRAM_QUEUE; i++) {
            telegramQueue[i - 1] = telegramQueue[i];
        }
        telegramQueueCount--;
    }

    telegramQueue[telegramQueueCount++] = message;
    saveTelegramQueue();
}

void processTelegramQueue() {
    if (!telegramConfigured() || WiFi.status() != WL_CONNECTED ||
        telegramQueueCount == 0) return;

    uint32_t now = millis();
    if (now - lastTelegramAttemptMs < 12000) return;
    lastTelegramAttemptMs = now;

    WiFiClientSecure secureClient;
    secureClient.setInsecure();
    secureClient.setTimeout(3000);

    HTTPClient http;
    String url = "https://api.telegram.org/bot";
    url += TELEGRAM_BOT_TOKEN;
    url += "/sendMessage?chat_id=";
    url += TELEGRAM_CHAT_ID;
    url += "&text=";
    url += urlEncode(telegramQueue[0]);

    http.setTimeout(3000);
    if (!http.begin(secureClient, url)) return;

    int code = http.GET();
    String response = (code > 0) ? http.getString() : "";
    http.end();

    if (code == HTTP_CODE_OK && response.indexOf("\"ok\":true") >= 0) {
        for (uint8_t i = 1; i < telegramQueueCount; i++) {
            telegramQueue[i - 1] = telegramQueue[i];
        }
        telegramQueueCount--;
        saveTelegramQueue();
        logLine("Telegram: notificacion enviada");
    } else {
        logLine("Telegram fallo; HTTP=" + String(code) +
                "; se conserva la notificacion en cola");
    }
}

// ============================================================
// EVENTOS Y TELEMETRIA
// ============================================================

void sendRemoteLine(const String& line) {
    if (remoteClient && remoteClient.connected()) {
        remoteClient.println(line);
    }
}

void emitEvent(const String& eventText) {
    lastEvent = eventText;
    String eventLine = "EVENT|" + cleanField(eventText);

    Serial.println(eventLine);
    sendRemoteLine(eventLine);

    String message = "Tostador: " + eventText;
    if (processId.length()) message += "\nProceso: " + processId;
    if (selectedProfile >= 0 && selectedProfile < profileCount) {
        message += "\nPerfil: " + profiles[selectedProfile].name;
    }
    queueTelegram(message);
}

String buildTelemetry() {
    String line;
    line.reserve(512);

    line += "TEMP=";
    line += temperatureValid ? String(temperatureC, 1) : "nan";
    // Se conserva TARGET por compatibilidad con la interfaz PC.
    // "nan" indica que ya no existe una temperatura objetivo por etapa.
    line += ";TARGET=nan";
    line += ";STAGE=" + String(processActiveOrPaused() ? currentStage + 1 : 0);
    line += ";STAGES=";
    line += (selectedProfile >= 0 && selectedProfile < profileCount)
        ? String(profiles[selectedProfile].stageCount) : "0";
    line += ";ELAPSED=" + String(processElapsedMs);
    line += ";REMAINING=" + String(totalRemainingMs());
    line += ";HEATER=" + String(heaterOn ? "ON" : "OFF");
    line += ";MOTOR=" + String(motorOn ? "ON" : "OFF");
    line += ";FAN=" + String(fanOn ? "ON" : "OFF");
    line += ";STATE=" + stateName(processState);
    line += ";PROFILE=" + cleanField(selectedProfileName());
    line += ";PROCESS_ID=" + processId;
    line += ";ERROR=" + cleanField(errorCode);
    line += ";DHT_VALID=" + String(dhtValid ? 1 : 0);
    line += ";AMBIENT_TEMP=" + (dhtValid ? String(ambientTemperatureC, 1) : "nan");
    line += ";HUMIDITY=" + (dhtValid ? String(humidityPercent, 1) : "nan");
    line += ";PHASE=" + String((processState == STATE_COOLING || (processState == STATE_PAUSED && stageRemainingMs == 0 && coolingRemainingMs > 0)) ? "COOLING" : (processRunning() || processState == STATE_PAUSED ? "ROASTING" : "IDLE"));
    line += ";PROFILE_INDEX=" + String(sequenceCount ? sequenceIndex + 1 : 0);
    line += ";PROFILE_COUNT=" + String(sequenceCount);
    line += ";COOLING_REMAINING=" + String(coolingRemainingMs);
    line += ";COOLING_DURATION=" + String(coolingDurationMs);

    return line;
}

void sendTelemetry() {
    String line = buildTelemetry();
    Serial.println(line);
    sendRemoteLine(line);
}

void sendSync() {
    String sync;
    sync.reserve(384);
    sync = "SYNC|PROCESS_ID=";
    sync += processId;
    sync += ";STATE=" + stateName(processState);
    sync += ";PROFILE=" + cleanField(selectedProfileName());
    sync += ";STAGE=" + String(processActiveOrPaused() ? currentStage + 1 : 0);
    sync += ";STAGES=";
    sync += (selectedProfile >= 0 && selectedProfile < profileCount)
        ? String(profiles[selectedProfile].stageCount) : "0";
    sync += ";ELAPSED=" + String(processElapsedMs);
    sync += ";REMAINING=" + String(totalRemainingMs());
    sync += ";ERROR=" + cleanField(errorCode);
    sync += ";PHASE=" + String((processState == STATE_COOLING || (processState == STATE_PAUSED && stageRemainingMs == 0 && coolingRemainingMs > 0)) ? "COOLING" : (processRunning() || processState == STATE_PAUSED ? "ROASTING" : "IDLE"));
    sync += ";PROFILE_INDEX=" + String(sequenceCount ? sequenceIndex + 1 : 0);
    sync += ";PROFILE_COUNT=" + String(sequenceCount);
    sync += ";COOLING_REMAINING=" + String(coolingRemainingMs);

    sendRemoteLine(sync);
    sendRemoteLine(buildTelemetry());
}

// ============================================================
// CONTROL DEL PROCESO
// ============================================================

String makeProcessId() {
    uint64_t mac = ESP.getEfuseMac();
    uint32_t suffix = (uint32_t)(mac & 0xFFFFFFFF) ^ millis() ^ esp_random();
    char id[20];
    snprintf(id, sizeof(id), "%08lX", (unsigned long)suffix);
    return String(id);
}

void setFault(const String& code) {
    if (processState == STATE_FAULT) return;

    processState = STATE_FAULT;
    errorCode = code;
    allActuatorsOff();
    saveProcess();
    emitEvent("FALLA: " + code);
}

bool validateStartSafety() {
    if (!temperatureValid || isnan(temperatureC) || lastGoodTemperatureMs == 0 || millis() - lastGoodTemperatureMs > 2000) {
        sendRemoteLine("NACK:TEMPERATURE_SENSOR_INVALID"); return false;
    }
    if (temperatureC >= MAX_SAFE_TEMP_C) { sendRemoteLine("NACK:OVERTEMPERATURE"); return false; }
    return true;
}

void beginSequenceProfile() {
    if (sequenceIndex >= sequenceCount) return;
    selectedProfile = findProfileById(sequenceProfileIds[sequenceIndex]);
    if (selectedProfile < 0 || profiles[selectedProfile].stageCount == 0) { setFault("PERFIL_SECUENCIA_INVALIDO"); return; }
    currentStage = 0;
    stageRemainingMs = profiles[selectedProfile].stages[0].durationSec * 1000UL;
    coolingRemainingMs = 0;
    stageHolding = true;
    processState = STATE_HOLDING;
    stageStartedMs = millis(); lastProcessTickMs = millis();
    applyActuators(); saveProcess();
    emitEvent("INICIO DE PERFIL " + profiles[selectedProfile].name);
}

void startSequence() {
    if (processRunning() || processState == STATE_PAUSED) { sendRemoteLine("NACK:PROCESS_ALREADY_ACTIVE"); return; }
    if (processState == STATE_FAULT) { sendRemoteLine("NACK:RESET_REQUIRED"); return; }
    if (sequenceCount == 0 || sequenceCount > MAX_PROFILES) { sendRemoteLine("NACK:NO_SEQUENCE"); return; }
    for (uint8_t i = 0; i < sequenceCount; ++i) {
        int idx = findProfileById(sequenceProfileIds[i]);
        if (idx < 0 || profiles[idx].stageCount == 0) { sendRemoteLine("NACK:SEQUENCE_PROFILE_NOT_FOUND"); return; }
    }
    if (!validateStartSafety()) return;
    processId = makeProcessId(); sequenceIndex = 0; processElapsedMs = 0;
    currentStage = 0; stageHolding = true; errorCode = ""; recoveredAfterRestart = false;
    beginSequenceProfile();
    sendRemoteLine("ACK:START_SEQUENCE|" + processId);
}

void startProcess() {
    if (processRunning()) { sendRemoteLine("ACK:ALREADY_RUNNING|" + processId); return; }
    if (processState == STATE_PAUSED) { sendRemoteLine("NACK:PROCESS_PAUSED_USE_RESUME"); return; }
    if (processState == STATE_FAULT) { sendRemoteLine("NACK:RESET_REQUIRED"); return; }
    if (selectedProfile < 0 || selectedProfile >= profileCount) { sendRemoteLine("NACK:NO_PROFILE"); return; }
    sequenceCount = 1; sequenceIndex = 0; sequenceProfileIds[0] = profiles[selectedProfile].id;
    // START heredado conserva el comportamiento de un solo perfil y sin enfriamiento configurado.
    coolingDurationMs = 0;
    startSequence();
}

void pauseProcess() {
    if (!processRunning()) {
        sendRemoteLine("NACK:NOT_RUNNING");
        return;
    }

    processState = STATE_PAUSED;
    recoveredAfterRestart = false; // Pausa solicitada por el operador.
    applyActuators();
    saveProcess();
    emitEvent("PROCESO PAUSADO");
    sendRemoteLine("ACK:PAUSE");
}

void resumeProcess() {
    if (processState != STATE_PAUSED) { sendRemoteLine("NACK:NOT_PAUSED"); return; }
    if (sequenceCount == 0 || sequenceIndex >= sequenceCount) { sendRemoteLine("NACK:INVALID_SAVED_SEQUENCE"); return; }
    if (selectedProfile < 0 || selectedProfile >= profileCount) { sendRemoteLine("NACK:PROFILE_NOT_FOUND"); return; }
    // Una pausa de enfriamiento se identifica porque la etapa de tueste ya terminó.
    // Esto funciona tanto para una pausa normal como después de reiniciar la Estación.
    bool wasCooling = (stageRemainingMs == 0 && coolingRemainingMs > 0);
    if (!wasCooling && (!temperatureValid || isnan(temperatureC) || lastGoodTemperatureMs == 0 || millis() - lastGoodTemperatureMs > 2000)) {
        sendRemoteLine("NACK:TEMPERATURE_SENSOR_INVALID"); return;
    }
    if (!wasCooling && temperatureValid && temperatureC >= MAX_SAFE_TEMP_C) { sendRemoteLine("NACK:OVERTEMPERATURE"); return; }
    processState = wasCooling ? STATE_COOLING : STATE_HOLDING;
    stageHolding = !wasCooling;
    recoveredAfterRestart = false;
    stageStartedMs = millis(); lastProcessTickMs = millis(); errorCode = "";
    applyActuators(); saveProcess(); emitEvent("PROCESO REANUDADO");
    sendRemoteLine("ACK:RESUME|" + processId);
}

void stopProcess() {
    if (!processActiveOrPaused()) {
        sendRemoteLine("NACK:NO_ACTIVE_PROCESS");
        return;
    }

    processState = STATE_STOPPED;
    recoveredAfterRestart = false;
    errorCode = "";
    allActuatorsOff();
    saveProcess();
    emitEvent("PROCESO DETENIDO");
    sendRemoteLine("ACK:STOP");
}

void resetProcess() {
    if (processRunning() || processState == STATE_PAUSED) {
        sendRemoteLine("NACK:STOP_OR_FINISH_FIRST");
        return;
    }

    processState = STATE_IDLE;
    recoveredAfterRestart = false;
    processId = "";
    currentStage = 0;
    stageRemainingMs = 0;
    processElapsedMs = 0;
    stageHolding = false;
    sequenceCount = 0; sequenceIndex = 0;
    coolingDurationMs = 0; coolingRemainingMs = 0;
    errorCode = "";
    allActuatorsOff();
    saveProcess();
    sendRemoteLine("ACK:RESET");
    emitEvent("ESTACION LISTA PARA UN NUEVO PROCESO");
}

void finishSequence() {
    processState = STATE_FINISHED;
    stageRemainingMs = 0; coolingRemainingMs = 0;
    allActuatorsOff(); saveProcess();
    emitEvent("SECUENCIA DE TUESTE Y ENFRIAMIENTO FINALIZADA");
    queueTelegram("PROCESO FINALIZADO\nProceso: " + processId + "\nDuracion: " + formatTime(processElapsedMs));
    sendRemoteLine("ACK:FINISHED|" + processId);
}

void advanceStage() {
    if (selectedProfile < 0 || selectedProfile >= profileCount) { setFault("PERFIL_INVALIDO"); return; }
    RoastProfile &p = profiles[selectedProfile];
    currentStage++;
    if (currentStage < p.stageCount) {
        stageRemainingMs = p.stages[currentStage].durationSec * 1000UL;
        stageHolding = true; stageStartedMs = millis(); processState = STATE_HOLDING;
        saveProcess(); emitEvent("INICIO DE ETAPA " + String(currentStage + 1)); return;
    }
    // Al terminar cada perfil se enfria la misma carga antes de continuar.
    processState = STATE_COOLING;
    stageRemainingMs = 0;
    coolingRemainingMs = coolingDurationMs;
    stageStartedMs = millis();
    applyActuators(); saveProcess();
    emitEvent("PERFIL FINALIZADO; INICIA ENFRIAMIENTO");
    if (coolingRemainingMs == 0) finishCoolingPhase();
}

void finishCoolingPhase() {
    if (sequenceIndex + 1 < sequenceCount) {
        sequenceIndex++;
        beginSequenceProfile();
    } else {
        finishSequence();
    }
}

void updateProcess() {
    uint32_t now = millis();
    uint32_t dt = now - lastProcessTickMs;
    lastProcessTickMs = now;
    if (!processRunning()) { applyActuators(); return; }

    processElapsedMs += dt;
    if (processState == STATE_COOLING) {
        if (dt >= coolingRemainingMs) coolingRemainingMs = 0;
        else coolingRemainingMs -= dt;
        applyActuators();
        if (coolingRemainingMs == 0) finishCoolingPhase();
    } else {
        if (selectedProfile < 0 || selectedProfile >= profileCount || currentStage >= profiles[selectedProfile].stageCount) { setFault("PERFIL_O_ETAPA_INVALIDA"); return; }
        if (dt >= stageRemainingMs) stageRemainingMs = 0; else stageRemainingMs -= dt;
        if (!temperatureValid || isnan(temperatureC)) {
            if (lastGoodTemperatureMs == 0 || now - lastGoodTemperatureMs > 2000) { setFault("TERMOPAR_DESCONECTADO"); return; }
        } else if (temperatureC >= MAX_SAFE_TEMP_C) { setFault("SOBRETEMPERATURA"); return; }
        if (stageRemainingMs == 0) advanceStage();
        applyActuators();
    }
    if (now - lastPersistMs >= PERSIST_INTERVAL_MS) saveProcess();
}

// ============================================================
// COMANDOS TCP DESDE ESP32 TOSTADOR
// ============================================================

bool receiveSequence(String line) {
    // SEQUENCE|cooling_seconds|profile_id_1;profile_id_2;...
    if (processActiveOrPaused()) return false;
    String rest = line.substring(9);
    String coolingText = takeField(rest, '|');
    if (!coolingText.length()) return false;
    uint32_t seconds = (uint32_t)strtoul(coolingText.c_str(), nullptr, 10);
    if (seconds > 86400UL) return false;
    String ids[MAX_PROFILES]; uint8_t count = 0;
    while (rest.length() && count < MAX_PROFILES) {
        String id = takeField(rest, ';'); id.trim();
        if (!id.length() || findProfileById(id) < 0) return false;
        for (uint8_t j = 0; j < count; ++j) if (ids[j] == id) return false;
        ids[count++] = id;
    }
    if (rest.length() || count == 0) return false;
    sequenceCount = count; sequenceIndex = 0;
    for (uint8_t i = 0; i < count; ++i) sequenceProfileIds[i] = ids[i];
    coolingDurationMs = seconds * 1000UL; coolingRemainingMs = 0;
    selectedProfile = findProfileById(sequenceProfileIds[0]);
    preferences.putString("selectedProfile", sequenceProfileIds[0]);
    saveProcess();
    return true;
}

void processRemoteCommand(String line) {
    line.trim(); if (!line.length()) return;
    logLine("TCP RX: " + line);
    if (line.startsWith("PROFILE|")) {
        if (processActiveOrPaused()) { sendRemoteLine("NACK:PROFILE_LOCKED_DURING_PROCESS"); return; }
        bool ok = receiveProfile(line); sendRemoteLine(ok ? "ACK:PROFILE_STORED" : "NACK:INVALID_PROFILE"); return;
    }
    if (line.startsWith("SEQUENCE|")) {
        bool ok = receiveSequence(line); sendRemoteLine(ok ? "ACK:SEQUENCE_STORED" : "NACK:INVALID_SEQUENCE"); return;
    }
    if (line == "START_SEQUENCE") { startSequence(); return; }
    if (line.startsWith("SELECT|")) {
        bool ok = selectProfileById(line.substring(7)); sendRemoteLine(ok ? "ACK:SELECT" : "NACK:PROFILE_NOT_FOUND_OR_LOCKED"); return;
    }
    if (line == "START") startProcess();
    else if (line.startsWith("START|")) {
        String id = line.substring(6);
        if (processActiveOrPaused()) { sendRemoteLine("NACK:PROCESS_ALREADY_ACTIVE"); return; }
        if (!selectProfileById(id)) { sendRemoteLine("NACK:PROFILE_NOT_FOUND_OR_LOCKED"); return; }
        startProcess();
    } else if (line == "PAUSE") pauseProcess();
    else if (line == "RESUME") resumeProcess();
    else if (line == "STOP") stopProcess();
    else if (line == "RESET") resetProcess();
    else if (line == "STATUS" || line == "SYNC") sendSync();
    else if (line == "PING") sendRemoteLine("PONG");
    else sendRemoteLine("NACK:UNKNOWN_COMMAND");
}

void handleSerialCommands() {
    while (Serial.available()) {
        char c = (char)Serial.read();

        if (c == '\n') {
            String line = serialRxBuffer;
            serialRxBuffer.remove(0);
            line.trim();
            if (line.length()) {
                logLine("SERIAL RX: " + line);
                processRemoteCommand(line);
            }
        } else if (c != '\r' && serialRxBuffer.length() < RX_BUFFER_CAPACITY) {
            serialRxBuffer += c;
        } else if (serialRxBuffer.length() >= RX_BUFFER_CAPACITY) {
            serialRxBuffer.remove(0);
            logLine("Comando serial demasiado largo");
        }
    }
}

void handleTcpServer() {
    if (!remoteClient || !remoteClient.connected()) {
        if (remoteClient) remoteClient.stop();

        WiFiClient incoming = tcpServer.available();
        if (incoming) {
            remoteClient = incoming;
            remoteClient.setNoDelay(true);
            remoteClient.setTimeout(20);
            remoteRxBuffer = "";

            sendRemoteLine("HELLO|ESTACION_TOSTADOR|1");
            sendSync();
            logLine("ESP32 Tostador conectado");
        }
    }

    if (!remoteClient || !remoteClient.connected()) return;

    while (remoteClient.available()) {
        char c = (char)remoteClient.read();

        if (c == '\n') {
            String line = remoteRxBuffer;
            remoteRxBuffer.remove(0);
            processRemoteCommand(line);
        } else if (c != '\r' && remoteRxBuffer.length() < RX_BUFFER_CAPACITY) {
            remoteRxBuffer += c;
        } else if (remoteRxBuffer.length() >= RX_BUFFER_CAPACITY) {
            remoteRxBuffer.remove(0);
            sendRemoteLine("NACK:COMMAND_TOO_LONG");
        }
    }
}

// ============================================================
// WIFI
// ============================================================

void scanWiFiNetworks() {
    logLine("ESCANEANDO REDES WIFI...");

    int networks = WiFi.scanNetworks(false, true);
    bool targetFound = false;

    if (networks < 0) {
        logLine("No fue posible completar el escaneo Wi-Fi");
        return;
    }

    for (int i = 0; i < networks; i++) {
        String ssid = WiFi.SSID(i);
        Serial.print("WIFI_RED=");
        Serial.print(ssid);
        Serial.print(";RSSI=");
        Serial.print(WiFi.RSSI(i));
        Serial.print(";CANAL=");
        Serial.println(WiFi.channel(i));

        if (ssid == WIFI_SSID) targetFound = true;
    }

    logLine(targetFound
        ? "RED CONFIGURADA DETECTADA"
        : "AVISO: NO SE DETECTO EL SSID CONFIGURADO");

    WiFi.scanDelete();
}

void updateWiFi() {
    if (WiFi.status() == WL_CONNECTED) {
        if (!wifiWasConnected) {
            wifiWasConnected = true;
            logLine("WIFI CONECTADO; IP=" + WiFi.localIP().toString());
            if (telegramConfigured() && !telegramStartupNotificationQueued) {
                queueTelegram("ESTACION DE TOSTADO CONECTADA\nIP: " +
                              WiFi.localIP().toString() +
                              "\nPuerto TCP: " + String(TCP_PORT));
                telegramStartupNotificationQueued = true;
            }
        }
        return;
    }

    if (wifiWasConnected) {
        wifiWasConnected = false;
        logLine("WIFI DESCONECTADO; se conserva el proceso local");
    }

    uint32_t now = millis();
    if (now - lastWifiAttemptMs < WIFI_RETRY_MS) return;

    lastWifiAttemptMs = now;
    logLine("Intentando reconectar Wi-Fi: " + String(WIFI_SSID));

    // La estacion sigue ejecutando el proceso aunque Wi-Fi no este disponible.
    WiFi.disconnect(false, false);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
}
// ============================================================
// PANTALLA: PANEL INFORMATIVO (SIN TOUCH NI BOTONES)
// ============================================================

void drawText(int x, int y, const char* value, uint16_t color, uint8_t size = 1) {
    gfx->setTextColor(color);
    gfx->setTextSize(size);
    gfx->setCursor(x, y);
    gfx->print(value);
}

void drawText(int x, int y, const String& value, uint16_t color, uint8_t size = 1) {
    gfx->setTextColor(color);
    gfx->setTextSize(size);
    gfx->setCursor(x, y);
    gfx->print(value);
}

String screenEventText() {
    if (processState == STATE_FAULT) {
        return "FALLA: " + errorCode;
    }
    if (processState == STATE_HEATING || processState == STATE_HOLDING) {
        return "PROCESO EN CURSO";
    }
    if (processState == STATE_COOLING) {
        return "ENFRIAMIENTO";
    }
    if (processState == STATE_PAUSED) {
        return "PROCESO PAUSADO";
    }
    if (processState == STATE_STOPPED) {
        return "PROCESO DETENIDO";
    }
    if (processState == STATE_FINISHED) {
        return "TOSTADO FINALIZADO";
    }
    if (lastEvent.length()) {
        return lastEvent;
    }
    return "ESTACION LISTA";
}

uint16_t screenStateColor() {
    switch (processState) {
        case STATE_HEATING:
        case STATE_HOLDING: return GREEN;
        case STATE_COOLING: return CYAN;
        case STATE_PAUSED: return ORANGE;
        case STATE_FAULT: return RED;
        case STATE_FINISHED: return GREEN;
        case STATE_STOPPED: return ORANGE;
        default: return CYAN;
    }
}

void drawScreen() {
    gfx->fillScreen(BLACK);

    // Encabezado.
    gfx->fillRect(0, 0, 172, 28, DARK_BLUE);
    drawText(8, 8, "ESTACION TOSTADOR", WHITE, 1);

    // Estado principal.
    gfx->fillRoundRect(6, 35, 160, 28, 5, DARK_BLUE);
    gfx->drawRoundRect(6, 35, 160, 28, 5, screenStateColor());
    drawText(12, 45, stateName(processState), screenStateColor(), 2);

    // Temperatura actual: solo supervision, ya no existe objetivo por etapa.
    gfx->drawRoundRect(6, 70, 160, 76, 6, GREY);
    drawText(12, 77, "TEMPERATURA ACTUAL", GREY);
    if (temperatureValid) {
        drawText(12, 96, String(temperatureC, 1) + " C", YELLOW, 3);
        drawText(12, 130, "CONTROL POR TIEMPO", CYAN);
    } else {
        drawText(12, 100, "SIN LECTURA", RED, 2);
        drawText(12, 130, "REVISAR TERMOPAR", RED);
    }

    // Perfil seleccionado.
    gfx->drawRoundRect(6, 153, 160, 39, 6, GREY);
    drawText(12, 159, "PERFIL", GREY);
    String profileLabel = selectedProfileName();
    if (profileLabel.length() > 23) profileLabel = profileLabel.substring(0, 23);
    drawText(12, 176, profileLabel, WHITE);

    // Etapa y tiempo.
    gfx->drawRoundRect(6, 199, 160, 43, 6, GREY);
    String stageText = "ETAPA ";
    stageText += processActiveOrPaused() ? String(currentStage + 1) : "-";
    stageText += "/";
    stageText += (selectedProfile >= 0 && selectedProfile < profileCount)
        ? String(profiles[selectedProfile].stageCount) : "-";
    drawText(12, 207, stageText, WHITE);
    drawText(12, 225, String(processState == STATE_COOLING ? "ENFRIA " : "RESTANTE ") + formatTime(processState == STATE_COOLING ? coolingRemainingMs : totalRemainingMs()), CYAN);

    // Estado de salidas.
    drawText(8, 251, "CALOR", GREY);
    drawText(49, 251, heaterOn ? "ON" : "OFF", heaterOn ? GREEN : RED);
    drawText(88, 251, "MOTOR", GREY);
    drawText(135, 251, motorOn ? "ON" : "OFF", motorOn ? GREEN : RED);
    drawText(8, 267, "VENTILADOR", GREY);
    drawText(83, 267, fanOn ? "ON" : "OFF", fanOn ? GREEN : RED);

    // Mensaje del último cambio de estado.
    gfx->fillRoundRect(6, 286, 160, 20, 4, DARK_BLUE);
    String eventText = screenEventText();
    if (eventText.length() > 25) eventText = eventText.substring(0, 25);
    drawText(10, 293, eventText, screenStateColor());

    // Conectividad.
    gfx->fillRect(0, 311, 172, 9, BLACK);
    if (WiFi.status() != WL_CONNECTED) {
        drawText(7, 311, "SIN WIFI", RED);
    } else if (remoteClient && remoteClient.connected()) {
        drawText(7, 311, "REMOTO CONECTADO", GREEN);
    } else {
        drawText(7, 311, "MODO AUTONOMO", CYAN);
    }
}

// ============================================================
// INICIALIZACION
// ============================================================

public:

ControladorEstacion() {
    remoteRxBuffer.reserve(RX_BUFFER_CAPACITY);
    serialRxBuffer.reserve(RX_BUFFER_CAPACITY);
}

void iniciar() {
    Serial.begin(115200);
    delay(800);

    logLine("INICIANDO ESP32-S3 ESTACION");

    // Preparar primero el nivel de apagado y despues habilitar las salidas.
    // Con relevadores activos en LOW, HIGH representa apagado.
    if (RELAY_ACTIVE_LOW) {
        digitalWrite(RELAY_HEATER, HIGH);
        digitalWrite(RELAY_MOTOR, HIGH);
        digitalWrite(RELAY_FAN, HIGH);
        digitalWrite(RELAY_SPARE, HIGH);
    } else {
        digitalWrite(RELAY_HEATER, LOW);
        digitalWrite(RELAY_MOTOR, LOW);
        digitalWrite(RELAY_FAN, LOW);
        digitalWrite(RELAY_SPARE, LOW);
    }
    pinMode(RELAY_HEATER, OUTPUT);
    pinMode(RELAY_MOTOR, OUTPUT);
    pinMode(RELAY_FAN, OUTPUT);
    pinMode(RELAY_SPARE, OUTPUT);
    // Inicializar relevadores y sensores mediante sus clases.
    sistemaControl.iniciar();
    sistemaControl.apagarTodo();
    for (Sensor* sensor : sensores) {
    if (sensor != nullptr) {
        sensor->iniciar();
    }
}

    heaterOn = actuadorCalefactor.getEstado();
    motorOn = actuadorMotor.getEstado();
    fanOn = actuadorVentilador.getEstado();

    logLine("Sensores y actuadores inicializados mediante clases");
    logLine("DHT22 iniciado en GPIO=" + String(DHT_PIN));

    // LCD.
    pinMode(LCD_BL, OUTPUT);
    digitalWrite(LCD_BL, HIGH);

    if (!gfx->begin()) {
        logLine("ERROR_LCD");
        while (true) {
            allActuatorsOff();
            delay(1000);
        }
    }

    gfx->fillScreen(BLACK);
    drawText(10, 140, "INICIANDO...", WHITE, 2);

    // NVS.
    preferences.begin("tostador", false);
    loadProfiles();
    restoreProcess();
    loadTelegramQueue();

    // Wi-Fi: ESP32-S3 utiliza redes de 2.4 GHz.
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.setAutoReconnect(true);
    WiFi.setHostname("Tostador-Estacion");

    // Se evita el escaneo sincrono: Wi-Fi conecta directamente sin bloquear
    // el arranque ni retrasar la disponibilidad del control autonomo.
    logLine("CONECTANDO A WIFI: " + String(WIFI_SSID));
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    lastWifiAttemptMs = millis();

    tcpServer.begin();
    tcpServer.setNoDelay(true);
    serverStarted = true;

    lastProcessTickMs = millis();
    lastPersistMs = millis();

    drawScreen();

    logLine("ESTACION LISTA");
    logLine("TCP PORT=" + String(TCP_PORT));
    logLine("Perfiles cargados=" + String(profileCount));
    logLine("DHT22 GPIO=" + String(DHT_PIN));
    logLine("MAX6675 SCK=" + String(MAX6675_SCK) +
            " CS=" + String(MAX6675_CS) +
            " SO=" + String(MAX6675_SO));
    logLine("RELES: HEATER=" + String(RELAY_HEATER) +
            " MOTOR=" + String(RELAY_MOTOR) +
            " FAN=" + String(RELAY_FAN));
    logLine(telegramConfigured()
            ? "TELEGRAM: credenciales configuradas; esperando Wi-Fi"
            : "TELEGRAM: FALTA BOT_TOKEN o CHAT_ID en main.cpp");
    logLine("WIFI: esperando asociacion; SSID=" + String(WIFI_SSID));
}

// ============================================================
// BUCLE PRINCIPAL
// ============================================================

void actualizar() {
    updateWiFi();
    updateTemperature();
    updateDHT();

    // El proceso local no depende de que exista un cliente TCP.
    updateProcess();

    // La PC puede enviar los mismos comandos por USB serial.
    handleSerialCommands();

    if (WiFi.status() == WL_CONNECTED) {
        handleTcpServer();
    }

    uint32_t now = millis();

    // Priorizar la pantalla: se refresca cada 500 ms antes de tareas
    // de red que puedan tardar varios segundos.
    if (now - lastUiMs >= UI_INTERVAL_MS) {
        lastUiMs = now;
        drawScreen();
    }

    if (now - lastTelemetryMs >= TELEMETRY_INTERVAL_MS) {
        lastTelemetryMs = now;
        sendTelemetry();
    }

    // HTTPS es bloqueante. No enviar Telegram durante el tostado para
    // evitar congelar la pantalla mientras el proceso esta en marcha.
    // Las notificaciones pendientes se envian al terminar o quedar pausado.
    if (WiFi.status() == WL_CONNECTED && !processRunning()) {
        processTelegramQueue();
    }

    delay(2);
}
};

ControladorEstacion firmware;

void setup() { firmware.iniciar(); }
void loop() { firmware.actualizar(); }
