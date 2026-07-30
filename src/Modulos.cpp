// LOTEK BAKARREAN - Implementaciones unificadas de todos los módulos
// Orden: 1) Sensores  2) RTC  3) Consignas  4) Interfaz (encoder)


#include "Modulos.h"

#include <Arduino.h>
#include <Wire.h>
#include <DHT.h>
#include <ScioSense_ENS160.h>
#include <Adafruit_AHTX0.h>
#include <RTClib.h>
#include <U8g2lib.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include "mbedtls/md.h"
#include "esp_random.h"
#include <string.h>
#include <math.h>

// =============================================================================
// 1) SENSORES (DHT22, FC-28, ENS160, AHT21)
// =============================================================================

static DHT dhtInterior(DHT_INTERIOR_PIN, DHT_TYPE);
static DHT dhtExterior(DHT_EXTERIOR_PIN, DHT_TYPE);
static ScioSense_ENS160 ens160;
static Adafruit_AHTX0 aht21;
static const uint8_t FC28_PINS[FC28_NUM] = { 34, 35, 36, 39 };

static float emaTempInt = 0.0f, emaHumInt = 0.0f;
static float emaTempExt = 0.0f, emaHumExt = 0.0f;
static bool emaIntOk = false, emaExtOk = false;

float Sensores_calcularVpd(float temperaturaC, float humedadPct) {
  if (isnan(temperaturaC) || isnan(humedadPct)) return NAN;
  float h = constrain(humedadPct, 0.0f, 100.0f);
  float svp = 0.6108f * expf((17.67f * temperaturaC) / (temperaturaC + 243.5f));
  return (1.0f - h / 100.0f) * svp;
}

void SensoresCultivo_init() {
  Wire.begin(I2C_SDA, I2C_SCL);
  dhtInterior.begin();
  dhtExterior.begin();
  for (int i = 0; i < FC28_NUM; i++)
    pinMode(FC28_PINS[i], INPUT);
  ens160.begin();
  ens160.setMode(ENS160_OPMODE_STD);
  aht21.begin();
  emaIntOk = false;
  emaExtOk = false;
}

LecturaDHT leerDHTInterior() {
  LecturaDHT r = { NAN, NAN, NAN, NAN, NAN, false };
  float h = dhtInterior.readHumidity();
  float t = dhtInterior.readTemperature();
  if (!isnan(h) && !isnan(t)) {
    r.temperatura = t;
    r.humedad = h;
    if (!emaIntOk) {
      emaTempInt = t;
      emaHumInt = h;
      emaIntOk = true;
    } else {
      emaTempInt = 0.96f * emaTempInt + 0.04f * t;
      emaHumInt = 0.96f * emaHumInt + 0.04f * h;
    }
    r.temperaturaAvg = emaTempInt;
    r.humedadAvg = emaHumInt;
    r.vpd = Sensores_calcularVpd(emaTempInt, emaHumInt);
    r.ok = true;
  }
  return r;
}

LecturaDHT leerDHTExterior() {
  LecturaDHT r = { NAN, NAN, NAN, NAN, NAN, false };
  float h = dhtExterior.readHumidity();
  float t = dhtExterior.readTemperature();
  if (!isnan(h) && !isnan(t)) {
    r.temperatura = t;
    r.humedad = h;
    if (!emaExtOk) {
      emaTempExt = t;
      emaHumExt = h;
      emaExtOk = true;
    } else {
      emaTempExt = 0.96f * emaTempExt + 0.04f * t;
      emaHumExt = 0.96f * emaHumExt + 0.04f * h;
    }
    r.temperaturaAvg = emaTempExt;
    r.humedadAvg = emaHumExt;
    r.vpd = Sensores_calcularVpd(emaTempExt, emaHumExt);
    r.ok = true;
  }
  return r;
}

LecturaSuelo leerFC28(uint8_t indice) {
  LecturaSuelo r = { 0, 0, true };
  if (indice >= FC28_NUM) {
    r.ok = false;
    return r;
  }
  uint8_t pin = FC28_PINS[indice];
  r.valorRaw = analogRead(pin);
  r.porcentaje = constrain(
    map(r.valorRaw, FC28_MAX_RAW, FC28_MIN_RAW, 0, 100), 0, 100);
  return r;
}

LecturaAire leerAire() {
  LecturaAire r = { NAN, NAN, 0, 0, 0, false };
  sensors_event_t humidity, temp;
  if (!aht21.getEvent(&humidity, &temp))
    return r;
  r.temp = temp.temperature;
  r.humedad = humidity.relative_humidity;
  ens160.set_envdata(r.temp, r.humedad);
  if (ens160.measure()) {
    r.aqi = ens160.getAQI();
    r.eco2 = ens160.geteCO2();
    r.tvoc = ens160.getTVOC();
    r.ok = true;
  }
  return r;
}

// =============================================================================
// 2) RTC DS3231
// =============================================================================

static RTC_DS3231 rtc;
static bool rtcOk = false;

bool RTC_init() {
  rtcOk = rtc.begin();
  if (rtcOk && rtc.lostPower())
    RTC_ajustarCompilacion();
  return rtcOk;
}

bool RTC_estaOK() {
  if (!rtcOk) return false;
  DateTime n = rtc.now();
  return n.isValid();
}

void RTC_obtener(uint16_t* anio, uint8_t* mes, uint8_t* dia,
                 uint8_t* hora, uint8_t* minuto, uint8_t* segundo) {
  DateTime n = rtc.now();
  if (anio)   *anio   = n.year();
  if (mes)   *mes   = n.month();
  if (dia)   *dia   = n.day();
  if (hora)  *hora  = n.hour();
  if (minuto) *minuto = n.minute();
  if (segundo) *segundo = n.second();
}

void RTC_formatearISO(char* buf, size_t len) {
  if (!buf || len < RTC_ISO_BUF_LEN) return;
  DateTime n = rtc.now();
  snprintf(buf, len, "%04u-%02u-%02u %02u:%02u:%02u",
           (unsigned)n.year(), (unsigned)n.month(), (unsigned)n.day(),
           (unsigned)n.hour(), (unsigned)n.minute(), (unsigned)n.second());
}

float RTC_temperaturaChip() {
  return rtc.getTemperature();
}

void RTC_ajustar(uint16_t anio, uint8_t mes, uint8_t dia,
                 uint8_t hora, uint8_t minuto, uint8_t segundo) {
  rtc.adjust(DateTime(anio, mes, dia, hora, minuto, segundo));
}

void RTC_ajustarCompilacion() {
  rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
}

// =============================================================================
// 3) CONSIGNAS Y AVISOS (variables editables + NVS + bancos veg/flora)
// =============================================================================

#define CONSIGNAS_NVS_NS "consignas"

static float consigna_temp_min = CONSIGNA_DEFAULT_TEMP_MIN;
static float consigna_temp_max = CONSIGNA_DEFAULT_TEMP_MAX;
static float consigna_hum_min = CONSIGNA_DEFAULT_HUM_MIN;
static float consigna_hum_max = CONSIGNA_DEFAULT_HUM_MAX;
static float consigna_co2_max = CONSIGNA_DEFAULT_CO2_MAX;
static uint8_t consignasFase = FASE_VEG;
static bool consignasDirty = false;

// Bancos por fase: [fase][0..4] = tmin,tmax,hmin,hmax,co2
static float consignasBanco[FASE_NUM][5];

static float clampf(float v, float lo, float hi) {
  if (v < lo) return lo;
  if (v > hi) return hi;
  return v;
}

static uint8_t consignasFaseValida(uint8_t f) {
  return (f < FASE_NUM) ? f : FASE_VEG;
}

static void consignasAplicarBancoActivo() {
  uint8_t f = consignasFaseValida(consignasFase);
  consigna_temp_min = consignasBanco[f][0];
  consigna_temp_max = consignasBanco[f][1];
  consigna_hum_min = consignasBanco[f][2];
  consigna_hum_max = consignasBanco[f][3];
  consigna_co2_max = consignasBanco[f][4];
}

static void consignasGuardarActivoEnBanco() {
  uint8_t f = consignasFaseValida(consignasFase);
  consignasBanco[f][0] = consigna_temp_min;
  consignasBanco[f][1] = consigna_temp_max;
  consignasBanco[f][2] = consigna_hum_min;
  consignasBanco[f][3] = consigna_hum_max;
  consignasBanco[f][4] = consigna_co2_max;
}

static void consignasDefaultsBanco(uint8_t fase) {
  switch (fase) {
    case FASE_GERM:
      consignasBanco[FASE_GERM][0] = CONSIGNA_GERM_TEMP_MIN;
      consignasBanco[FASE_GERM][1] = CONSIGNA_GERM_TEMP_MAX;
      consignasBanco[FASE_GERM][2] = CONSIGNA_GERM_HUM_MIN;
      consignasBanco[FASE_GERM][3] = CONSIGNA_GERM_HUM_MAX;
      consignasBanco[FASE_GERM][4] = CONSIGNA_GERM_CO2_MAX;
      break;
    case FASE_FLORA:
      consignasBanco[FASE_FLORA][0] = CONSIGNA_FLORA_TEMP_MIN;
      consignasBanco[FASE_FLORA][1] = CONSIGNA_FLORA_TEMP_MAX;
      consignasBanco[FASE_FLORA][2] = CONSIGNA_FLORA_HUM_MIN;
      consignasBanco[FASE_FLORA][3] = CONSIGNA_FLORA_HUM_MAX;
      consignasBanco[FASE_FLORA][4] = CONSIGNA_FLORA_CO2_MAX;
      break;
    case FASE_MADUR:
      consignasBanco[FASE_MADUR][0] = CONSIGNA_MADUR_TEMP_MIN;
      consignasBanco[FASE_MADUR][1] = CONSIGNA_MADUR_TEMP_MAX;
      consignasBanco[FASE_MADUR][2] = CONSIGNA_MADUR_HUM_MIN;
      consignasBanco[FASE_MADUR][3] = CONSIGNA_MADUR_HUM_MAX;
      consignasBanco[FASE_MADUR][4] = CONSIGNA_MADUR_CO2_MAX;
      break;
    case FASE_VEG:
    default:
      consignasBanco[FASE_VEG][0] = CONSIGNA_DEFAULT_TEMP_MIN;
      consignasBanco[FASE_VEG][1] = CONSIGNA_DEFAULT_TEMP_MAX;
      consignasBanco[FASE_VEG][2] = CONSIGNA_DEFAULT_HUM_MIN;
      consignasBanco[FASE_VEG][3] = CONSIGNA_DEFAULT_HUM_MAX;
      consignasBanco[FASE_VEG][4] = CONSIGNA_DEFAULT_CO2_MAX;
      break;
  }
}

static void consignasClampActivas() {
  consigna_temp_min = clampf(consigna_temp_min, 5.0f, 35.0f);
  consigna_temp_max = clampf(consigna_temp_max, 10.0f, 40.0f);
  consigna_hum_min = clampf(consigna_hum_min, 0.0f, 99.0f);
  consigna_hum_max = clampf(consigna_hum_max, 1.0f, 100.0f);
  consigna_co2_max = clampf(consigna_co2_max, 400.0f, 5000.0f);
  if (consigna_temp_min > consigna_temp_max) consigna_temp_min = consigna_temp_max;
  if (consigna_hum_min > consigna_hum_max) consigna_hum_min = consigna_hum_max;
}

static void Consignas_logActuales(const __FlashStringHelper* prefijo) {
  Serial.print(prefijo);
  Serial.print(F(" fase="));
  Serial.print(Consignas_nombreFase());
  Serial.print(F(" Tmin="));
  Serial.print(consigna_temp_min, 1);
  Serial.print(F(" Tmax="));
  Serial.print(consigna_temp_max, 1);
  Serial.print(F(" Hmin="));
  Serial.print(consigna_hum_min, 1);
  Serial.print(F(" Hmax="));
  Serial.print(consigna_hum_max, 1);
  Serial.print(F(" CO2max="));
  Serial.println(consigna_co2_max, 0);
}

const char* Consignas_nombreFase() {
  switch (consignasFase) {
    case FASE_GERM:  return "GERM";
    case FASE_FLORA: return "FLOR";
    case FASE_MADUR: return "MADU";
    case FASE_VEG:
    default:         return "VEG";
  }
}

uint8_t Consignas_getFase() { return consignasFase; }

void Consignas_setFase(uint8_t fase) {
  fase = consignasFaseValida(fase);
  if (fase == consignasFase) return;
  consignasGuardarActivoEnBanco();
  consignasFase = fase;
  consignasAplicarBancoActivo();
  consignasClampActivas();
  consignasDirty = true;
}

static void consignasLoadBancoPrefs(Preferences& prefs, uint8_t fase,
                                   const char* k0, const char* k1, const char* k2,
                                   const char* k3, const char* k4,
                                   float d0, float d1, float d2, float d3, float d4) {
  consignasBanco[fase][0] = prefs.getFloat(k0, d0);
  consignasBanco[fase][1] = prefs.getFloat(k1, d1);
  consignasBanco[fase][2] = prefs.getFloat(k2, d2);
  consignasBanco[fase][3] = prefs.getFloat(k3, d3);
  consignasBanco[fase][4] = prefs.getFloat(k4, d4);
}

