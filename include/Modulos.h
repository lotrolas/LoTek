#ifndef MODULOS_H
#define MODULOS_H

#include <stdint.h>
#include <stddef.h>

// LOTEK BAKARREAN - Declaraciones unificadas de todos los módulos
// Orden: 1) Sensores  2) RTC  3) Consignas  4) Interfaz (encoder)

// =============================================================================
// 1) SENSORES (DHT22, FC-28, ENS160, AHT21)
// =============================================================================

#define DHT_INTERIOR_PIN  4
#define DHT_EXTERIOR_PIN  5
#define DHT_TYPE          DHT22

#define FC28_NUM          4
#define FC28_MIN_RAW      1500   // inmerso en agua -> 100% humedad
#define FC28_MAX_RAW      3500   // aire -> 0% humedad

#define I2C_SDA           21
#define I2C_SCL           22

struct LecturaDHT {
  float temperatura;
  float humedad;
  float temperaturaAvg;  // media móvil EMA
  float humedadAvg;
  float vpd;             // kPa (aire), desde media móvil
  bool ok;
};

struct LecturaSuelo {
  int valorRaw;       // 0-4095 (12-bit ADC)
  int porcentaje;     // 0-100 (seco=0, húmedo=100)
  bool ok;
};

struct LecturaAire {
  float temp;
  float humedad;
  int aqi;            // Índice calidad aire 1-5
  uint16_t eco2;       // eCO2 ppm
  uint16_t tvoc;       // TVOC ppb
  bool ok;
};

float Sensores_calcularVpd(float temperaturaC, float humedadPct);

void SensoresCultivo_init();
LecturaDHT leerDHTInterior();
LecturaDHT leerDHTExterior();
LecturaSuelo leerFC28(uint8_t indice);
LecturaAire leerAire();

// =============================================================================
// 2) RTC DS3231
// =============================================================================

#define RTC_ISO_BUF_LEN  22

bool RTC_init();
bool RTC_estaOK();
void RTC_obtener(uint16_t* anio, uint8_t* mes, uint8_t* dia,
                 uint8_t* hora, uint8_t* minuto, uint8_t* segundo);
void RTC_formatearISO(char* buf, size_t len);
float RTC_temperaturaChip();
void RTC_ajustar(uint16_t anio, uint8_t mes, uint8_t dia,
                 uint8_t hora, uint8_t minuto, uint8_t segundo);
void RTC_ajustarCompilacion();

// =============================================================================
// 3) CONSIGNAS Y AVISOS (consignas editables desde pantalla)
// =============================================================================

#define CONSIGNA_DEFAULT_TEMP_MIN  18.0f
#define CONSIGNA_DEFAULT_TEMP_MAX  28.0f
#define CONSIGNA_DEFAULT_HUM_MIN   40.0f
#define CONSIGNA_DEFAULT_HUM_MAX   70.0f
#define CONSIGNA_DEFAULT_CO2_MAX   1200.0f

// Defaults por fase (además de VEG = CONSIGNA_DEFAULT_*)
#define CONSIGNA_GERM_TEMP_MIN     20.0f
#define CONSIGNA_GERM_TEMP_MAX     28.0f
#define CONSIGNA_GERM_HUM_MIN      65.0f
#define CONSIGNA_GERM_HUM_MAX      80.0f
#define CONSIGNA_GERM_CO2_MAX      1200.0f

#define CONSIGNA_FLORA_TEMP_MIN    18.0f
#define CONSIGNA_FLORA_TEMP_MAX    26.0f
#define CONSIGNA_FLORA_HUM_MIN     40.0f
#define CONSIGNA_FLORA_HUM_MAX     60.0f
#define CONSIGNA_FLORA_CO2_MAX     1000.0f

#define CONSIGNA_MADUR_TEMP_MIN    16.0f
#define CONSIGNA_MADUR_TEMP_MAX    24.0f
#define CONSIGNA_MADUR_HUM_MIN     35.0f
#define CONSIGNA_MADUR_HUM_MAX     50.0f
#define CONSIGNA_MADUR_CO2_MAX     900.0f

enum FaseCultivo : uint8_t {
  FASE_GERM = 0,   // Germinación / plántula
  FASE_VEG = 1,    // Vegetativo
  FASE_FLORA = 2,  // Floración
  FASE_MADUR = 3,  // Maduración
  FASE_NUM = 4
};

struct AvisosEstado {
  bool tempAlta;
  bool tempBaja;
  bool humAlta;
  bool humBaja;
  bool alguno() const { return tempAlta || tempBaja || humAlta || humBaja; }
};

void Avisos_evaluar(const LecturaDHT& interior, AvisosEstado* estado = nullptr);

