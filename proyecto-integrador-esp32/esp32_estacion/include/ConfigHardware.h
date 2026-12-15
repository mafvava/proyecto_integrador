#ifndef CONFIG_HARDWARE_H
#define CONFIG_HARDWARE_H

// Pantalla Waveshare ESP32-S3 Touch LCD 1.47
#define LCD_DC       45
#define LCD_CS       21
#define LCD_SCK      38
#define LCD_MOSI     39
#define LCD_RST      40
#define LCD_BL       46

// Sensor MAX6675 (termopar)
#define MAX6675_SCK  8
#define MAX6675_CS   9
#define MAX6675_SO   10

// Sensor ambiental DHT22
#define DHT_PIN      11
#define DHT_TYPE     DHT22

// Relevadores
#define RELAY_HEATER 4
#define RELAY_MOTOR  5
#define RELAY_FAN    6
#define RELAY_SPARE  7
#define RELAY_ACTIVE_LOW true

#endif