void Consignas_init() {
  for (uint8_t f = 0; f < FASE_NUM; f++)
    consignasDefaultsBanco(f);
  consignasFase = FASE_VEG;

  Preferences prefs;
  if (prefs.begin(CONSIGNAS_NVS_NS, true)) {
    uint8_t ver = prefs.getUChar("fase_v", 1);
    if (ver < 2) {
      // Migración desde esquema de 2 fases (0=VEG, 1=FLORA)
      consignasLoadBancoPrefs(prefs, FASE_VEG,
        "tmin", "tmax", "hmin", "hmax", "co2max",
        CONSIGNA_DEFAULT_TEMP_MIN, CONSIGNA_DEFAULT_TEMP_MAX,
        CONSIGNA_DEFAULT_HUM_MIN, CONSIGNA_DEFAULT_HUM_MAX, CONSIGNA_DEFAULT_CO2_MAX);
      consignasLoadBancoPrefs(prefs, FASE_FLORA,
        "f_tmin", "f_tmax", "f_hmin", "f_hmax", "f_co2max",
        CONSIGNA_FLORA_TEMP_MIN, CONSIGNA_FLORA_TEMP_MAX,
        CONSIGNA_FLORA_HUM_MIN, CONSIGNA_FLORA_HUM_MAX, CONSIGNA_FLORA_CO2_MAX);
      uint8_t oldFase = prefs.getUChar("fase", 0);
      consignasFase = (oldFase == 1) ? FASE_FLORA : FASE_VEG;
    } else {
      consignasFase = consignasFaseValida(prefs.getUChar("fase", FASE_VEG));
      consignasLoadBancoPrefs(prefs, FASE_GERM,
        "g_tmin", "g_tmax", "g_hmin", "g_hmax", "g_co2max",
        CONSIGNA_GERM_TEMP_MIN, CONSIGNA_GERM_TEMP_MAX,
        CONSIGNA_GERM_HUM_MIN, CONSIGNA_GERM_HUM_MAX, CONSIGNA_GERM_CO2_MAX);
      consignasLoadBancoPrefs(prefs, FASE_VEG,
        "tmin", "tmax", "hmin", "hmax", "co2max",
        CONSIGNA_DEFAULT_TEMP_MIN, CONSIGNA_DEFAULT_TEMP_MAX,
        CONSIGNA_DEFAULT_HUM_MIN, CONSIGNA_DEFAULT_HUM_MAX, CONSIGNA_DEFAULT_CO2_MAX);
      consignasLoadBancoPrefs(prefs, FASE_FLORA,
        "f_tmin", "f_tmax", "f_hmin", "f_hmax", "f_co2max",
        CONSIGNA_FLORA_TEMP_MIN, CONSIGNA_FLORA_TEMP_MAX,
        CONSIGNA_FLORA_HUM_MIN, CONSIGNA_FLORA_HUM_MAX, CONSIGNA_FLORA_CO2_MAX);
      consignasLoadBancoPrefs(prefs, FASE_MADUR,
        "m_tmin", "m_tmax", "m_hmin", "m_hmax", "m_co2max",
        CONSIGNA_MADUR_TEMP_MIN, CONSIGNA_MADUR_TEMP_MAX,
        CONSIGNA_MADUR_HUM_MIN, CONSIGNA_MADUR_HUM_MAX, CONSIGNA_MADUR_CO2_MAX);
    }
    prefs.end();
  }

  consignasAplicarBancoActivo();
  consignasClampActivas();
  consignasDirty = false;
  Consignas_logActuales(F("Consignas: cargadas desde NVS."));
}

void Consignas_guardar() {
  if (!consignasDirty) return;
  consignasGuardarActivoEnBanco();
  Preferences prefs;
  if (!prefs.begin(CONSIGNAS_NVS_NS, false)) {
    Serial.println(F("Consignas: error abriendo NVS para guardar"));
    return;
  }
  prefs.putUChar("fase_v", 2);
  prefs.putUChar("fase", consignasFase);
  prefs.putFloat("g_tmin", consignasBanco[FASE_GERM][0]);
  prefs.putFloat("g_tmax", consignasBanco[FASE_GERM][1]);
  prefs.putFloat("g_hmin", consignasBanco[FASE_GERM][2]);
  prefs.putFloat("g_hmax", consignasBanco[FASE_GERM][3]);
  prefs.putFloat("g_co2max", consignasBanco[FASE_GERM][4]);
  prefs.putFloat("tmin", consignasBanco[FASE_VEG][0]);
  prefs.putFloat("tmax", consignasBanco[FASE_VEG][1]);
  prefs.putFloat("hmin", consignasBanco[FASE_VEG][2]);
  prefs.putFloat("hmax", consignasBanco[FASE_VEG][3]);
  prefs.putFloat("co2max", consignasBanco[FASE_VEG][4]);
  prefs.putFloat("f_tmin", consignasBanco[FASE_FLORA][0]);
  prefs.putFloat("f_tmax", consignasBanco[FASE_FLORA][1]);
  prefs.putFloat("f_hmin", consignasBanco[FASE_FLORA][2]);
  prefs.putFloat("f_hmax", consignasBanco[FASE_FLORA][3]);
  prefs.putFloat("f_co2max", consignasBanco[FASE_FLORA][4]);
  prefs.putFloat("m_tmin", consignasBanco[FASE_MADUR][0]);
  prefs.putFloat("m_tmax", consignasBanco[FASE_MADUR][1]);
  prefs.putFloat("m_hmin", consignasBanco[FASE_MADUR][2]);
  prefs.putFloat("m_hmax", consignasBanco[FASE_MADUR][3]);
  prefs.putFloat("m_co2max", consignasBanco[FASE_MADUR][4]);
  prefs.end();
  consignasDirty = false;
  Consignas_logActuales(F("Consignas: guardadas en NVS."));
}

float Consignas_getTempMin() { return consigna_temp_min; }
float Consignas_getTempMax() { return consigna_temp_max; }
float Consignas_getHumMin() { return consigna_hum_min; }
float Consignas_getHumMax() { return consigna_hum_max; }
float Consignas_getCO2Max() { return consigna_co2_max; }

void Consignas_setTempMin(float v) {
  float n = clampf(v, 5.0f, 35.0f);
  if (n == consigna_temp_min) return;
  consigna_temp_min = n;
  consignasDirty = true;
}
void Consignas_setTempMax(float v) {
  float n = clampf(v, 10.0f, 40.0f);
  if (n == consigna_temp_max) return;
  consigna_temp_max = n;
  consignasDirty = true;
}
void Consignas_setHumMin(float v) {
  float n = clampf(v, 0.0f, 99.0f);
  if (n == consigna_hum_min) return;
  consigna_hum_min = n;
  consignasDirty = true;
}
void Consignas_setHumMax(float v) {
  float n = clampf(v, 1.0f, 100.0f);
  if (n == consigna_hum_max) return;
  consigna_hum_max = n;
  consignasDirty = true;
}
void Consignas_setCO2Max(float v) {
  float n = clampf(v, 400.0f, 5000.0f);
  if (n == consigna_co2_max) return;
  consigna_co2_max = n;
  consignasDirty = true;
}

void Avisos_evaluar(const LecturaDHT& interior, AvisosEstado* estado) {
  if (estado) {
    estado->tempAlta = false;
    estado->tempBaja = false;
    estado->humAlta = false;
    estado->humBaja = false;
  }
  if (!interior.ok)
    return;
  float t = interior.temperatura;
  float h = interior.humedad;

  if (t > consigna_temp_max) {
    Serial.print(F("*** AVISO: Temperatura interior por encima del máximo ("));
    Serial.print(t, 1);
    Serial.print(F(" > "));
    Serial.print(consigna_temp_max, 1);
    Serial.println(F(" °C)"));
    if (estado) estado->tempAlta = true;
  }
  if (t < consigna_temp_min) {
    Serial.print(F("*** AVISO: Temperatura interior por debajo del mínimo ("));
    Serial.print(t, 1);
    Serial.print(F(" < "));
    Serial.print(consigna_temp_min, 1);
    Serial.println(F(" °C)"));
    if (estado) estado->tempBaja = true;
  }
  if (h > consigna_hum_max) {
    Serial.print(F("*** AVISO: Humedad interior por encima del máximo ("));
    Serial.print(h, 1);
    Serial.print(F(" > "));
    Serial.print(consigna_hum_max, 1);
    Serial.println(F(" %)"));
    if (estado) estado->humAlta = true;
  }
  if (h < consigna_hum_min) {
    Serial.print(F("*** AVISO: Humedad interior por debajo del mínimo ("));
    Serial.print(h, 1);
    Serial.print(F(" < "));
    Serial.print(consigna_hum_min, 1);
    Serial.println(F(" %)"));
    if (estado) estado->humBaja = true;
  }
}

// =============================================================================
// 4) INTERFAZ USUARIO (encoder KY-040 con interrupciones)
// =============================================================================

static volatile int encoderDelta = 0;
static volatile bool buttonFlag = false;
static volatile bool buttonLongFlag = false;
static volatile bool buttonPressActive = false;
static const uint32_t ENCODER_DEBOUNCE_US = 300;
static const uint32_t BOTON_DEBOUNCE_US = 80000;
static const uint32_t BOTON_LONG_PRESS_US = 700000;
static volatile uint32_t lastEncoderUs = 0;
static volatile uint32_t lastBotonUs = 0;
static volatile uint32_t botonPressStartUs = 0;

void IRAM_ATTR isrEncoder() {
  uint32_t ahora = micros();
  if (ahora - lastEncoderUs < ENCODER_DEBOUNCE_US)
    return;
  lastEncoderUs = ahora;
  int dt = digitalRead(ENCODER_DT);
  if (dt == HIGH)
    encoderDelta++;
  else
    encoderDelta--;
}

void IRAM_ATTR isrBoton() {
  uint32_t ahora = micros();
  if (ahora - lastBotonUs < BOTON_DEBOUNCE_US)
    return;
  lastBotonUs = ahora;
  int sw = digitalRead(ENCODER_SW);
  if (sw == LOW) {
    buttonPressActive = true;
    botonPressStartUs = ahora;
  } else {
    if (buttonPressActive) {
      uint32_t dur = ahora - botonPressStartUs;
      if (dur >= BOTON_LONG_PRESS_US)
        buttonLongFlag = true;
      else
        buttonFlag = true;
      buttonPressActive = false;
    }
  }
}

void Encoder_init() {
  pinMode(ENCODER_CLK, INPUT_PULLUP);
  pinMode(ENCODER_DT, INPUT_PULLUP);
  pinMode(ENCODER_SW, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(ENCODER_CLK), isrEncoder, FALLING);
  attachInterrupt(digitalPinToInterrupt(ENCODER_SW), isrBoton, CHANGE);
}

int Encoder_leeRotacion() {
  noInterrupts();
  int d = encoderDelta;
  encoderDelta = 0;
  interrupts();
  return d;
}

bool Encoder_botonPulsado() {
  noInterrupts();
  bool f = buttonFlag;
  buttonFlag = false;
  interrupts();
  return f;
}

bool Encoder_botonLargoPulsado() {
  noInterrupts();
  bool f = buttonLongFlag;
  buttonLongFlag = false;
  interrupts();
  return f;
}

// =============================================================================
// 5) PANTALLA GMG12864-06D (ST7565) — tres visualizaciones
// =============================================================================

// Nota: algunos GMG12864-06D se comportan mejor con init "ERC12864" que con "EA_DOGM128".
static U8G2_ST7565_ERC12864_F_4W_SW_SPI u8g2(U8G2_R0, LCD_SCLK, LCD_SDA, LCD_CS, LCD_DC, LCD_RST);
static int pantallaVista = PANTALLA_VISTA_INICIO;
static int pantallaScrollAvisos = 0;
static int pantallaConsignaSeleccionada = 0;
static int pantallaMenuSeleccionada = 0;
static int pantallaActuadorSeleccionado = 0;
static int pantallaRtcSeleccionado = 0;
static uint16_t rtcEditAnio = 2026;
static uint8_t rtcEditMes = 1;
static uint8_t rtcEditDia = 1;
static uint8_t rtcEditHora = 0;
static uint8_t rtcEditMin = 0;
static bool rtcEditDirty = false;
// Ajuste fino de geometría para evitar recortes en algunos módulos ST7565.
static const int LCD_X_OFFSET = 0;
static const int LCD_Y_MAX_TEXT = 60;

static AvisoRegistrado avisosBuffer[PANTALLA_AVISOS_MAX];
static int avisosCount = 0;
static int avisosHead = 0;

static void drawText(int x, int y, const char* s) {
  if (!s) return;
  if (y > LCD_Y_MAX_TEXT) y = LCD_Y_MAX_TEXT;
  u8g2.drawStr(x + LCD_X_OFFSET, y, s);
}

void Pantalla_init() {
  u8g2.begin();
  u8g2.setFlipMode(0);
  u8g2.setContrast(0x2E);
  u8g2.setFont(u8g2_font_6x10_tf);
  u8g2.clearBuffer();
  u8g2.sendBuffer();
  memset(avisosBuffer, 0, sizeof(avisosBuffer));
}

