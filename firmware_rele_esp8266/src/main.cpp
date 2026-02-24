/**
 * LOTEK BAKARREAN - Firmware relé inalámbrico (ESP8266 ESP-01S)
 * Conectar a la misma WiFi que la ESP32. Recibe GET /on y GET /off por HTTP.
 * Relé en GPIO0 (activo en LOW en la mayoría de módulos).
 */

#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>

#define WIFI_SSID      "TU_WIFI"       // Misma red que la ESP32
#define WIFI_PASSWORD  "TU_PASSWORD"
#define RELAY_PIN      0               // GPIO0 (relé activo en LOW en muchos módulos)
#define SERVER_PORT    80

ESP8266WebServer server(SERVER_PORT);

void handleRoot() {
  server.send(200, F("text/plain"), F("OK"));
}

void handleOn() {
  digitalWrite(RELAY_PIN, LOW);   // Relé ON (activo bajo)
  server.send(200, F("text/plain"), F("ON"));
}

void handleOff() {
  digitalWrite(RELAY_PIN, HIGH);  // Relé OFF
  server.send(200, F("text/plain"), F("OFF"));
}

void handleNotFound() {
  server.send(404, F("text/plain"), F("404"));
}

void setup() {
  pinMode(RELAY_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, HIGH);  // Inicio con relé apagado

  Serial.begin(115200);
  Serial.println(F("\nLOTEK BAKARREAN - Relé ESP8266"));

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.print(F("WiFi"));
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print('.');
  }
  Serial.println();
  Serial.print(F("IP: "));
  Serial.println(WiFi.localIP());

  server.on(F("/"), handleRoot);
  server.on(F("/on"), handleOn);
  server.on(F("/off"), handleOff);
  server.onNotFound(handleNotFound);
  server.begin();
  Serial.println(F("HTTP /on y /off listos."));
}

void loop() {
  server.handleClient();
}