// Consignas: get/set editables; persistencia NVS (namespace "consignas") + bancos por fase
void Consignas_init();
void Consignas_guardar();
float Consignas_getTempMin();
float Consignas_getTempMax();
float Consignas_getHumMin();
float Consignas_getHumMax();
void Consignas_setTempMin(float v);
void Consignas_setTempMax(float v);
void Consignas_setHumMin(float v);
void Consignas_setHumMax(float v);
float Consignas_getCO2Max();
void Consignas_setCO2Max(float v);
uint8_t Consignas_getFase();
void Consignas_setFase(uint8_t fase);
const char* Consignas_nombreFase();

// =============================================================================
// 4) INTERFAZ USUARIO (encoder KY-040)
// =============================================================================

#define ENCODER_CLK  18
#define ENCODER_DT   19
#define ENCODER_SW   23

void Encoder_init();
int Encoder_leeRotacion();
bool Encoder_botonPulsado();
bool Encoder_botonLargoPulsado();

// =============================================================================
// 5) PANTALLA GMG12864-06D (ST7565) — tres visualizaciones con KY-040
// =============================================================================

#define LCD_SCLK  12
#define LCD_SDA   13
#define LCD_CS    14
#define LCD_DC    27
#define LCD_RST   26

#define PANTALLA_VISTA_INICIO     0   // Inicio: sensorica actual
#define PANTALLA_VISTA_MENU       1   // Menu principal de navegacion
#define PANTALLA_VISTA_CONSIGNAS  2   // Editar consignas
#define PANTALLA_VISTA_AVISOS     3   // Historial de avisos
#define PANTALLA_VISTA_ACTUADORES 4   // Ajustes actuadores
#define PANTALLA_VISTA_RTC        5   // Configuracion fecha/hora
#define PANTALLA_NUM_VISTAS       6

#define PANTALLA_AVISOS_MAX      20  // Tamaño del buffer circular de avisos

enum TipoAviso { AVISO_TEMP_ALTA = 0, AVISO_TEMP_BAJA, AVISO_HUM_ALTA, AVISO_HUM_BAJA, AVISO_NUM };

struct AvisoRegistrado {
  uint8_t tipo;   // TipoAviso
  char fecha[RTC_ISO_BUF_LEN];
};

void Pantalla_init();
void Pantalla_setVista(int vista);
int Pantalla_getVista();
void Pantalla_actualizar(const LecturaDHT* interior, const LecturaDHT* exterior,
                         const LecturaSuelo* suelo, const LecturaAire* aire);
void Pantalla_registrarAviso(uint8_t tipoAviso);
void Pantalla_scrollAvisos(int delta);

// Vista Consignas: 0=Fase, 1=Tmin, 2=Tmax, 3=Hmin, 4=Hmax, 5=CO2, 6=FotoH, 7=FotoIni
#define PANTALLA_CONSIGNA_ITEMS  8
int Pantalla_getConsignaSeleccionada();
void Pantalla_setConsignaSeleccionada(int indice);
void Pantalla_incConsignaValor(int delta);
int Pantalla_getMenuSeleccionada();
void Pantalla_incMenuSeleccion(int delta);

// Vista Actuadores: 0-4 modos (Vent/Hum/Int/Ext/Luz), 5-7 hyst, 8-12 último octeto IP
#define PANTALLA_ACTUADOR_ITEMS  13
int Pantalla_getActuadorSeleccionado();
void Pantalla_setActuadorSeleccionado(int indice);
void Pantalla_incActuadorValor(int delta);

// Vista RTC: 0=Año, 1=Mes, 2=Día, 3=Hora, 4=Min
#define PANTALLA_RTC_ITEMS  5
int Pantalla_getRtcSeleccionado();
void Pantalla_setRtcSeleccionado(int indice);
void Pantalla_incRtcValor(int delta);

// =============================================================================
// 6) ACTUADORES (relés inalámbricos — módulos ESP8266 ESP-01S por WiFi)
// =============================================================================

// Misma red WiFi que la ESP32. Cada módulo ESP-01S con relé tiene su IP (asignada por el router o DHCP estático).
#define RELAY_VENTILADOR_IP     "192.168.1.101"   // 1) Ventilador
#define RELAY_HUMIDIFICADOR_IP  "192.168.1.102"   // 2) Humidificador
#define RELAY_INTRACTOR_IP      "192.168.1.103"   // 3) Intractor
#define RELAY_EXTRACTOR_IP      "192.168.1.104"   // 4) Extractor
#define RELAY_LUZ_IP            "192.168.1.105"   // 5) Luz (fotoperiodo)
#define RELAY_PORT              80
#define RELAY_PATH_ON           "on"
#define RELAY_PATH_OFF          "off"
#define RELAY_HTTP_TIMEOUT_MS   2000
#define RELAY_HTTP_RETRIES      1
#define ACTUADOR_HYST_TEMP      1.0f
#define ACTUADOR_HYST_HUM       5.0f
#define ACTUADOR_HYST_CO2       100.0f
#define FOTO_INICIO_DEFAULT     6     // hora local de encendido de luces (0-23)
#define FOTO_HORAS_GERM         18
#define FOTO_HORAS_VEG          18
#define FOTO_HORAS_FLORA        12
#define FOTO_HORAS_MADUR        12