static uint8_t rtcDiasEnMes(uint16_t anio, uint8_t mes) {
  static const uint8_t dias[] = { 0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
  if (mes < 1 || mes > 12) return 31;
  if (mes == 2) {
    bool bisiesto = ((anio % 4 == 0) && (anio % 100 != 0)) || (anio % 400 == 0);
    return bisiesto ? 29 : 28;
  }
  return dias[mes];
}

static void rtcClampDia() {
  uint8_t maxd = rtcDiasEnMes(rtcEditAnio, rtcEditMes);
  if (rtcEditDia < 1) rtcEditDia = 1;
  if (rtcEditDia > maxd) rtcEditDia = maxd;
}

static void rtcCargarEdicionDesdeChip() {
  if (RTC_estaOK()) {
    RTC_obtener(&rtcEditAnio, &rtcEditMes, &rtcEditDia, &rtcEditHora, &rtcEditMin, nullptr);
  } else {
    rtcEditAnio = 2026;
    rtcEditMes = 1;
    rtcEditDia = 1;
    rtcEditHora = 0;
    rtcEditMin = 0;
  }
  rtcClampDia();
  rtcEditDirty = false;
}

static void rtcAplicarEdicionSiDirty() {
  if (!rtcEditDirty) return;
  if (!RTC_estaOK()) {
    Serial.println(F("RTC: no se puede aplicar (chip no disponible)"));
    rtcEditDirty = false;
    return;
  }
  rtcClampDia();
  RTC_ajustar(rtcEditAnio, rtcEditMes, rtcEditDia, rtcEditHora, rtcEditMin, 0);
  rtcEditDirty = false;
  Serial.print(F("RTC ajustado: "));
  char buf[RTC_ISO_BUF_LEN];
  RTC_formatearISO(buf, sizeof(buf));
  Serial.println(buf);
}

void Pantalla_setVista(int vista) {
  if (vista < 0 || vista >= PANTALLA_NUM_VISTAS)
    return;
  // Al salir de Consignas/Actuadores/RTC, persistir cambios.
  if (pantallaVista == PANTALLA_VISTA_CONSIGNAS && vista != PANTALLA_VISTA_CONSIGNAS)
    Consignas_guardar();
  if (pantallaVista == PANTALLA_VISTA_ACTUADORES && vista != PANTALLA_VISTA_ACTUADORES)
    Actuadores_guardar();
  if (pantallaVista == PANTALLA_VISTA_RTC && vista != PANTALLA_VISTA_RTC)
    rtcAplicarEdicionSiDirty();
  pantallaVista = vista;
  if (vista == PANTALLA_VISTA_AVISOS)
    pantallaScrollAvisos = 0;
  if (vista == PANTALLA_VISTA_CONSIGNAS)
    pantallaConsignaSeleccionada = 0;
  if (vista == PANTALLA_VISTA_ACTUADORES)
    pantallaActuadorSeleccionado = 0;
  if (vista == PANTALLA_VISTA_RTC) {
    pantallaRtcSeleccionado = 0;
    rtcCargarEdicionDesdeChip();
  }
  if (vista == PANTALLA_VISTA_MENU)
    pantallaMenuSeleccionada = 0;
}

int Pantalla_getVista() { return pantallaVista; }

void Pantalla_registrarAviso(uint8_t tipoAviso) {
  if (tipoAviso >= AVISO_NUM) return;
  int idx = avisosHead % PANTALLA_AVISOS_MAX;
  avisosBuffer[idx].tipo = tipoAviso;
  RTC_formatearISO(avisosBuffer[idx].fecha, RTC_ISO_BUF_LEN);
  avisosHead++;
  if (avisosCount < PANTALLA_AVISOS_MAX) avisosCount++;
}

void Pantalla_scrollAvisos(int delta) {
  pantallaScrollAvisos += delta;
  int maxScroll = (avisosCount > 6) ? (avisosCount - 6) : 0;
  if (pantallaScrollAvisos > maxScroll) pantallaScrollAvisos = maxScroll;
  if (pantallaScrollAvisos < 0) pantallaScrollAvisos = 0;
}

int Pantalla_getConsignaSeleccionada() { return pantallaConsignaSeleccionada; }
void Pantalla_setConsignaSeleccionada(int indice) {
  if (indice >= 0 && indice < PANTALLA_CONSIGNA_ITEMS)
    pantallaConsignaSeleccionada = indice;
}

int Pantalla_getMenuSeleccionada() { return pantallaMenuSeleccionada; }
void Pantalla_incMenuSeleccion(int delta) {
  if (delta == 0) return;
  pantallaMenuSeleccionada += (delta > 0 ? 1 : -1);
  if (pantallaMenuSeleccionada < 0) pantallaMenuSeleccionada = 3;
  if (pantallaMenuSeleccionada > 3) pantallaMenuSeleccionada = 0;
}

void Pantalla_incConsignaValor(int delta) {
  float v;
  switch (pantallaConsignaSeleccionada) {
    case 0: {
      int next = (int)Consignas_getFase() + (delta > 0 ? 1 : -1);
      if (next < 0) next = FASE_NUM - 1;
      if (next >= FASE_NUM) next = 0;
      Consignas_setFase((uint8_t)next);
      break;
    }
    case 1:
      v = Consignas_getTempMin() + 0.5f * delta;
      Consignas_setTempMin(v);
      break;
    case 2:
      v = Consignas_getTempMax() + 0.5f * delta;
      Consignas_setTempMax(v);
      break;
    case 3:
      v = Consignas_getHumMin() + 1.0f * delta;
      Consignas_setHumMin(v);
      break;
    case 4:
      v = Consignas_getHumMax() + 1.0f * delta;
      Consignas_setHumMax(v);
      break;
    case 5:
      v = Consignas_getCO2Max() + 50.0f * delta;
      Consignas_setCO2Max(v);
      break;
    case 6: {
      int h = (int)Actuadores_getFotoHoras() + (delta > 0 ? 1 : -1);
      if (h < 0) h = 24;
      if (h > 24) h = 0;
      Actuadores_setFotoHoras((uint8_t)h);
      break;
    }
    case 7: {
      int h = (int)Actuadores_getFotoInicio() + (delta > 0 ? 1 : -1);
      if (h < 0) h = 23;
      if (h > 23) h = 0;
      Actuadores_setFotoInicio((uint8_t)h);
      break;
    }
  }
}

int Pantalla_getActuadorSeleccionado() { return pantallaActuadorSeleccionado; }
void Pantalla_setActuadorSeleccionado(int indice) {
  if (indice >= 0 && indice < PANTALLA_ACTUADOR_ITEMS)
    pantallaActuadorSeleccionado = indice;
}

void Pantalla_incActuadorValor(int delta) {
  if (delta == 0) return;
  int sel = pantallaActuadorSeleccionado;
  if (sel >= 0 && sel < ACTUADOR_NUM) {
    int m = (int)Actuadores_getModo((uint8_t)sel) + (delta > 0 ? 1 : -1);
    if (m < 0) m = 2;
    if (m > 2) m = 0;
    Actuadores_setModo((uint8_t)sel, (uint8_t)m);
    return;
  }
  if (sel == 5)
    Actuadores_setHystTemp(Actuadores_getHystTemp() + 0.5f * delta);
  else if (sel == 6)
    Actuadores_setHystHum(Actuadores_getHystHum() + 1.0f * delta);
  else if (sel == 7)
    Actuadores_setHystCO2(Actuadores_getHystCO2() + 50.0f * delta);
  else if (sel >= 8 && sel < 8 + ACTUADOR_NUM)
    Actuadores_incIpUltimoOcteto((uint8_t)(sel - 8), delta);
}

int Pantalla_getRtcSeleccionado() { return pantallaRtcSeleccionado; }
void Pantalla_setRtcSeleccionado(int indice) {
  if (indice >= 0 && indice < PANTALLA_RTC_ITEMS)
    pantallaRtcSeleccionado = indice;
}

void Pantalla_incRtcValor(int delta) {
  if (delta == 0) return;
  int step = (delta > 0) ? 1 : -1;
  switch (pantallaRtcSeleccionado) {
    case 0: {
      int y = (int)rtcEditAnio + step;
      if (y < 2000) y = 2099;
      if (y > 2099) y = 2000;
      if ((uint16_t)y != rtcEditAnio) { rtcEditAnio = (uint16_t)y; rtcEditDirty = true; }
      rtcClampDia();
      break;
    }
    case 1: {
      int m = (int)rtcEditMes + step;
      if (m < 1) m = 12;
      if (m > 12) m = 1;
      if ((uint8_t)m != rtcEditMes) { rtcEditMes = (uint8_t)m; rtcEditDirty = true; }
      rtcClampDia();
      break;
    }
    case 2: {
      int maxd = rtcDiasEnMes(rtcEditAnio, rtcEditMes);
      int d = (int)rtcEditDia + step;
      if (d < 1) d = maxd;
      if (d > maxd) d = 1;
      if ((uint8_t)d != rtcEditDia) { rtcEditDia = (uint8_t)d; rtcEditDirty = true; }
      break;
    }
    case 3: {
      int h = (int)rtcEditHora + step;
      if (h < 0) h = 23;
      if (h > 23) h = 0;
      if ((uint8_t)h != rtcEditHora) { rtcEditHora = (uint8_t)h; rtcEditDirty = true; }
      break;
    }
    case 4: {
      int mi = (int)rtcEditMin + step;
      if (mi < 0) mi = 59;
      if (mi > 59) mi = 0;
      if ((uint8_t)mi != rtcEditMin) { rtcEditMin = (uint8_t)mi; rtcEditDirty = true; }
      break;
    }
  }
}

static void dibujarVistaEstado(const LecturaDHT* interior, const LecturaDHT* exterior,
                               const LecturaSuelo* suelo, const LecturaAire* aire) {
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_6x10_tf);
  char titulo[22];
  snprintf(titulo, sizeof(titulo), "LOTEK %s", Consignas_nombreFase());
  drawText(0, 10, titulo);
  char buf[24];
  drawText(0, 22, "Int:");
  if (interior && interior->ok) {
    snprintf(buf, sizeof(buf), "%.1fC %.0f%%", interior->temperatura, interior->humedad);
    drawText(36, 22, buf);
  } else drawText(36, 22, "--");
  drawText(0, 34, "Ext:");
  if (exterior && exterior->ok) {
    snprintf(buf, sizeof(buf), "%.1fC %.0f%%", exterior->temperatura, exterior->humedad);
    drawText(36, 34, buf);
  } else drawText(36, 34, "--");
  drawText(0, 46, "Suelo:");
  if (suelo && suelo[0].ok) {
    snprintf(buf, sizeof(buf), "%d%%", suelo[0].porcentaje);
    drawText(42, 46, buf);
  }
  if (interior && interior->ok && !isnan(interior->vpd)) {
    snprintf(buf, sizeof(buf), "VPD%.2f", (double)interior->vpd);
    drawText(72, 46, buf);
  }
  drawText(0, 58, "Aire:");
  if (aire && aire->ok) {
    snprintf(buf, sizeof(buf), "AQI%d %u", aire->aqi, (unsigned)aire->eco2);
    drawText(36, 58, buf);
  } else drawText(36, 58, "--");
  u8g2.sendBuffer();
}

static void dibujarVistaMenu() {
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_6x10_tf);
  drawText(0, 10, "--- Menu principal ---");
  const char* items[4] = {
    "Consignas",
    "Avisos",
    "Actuadores",
    "Fecha/Hora"
  };
  for (int i = 0; i < 4; i++) {
    int y = 24 + i * 10;
    if (i == pantallaMenuSeleccionada) drawText(0, y, ">");
    drawText(8, y, items[i]);
  }
  u8g2.setFont(u8g2_font_5x7_tf);
  drawText(0, 60, "Pulsar: entrar  Largo: inicio");
  u8g2.sendBuffer();
}

static const char* avisoTexto(uint8_t tipo) {
  switch (tipo) {
    case AVISO_TEMP_ALTA: return "T>max";
    case AVISO_TEMP_BAJA: return "T<min";
    case AVISO_HUM_ALTA:  return "H>max";
    case AVISO_HUM_BAJA:  return "H<min";
    default: return "?";
  }
}

static void dibujarVistaAvisos() {
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_6x10_tf);
  drawText(0, 10, "--- Historial avisos ---");
  if (avisosCount == 0) {
    drawText(0, 32, "Sin avisos");
    u8g2.sendBuffer();
    return;
  }
  for (int row = 0; row < 5; row++) {
    int logical = pantallaScrollAvisos + row;
    if (logical >= avisosCount) break;
    int idx = (avisosHead - 1 - logical + PANTALLA_AVISOS_MAX) % PANTALLA_AVISOS_MAX;
    int y = 22 + row * 10;
    drawText(0, y, avisosBuffer[idx].fecha);
    drawText(90, y, avisoTexto(avisosBuffer[idx].tipo));
  }
  u8g2.sendBuffer();
}

