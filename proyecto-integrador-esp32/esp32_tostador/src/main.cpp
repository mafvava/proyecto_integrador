#include <Arduino.h>
#include <WiFi.h>

#if __has_include("Secrets.h")
#include "Secrets.h"
#else
#define SECRET_WIFI_SSID "CAMBIA_TU_WIFI"
#define SECRET_WIFI_PASSWORD "CAMBIA_TU_PASSWORD"
#endif

class ControladorPuente {
private:

// ============================================================
// CONFIGURACION DE RED
// ============================================================

const char* WIFI_SSID = SECRET_WIFI_SSID;
const char* WIFI_PASSWORD = SECRET_WIFI_PASSWORD;

// Debe coincidir con la IP REAL que muestra la ESP32-S3 Estacion.
IPAddress ESTACION_IP{172, 21, 166, 11};

static constexpr uint16_t ESTACION_PORT = 4210;
static constexpr uint16_t PC_PORT = 4211;

// ============================================================
// TIEMPOS Y LIMITES
// ============================================================

static constexpr uint32_t WIFI_RETRY_MS = 10000;
static constexpr uint32_t ESTACION_RETRY_MS = 3000;
static constexpr uint32_t LOG_INTERVAL_MS = 5000;
// Limite amplio para telemetria y respuestas completas de la Estacion.
static constexpr size_t MAX_LINE_LENGTH = 1024;

// ============================================================
// COMUNICACIONES
// ============================================================

WiFiServer pcServer{PC_PORT};
WiFiClient pcClient;
WiFiClient estacionClient;

String pcRxBuffer;
String estacionRxBuffer;

bool pcServerStarted = false;
bool wifiWasConnected = false;
bool pcLineOverflow = false;
bool estacionLineOverflow = false;

uint32_t lastWifiAttemptMs = 0;
uint32_t lastEstacionAttemptMs = 0;
uint32_t lastLogMs = 0;

// ============================================================
// REGISTRO SERIAL
// ============================================================

void logLine(const String& message) {
    Serial.print("[TOSTADOR] ");
    Serial.println(message);
}

// ============================================================
// ENVIO DE LINEAS TCP
// ============================================================

bool sendLine(WiFiClient& client, const String& line) {
    if (!client || !client.connected()) {
        return false;
    }

    size_t expected = line.length() + 1;
    size_t written = client.print(line);
    written += client.print('\n');

    return written == expected;
}

void closePCConnection() {
    if (pcClient) {
        pcClient.stop();
    }

    pcRxBuffer = "";
    pcLineOverflow = false;
}

void closeEstacionConnection() {
    if (estacionClient) {
        estacionClient.stop();
    }

    estacionRxBuffer = "";
    estacionLineOverflow = false;
}

void sendToPC(const String& line) {
    if (!pcClient || !pcClient.connected()) {
        return;
    }

    if (!sendLine(pcClient, line)) {
        logLine("Error enviando respuesta a la PC");
        closePCConnection();
    }
}

// ============================================================
// SERVIDOR TCP PARA LA PC
// ============================================================

void startPCServer() {
    if (WiFi.status() != WL_CONNECTED || pcServerStarted) {
        return;
    }

    pcServer.begin();
    pcServer.setNoDelay(true);
    pcServerStarted = true;

    logLine("Servidor TCP para PC iniciado");
    logLine("Puerto PC: " + String(PC_PORT));
    logLine("IP del Tostador: " + WiFi.localIP().toString());
}

// ============================================================
// WIFI
// ============================================================

void updateWiFi() {
    if (WiFi.status() == WL_CONNECTED) {
        if (!wifiWasConnected) {
            wifiWasConnected = true;
            logLine("Wi-Fi conectado");
            logLine("IP del Tostador: " + WiFi.localIP().toString());
            startPCServer();
        }
        return;
    }

    if (wifiWasConnected) {
        wifiWasConnected = false;
        logLine("Wi-Fi desconectado");

        closeEstacionConnection();
        closePCConnection();

        if (pcServerStarted) {
            pcServer.end();
            pcServerStarted = false;
        }
    }

    uint32_t now = millis();
    if (now - lastWifiAttemptMs < WIFI_RETRY_MS) {
        return;
    }

    lastWifiAttemptMs = now;
    logLine("Intentando reconectar al Wi-Fi");
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
}

// ============================================================
// CONEXION CON LA ESP32-S3 ESTACION
// ============================================================

void connectToEstacion() {
    if (WiFi.status() != WL_CONNECTED) {
        return;
    }

    if (estacionClient && estacionClient.connected()) {
        return;
    }

    uint32_t now = millis();
    if (now - lastEstacionAttemptMs < ESTACION_RETRY_MS) {
        return;
    }

    lastEstacionAttemptMs = now;
    closeEstacionConnection();

    logLine("Conectando con Estacion " + ESTACION_IP.toString() + ":" + String(ESTACION_PORT));

    if (estacionClient.connect(ESTACION_IP, ESTACION_PORT, 2000)) {
        estacionClient.setNoDelay(true);
        estacionRxBuffer = "";
        estacionLineOverflow = false;

        logLine("Conexion TCP con Estacion establecida");

        // Al conectar solo se consulta el estado actual.
        // Nunca iniciar ni reiniciar un proceso desde el puente.
        if (!sendLine(estacionClient, "SYNC")) {
            logLine("No se pudo enviar SYNC a Estacion");
            closeEstacionConnection();
        } else {
            logLine("SYNC enviado a Estacion");
        }
    } else {
        logLine("Estacion no disponible; se intentara nuevamente");
        closeEstacionConnection();
    }
}

void checkEstacionConnection() {
    if (estacionClient && estacionClient.connected()) {
        return;
    }

    if (estacionClient) {
        logLine("Conexion con Estacion perdida");
    }

    closeEstacionConnection();
    connectToEstacion();
}

// ============================================================
// CONEXION DE LA PC
// ============================================================

void acceptPCConnection() {
    if (!pcServerStarted || WiFi.status() != WL_CONNECTED) {
        return;
    }

    if (pcClient && pcClient.connected()) {
        return;
    }

    WiFiClient incoming = pcServer.available();
    if (!incoming) {
        return;
    }

    pcClient = incoming;
    pcClient.setNoDelay(true);
    pcRxBuffer = "";
    pcLineOverflow = false;

    logLine("PC conectada");
    sendToPC("HELLO|TOSTADOR_BRIDGE|1");

    // Consultar estado; no ejecutar comandos de proceso.
    if (estacionClient && estacionClient.connected()) {
        if (!sendLine(estacionClient, "SYNC")) {
            sendToPC("NACK:ESTACION_SEND_FAILED");
            closeEstacionConnection();
        }
    } else {
        sendToPC("NACK:ESTACION_OFFLINE");
    }
}

void checkPCConnection() {
    if (pcClient && !pcClient.connected()) {
        logLine("PC desconectada");
        closePCConnection();
    }
}

// ============================================================
// COMANDOS PC -> ESTACION
// ============================================================

void processPCCommand(String line) {
    line.trim();
    if (line.length() == 0) {
        return;
    }

    logLine("PC -> " + line);

    if (line.length() > MAX_LINE_LENGTH) {
        sendToPC("NACK:COMMAND_TOO_LONG");
        logLine("Comando rechazado: excede el limite de longitud");
        return;
    }

    if (!estacionClient || !estacionClient.connected()) {
        sendToPC("NACK:ESTACION_OFFLINE");
        logLine("Comando rechazado: Estacion desconectada");
        return;
    }

    // El Tostador NO interpreta ni modifica PROFILE, SEQUENCE,
    // START_SEQUENCE, PAUSE, RESUME o STOP. Solo los reenvia.
    if (!sendLine(estacionClient, line)) {
        logLine("Fallo al transmitir comando a Estacion");
        sendToPC("NACK:ESTACION_SEND_FAILED");
        closeEstacionConnection();
        return;
    }

    logLine("Comando reenviado a Estacion; esperando respuesta de la Estacion");
}

void readPCData() {
    if (!pcClient || !pcClient.connected()) {
        return;
    }

    while (pcClient.available()) {
        char c = (char)pcClient.read();

        if (c == '\n') {
            if (pcLineOverflow) {
                sendToPC("NACK:COMMAND_TOO_LONG");
            } else {
                processPCCommand(pcRxBuffer);
            }

            pcRxBuffer = "";
            pcLineOverflow = false;
        } else if (c != '\r') {
            if (!pcLineOverflow) {
                if (pcRxBuffer.length() < MAX_LINE_LENGTH) {
                    pcRxBuffer += c;
                } else {
                    pcLineOverflow = true;
                    pcRxBuffer = "";
                }
            }
        }
    }
}

// ============================================================
// RESPUESTAS ESTACION -> PC
// ============================================================

void processEstacionLine(String line) {
    line.trim();
    if (line.length() == 0) {
        return;
    }

    // La Estacion es la autoridad: sus ACK/NACK y telemetria
    // se reenvian a la interfaz sin alterar su contenido.
    logLine("Estacion -> " + line);
    sendToPC(line);
}

void readEstacionData() {
    if (!estacionClient || !estacionClient.connected()) {
        return;
    }

    while (estacionClient.available()) {
        char c = (char)estacionClient.read();

        if (c == '\n') {
            if (!estacionLineOverflow) {
                processEstacionLine(estacionRxBuffer);
            } else {
                logLine("Linea recibida demasiado larga desde Estacion");
                sendToPC("NACK:STATION_RESPONSE_TOO_LONG");
            }

            estacionRxBuffer = "";
            estacionLineOverflow = false;
        } else if (c != '\r') {
            if (!estacionLineOverflow) {
                if (estacionRxBuffer.length() < MAX_LINE_LENGTH) {
                    estacionRxBuffer += c;
                } else {
                    estacionLineOverflow = true;
                    estacionRxBuffer = "";
                }
            }
        }
    }
}

// ============================================================
// MONITOR DE COMUNICACIONES
// ============================================================

void printCommunicationStatus() {
    uint32_t now = millis();
    if (now - lastLogMs < LOG_INTERVAL_MS) {
        return;
    }

    lastLogMs = now;

    String status = "WIFI=";
    status += (WiFi.status() == WL_CONNECTED) ? "CONECTADO" : "DESCONECTADO";
    status += " | ESTACION=";
    status += (estacionClient && estacionClient.connected()) ? "CONECTADA" : "DESCONECTADA";
    status += " | PC=";
    status += (pcClient && pcClient.connected()) ? "CONECTADA" : "DESCONECTADA";

    logLine(status);
}

// ============================================================
// INICIALIZACION
// ============================================================

public:

void iniciar() {
    Serial.begin(115200);
    delay(500);

    logLine("INICIANDO ESP32 TOSTADOR");
    logLine("FUNCION: PUENTE TCP PC <-> ESTACION");
    logLine("Puerto PC: " + String(PC_PORT));
    logLine("Destino Estacion: " + ESTACION_IP.toString() + ":" + String(ESTACION_PORT));

    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.setAutoReconnect(true);
    WiFi.setHostname("ESP32-Tostador");

    logLine("Conectando a Wi-Fi: " + String(WIFI_SSID));
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    lastWifiAttemptMs = millis();
    lastEstacionAttemptMs = millis();
}

// ============================================================
// BUCLE PRINCIPAL
// ============================================================

void actualizar() {
    updateWiFi();

    if (WiFi.status() == WL_CONNECTED) {
        startPCServer();
        checkEstacionConnection();
        acceptPCConnection();
        checkPCConnection();

        // Leer ambos sentidos en cada ciclo para retransmitir
        // inmediatamente comandos, ACK/NACK y telemetria.
        readPCData();
        readEstacionData();

        printCommunicationStatus();
    }

    delay(2);
}
};

ControladorPuente firmware;

void setup() { firmware.iniciar(); }
void loop() { firmware.actualizar(); }