enum ActuadorId : uint8_t {
  ACTUADOR_VENTILADOR = 0,
  ACTUADOR_HUMIDIFICADOR = 1,
  ACTUADOR_INTRACTOR = 2,
  ACTUADOR_EXTRACTOR = 3,
  ACTUADOR_LUZ = 4,
  ACTUADOR_NUM = 5
};

enum ActuadorModo : uint8_t {
  ACT_MODO_AUTO = 0,
  ACT_MODO_ON = 1,
  ACT_MODO_OFF = 2
};

void Actuadores_init();
void Actuadores_guardar();
void Actuadores_actualizar(const LecturaDHT& interior, const LecturaDHT& exterior, const LecturaAire& aire);
bool Actuadores_estaOn(uint8_t id);
bool Actuadores_ultimoOk(uint8_t id);
int Actuadores_ultimoCodigoHttp(uint8_t id);
const char* Actuadores_nombreCorto(uint8_t id);
uint8_t Actuadores_getModo(uint8_t id);
void Actuadores_setModo(uint8_t id, uint8_t modo);
float Actuadores_getHystTemp();
float Actuadores_getHystHum();
float Actuadores_getHystCO2();
void Actuadores_setHystTemp(float v);
void Actuadores_setHystHum(float v);
void Actuadores_setHystCO2(float v);
const char* Actuadores_getIp(uint8_t id);
bool Actuadores_setIp(uint8_t id, const char* ip);
void Actuadores_incIpUltimoOcteto(uint8_t id, int delta);
uint8_t Actuadores_getFotoHoras();          // horas de luz de la fase actual
void Actuadores_setFotoHoras(uint8_t h);   // 0-24, para fase actual
uint8_t Actuadores_getFotoInicio();
void Actuadores_setFotoInicio(uint8_t hora); // 0-23

// =============================================================================
// 6b) HISTORIAL (anillo en RAM para gráficos web)
// =============================================================================

#define HISTORIAL_MAX           144   // p.ej. 144 × 10 min ≈ 24 h
#define HISTORIAL_PERIODO_MS    (10UL * 60UL * 1000UL)

struct HistMuestra {
  uint32_t epochSec;  // segundos desde 2000-01-01 si hay RTC; si no, millis/1000
  float t;
  float h;
  float vpd;
  uint16_t eco2;
};

void Historial_init();
void Historial_agregar(const LecturaDHT& interior, const LecturaAire& aire);
uint16_t Historial_count();
bool Historial_get(uint16_t logicalNewestFirst, HistMuestra* out);

// =============================================================================
// 7) RED (WiFi + servidor web para móvil)
// =============================================================================

#define WIFI_SSID       "TU_WIFI"      // Default / fallback si NVS vacío
#define WIFI_PASSWORD   "TU_PASSWORD"  // Default / fallback si NVS vacío
#define WIFI_AP_PREFIX  "LOTEK-"       // AP de emergencia: LOTEK-XXXX
#define WIFI_AP_PASSWORD "loteksetup"  // Mín. 8 caracteres (WPA2)
#define WIFI_CONNECT_TRIES 30          // *500 ms ≈ 15 s
#define WIFI_RETRY_MS   60000UL        // Reintento STA en modo AP
#define WEB_SERVER_PORT 80
#define MDNS_HOSTNAME   "lotek-bakarrean"

// Login: solo quien conozca la contraseña puede ver datos y (en el futuro) usar actuadores.
// La contraseña NUNCA se guarda en claro: se guarda su hash SHA-256 (64 caracteres hex).
// Generar hash: python -c "import hashlib; print(hashlib.sha256(b'tu_password').hexdigest())"
#define WEB_USERNAME        "admin"
#define WEB_PASSWORD_HASH  "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"  // hash de ""; sustituir por hash de tu contraseña
#define SESSION_TIMEOUT_SEC (24 * 3600)  // Sesión válida 24 h
#define WEB_MAX_SESSIONS    2             // Máximo de sesiones simultáneas (p. ej. móvil + tablet)

// Snapshot de todas las lecturas para la API / página web
struct DatosCultivoWeb {
  LecturaDHT interior;
  LecturaDHT exterior;
  LecturaSuelo suelo[FC28_NUM];
  LecturaAire aire;
  AvisosEstado avisos;
  char fecha[RTC_ISO_BUF_LEN];
  uint8_t fase;
  float vpd;
};

void Red_init();
bool Red_estaConectada();   // STA asociada a la red doméstica
bool Red_enAP();            // Modo AP de configuración
void Red_actualizarDatos(const DatosCultivoWeb* datos);
void Red_servir();

#endif // MODULOS_H