static void dibujarVistaConsignas() {
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_6x10_tf);
  char titulo[22];
  snprintf(titulo, sizeof(titulo), "--- Cons. %s ---", Consignas_nombreFase());
  drawText(0, 10, titulo);

  const int visible = 5;
  int start = pantallaConsignaSeleccionada - 2;
  if (start < 0) start = 0;
  int maxStart = PANTALLA_CONSIGNA_ITEMS - visible;
  if (maxStart < 0) maxStart = 0;
  if (start > maxStart) start = maxStart;

  char buf[28];
  for (int row = 0; row < visible; row++) {
    int i = start + row;
    if (i >= PANTALLA_CONSIGNA_ITEMS) break;
    int y = 22 + row * 8;
    if (i == pantallaConsignaSeleccionada) drawText(0, y, ">");
    if (i == 0) {
      snprintf(buf, sizeof(buf), "Fase %s", Consignas_nombreFase());
      drawText(8, y, buf);
    } else if (i <= 4) {
      float v = i == 1 ? Consignas_getTempMin() : i == 2 ? Consignas_getTempMax()
               : i == 3 ? Consignas_getHumMin() : Consignas_getHumMax();
      const char* pref = i == 1 ? "Tmin" : i == 2 ? "Tmax" : i == 3 ? "Hmin" : "Hmax";
      snprintf(buf, sizeof(buf), "%s %.1f%s", pref, (double)v, (i <= 2) ? "C" : "%");
      drawText(8, y, buf);
    } else if (i == 5) {
      snprintf(buf, sizeof(buf), "CO2 %.0f ppm", (double)Consignas_getCO2Max());
      drawText(8, y, buf);
    } else if (i == 6) {
      snprintf(buf, sizeof(buf), "Foto %uh", (unsigned)Actuadores_getFotoHoras());
      drawText(8, y, buf);
    } else {
      snprintf(buf, sizeof(buf), "Ini %02uh", (unsigned)Actuadores_getFotoInicio());
      drawText(8, y, buf);
    }
  }
  u8g2.setFont(u8g2_font_5x7_tf);
  drawText(0, 62, "Gira:valor Pulsar:sig");
  u8g2.sendBuffer();
}

static void dibujarVistaActuadores() {
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_6x10_tf);
  drawText(0, 10, "--- Actuadores ---");

  const int visible = 5;
  int start = pantallaActuadorSeleccionado - 2;
  if (start < 0) start = 0;
  int maxStart = PANTALLA_ACTUADOR_ITEMS - visible;
  if (maxStart < 0) maxStart = 0;
  if (start > maxStart) start = maxStart;

  char buf[28];
  for (int row = 0; row < visible; row++) {
    int i = start + row;
    if (i >= PANTALLA_ACTUADOR_ITEMS) break;
    int y = 22 + row * 10;
    if (i == pantallaActuadorSeleccionado) drawText(0, y, ">");

    if (i < ACTUADOR_NUM) {
      uint8_t modo = Actuadores_getModo((uint8_t)i);
      const char* modoStr = (modo == ACT_MODO_ON) ? "On " : (modo == ACT_MODO_OFF) ? "Off" : "Aut";
      const char* st = Actuadores_estaOn((uint8_t)i) ? "ON" : "OFF";
      const char* ok = Actuadores_ultimoOk((uint8_t)i) ? "OK" : "ERR";
      snprintf(buf, sizeof(buf), "%s %s %s %s", Actuadores_nombreCorto((uint8_t)i), modoStr, st, ok);
    } else if (i == 5) {
      snprintf(buf, sizeof(buf), "HyT %.1fC", (double)Actuadores_getHystTemp());
    } else if (i == 6) {
      snprintf(buf, sizeof(buf), "HyH %.0f%%", (double)Actuadores_getHystHum());
    } else if (i == 7) {
      snprintf(buf, sizeof(buf), "HyCO2 %.0f", (double)Actuadores_getHystCO2());
    } else {
      uint8_t id = (uint8_t)(i - 8);
      const char* ip = Actuadores_getIp(id);
      // Mostrar nombre + último octeto para caber en 128 px
      const char* dot = strrchr(ip, '.');
      snprintf(buf, sizeof(buf), "%sIP %s", Actuadores_nombreCorto(id), dot ? dot + 1 : ip);
    }
    drawText(8, y, buf);
  }
  u8g2.setFont(u8g2_font_5x7_tf);
  drawText(0, 62, "Gira:valor Pulsar:sig");
  u8g2.sendBuffer();
}

static void dibujarVistaRTC() {
  u8g2.clearBuffer();
  u8g2.setFont(u8g2_font_6x10_tf);
  drawText(0, 10, "--- Fecha y hora ---");
  if (!RTC_estaOK()) {
    drawText(0, 28, "RTC no disponible");
    u8g2.setFont(u8g2_font_5x7_tf);
    drawText(0, 60, "Largo: inicio");
    u8g2.sendBuffer();
    return;
  }

  char buf[22];
  const char* labels[PANTALLA_RTC_ITEMS] = { "Anio", "Mes", "Dia", "Hora", "Min" };
  for (int i = 0; i < PANTALLA_RTC_ITEMS; i++) {
    int y = 22 + i * 8;
    if (i == pantallaRtcSeleccionado) drawText(0, y, ">");
    switch (i) {
      case 0: snprintf(buf, sizeof(buf), "%s %04u", labels[i], (unsigned)rtcEditAnio); break;
      case 1: snprintf(buf, sizeof(buf), "%s %02u", labels[i], (unsigned)rtcEditMes); break;
      case 2: snprintf(buf, sizeof(buf), "%s %02u", labels[i], (unsigned)rtcEditDia); break;
      case 3: snprintf(buf, sizeof(buf), "%s %02u", labels[i], (unsigned)rtcEditHora); break;
      default: snprintf(buf, sizeof(buf), "%s %02u", labels[i], (unsigned)rtcEditMin); break;
    }
    drawText(8, y, buf);
  }
  u8g2.setFont(u8g2_font_5x7_tf);
  drawText(0, 62, rtcEditDirty ? "Gira  Pulsar  *sin guardar*" : "Gira:valor Pulsar:sig");
  u8g2.sendBuffer();
}

void Pantalla_actualizar(const LecturaDHT* interior, const LecturaDHT* exterior,
                         const LecturaSuelo* suelo, const LecturaAire* aire) {
  switch (pantallaVista) {
    case PANTALLA_VISTA_INICIO:
      dibujarVistaEstado(interior, exterior, suelo, aire);
      break;
    case PANTALLA_VISTA_MENU:
      dibujarVistaMenu();
      break;
    case PANTALLA_VISTA_AVISOS:
      dibujarVistaAvisos();
      break;
    case PANTALLA_VISTA_CONSIGNAS:
      dibujarVistaConsignas();
      break;
    case PANTALLA_VISTA_ACTUADORES:
      dibujarVistaActuadores();
      break;
    case PANTALLA_VISTA_RTC:
      dibujarVistaRTC();
      break;
    default:
      dibujarVistaEstado(interior, exterior, suelo, aire);
      break;
  }
}

// =============================================================================
// 6) ACTUADORES (relés inalámbricos ESP8266 por WiFi)
// =============================================================================

#define ACTUADORES_NVS_NS "actuadores"

struct ActuadorRuntime {
  bool on;              // último estado confirmado por HTTP OK
  bool lastOk;          // último intento HTTP OK
  int lastHttpCode;     // código HTTP (>0) o 0 si fallo de conexión
};

static ActuadorRuntime actuadoresRt[ACTUADOR_NUM];
static uint8_t actuadorModo[ACTUADOR_NUM];
static float actuadorHystTemp = ACTUADOR_HYST_TEMP;
static float actuadorHystHum = ACTUADOR_HYST_HUM;
static float actuadorHystCO2 = ACTUADOR_HYST_CO2;
static bool actuadoresDirty = false;
static char actuadorIp[ACTUADOR_NUM][16];
static uint8_t fotoHorasFase[FASE_NUM];
static uint8_t fotoInicioH = FOTO_INICIO_DEFAULT;

static const char* const ACTUADOR_IP_DEFAULTS[ACTUADOR_NUM] = {
  RELAY_VENTILADOR_IP,
  RELAY_HUMIDIFICADOR_IP,
  RELAY_INTRACTOR_IP,
  RELAY_EXTRACTOR_IP,
  RELAY_LUZ_IP
};

static const char* const ACTUADOR_NOMBRES[ACTUADOR_NUM] = {
  "Vent", "Hum", "Int", "Ext", "Luz"
};

static uint8_t fotoHorasDefault(uint8_t fase) {
  switch (fase) {
    case FASE_GERM:  return FOTO_HORAS_GERM;
    case FASE_FLORA: return FOTO_HORAS_FLORA;
    case FASE_MADUR: return FOTO_HORAS_MADUR;
    case FASE_VEG:
    default:         return FOTO_HORAS_VEG;
  }
}

static bool ipPareceValida(const char* ip) {
  if (!ip) return false;
  size_t n = strlen(ip);
  if (n < 7 || n > 15) return false;
  int dots = 0, digits = 0;
  for (size_t i = 0; i < n; i++) {
    char c = ip[i];
    if (c == '.') {
      if (digits == 0 || digits > 3) return false;
      dots++;
      digits = 0;
    } else if (c >= '0' && c <= '9') {
      digits++;
    } else {
      return false;
    }
  }
  return dots == 3 && digits >= 1 && digits <= 3;
}

static void ipCopiar(uint8_t id, const char* src) {
  if (id >= ACTUADOR_NUM || !src) return;
  strncpy(actuadorIp[id], src, sizeof(actuadorIp[id]) - 1);
  actuadorIp[id][sizeof(actuadorIp[id]) - 1] = '\0';
}

const char* Actuadores_getIp(uint8_t id) {
  return id < ACTUADOR_NUM ? actuadorIp[id] : "";
}

bool Actuadores_setIp(uint8_t id, const char* ip) {
  if (id >= ACTUADOR_NUM || !ipPareceValida(ip)) return false;
  if (strcmp(actuadorIp[id], ip) == 0) return true;
  ipCopiar(id, ip);
  actuadoresDirty = true;
  return true;
}

void Actuadores_incIpUltimoOcteto(uint8_t id, int delta) {
  if (id >= ACTUADOR_NUM || delta == 0) return;
  char* ip = actuadorIp[id];
  char* last = strrchr(ip, '.');
  if (!last || !last[1]) return;
  int oct = atoi(last + 1) + delta;
  if (oct < 1) oct = 254;
  if (oct > 254) oct = 1;
  snprintf(last + 1, sizeof(actuadorIp[id]) - (size_t)(last + 1 - ip), "%d", oct);
  actuadoresDirty = true;
}

uint8_t Actuadores_getFotoHoras() {
  uint8_t f = Consignas_getFase();
  if (f >= FASE_NUM) f = FASE_VEG;
  return fotoHorasFase[f];
}

void Actuadores_setFotoHoras(uint8_t h) {
  if (h > 24) h = 24;
  uint8_t f = Consignas_getFase();
  if (f >= FASE_NUM) f = FASE_VEG;
  if (fotoHorasFase[f] == h) return;
  fotoHorasFase[f] = h;
  actuadoresDirty = true;
}

uint8_t Actuadores_getFotoInicio() { return fotoInicioH; }

void Actuadores_setFotoInicio(uint8_t hora) {
  if (hora > 23) hora = 23;
  if (fotoInicioH == hora) return;
  fotoInicioH = hora;
  actuadoresDirty = true;
}

static bool fotoQuiereLuzOn() {
  uint8_t horas = Actuadores_getFotoHoras();
  if (horas == 0) return false;
  if (horas >= 24) return true;
  if (!RTC_estaOK()) return false;
  uint8_t h = 0, m = 0;
  RTC_obtener(nullptr, nullptr, nullptr, &h, &m, nullptr);
  int nowMin = (int)h * 60 + (int)m;
  int startMin = (int)fotoInicioH * 60;
  int endMin = startMin + (int)horas * 60;
  if (endMin <= 24 * 60)
    return nowMin >= startMin && nowMin < endMin;
  return nowMin >= startMin || nowMin < (endMin - 24 * 60);
}

bool Actuadores_estaOn(uint8_t id) {
  return id < ACTUADOR_NUM ? actuadoresRt[id].on : false;
}
bool Actuadores_ultimoOk(uint8_t id) {
  return id < ACTUADOR_NUM ? actuadoresRt[id].lastOk : false;
}
int Actuadores_ultimoCodigoHttp(uint8_t id) {
  return id < ACTUADOR_NUM ? actuadoresRt[id].lastHttpCode : 0;
}
const char* Actuadores_nombreCorto(uint8_t id) {
  return id < ACTUADOR_NUM ? ACTUADOR_NOMBRES[id] : "?";
}
uint8_t Actuadores_getModo(uint8_t id) {
  return id < ACTUADOR_NUM ? actuadorModo[id] : ACT_MODO_AUTO;
}
float Actuadores_getHystTemp() { return actuadorHystTemp; }
float Actuadores_getHystHum() { return actuadorHystHum; }
float Actuadores_getHystCO2() { return actuadorHystCO2; }

void Actuadores_setHystTemp(float v) {
  float n = clampf(v, 0.5f, 10.0f);
  if (n == actuadorHystTemp) return;
  actuadorHystTemp = n;
  actuadoresDirty = true;
}
void Actuadores_setHystHum(float v) {
  float n = clampf(v, 1.0f, 30.0f);
  if (n == actuadorHystHum) return;
  actuadorHystHum = n;
  actuadoresDirty = true;
}
void Actuadores_setHystCO2(float v) {
  float n = clampf(v, 50.0f, 1000.0f);
  if (n == actuadorHystCO2) return;
  actuadorHystCO2 = n;
  actuadoresDirty = true;
}

// Un intento HTTP GET a http://IP:PORT/path. Devuelve código HTTP o <=0 si falla.
static int relayHttpGetOnce(const char* ip, const char* path) {
  char url[96];
  snprintf(url, sizeof(url), "http://%s:%d/%s", ip, RELAY_PORT, path);

  WiFiClient client;
  HTTPClient http;
  http.setTimeout(RELAY_HTTP_TIMEOUT_MS);
  if (!http.begin(client, url)) {
    http.end();
    return 0;
  }
  int code = http.GET();
  http.end();
  return code;
}

