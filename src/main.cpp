/**
 * LOTEK BAKARREAN - Controlador de cultivo interior
 * ESP32 + DHT22 (interior/exterior), FC-28 (humedad suelo), ENS160 + AHT21 (calidad aire)
 * Las funciones de sensores están en SensoresCultivo.h / SensoresCultivo.cpp
 */

#include <Arduino.h>
#include "Modulos.h"

// Vista pantalla: 0=Estado, 1=Avisos, 2=Consignas (cambio con ruleta)

// ============== SETUP ==============

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println(F("\n=== LOTEK BAKARREAN - Controlador cultivo interior ===\n"));

  SensoresCultivo_init();
  Consignas_init();
  if (RTC_init()) {
    Serial.println(F("RTC DS3231 OK"));
    if (RTC_estaOK()) {
      char buf[RTC_ISO_BUF_LEN];
      RTC_formatearISO(buf, sizeof(buf));
      Serial.println(buf);
    }
  } else
    Serial.println(F("RTC DS3231 no encontrado (comprobar I2C)."));
  Encoder_init();
  Pantalla_init();
  Red_init();
  Actuadores_init();
  Historial_init();
  Serial.println(F("--- Pantalla + ruleta + actuadores inalámbricos (ESP8266). ---\n"));
}

// ============== LOOP ==============