// Envía ON/OFF con reintento. Solo actualiza estado local si HTTP responde 2xx/3xx.
static bool enviarRelay(uint8_t id, bool on) {
  if (id >= ACTUADOR_NUM) return false;
  const char* ip = actuadorIp[id];
  const char* path = on ? RELAY_PATH_ON : RELAY_PATH_OFF;
  int code = 0;

  for (int attempt = 0; attempt <= RELAY_HTTP_RETRIES; attempt++) {
    code = relayHttpGetOnce(ip, path);
    if (code >= 200 && code < 400) {
      actuadoresRt[id].on = on;
      actuadoresRt[id].lastOk = true;
      actuadoresRt[id].lastHttpCode = code;
      if (attempt > 0) {
        Serial.print(F("Relé "));
        Serial.print(ACTUADOR_NOMBRES[id]);
        Serial.print(F(" OK en reintento "));
        Serial.println(attempt);
      }
      return true;
    }
    if (attempt < RELAY_HTTP_RETRIES)
      delay(80);
  }

  actuadoresRt[id].lastOk = false;
  actuadoresRt[id].lastHttpCode = code;
  Serial.print(F("Relé "));
  Serial.print(ACTUADOR_NOMBRES[id]);
  Serial.print(F(" FALLO "));
  Serial.print(on ? F("ON") : F("OFF"));
  Serial.print(F(" http="));
  Serial.print(code);
  Serial.print(F(" "));
  Serial.println(ip);
  return false;
}

// Aplica el estado deseado; reintenta si el último comando falló aunque coincida el ON/OFF.
static void aplicarRelay(uint8_t id, bool wantOn) {
  if (id >= ACTUADOR_NUM) return;
  if (actuadoresRt[id].on == wantOn && actuadoresRt[id].lastOk)
    return;
  enviarRelay(id, wantOn);
}

void Actuadores_setModo(uint8_t id, uint8_t modo) {
  if (id >= ACTUADOR_NUM) return;
  if (modo > ACT_MODO_OFF) modo = ACT_MODO_AUTO;
  if (actuadorModo[id] == modo) return;
  actuadorModo[id] = modo;
  actuadoresDirty = true;
  if (modo == ACT_MODO_ON)
    aplicarRelay(id, true);
  else if (modo == ACT_MODO_OFF)
    aplicarRelay(id, false);
}

void Actuadores_guardar() {
  if (!actuadoresDirty) return;
  Preferences prefs;
  if (!prefs.begin(ACTUADORES_NVS_NS, false)) {
    Serial.println(F("Actuadores: error abriendo NVS para guardar"));
    return;
  }
  prefs.putFloat("hyst_t", actuadorHystTemp);
  prefs.putFloat("hyst_h", actuadorHystHum);
  prefs.putFloat("hyst_c", actuadorHystCO2);
  prefs.putUChar("foto_i", fotoInicioH);
  for (uint8_t i = 0; i < ACTUADOR_NUM; i++) {
    char key[8];
    snprintf(key, sizeof(key), "modo%u", (unsigned)i);
    prefs.putUChar(key, actuadorModo[i]);
    snprintf(key, sizeof(key), "ip%u", (unsigned)i);
    prefs.putString(key, actuadorIp[i]);
  }
  for (uint8_t f = 0; f < FASE_NUM; f++) {
    char key[8];
    snprintf(key, sizeof(key), "fh%u", (unsigned)f);
    prefs.putUChar(key, fotoHorasFase[f]);
  }
  prefs.end();
  actuadoresDirty = false;
  Serial.print(F("Actuadores: NVS HyT="));
  Serial.print(actuadorHystTemp, 1);
  Serial.print(F(" foto="));
  Serial.print(Actuadores_getFotoHoras());
  Serial.print(F("h@"));
  Serial.println(fotoInicioH);
}

void Actuadores_init() {
  for (uint8_t i = 0; i < ACTUADOR_NUM; i++) {
    actuadoresRt[i].on = false;
    actuadoresRt[i].lastOk = true;
    actuadoresRt[i].lastHttpCode = 0;
    actuadorModo[i] = ACT_MODO_AUTO;
    ipCopiar(i, ACTUADOR_IP_DEFAULTS[i]);
  }
  for (uint8_t f = 0; f < FASE_NUM; f++)
    fotoHorasFase[f] = fotoHorasDefault(f);
  fotoInicioH = FOTO_INICIO_DEFAULT;
  actuadorHystTemp = ACTUADOR_HYST_TEMP;
  actuadorHystHum = ACTUADOR_HYST_HUM;
  actuadorHystCO2 = ACTUADOR_HYST_CO2;

  Preferences prefs;
  if (prefs.begin(ACTUADORES_NVS_NS, true)) {
    actuadorHystTemp = prefs.getFloat("hyst_t", ACTUADOR_HYST_TEMP);
    actuadorHystHum = prefs.getFloat("hyst_h", ACTUADOR_HYST_HUM);
    actuadorHystCO2 = prefs.getFloat("hyst_c", ACTUADOR_HYST_CO2);
    fotoInicioH = prefs.getUChar("foto_i", FOTO_INICIO_DEFAULT);
    for (uint8_t i = 0; i < ACTUADOR_NUM; i++) {
      char key[8];
      snprintf(key, sizeof(key), "modo%u", (unsigned)i);
      uint8_t m = prefs.getUChar(key, ACT_MODO_AUTO);
      if (m > ACT_MODO_OFF) m = ACT_MODO_AUTO;
      actuadorModo[i] = m;
      snprintf(key, sizeof(key), "ip%u", (unsigned)i);
      String sip = prefs.getString(key, ACTUADOR_IP_DEFAULTS[i]);
      if (ipPareceValida(sip.c_str()))
        ipCopiar(i, sip.c_str());
    }
    for (uint8_t f = 0; f < FASE_NUM; f++) {
      char key[8];
      snprintf(key, sizeof(key), "fh%u", (unsigned)f);
      uint8_t h = prefs.getUChar(key, fotoHorasDefault(f));
      if (h > 24) h = 24;
      fotoHorasFase[f] = h;
    }
    prefs.end();
  }
  if (fotoInicioH > 23) fotoInicioH = FOTO_INICIO_DEFAULT;
  actuadorHystTemp = clampf(actuadorHystTemp, 0.5f, 10.0f);
  actuadorHystHum = clampf(actuadorHystHum, 1.0f, 30.0f);
  actuadorHystCO2 = clampf(actuadorHystCO2, 50.0f, 1000.0f);
  actuadoresDirty = false;
  Serial.println(F("Actuadores: IPs/foto/modos/histéresis (NVS) listos"));
}

void Actuadores_actualizar(const LecturaDHT& interior, const LecturaDHT& exterior, const LecturaAire& aire) {
  if (!Red_estaConectada()) return;

  // Forzados manuales siempre (no requieren lectura interior)
  for (uint8_t i = 0; i < ACTUADOR_NUM; i++) {
    if (actuadorModo[i] == ACT_MODO_ON)
      aplicarRelay(i, true);
    else if (actuadorModo[i] == ACT_MODO_OFF)
      aplicarRelay(i, false);
  }

  // Luz AUTO: solo RTC / fotoperiodo (no depende del DHT)
  if (actuadorModo[ACTUADOR_LUZ] == ACT_MODO_AUTO)
    aplicarRelay(ACTUADOR_LUZ, fotoQuiereLuzOn());

  if (!interior.ok) return;
  float t = interior.temperatura;
  float h = interior.humedad;
  float tExt = exterior.ok ? exterior.temperatura : t;
  uint16_t eco2 = aire.ok ? aire.eco2 : 0;
  float tMax = Consignas_getTempMax();
  float hMin = Consignas_getHumMin();
  float co2Max = Consignas_getCO2Max();

  bool need_cooling = (t >= tMax);
  bool need_fresh_air = (aire.ok && (float)eco2 >= co2Max);
  bool exterior_cooler = (tExt < t);
  bool cooling_off_hyst = (t <= tMax - actuadorHystTemp);
  bool co2_off_hyst = (!aire.ok || (float)eco2 <= co2Max - actuadorHystCO2);

  // 1) Ventilador AUTO
  if (actuadorModo[ACTUADOR_VENTILADOR] == ACT_MODO_AUTO) {
    if (t >= tMax)
      aplicarRelay(ACTUADOR_VENTILADOR, true);
    else if (cooling_off_hyst)
      aplicarRelay(ACTUADOR_VENTILADOR, false);
  }

  // 2) Humidificador AUTO
  if (actuadorModo[ACTUADOR_HUMIDIFICADOR] == ACT_MODO_AUTO) {
    if (h <= hMin)
      aplicarRelay(ACTUADOR_HUMIDIFICADOR, true);
    else if (h >= hMin + actuadorHystHum)
      aplicarRelay(ACTUADOR_HUMIDIFICADOR, false);
  }

  // 3) Intractor AUTO
  if (actuadorModo[ACTUADOR_INTRACTOR] == ACT_MODO_AUTO) {
    bool want_intractor = (need_cooling || need_fresh_air) && exterior_cooler;
    bool intractor_off_cond = (cooling_off_hyst && co2_off_hyst) || !exterior_cooler;
    if (want_intractor)
      aplicarRelay(ACTUADOR_INTRACTOR, true);
    else if (intractor_off_cond)
      aplicarRelay(ACTUADOR_INTRACTOR, false);
  }

  // 4) Extractor AUTO
  if (actuadorModo[ACTUADOR_EXTRACTOR] == ACT_MODO_AUTO) {
    bool want_extractor = need_cooling || need_fresh_air;
    if (want_extractor)
      aplicarRelay(ACTUADOR_EXTRACTOR, true);
    else if (cooling_off_hyst && co2_off_hyst)
      aplicarRelay(ACTUADOR_EXTRACTOR, false);
  }
}

// =============================================================================
// 6b) HISTORIAL (anillo en RAM)
// =============================================================================

static HistMuestra histBuf[HISTORIAL_MAX];
static uint16_t histHead = 0;
static uint16_t histCount = 0;
static uint32_t histLastMs = 0;
static bool histTienePrimera = false;

static uint32_t historialEpochSec() {
  if (!RTC_estaOK())
    return (uint32_t)(millis() / 1000UL);
  uint16_t y = 2000;
  uint8_t mo = 1, d = 1, h = 0, mi = 0, s = 0;
  RTC_obtener(&y, &mo, &d, &h, &mi, &s);
  if (y < 2000) y = 2000;
  static const uint8_t DIM[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
  uint32_t days = 0;
  for (uint16_t yy = 2000; yy < y; yy++)
    days += ((yy % 4) == 0) ? 366 : 365;
  for (uint8_t m = 1; m < mo && m <= 12; m++) {
    days += DIM[m - 1];
    if (m == 2 && (y % 4) == 0) days++;
  }
  if (d > 0) days += (uint32_t)(d - 1);
  return days * 86400UL + (uint32_t)h * 3600UL + (uint32_t)mi * 60UL + (uint32_t)s;
}

void Historial_init() {
  histHead = 0;
  histCount = 0;
  histLastMs = 0;
  histTienePrimera = false;
  Serial.println(F("Historial: anillo RAM listo"));
}

void Historial_agregar(const LecturaDHT& interior, const LecturaAire& aire) {
  if (!interior.ok) return;
  uint32_t now = millis();
  if (histTienePrimera && (now - histLastMs) < HISTORIAL_PERIODO_MS)
    return;
  HistMuestra m;
  m.epochSec = historialEpochSec();
  m.t = interior.temperaturaAvg;
  m.h = interior.humedadAvg;
  m.vpd = interior.vpd;
  m.eco2 = aire.ok ? aire.eco2 : 0;
  histBuf[histHead] = m;
  histHead = (uint16_t)((histHead + 1) % HISTORIAL_MAX);
  if (histCount < HISTORIAL_MAX) histCount++;
  histLastMs = now;
  histTienePrimera = true;
}

uint16_t Historial_count() { return histCount; }

bool Historial_get(uint16_t logicalNewestFirst, HistMuestra* out) {
  if (!out || logicalNewestFirst >= histCount) return false;
  uint16_t idx = (uint16_t)((histHead + HISTORIAL_MAX - 1 - logicalNewestFirst) % HISTORIAL_MAX);
  *out = histBuf[idx];
  return true;
}

// =============================================================================
// 7) RED (WiFi + servidor web para móvil) + autenticación por sesión
// =============================================================================

static WebServer server(WEB_SERVER_PORT);
static DatosCultivoWeb datosWeb;
static bool datosWebListos = false;

struct WebSession {
  char id[33];           // token en hex (32 chars + \0)
  uint32_t expires_ms;   // millis() hasta cuándo es válida
  bool usada;
};
static WebSession sesiones[WEB_MAX_SESSIONS];
static int numSesiones = 0;

// Convierte el password a hash SHA-256 en hex (64 chars). out debe tener al menos 65 bytes.
static void hashPassword(const char* password, char* outHex64) {
  unsigned char hash[32];
  const mbedtls_md_info_t* md = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
  if (!md) { outHex64[0] = '\0'; return; }
  mbedtls_md_context_t ctx;
  mbedtls_md_init(&ctx);
  mbedtls_md_setup(&ctx, md, 0);
  mbedtls_md_starts(&ctx);
  mbedtls_md_update(&ctx, (const unsigned char*)password, strlen(password));
  mbedtls_md_finish(&ctx, hash);
  mbedtls_md_free(&ctx);
  for (int i = 0; i < 32; i++)
    sprintf(outHex64 + i * 2, "%02x", (unsigned)hash[i]);
  outHex64[64] = '\0';
}

// Extrae el valor de la cookie "session=XXX"
static bool cookieSessionId(String* outId) {
  if (!server.hasHeader("Cookie")) return false;
  String c = server.header("Cookie");
  int i = c.indexOf("session=");
  if (i < 0) return false;
  i += 8;
  int j = c.indexOf(';', i);
  if (j < 0) j = c.length();
  *outId = c.substring(i, j);
  outId->trim();
  return outId->length() >= 16;
}

// Comprueba si la petición tiene una sesión válida. Si no, devuelve false (y ya envía 302 o 401).
static bool requiereSesion(bool esApi) {
  String sid;
  if (!cookieSessionId(&sid)) {
    if (esApi) server.send(401, F("application/json"), F("{\"error\":\"No autorizado\"}"));
    else server.sendHeader("Location", "/login", true), server.send(302, F("text/plain"), F(""));
    return false;
  }
  uint32_t now = (uint32_t)millis();
  for (int i = 0; i < numSesiones; i++) {
    if (!sesiones[i].usada) continue;
    if (strcmp(sesiones[i].id, sid.c_str()) != 0) continue;
    if (now >= sesiones[i].expires_ms) {
      sesiones[i].usada = false;
      if (esApi) server.send(401, F("application/json"), F("{\"error\":\"Sesión expirada\"}"));
      else server.sendHeader("Location", "/login", true), server.send(302, F("text/plain"), F(""));
      return false;
    }
    return true;
  }
  if (esApi) server.send(401, F("application/json"), F("{\"error\":\"No autorizado\"}"));
  else server.sendHeader("Location", "/login", true), server.send(302, F("text/plain"), F(""));
  return false;
}

// Elimina sesiones expiradas
static void limpiarSesionesExpiradas() {
  uint32_t now = (uint32_t)millis();
  for (int i = 0; i < numSesiones; i++)
    if (sesiones[i].usada && now >= sesiones[i].expires_ms)
      sesiones[i].usada = false;
}

// Crea una nueva sesión y devuelve el token (para la cookie)
static void crearSesion(char* tokenOut33) {
  limpiarSesionesExpiradas();
  uint8_t buf[16];
  esp_fill_random(buf, 16);
  for (int i = 0; i < 16; i++)
    sprintf(tokenOut33 + i * 2, "%02x", (unsigned)buf[i]);
  tokenOut33[32] = '\0';
  uint32_t exp = (uint32_t)millis() + (SESSION_TIMEOUT_SEC * 1000ul);
  int hueco = -1;
  for (int i = 0; i < WEB_MAX_SESSIONS; i++) {
    if (!sesiones[i].usada) { hueco = i; break; }
  }
  if (hueco < 0) {
    hueco = 0;
    for (int i = 1; i < WEB_MAX_SESSIONS; i++)
      if (sesiones[i].expires_ms < sesiones[hueco].expires_ms) hueco = i;
  }
  strncpy(sesiones[hueco].id, tokenOut33, 32);
  sesiones[hueco].id[32] = '\0';
  sesiones[hueco].expires_ms = exp;
  sesiones[hueco].usada = true;
  if (hueco >= numSesiones) numSesiones = hueco + 1;
  if (numSesiones > WEB_MAX_SESSIONS) numSesiones = WEB_MAX_SESSIONS;
}

static void enviarJSON() {
  if (!requiereSesion(true)) return;
  if (!datosWebListos) {
    server.send(503, F("application/json"), F("{\"error\":\"Datos no disponibles\"}"));
    return;
  }
  StaticJsonDocument<1536> doc;
  JsonObject dhtInt = doc.createNestedObject("dht_interior");
  dhtInt["ok"] = datosWeb.interior.ok;
  if (datosWeb.interior.ok) {
    dhtInt["temperatura"] = round(datosWeb.interior.temperatura * 10) / 10.0;
    dhtInt["humedad"] = round(datosWeb.interior.humedad * 10) / 10.0;
    dhtInt["temp_avg"] = round(datosWeb.interior.temperaturaAvg * 10) / 10.0;
    dhtInt["hum_avg"] = round(datosWeb.interior.humedadAvg * 10) / 10.0;
    dhtInt["vpd"] = round(datosWeb.interior.vpd * 100) / 100.0;
  }
  JsonObject dhtExt = doc.createNestedObject("dht_exterior");
  dhtExt["ok"] = datosWeb.exterior.ok;
  if (datosWeb.exterior.ok) {
    dhtExt["temperatura"] = round(datosWeb.exterior.temperatura * 10) / 10.0;
    dhtExt["humedad"] = round(datosWeb.exterior.humedad * 10) / 10.0;
    dhtExt["vpd"] = round(datosWeb.exterior.vpd * 100) / 100.0;
  }
  JsonArray suelo = doc.createNestedArray("suelo");
  for (int i = 0; i < FC28_NUM; i++) {
    JsonObject s = suelo.createNestedObject();
    s["raw"] = datosWeb.suelo[i].valorRaw;
    s["porcentaje"] = datosWeb.suelo[i].porcentaje;
    s["ok"] = datosWeb.suelo[i].ok;
  }
  JsonObject aire = doc.createNestedObject("aire");
  aire["ok"] = datosWeb.aire.ok;
  if (datosWeb.aire.ok) {
    aire["temp"] = round(datosWeb.aire.temp * 10) / 10.0;
    aire["humedad"] = round(datosWeb.aire.humedad * 10) / 10.0;
    aire["aqi"] = datosWeb.aire.aqi;
    aire["eco2"] = datosWeb.aire.eco2;
    aire["tvoc"] = datosWeb.aire.tvoc;
  }
  JsonObject avisos = doc.createNestedObject("avisos");
  avisos["tempAlta"] = datosWeb.avisos.tempAlta;
  avisos["tempBaja"] = datosWeb.avisos.tempBaja;
  avisos["humAlta"] = datosWeb.avisos.humAlta;
  avisos["humBaja"] = datosWeb.avisos.humBaja;
  doc["fecha"] = datosWeb.fecha;
  doc["fase"] = Consignas_nombreFase();
  doc["fase_id"] = datosWeb.fase;
  if (!isnan(datosWeb.vpd))
    doc["vpd"] = round(datosWeb.vpd * 100) / 100.0;

  String out;
  serializeJson(doc, out);
  server.send(200, F("application/json"), out);
}

static void handleActuadoresGet() {
  if (!requiereSesion(true)) return;
  StaticJsonDocument<768> doc;
  doc["fase"] = Consignas_nombreFase();
  doc["foto_horas"] = Actuadores_getFotoHoras();
  doc["foto_inicio"] = Actuadores_getFotoInicio();
  JsonArray arr = doc.createNestedArray("actuadores");
  for (uint8_t i = 0; i < ACTUADOR_NUM; i++) {
    JsonObject o = arr.createNestedObject();
    o["id"] = i;
    o["nombre"] = Actuadores_nombreCorto(i);
    o["modo"] = Actuadores_getModo(i);
    o["on"] = Actuadores_estaOn(i);
    o["ok"] = Actuadores_ultimoOk(i);
    o["http"] = Actuadores_ultimoCodigoHttp(i);
    o["ip"] = Actuadores_getIp(i);
  }
  String out;
  serializeJson(doc, out);
  server.send(200, F("application/json"), out);
}

static void handleActuadoresPost() {
  if (!requiereSesion(true)) return;
  if (!server.hasArg("id") || !server.hasArg("modo")) {
    server.send(400, F("application/json"), F("{\"error\":\"Faltan id y modo\"}"));
    return;
  }
  int id = server.arg("id").toInt();
  int modo = server.arg("modo").toInt();
  if (id < 0 || id >= ACTUADOR_NUM || modo < 0 || modo > 2) {
    server.send(400, F("application/json"), F("{\"error\":\"id o modo invalido\"}"));
    return;
  }
  Actuadores_setModo((uint8_t)id, (uint8_t)modo);
  Actuadores_guardar();
  StaticJsonDocument<192> doc;
  doc["ok"] = true;
  doc["id"] = id;
  doc["modo"] = Actuadores_getModo((uint8_t)id);
  doc["on"] = Actuadores_estaOn((uint8_t)id);
  String out;
  serializeJson(doc, out);
  server.send(200, F("application/json"), out);
}

static void handleFasePost() {
  if (!requiereSesion(true)) return;
  if (!server.hasArg("fase")) {
    server.send(400, F("application/json"), F("{\"error\":\"Falta fase\"}"));
    return;
  }
  String f = server.arg("fase");
  f.toUpperCase();
  uint8_t fase = FASE_VEG;
  if (f == "GERM" || f == "0") fase = FASE_GERM;
  else if (f == "VEG" || f == "1") fase = FASE_VEG;
  else if (f == "FLOR" || f == "FLORA" || f == "2") fase = FASE_FLORA;
  else if (f == "MADU" || f == "MADUR" || f == "3") fase = FASE_MADUR;
  else {
    server.send(400, F("application/json"), F("{\"error\":\"fase invalida\"}"));
    return;
  }
  Consignas_setFase(fase);
  Consignas_guardar();
  StaticJsonDocument<128> doc;
  doc["ok"] = true;
  doc["fase"] = Consignas_nombreFase();
  String out;
  serializeJson(doc, out);
  server.send(200, F("application/json"), out);
}

static void handleIpsGet() {
  if (!requiereSesion(true)) return;
  StaticJsonDocument<512> doc;
  doc["foto_horas"] = Actuadores_getFotoHoras();
  doc["foto_inicio"] = Actuadores_getFotoInicio();
  JsonArray arr = doc.createNestedArray("ips");
  for (uint8_t i = 0; i < ACTUADOR_NUM; i++) {
    JsonObject o = arr.createNestedObject();
    o["id"] = i;
    o["nombre"] = Actuadores_nombreCorto(i);
    o["ip"] = Actuadores_getIp(i);
  }
  String out;
  serializeJson(doc, out);
  server.send(200, F("application/json"), out);
}

static void handleIpsPost() {
  if (!requiereSesion(true)) return;
  if (!server.hasArg("id") || !server.hasArg("ip")) {
    server.send(400, F("application/json"), F("{\"error\":\"Faltan id e ip\"}"));
    return;
  }
  int id = server.arg("id").toInt();
  String ip = server.arg("ip");
  ip.trim();
  if (id < 0 || id >= ACTUADOR_NUM || !Actuadores_setIp((uint8_t)id, ip.c_str())) {
    server.send(400, F("application/json"), F("{\"error\":\"id o ip invalida\"}"));
    return;
  }
  Actuadores_guardar();
  StaticJsonDocument<192> doc;
  doc["ok"] = true;
  doc["id"] = id;
  doc["ip"] = Actuadores_getIp((uint8_t)id);
  String out;
  serializeJson(doc, out);
  server.send(200, F("application/json"), out);
}

static void handleFotoPost() {
  if (!requiereSesion(true)) return;
  bool any = false;
  if (server.hasArg("horas")) {
    int h = server.arg("horas").toInt();
    if (h < 0 || h > 24) {
      server.send(400, F("application/json"), F("{\"error\":\"horas 0-24\"}"));
      return;
    }
    Actuadores_setFotoHoras((uint8_t)h);
    any = true;
  }
  if (server.hasArg("inicio")) {
    int ini = server.arg("inicio").toInt();
    if (ini < 0 || ini > 23) {
      server.send(400, F("application/json"), F("{\"error\":\"inicio 0-23\"}"));
      return;
    }
    Actuadores_setFotoInicio((uint8_t)ini);
    any = true;
  }
  if (!any) {
    server.send(400, F("application/json"), F("{\"error\":\"Falta horas o inicio\"}"));
    return;
  }
  Actuadores_guardar();
  StaticJsonDocument<128> doc;
  doc["ok"] = true;
  doc["foto_horas"] = Actuadores_getFotoHoras();
  doc["foto_inicio"] = Actuadores_getFotoInicio();
  String out;
  serializeJson(doc, out);
  server.send(200, F("application/json"), out);
}

static void handleHistorialGet() {
  if (!requiereSesion(true)) return;
  uint16_t n = Historial_count();
  String out;
  out.reserve((size_t)n * 56 + 80);
  out += F("{\"count\":");
  out += n;
  out += F(",\"periodo_ms\":");
  out += (unsigned long)HISTORIAL_PERIODO_MS;
  out += F(",\"samples\":[");
  for (uint16_t i = 0; i < n; i++) {
    // oldest first para el gráfico
    uint16_t newestIdx = (uint16_t)(n - 1 - i);
    HistMuestra m;
    if (!Historial_get(newestIdx, &m)) continue;
    if (i) out += ',';
    out += F("{\"ts\":");
    out += m.epochSec;
    out += F(",\"t\":");
    out += String(m.t, 1);
    out += F(",\"h\":");
    out += String(m.h, 1);
    out += F(",\"vpd\":");
    out += String(m.vpd, 2);
    out += F(",\"eco2\":");
    out += m.eco2;
    out += '}';
  }
  out += F("]}");
  server.send(200, F("application/json"), out);
}

static const char PAGE_LOGIN_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="es">
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width,initial-scale=1">
  <title>Login - LOTEK BAKARREAN</title>
  <style>
    *{box-sizing:border-box}
    body{font-family:system-ui,sans-serif;margin:0;padding:20px;background:#0f1419;color:#e6edf3;min-height:100vh;display:flex;align-items:center;justify-content:center}
    .box{background:#161b22;border:1px solid #30363d;border-radius:12px;padding:24px;width:100%;max-width:320px}
    h1{font-size:1.2rem;margin:0 0 16px;color:#7ee787;text-align:center}
    label{display:block;margin-bottom:4px;color:#8b949e;font-size:0.9rem}
    input{width:100%;padding:10px 12px;margin-bottom:12px;border:1px solid #30363d;border-radius:6px;background:#0d1117;color:#e6edf3;font-size:1rem}
    button{width:100%;padding:12px;background:#238636;color:#fff;border:none;border-radius:6px;font-size:1rem;font-weight:600;cursor:pointer}
    button:active{background:#2ea043}
    .err{background:#da3633;color:#fff;padding:8px 12px;border-radius:6px;margin-bottom:12px;font-size:0.9rem;display:none}
  </style>
</head>
<body>
  <div class="box">
    <h1>LOTEK BAKARREAN</h1>
    <div class="err" id="err">Usuario o contraseña incorrectos.</div>
    <form method="post" action="/login">
      <label for="user">Usuario</label>
      <input type="text" id="user" name="user" required autocomplete="username">
      <label for="pass">Contraseña</label>
      <input type="password" id="pass" name="pass" required autocomplete="current-password">
      <button type="submit">Entrar</button>
    </form>
  </div>
  <script>
    if (/[?&]err=1/.test(location.search)) document.getElementById('err').style.display='block';
  </script>
</body>
</html>
)rawliteral";

static const char PAGE_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="es">
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width,initial-scale=1">
  <title>LOTEK BAKARREAN</title>
  <style>
    *{box-sizing:border-box}
    body{font-family:system-ui,sans-serif;margin:0;padding:12px;background:#0f1419;color:#e6edf3;min-height:100vh}
    h1{font-size:1.3rem;margin:0 0 12px;color:#7ee787}
    .card{background:#161b22;border:1px solid #30363d;border-radius:8px;padding:12px;margin-bottom:10px}
    .card h2{font-size:0.95rem;margin:0 0 8px;color:#8b949e}
    .row{display:flex;flex-wrap:wrap;gap:8px;margin:4px 0;align-items:center}
    .badge{display:inline-block;padding:4px 10px;border-radius:6px;font-size:0.9rem;font-weight:600}
    .ok{background:#238636;color:#fff}
    .warn{background:#9e6a03;color:#fff}
    .err{background:#da3633;color:#fff}
    .muted{color:#8b949e;font-size:0.85rem}
    #fecha{margin-bottom:8px;color:#8b949e;font-size:0.9rem}
    .aviso{background:#9e6a03;color:#fff;padding:6px 10px;border-radius:6px;margin:4px 0;font-size:0.9rem}
    .btn{border:1px solid #30363d;background:#21262d;color:#e6edf3;padding:6px 10px;border-radius:6px;font-size:0.85rem;cursor:pointer}
    .btn.on{background:#238636;border-color:#238636}
    .act{display:flex;flex-wrap:wrap;gap:8px;align-items:center;margin:8px 0;padding-bottom:8px;border-bottom:1px solid #30363d}
    .act:last-child{border-bottom:0}
    .name{min-width:42px;font-weight:600}
    input[type=text],input[type=number]{background:#0d1117;border:1px solid #30363d;color:#e6edf3;border-radius:6px;padding:6px 8px;width:140px}
    canvas{width:100%;height:160px;background:#0d1117;border-radius:6px;border:1px solid #30363d}
  </style>
</head>
<body>
  <h1>LOTEK BAKARREAN</h1>
  <div id="fecha">--</div>
  <div class="row" style="margin-bottom:10px">
    <span class="badge warn" id="fase">--</span>
    <span class="badge ok" id="vpd">VPD --</span>
    <button class="btn" type="button" onclick="setFase('GERM')">GERM</button>
    <button class="btn" type="button" onclick="setFase('VEG')">VEG</button>
    <button class="btn" type="button" onclick="setFase('FLOR')">FLOR</button>
    <button class="btn" type="button" onclick="setFase('MADU')">MADU</button>
  </div>
  <div id="avisos"></div>
  <div class="card"><h2>DHT Interior</h2><div id="dht-int"></div></div>
  <div class="card"><h2>DHT Exterior</h2><div id="dht-ext"></div></div>
  <div class="card"><h2>Humedad suelo (FC-28)</h2><div id="suelo"></div></div>
  <div class="card"><h2>Calidad aire (ENS160)</h2><div id="aire"></div></div>
  <div class="card"><h2>Historial (~24 h)</h2><canvas id="chart" width="600" height="160"></canvas><div class="muted" id="histInfo">Cargando…</div></div>
  <div class="card"><h2>Fotoperiodo</h2>
    <div class="row">
      <label class="muted">Horas luz</label>
      <input type="number" id="fotoH" min="0" max="24" step="1">
      <label class="muted">Inicio</label>
      <input type="number" id="fotoI" min="0" max="23" step="1">
      <button class="btn" type="button" onclick="saveFoto()">Guardar</button>
    </div>
  </div>
  <div class="card"><h2>Actuadores</h2><div id="acts" class="muted">Cargando…</div></div>
  <div class="card"><h2>IPs de relés</h2><div id="ips" class="muted">Cargando…</div></div>
  <p style="margin-top:12px"><a href="/wifi" style="color:#8b949e;font-size:0.9rem">WiFi</a>
  · <a href="/logout" style="color:#8b949e;font-size:0.9rem">Cerrar sesión</a></p>
  <script>
    function fmt(v,n){ n=n==null?1:n; return v!=null&&!isNaN(v)?Number(v).toFixed(n):'--'; }
    function modoLabel(m){ return m==1?'On':m==2?'Off':'Aut'; }
    function setFase(f){
      fetch('/api/fase',{method:'POST',credentials:'same-origin',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'fase='+encodeURIComponent(f)})
        .then(r=>{ if(r.status===401){location.href='/login';return;} return r.json(); })
        .then(()=>{ actualizar(); actRefresh(); ipsRefresh(); });
    }
    function setModo(id,modo){
      fetch('/api/actuadores',{method:'POST',credentials:'same-origin',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'id='+id+'&modo='+modo})
        .then(r=>{ if(r.status===401){location.href='/login';return;} return r.json(); })
        .then(()=>actRefresh());
    }
    function saveFoto(){
      var h=document.getElementById('fotoH').value, i=document.getElementById('fotoI').value;
      fetch('/api/foto',{method:'POST',credentials:'same-origin',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'horas='+encodeURIComponent(h)+'&inicio='+encodeURIComponent(i)})
        .then(r=>{ if(r.status===401){location.href='/login';return;} return r.json(); })
        .then(function(d){ if(d){ document.getElementById('fotoH').value=d.foto_horas; document.getElementById('fotoI').value=d.foto_inicio; }});
    }
    function saveIp(id){
      var ip=document.getElementById('ip'+id).value;
      fetch('/api/ips',{method:'POST',credentials:'same-origin',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'id='+id+'&ip='+encodeURIComponent(ip)})
        .then(r=>{ if(r.status===401){location.href='/login';return;} return r.json(); })
        .then(()=>ipsRefresh());
    }
    function actRefresh(){
      fetch('/api/actuadores',{credentials:'same-origin'}).then(r=>{ if(r.status===401){location.href='/login';return;} return r.json(); }).then(d=>{
        if(!d||!d.actuadores) return;
        if(d.foto_horas!=null) document.getElementById('fotoH').value=d.foto_horas;
        if(d.foto_inicio!=null) document.getElementById('fotoI').value=d.foto_inicio;
        var h='';
        d.actuadores.forEach(function(a){
          h+='<div class="act"><span class="name">'+a.nombre+'</span>';
          h+='<span class="badge '+(a.on?'ok':'warn')+'">'+(a.on?'ON':'OFF')+'</span>';
          h+='<span class="badge '+(a.ok?'ok':'err')+'">'+(a.ok?'OK':'ERR')+'</span>';
          [0,1,2].forEach(function(m){
            h+='<button class="btn'+(a.modo===m?' on':'')+'" type="button" onclick="setModo('+a.id+','+m+')">'+modoLabel(m)+'</button>';
          });
          h+='</div>';
        });
        document.getElementById('acts').innerHTML=h;
      }).catch(function(){});
    }
    function ipsRefresh(){
      fetch('/api/ips',{credentials:'same-origin'}).then(r=>{ if(r.status===401){location.href='/login';return;} return r.json(); }).then(d=>{
        if(!d||!d.ips) return;
        var h='';
        d.ips.forEach(function(a){
          h+='<div class="row"><span class="name">'+a.nombre+'</span>';
          h+='<input type="text" id="ip'+a.id+'" value="'+a.ip+'" maxlength="15">';
          h+='<button class="btn" type="button" onclick="saveIp('+a.id+')">OK</button></div>';
        });
        document.getElementById('ips').innerHTML=h;
      }).catch(function(){});
    }
    function drawHist(samples){
      var c=document.getElementById('chart'), ctx=c.getContext('2d');
      var W=c.width, H=c.height;
      ctx.clearRect(0,0,W,H);
      if(!samples||!samples.length){ document.getElementById('histInfo').textContent='Sin muestras aún'; return; }
      var n=samples.length, tMin=1e9,tMax=-1e9,hMin=1e9,hMax=-1e9;
      for(var i=0;i<n;i++){ var s=samples[i]; if(s.t<tMin)tMin=s.t; if(s.t>tMax)tMax=s.t; if(s.h<hMin)hMin=s.h; if(s.h>hMax)hMax=s.h; }
      if(tMax-tMin<1){ tMin-=0.5; tMax+=0.5; }
      if(hMax-hMin<1){ hMin-=0.5; hMax+=0.5; }
      function X(i){ return 8+(W-16)*(n===1?0.5:i/(n-1)); }
      function Yt(v){ return H-10-(H-20)*((v-tMin)/(tMax-tMin)); }
      function Yh(v){ return H-10-(H-20)*((v-hMin)/(hMax-hMin)); }
      ctx.strokeStyle='#30363d'; ctx.beginPath(); ctx.moveTo(0,H/2); ctx.lineTo(W,H/2); ctx.stroke();
      ctx.strokeStyle='#7ee787'; ctx.beginPath();
      for(i=0;i<n;i++){ var x=X(i),y=Yt(samples[i].t); if(i===0)ctx.moveTo(x,y); else ctx.lineTo(x,y); }
      ctx.stroke();
      ctx.strokeStyle='#58a6ff'; ctx.beginPath();
      for(i=0;i<n;i++){ x=X(i); y=Yh(samples[i].h); if(i===0)ctx.moveTo(x,y); else ctx.lineTo(x,y); }
      ctx.stroke();
      document.getElementById('histInfo').textContent=n+' pts · T '+fmt(tMin)+'–'+fmt(tMax)+' °C · H '+fmt(hMin)+'–'+fmt(hMax)+' % (verde=T, azul=H)';
    }
    function histRefresh(){
      fetch('/api/historial',{credentials:'same-origin'}).then(r=>{ if(r.status===401){location.href='/login';return;} return r.json(); }).then(d=>{
        if(!d) return; drawHist(d.samples||[]);
      }).catch(function(){});
    }
    function actualizar(){
      fetch('/api/datos', { credentials: 'same-origin' }).then(r=>{ if(r.status===401){ location.href='/login'; return; } return r.json(); }).then(d=>{
        if(!d) return;
        document.getElementById('fecha').textContent = d.fecha || '--';
        document.getElementById('fase').textContent = d.fase || '--';
        document.getElementById('vpd').textContent = 'VPD '+fmt(d.vpd,2)+' kPa';
        var av='';
        if(d.avisos&&(d.avisos.tempAlta||d.avisos.tempBaja||d.avisos.humAlta||d.avisos.humBaja)){
          if(d.avisos.tempAlta)av+='<div class="aviso">Temperatura alta</div>';
          if(d.avisos.tempBaja)av+='<div class="aviso">Temperatura baja</div>';
          if(d.avisos.humAlta)av+='<div class="aviso">Humedad alta</div>';
          if(d.avisos.humBaja)av+='<div class="aviso">Humedad baja</div>';
        }
        document.getElementById('avisos').innerHTML=av||'<span class="muted">Sin avisos</span>';
        if(d.dht_interior&&d.dht_interior.ok)
          document.getElementById('dht-int').innerHTML='<div class="row"><span class="badge ok">'+fmt(d.dht_interior.temperatura)+' °C</span><span class="badge ok">'+fmt(d.dht_interior.humedad)+' %</span><span class="badge ok">avg '+fmt(d.dht_interior.temp_avg)+'/'+fmt(d.dht_interior.hum_avg)+'</span></div>';
        else document.getElementById('dht-int').innerHTML='<span class="muted">Sin datos</span>';
        if(d.dht_exterior&&d.dht_exterior.ok)
          document.getElementById('dht-ext').innerHTML='<div class="row"><span class="badge ok">'+fmt(d.dht_exterior.temperatura)+' °C</span><span class="badge ok">'+fmt(d.dht_exterior.humedad)+' %</span></div>';
        else document.getElementById('dht-ext').innerHTML='<span class="muted">Sin datos</span>';
        if(d.suelo){
          var s='<div class="row">';
          for(var i=0;i<d.suelo.length;i++)
            s+='<span class="badge ok">S'+(i+1)+': '+d.suelo[i].porcentaje+'%</span>';
          s+='</div>';
          document.getElementById('suelo').innerHTML=s;
        }
        if(d.aire&&d.aire.ok)
          document.getElementById('aire').innerHTML='<div class="row"><span class="badge ok">'+fmt(d.aire.temp)+' °C</span><span class="badge ok">'+fmt(d.aire.humedad)+' %</span><span class="badge ok">AQI '+d.aire.aqi+'</span><span class="badge ok">eCO2 '+d.aire.eco2+' ppm</span><span class="badge ok">TVOC '+d.aire.tvoc+' ppb</span></div>';
        else document.getElementById('aire').innerHTML='<span class="muted">Sin datos</span>';
      }).catch(()=>{ document.getElementById('fecha').textContent='Error conexión'; });
    }
    actualizar();
    actRefresh();
    ipsRefresh();
    histRefresh();
    setInterval(actualizar,5000);
    setInterval(actRefresh,5000);
    setInterval(histRefresh,60000);
  </script>
</body>
</html>
)rawliteral";

static void handleLoginGet() {
  server.send_P(200, "text/html", PAGE_LOGIN_HTML);
}

static void handleLoginPost() {
  String user = server.arg("user");
  String pass = server.arg("pass");
  if (user != WEB_USERNAME) {
    server.sendHeader("Location", "/login?err=1", true);
    server.send(302, F("text/plain"), F(""));
    return;
  }
  char hashHex[65];
  hashPassword(pass.c_str(), hashHex);
  if (strcmp(hashHex, WEB_PASSWORD_HASH) != 0) {
    server.sendHeader("Location", "/login?err=1", true);
    server.send(302, F("text/plain"), F(""));
    return;
  }
  char token[33];
  crearSesion(token);
  server.sendHeader("Location", "/", true);
  server.sendHeader("Set-Cookie", "session=" + String(token) + "; HttpOnly; Max-Age=" + String(SESSION_TIMEOUT_SEC) + "; Path=/", true);
  server.send(302, F("text/plain"), F(""));
}

static void handleLogout() {
  String sid;
  if (cookieSessionId(&sid)) {
    for (int i = 0; i < numSesiones; i++)
      if (sesiones[i].usada && strcmp(sesiones[i].id, sid.c_str()) == 0)
        sesiones[i].usada = false;
  }
  server.sendHeader("Location", "/login", true);
  server.sendHeader("Set-Cookie", "session=; HttpOnly; Max-Age=0; Path=/", true);
  server.send(302, F("text/plain"), F(""));
}

// ---- WiFi NVS + AP de emergencia ----

#define WIFI_NVS_NS "wifi"

static char wifiSsid[33];
static char wifiPass[65];
static bool wifiApMode = false;
static bool wifiServerUp = false;
static bool wifiRetrying = false;
static uint32_t wifiLastRetryMs = 0;
static uint32_t wifiRetryStartMs = 0;

static void wifiLoadCredentials() {
  wifiSsid[0] = '\0';
  wifiPass[0] = '\0';
  Preferences prefs;
  if (prefs.begin(WIFI_NVS_NS, true)) {
    String s = prefs.getString("ssid", "");
    String p = prefs.getString("pass", "");
    prefs.end();
    if (s.length() > 0 && s.length() < (int)sizeof(wifiSsid)) {
      s.toCharArray(wifiSsid, sizeof(wifiSsid));
      p.toCharArray(wifiPass, sizeof(wifiPass));
      return;
    }
  }
  strncpy(wifiSsid, WIFI_SSID, sizeof(wifiSsid) - 1);
  wifiSsid[sizeof(wifiSsid) - 1] = '\0';
  strncpy(wifiPass, WIFI_PASSWORD, sizeof(wifiPass) - 1);
  wifiPass[sizeof(wifiPass) - 1] = '\0';
}

static void wifiSaveCredentials(const char* ssid, const char* pass) {
  Preferences prefs;
  if (!prefs.begin(WIFI_NVS_NS, false)) return;
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass ? pass : "");
  prefs.end();
}

static void wifiStartAP() {
  wifiApMode = true;
  WiFi.mode(WIFI_AP_STA);
  uint8_t mac[6];
  WiFi.macAddress(mac);
  char apSsid[20];
  snprintf(apSsid, sizeof(apSsid), "%s%02X%02X", WIFI_AP_PREFIX, mac[4], mac[5]);
  WiFi.softAP(apSsid, WIFI_AP_PASSWORD);
  IPAddress ip = WiFi.softAPIP();
  Serial.println(F("WiFi AP de emergencia:"));
  Serial.print(F("  SSID: "));
  Serial.println(apSsid);
  Serial.print(F("  Pass: "));
  Serial.println(WIFI_AP_PASSWORD);
  Serial.print(F("  Abre http://"));
  Serial.print(ip);
  Serial.println(F("/wifi"));
}

static bool wifiTrySTA(int maxTries) {
  if (wifiSsid[0] == '\0') return false;
  WiFi.mode(wifiApMode ? WIFI_AP_STA : WIFI_STA);
  WiFi.begin(wifiSsid, wifiPass);
  Serial.print(F("WiFi conectando a "));
  Serial.print(wifiSsid);
  int n = 0;
  while (WiFi.status() != WL_CONNECTED && n < maxTries) {
    delay(500);
    Serial.print('.');
    n++;
  }
  Serial.println();
  return WiFi.status() == WL_CONNECTED;
}

static void wifiOnStaOk() {
  Serial.print(F("WiFi OK. IP: "));
  Serial.println(WiFi.localIP());
  if (wifiApMode) {
    WiFi.softAPdisconnect(true);
    wifiApMode = false;
    WiFi.mode(WIFI_STA);
    Serial.println(F("AP de emergencia cerrado"));
  }
  if (MDNS.begin(MDNS_HOSTNAME)) {
    Serial.print(F("mDNS: http://"));
    Serial.print(MDNS_HOSTNAME);
    Serial.println(F(".local"));
  }
}

static const char PAGE_WIFI_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="es">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width,initial-scale=1">
  <title>WiFi - LOTEK BAKARREAN</title>
  <style>
    body{font-family:system-ui,sans-serif;max-width:420px;margin:24px auto;padding:0 16px;background:#0d1117;color:#e6edf3}
    h1{font-size:1.25rem} label{display:block;margin:12px 0 4px;color:#8b949e;font-size:0.9rem}
    input{width:100%;padding:10px;border-radius:8px;border:1px solid #30363d;background:#161b22;color:#e6edf3;box-sizing:border-box}
    button{margin-top:16px;width:100%;padding:12px;border:0;border-radius:8px;background:#238636;color:#fff;font-weight:600}
    .info{background:#161b22;border:1px solid #30363d;border-radius:8px;padding:12px;margin:12px 0;font-size:0.9rem;color:#8b949e}
    a{color:#58a6ff}
  </style>
</head>
<body>
  <h1>Configurar WiFi</h1>
  <div class="info" id="status">Cargando…</div>
  <form method="post" action="/wifi">
    <label>SSID</label>
    <input name="ssid" id="ssid" maxlength="32" required autocomplete="off">
    <label>Contraseña</label>
    <input name="pass" id="pass" type="password" maxlength="64" autocomplete="off">
    <button type="submit">Guardar y reiniciar</button>
  </form>
  <p style="margin-top:16px"><a href="/">Volver</a></p>
  <script>
    fetch('/api/wifi',{credentials:'same-origin'}).then(r=>r.json()).then(d=>{
      document.getElementById('ssid').value=d.ssid||'';
      var t='Modo: '+(d.ap?'AP emergencia':'STA');
      if(d.sta) t+=' · IP '+d.ip;
      if(d.ap) t+=' · AP '+d.ap_ip;
      document.getElementById('status').textContent=t;
    }).catch(()=>{document.getElementById('status').textContent='Sin datos de estado';});
  </script>
</body>
</html>
)rawliteral";

static void handleWifiGet() {
  if (!wifiApMode && !requiereSesion(false)) return;
  server.send_P(200, "text/html", PAGE_WIFI_HTML);
}

static void handleWifiApi() {
  if (!wifiApMode) {
    // API: 401 JSON si no hay sesión
    String sid;
    bool ok = false;
    if (cookieSessionId(&sid)) {
      uint32_t now = (uint32_t)millis();
      for (int i = 0; i < numSesiones; i++) {
        if (sesiones[i].usada && strcmp(sesiones[i].id, sid.c_str()) == 0 && now < sesiones[i].expires_ms) {
          ok = true;
          break;
        }
      }
    }
    if (!ok) {
      server.send(401, F("application/json"), F("{\"error\":\"No autorizado\"}"));
      return;
    }
  }
  StaticJsonDocument<256> doc;
  doc["ssid"] = wifiSsid;
  doc["ap"] = wifiApMode;
  doc["sta"] = (WiFi.status() == WL_CONNECTED);
  if (WiFi.status() == WL_CONNECTED)
    doc["ip"] = WiFi.localIP().toString();
  if (wifiApMode)
    doc["ap_ip"] = WiFi.softAPIP().toString();
  String out;
  serializeJson(doc, out);
  server.send(200, F("application/json"), out);
}

static void handleWifiPost() {
  if (!wifiApMode && !requiereSesion(false)) return;
  String ssid = server.arg("ssid");
  String pass = server.arg("pass");
  ssid.trim();
  if (ssid.length() == 0 || ssid.length() > 32) {
    server.send(400, F("text/plain"), F("SSID invalido"));
    return;
  }
  if (pass.length() > 64) {
    server.send(400, F("text/plain"), F("Password demasiado larga"));
    return;
  }
  wifiSaveCredentials(ssid.c_str(), pass.c_str());
  server.send(200, F("text/html"),
              F("<!DOCTYPE html><html><body style=\"font-family:sans-serif;background:#0d1117;color:#e6edf3;padding:24px\">"
                "<p>WiFi guardado. Reiniciando…</p></body></html>"));
  delay(700);
  ESP.restart();
}

static void handleRoot() {
  if (wifiApMode) {
    server.sendHeader("Location", "/wifi", true);
    server.send(302, F("text/plain"), F(""));
    return;
  }
  if (!requiereSesion(false)) return;
  server.send_P(200, "text/html", PAGE_HTML);
}

void Red_init() {
  memset(sesiones, 0, sizeof(sesiones));
  wifiLoadCredentials();
  Serial.print(F("WiFi credenciales: "));
  Serial.println(wifiSsid[0] ? wifiSsid : "(vacío)");

  if (wifiTrySTA(WIFI_CONNECT_TRIES)) {
    wifiOnStaOk();
  } else {
    Serial.println(F("WiFi STA fallo → AP de emergencia"));
    wifiStartAP();
  }

  server.on("/", handleRoot);
  server.on("/login", HTTP_GET, handleLoginGet);
  server.on("/login", HTTP_POST, handleLoginPost);
  server.on("/logout", handleLogout);
  server.on("/api/datos", enviarJSON);
  server.on("/api/actuadores", HTTP_GET, handleActuadoresGet);
  server.on("/api/actuadores", HTTP_POST, handleActuadoresPost);
  server.on("/api/fase", HTTP_POST, handleFasePost);
  server.on("/api/ips", HTTP_GET, handleIpsGet);
  server.on("/api/ips", HTTP_POST, handleIpsPost);
  server.on("/api/foto", HTTP_POST, handleFotoPost);
  server.on("/api/historial", HTTP_GET, handleHistorialGet);
  server.on("/wifi", HTTP_GET, handleWifiGet);
  server.on("/wifi", HTTP_POST, handleWifiPost);
  server.on("/api/wifi", HTTP_GET, handleWifiApi);
  server.begin();
  wifiServerUp = true;
  wifiLastRetryMs = millis();
  Serial.println(F("Servidor web puerto 80. /wifi para configurar red."));
}

bool Red_estaConectada() {
  return WiFi.status() == WL_CONNECTED;
}

bool Red_enAP() {
  return wifiApMode;
}

void Red_actualizarDatos(const DatosCultivoWeb* datos) {
  if (!datos) return;
  memcpy(&datosWeb, datos, sizeof(DatosCultivoWeb));
  datosWebListos = true;
}

void Red_servir() {
  if (!wifiServerUp) return;
  server.handleClient();

  if (!wifiApMode) return;

  uint32_t now = millis();
  if (!wifiRetrying && (now - wifiLastRetryMs >= WIFI_RETRY_MS) && wifiSsid[0] != '\0') {
    wifiLastRetryMs = now;
    wifiRetryStartMs = now;
    wifiRetrying = true;
    Serial.print(F("Reintento STA: "));
    Serial.println(wifiSsid);
    WiFi.mode(WIFI_AP_STA);
    WiFi.begin(wifiSsid, wifiPass);
  }

  if (wifiRetrying) {
    if (WiFi.status() == WL_CONNECTED) {
      wifiRetrying = false;
      wifiOnStaOk();
    } else if (now - wifiRetryStartMs >= (uint32_t)WIFI_CONNECT_TRIES * 500UL) {
      wifiRetrying = false;
      Serial.println(F("Reintento STA agotado; se mantiene AP"));
    }
  }
}