void loop() {
// ---------------------- Encoder: cambiar vista / scroll / editar consignas -----------------
  int rot = Encoder_leeRotacion();
  bool btn = Encoder_botonPulsado();
  bool btnLong = Encoder_botonLargoPulsado();
  int vista = Pantalla_getVista();

  // Pulsación larga: volver a inicio desde cualquier pantalla.
  if (btnLong) {
    Pantalla_setVista(PANTALLA_VISTA_INICIO);
  } else if (vista == PANTALLA_VISTA_INICIO) {
    if (btn) Pantalla_setVista(PANTALLA_VISTA_MENU);
  } else if (vista == PANTALLA_VISTA_MENU) {
    if (rot != 0) Pantalla_incMenuSeleccion(rot);
    if (btn) {
      int sel = Pantalla_getMenuSeleccionada();
      if (sel == 0) Pantalla_setVista(PANTALLA_VISTA_CONSIGNAS);
      else if (sel == 1) Pantalla_setVista(PANTALLA_VISTA_AVISOS);
      else if (sel == 2) Pantalla_setVista(PANTALLA_VISTA_ACTUADORES);
      else if (sel == 3) Pantalla_setVista(PANTALLA_VISTA_RTC);
    }
  } else if (vista == PANTALLA_VISTA_AVISOS) {
    if (rot != 0) Pantalla_scrollAvisos(-rot);
    if (btn) Pantalla_setVista(PANTALLA_VISTA_MENU);
  } else if (vista == PANTALLA_VISTA_CONSIGNAS) {
    if (rot != 0) Pantalla_incConsignaValor(rot);
    if (btn) {
      if (Pantalla_getConsignaSeleccionada() >= PANTALLA_CONSIGNA_ITEMS - 1)
        Pantalla_setVista(PANTALLA_VISTA_MENU);
      else
        Pantalla_setConsignaSeleccionada(Pantalla_getConsignaSeleccionada() + 1);
    }
  } else if (vista == PANTALLA_VISTA_ACTUADORES) {
    if (rot != 0) Pantalla_incActuadorValor(rot);
    if (btn) {
      if (Pantalla_getActuadorSeleccionado() >= PANTALLA_ACTUADOR_ITEMS - 1)
        Pantalla_setVista(PANTALLA_VISTA_MENU);
      else
        Pantalla_setActuadorSeleccionado(Pantalla_getActuadorSeleccionado() + 1);
    }
  } else if (vista == PANTALLA_VISTA_RTC) {
    if (rot != 0) Pantalla_incRtcValor(rot);
    if (btn) {
      if (Pantalla_getRtcSeleccionado() >= PANTALLA_RTC_ITEMS - 1)
        Pantalla_setVista(PANTALLA_VISTA_MENU);
      else
        Pantalla_setRtcSeleccionado(Pantalla_getRtcSeleccionado() + 1);
    }
  }

  // UI fluida: refresco frecuente de la pantalla/ruleta.
  // Las lecturas pesadas de sensores y red se ejecutan cada 2 s.
  static unsigned long lastSensorMs = 0;
  unsigned long nowMs = millis();
  const unsigned long SENSOR_PERIOD_MS = 2000;
  if (nowMs - lastSensorMs < SENSOR_PERIOD_MS) {
    delay(15);
    return;
  }
  lastSensorMs = nowMs;

//  -------------------- Visualizar fecha y hora  (RTC) -----------------------------------------
  if (RTC_estaOK()) {
    char buf[RTC_ISO_BUF_LEN];
    RTC_formatearISO(buf, sizeof(buf));
    Serial.print(F("["));
    Serial.print(buf);
    Serial.println(F("]"));
  }

//  -------------------- Lecturas  DHT exterior / interior-------------------------------------
  LecturaDHT interior = leerDHTInterior();
  LecturaDHT exterior = leerDHTExterior();
  Serial.println(F("--- DHT22 ---"));
  if (interior.ok) {
    Serial.print(F("  Interior: "));
    Serial.print(interior.temperatura, 1);
    Serial.print(F(" °C, "));
    Serial.print(interior.humedad, 1);
    Serial.println(F(" %"));
  } else
    Serial.println(F("  Interior: error lectura"));
  if (exterior.ok) {
    Serial.print(F("  Exterior: "));
    Serial.print(exterior.temperatura, 1);
    Serial.print(F(" °C, "));
    Serial.print(exterior.humedad, 1);
    Serial.println(F(" %"));
  } else
    Serial.println(F("  Exterior: error lectura"));

// ---------------------- Avisos: evaluar y registrar en pantalla (solo al activarse) ---------
  static bool prevTempAlta = false, prevTempBaja = false, prevHumAlta = false, prevHumBaja = false;
  AvisosEstado avisosEstado;
  Avisos_evaluar(interior, &avisosEstado);
  if (avisosEstado.tempAlta && !prevTempAlta) Pantalla_registrarAviso(AVISO_TEMP_ALTA);
  if (avisosEstado.tempBaja && !prevTempBaja) Pantalla_registrarAviso(AVISO_TEMP_BAJA);
  if (avisosEstado.humAlta && !prevHumAlta) Pantalla_registrarAviso(AVISO_HUM_ALTA);
  if (avisosEstado.humBaja && !prevHumBaja) Pantalla_registrarAviso(AVISO_HUM_BAJA);
  prevTempAlta = avisosEstado.tempAlta;
  prevTempBaja = avisosEstado.tempBaja;
  prevHumAlta = avisosEstado.humAlta;
  prevHumBaja = avisosEstado.humBaja;

  LecturaAire aire = leerAire();
  Actuadores_actualizar(interior, exterior, aire);
  Historial_agregar(interior, aire);

  DatosCultivoWeb datosWeb;
  datosWeb.interior = interior;
  datosWeb.exterior = exterior;
  datosWeb.avisos = avisosEstado;
  datosWeb.aire = aire;
  datosWeb.fase = Consignas_getFase();
  datosWeb.vpd = interior.ok ? interior.vpd : NAN;
  datosWeb.fecha[0] = '\0';
  if (RTC_estaOK())
    RTC_formatearISO(datosWeb.fecha, sizeof(datosWeb.fecha));
  if (interior.ok) {
    Serial.print(F("  VPD int: "));
    Serial.print(interior.vpd, 2);
    Serial.print(F(" kPa  fase="));
    Serial.println(Consignas_nombreFase());
  }

// --------------------- FC-28 Humedad suelo -------------------------------------------------
  Serial.println(F("--- FC-28 Humedad suelo ---"));
  for (int i = 0; i < FC28_NUM; i++) {
    LecturaSuelo s = leerFC28(i);
    datosWeb.suelo[i] = s;
    Serial.print(F("  Sensor "));
    Serial.print(i + 1);
    Serial.print(F(": raw="));
    Serial.print(s.valorRaw);
    Serial.print(F(" -> "));
    Serial.print(s.porcentaje);
    Serial.println(F(" %"));
  }

// --------------------- ENS160 + AHT21 Calidad aire -----------------------------------------
  Serial.println(F("--- ENS160 + AHT21 ---"));
  if (aire.ok) {
    Serial.print(F("  AHT21: "));
    Serial.print(aire.temp, 1);
    Serial.print(F(" °C, "));
    Serial.print(aire.humedad, 1);
    Serial.println(F(" %"));
    Serial.print(F("  AQI: "));
    Serial.print(aire.aqi);
    Serial.print(F("  eCO2: "));
    Serial.print(aire.eco2);
    Serial.print(F(" ppm  TVOC: "));
    Serial.print(aire.tvoc);
    Serial.println(F(" ppb"));
  } else
    Serial.println(F("  Error lectura calidad aire"));

  Pantalla_actualizar(&interior, &exterior, datosWeb.suelo, &datosWeb.aire);

  Red_actualizarDatos(&datosWeb);
  Red_servir();

  Serial.println();
  // Sin bloqueo largo aquí: la periodicidad se controla arriba con SENSOR_PERIOD_MS.
  delay(15);
}
