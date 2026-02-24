# LOTEK BAKARREAN – Controlador de cultivo interior (ESP32)

Controlador de ambiente para cultivo interior con ESP32 y sensores de temperatura, humedad, humedad de suelo y calidad del aire.

## Sensores

| Sensor | Función | Conexión |
|--------|--------|----------|
| **DHT22** x2 | Temperatura y humedad (interior y exterior del cultivo) | Digital (1-wire) |
| **FC-28** x4 | Humedad del suelo (higrómetros) | Entrada analógica |
| **ENS160** | Calidad del aire (eCO2, TVOC, AQI) | I2C |
| **AHT21** | Temperatura y humedad para compensación del ENS160 | I2C (mismo bus) |
| **DS3231** | RTC (reloj en tiempo real) | I2C (mismo bus) |
| **Relés** | Ventilador / humidificador (módulos ESP8266 ESP-01S) | WiFi (misma red que la ESP32) |

## Esquema de conexiones (ESP32 DevKit)

### DHT22 (interior y exterior)

| DHT22 | ESP32 |
|-------|--------|
| VCC | 3.3 V |
| GND | GND |
| DATA (interior) | **GPIO 4** |
| DATA (exterior) | **GPIO 5** |

Usar resistencia de **4,7 kΩ – 10 kΩ** entre DATA y VCC en cada DHT22.

### FC-28 (higrómetros de suelo)

Cada FC-28 tiene salida analógica (AO) y digital (DO). Para este proyecto se usa **solo la salida analógica (AO)**.

| FC-28 | ESP32 |
|-------|--------|
| VCC | 3.3 V |
| GND | GND |
| AO (Sensor 1) | **GPIO 34** |
| AO (Sensor 2) | **GPIO 35** |
| AO (Sensor 3) | **GPIO 36** |
| AO (Sensor 4) | **GPIO 39** |

No conectar el pin DO si no lo usas. Los pines 32–39 son ADC1 y admiten entrada analógica.

### ENS160 + AHT21 (I2C)

Si usas un breakout que integra ENS160 y AHT21 en el mismo módulo, suele compartir I2C:

| Módulo | ESP32 |
|--------|--------|
| VCC | 3.3 V |
| GND | GND |
| SDA | **GPIO 21** |
| SCL | **GPIO 22** |

Direcciones I2C típicas: ENS160 `0x52`, AHT21 `0x38`, DS3231 `0x68` (pueden variar según fabricante).

### RTC DS3231 (I2C, mismo bus)

Conectar al mismo bus I2C (SDA 21, SCL 22):

| DS3231 | ESP32 |
|--------|--------|
| VCC | 3.3 V |
| GND | GND |
| SDA | **GPIO 21** |
| SCL | **GPIO 22** |

Pila de respaldo (CR2032) en el módulo para mantener la hora sin alimentación. La primera vez que se flashea el firmware, si el RTC ha perdido alimentación, se ajusta la hora con la de compilación; luego puedes usar `RTC_ajustar()` o un menú para corregirla.

### Pantalla GMG12864-06D Ver2.2 (ST7565) y tres visualizaciones

Conexión SPI por software (no usa I2C):

| Display | ESP32 |
|---------|--------|
| SCLK | **GPIO 12** |
| SDA/DIN | **GPIO 13** |
| CS | **GPIO 14** |
| DC/RS | **GPIO 27** |
| RST | **GPIO 26** |
| VCC/GND | 3.3 V / GND |

Se cambia de vista con la **ruleta KY-040**:

1. **Estado** — Valores actuales: interior/exterior (T, H), suelo, aire (AQI, eCO2).
2. **Avisos** — Historial de avisos con fecha y hora (scroll con la ruleta; pulsar = volver a Estado).
3. **Consignas** — Editar T mín/máx y H mín/máx: girar = cambiar valor, pulsar = siguiente consigna o salir.

Plan detallado en **`PLAN_PANTALLA.md`**.

### Actuadores inalámbricos (cuatro relés ESP8266 ESP-01S por WiFi)

Los relés son **módulos integrados ESP8266 ESP-01S 5 V** en la misma red WiFi que la ESP32. La ESP32 envía `GET http://IP:80/on` o `GET .../off` a cada uno.

| # | Actuador      | Cuándo se activa |
|---|---------------|------------------|
| 1 | **Ventilador**   | T interior ≥ T máx (apagado cuando T ≤ T máx − histéresis). |
| 2 | **Humidificador** | H interior ≤ H mín (apagado cuando H ≥ H mín + histéresis). |
| 3 | **Intractor**   | Mete aire exterior cuando **(T interior ≥ T máx O eCO2 ≥ CO2 máx)** y **temperatura exterior &lt; interior** (así el aire que entra es más frío). También responde a CO2 alto para renovar aire. |
| 4 | **Extractor**   | Expulsa aire cuando **T interior ≥ T máx** (aire caliente) o **eCO2 ≥ CO2 máx** (renovación por CO2). |

Consigna **CO2 máx** (ppm): por encima de este valor se considera que hace falta renovar aire; se usan intractor (si fuera más frío) y extractor. Se puede editar en la pantalla (vista Consignas, 5.ª línea) y en código con `Consignas_getCO2Max()` / `Consignas_setCO2Max()`.

**Configuración en la ESP32** (`include/Modulos.h`, sección Actuadores):

- `RELAY_VENTILADOR_IP`, `RELAY_HUMIDIFICADOR_IP`, `RELAY_INTRACTOR_IP`, `RELAY_EXTRACTOR_IP`: IP de cada ESP8266.
- `ACTUADOR_HYST_TEMP`, `ACTUADOR_HYST_HUM`, `ACTUADOR_HYST_CO2`: histéresis para evitar ciclos continuos.

**Firmware para cada ESP-01S:** carpeta **`firmware_rele_esp8266/`**. Mismo SSID/contraseña que la ESP32; relé en **GPIO0** (activo en LOW en la mayoría de placas).

## Estructura del código

- **`src/main.cpp`**: `setup()` y `loop()`; orquesta sensores, encoder, consignas y Serial.
- **`include/Modulos.h`**: declaraciones unificadas:
  1. **Sensores** — DHT22, FC-28, ENS160, AHT21
  2. **RTC DS3231** — fecha/hora
  3. **Consignas** — límites editables y `Avisos_evaluar`
  4. **Interfaz** — encoder KY-040
  5. **Pantalla** — GMG12864-06D (ST7565), tres vistas (Estado, Avisos, Consignas)
  6. **Actuadores** — Relés inalámbricos (HTTP a ESP8266), ventilador y humidificador con histéresis
  7. **Red** — WiFi y servidor web
- **`src/Modulos.cpp`**: implementaciones de todo lo declarado en `Modulos.h` (mismo orden).
- **`firmware_rele_esp8266/`**: proyecto aparte para flashear en cada módulo ESP-01S con relé (servidor HTTP `/on` y `/off`).
- **`src/main.cpp`**: `setup()` y `loop()`; orquesta todos los módulos.

Las funciones nuevas se declaran en **`Modulos.h`** en la sección que corresponda y se implementan en **`Modulos.cpp`** en el mismo bloque.

## Calibración FC-28

El código mapea el valor analógico (0–4095) a un porcentaje de humedad. Por defecto:

- **FC28_MIN_RAW = 1500**: valor cuando el sensor está en agua (suelo muy húmedo) → 100 %
- **FC28_MAX_RAW = 3500**: valor en aire (suelo muy seco) → 0 %

Para calibrar: mide el `raw` con el sensor en agua y en suelo seco y ajusta `FC28_MIN_RAW` y `FC28_MAX_RAW` en `include/Modulos.h` (sección Sensores).

## Compilación y subida (PlatformIO)

1. Abrir el proyecto en VS Code / Cursor con la extensión PlatformIO.
2. Conectar la ESP32 por USB.
3. Compilar y subir: **PlatformIO: Upload** o desde terminal:

```bash
cd "c:\Users\joane\Documents\PROIEKTUEK\LOTEK_BAKARREAN\BAKARREAN 1.0\IA"
pio run -t upload
```

4. Monitor serie a 115200 baud para ver las lecturas:

```bash
pio device monitor -b 115200
```

## WiFi y visualización en el móvil

La ESP32 se conecta a tu WiFi doméstico y actúa como servidor web. Cualquier dispositivo en la misma red (móvil, tablet, PC) puede ver los datos del cultivo en el navegador, sin instalar ninguna app.

### Configuración WiFi

En **`include/Modulos.h`** (sección 5) Red), cambia:

- **`WIFI_SSID`**: nombre de tu red WiFi.
- **`WIFI_PASSWORD`**: contraseña de la red.

### Uso desde el móvil

1. Conecta la ESP32 a la corriente y asegúrate de que se conecta al WiFi (en el monitor serie verás "WiFi OK. IP: 192.168.x.x").
2. Conecta el móvil a la **misma red WiFi**.
3. En el navegador del móvil abre:
   - **Por IP**: `http://192.168.x.x` (usa la IP que muestra el Serial).
   - **Por nombre** (mDNS): `http://lotek-bakarrean.local` (puede no funcionar en todos los routers o móviles).

Verás una página con DHT interior/exterior, humedad de suelo (FC-28), calidad del aire (ENS160) y avisos de consignas. Los datos se actualizan solos cada 5 segundos.

### API JSON

- **`GET /`** — Página HTML (requiere estar logueado).
- **`GET /api/datos`** — Devuelve todas las lecturas en JSON (requiere sesión; si no, 401).

## Login y seguridad (datos y futuros actuadores)

El acceso a los datos y, en el futuro, al control de actuadores está protegido por **usuario y contraseña**. Así solo quien conozca la contraseña puede ver datos y actuar sobre el cultivo.

- **La contraseña no se guarda en claro** en la placa: se guarda solo su **hash SHA-256** (64 caracteres en hexadecimal). Así, si alguien lee la memoria o el firmware, no obtiene la contraseña.
- **Sesión con cookie HttpOnly**: tras un login correcto, la ESP32 genera un token aleatorio y lo envía en una cookie. Las peticiones siguientes solo envían esa cookie; la contraseña no vuelve a enviarse. La sesión expira a las 24 h (configurable).
- **Preparado para actuadores**: cuando añadas relés/ventiladores/etc., las rutas que los controlen deben comprobar sesión con la misma función que ya usan `/` y `/api/datos`; no hace falta cambiar el esquema de seguridad.

### Configurar usuario y contraseña

En **`include/Modulos.h`** (sección 5) Red):

- **`WEB_USERNAME`**: usuario para entrar (p. ej. `"admin"`).
- **`WEB_PASSWORD_HASH`**: hash SHA-256 de tu contraseña. **No pongas la contraseña en claro.**

**Generar el hash** (en PC o móvil):

```bash
# En Linux/macOS o WSL (sustituye mipassword por tu contraseña):
python3 -c "import hashlib; print(hashlib.sha256(b'mipassword').hexdigest())"
```

En Windows (PowerShell):

```powershell
# Sustituye mipassword por tu contraseña
[System.BitConverter]::ToString((New-Object System.Security.Cryptography.SHA256Managed).ComputeHash([System.Text.Encoding]::UTF8.GetBytes("mipassword"))).Replace("-","").ToLower()
```

Copia el resultado (64 caracteres hex) y pégalo en `WEB_PASSWORD_HASH` en `Modulos.h`. Por defecto el hash corresponde a contraseña vacía; **cámbialo** antes de usar en red.

### Rutas de login

- **`GET /login`** — Página de inicio de sesión (usuario y contraseña).
- **`POST /login`** — Envía el formulario; si es correcto, redirige a `/` y establece la sesión.
- **`GET /logout`** — Cierra la sesión y redirige a `/login`.

### Futuro: actuadores y más seguridad

- Todas las rutas que **cambien estado** (encender/apagar relés, cambiar consignas, etc.) deben comprobar sesión igual que `/api/datos` (por ejemplo con `requiereSesion(true)` antes de actuar).
- Opcional: cuando quieras **máxima seguridad** en la red local, puedes servir la web por **HTTPS** (certificado autofirmado en la ESP32) para que nadie en la WiFi pueda ver las cookies ni la contraseña en claro. El código actual ya está preparado para añadir esa capa encima.

## Salida por Serial

Cada 2 segundos se imprimen:

- **DHT22**: temperatura y humedad interior y exterior.
- **FC-28**: valor raw y porcentaje de humedad por cada sensor de suelo.
- **ENS160 + AHT21**: temperatura/humedad (AHT21), AQI, eCO2 (ppm) y TVOC (ppb).

## Consignas y avisos

Se usan límites preestablecidos para el interior del cultivo. Si la temperatura o la humedad salen del rango, se envían avisos por Serial:

| Consigna        | Valor por defecto | Aviso cuando…              |
|-----------------|-------------------|----------------------------|
| Temperatura mín | 18 °C             | T interior &lt; 18 °C      |
| Temperatura máx | 28 °C             | T interior &gt; 28 °C      |
| Humedad mín     | 40 %              | H interior &lt; 40 %        |
| Humedad máx     | 70 %              | H interior &gt; 70 %        |

Los valores se definen en `include/Modulos.h` (sección Consignas). La función `Avisos_evaluar(interior, &estado)` opcionalmente rellena un `AvisosEstado` para usar en pantalla o LED.

## Personalización

- **Número de FC-28**: cambiar `FC28_NUM` en `include/Modulos.h` y el array `FC28_PINS[]` en `src/Modulos.cpp` (sección Sensores).
- **Pines DHT22**: modificar `DHT_INTERIOR_PIN` y `DHT_EXTERIOR_PIN` en `include/Modulos.h`.
- **I2C**: cambiar `I2C_SDA` e `I2C_SCL` en `include/Modulos.h`.
- **Consignas**: valores por defecto en `Modulos.h` (`CONSIGNA_DEFAULT_*`); se pueden editar en pantalla (vista 3) y hay get/set en código.
- **Pantalla**: pines `LCD_*` en `Modulos.h`; contraste en `Modulos.cpp` (`u8g2.setContrast`). Detalle de las tres vistas en **`PLAN_PANTALLA.md`**.
- **RTC**: para ajustar la hora por código usar `RTC_ajustar(...)` (declarado en `Modulos.h`, sección RTC).
- **Encoder**: pines `ENCODER_CLK`, `ENCODER_DT`, `ENCODER_SW` en `include/Modulos.h`.
- **Actuadores**: IPs en `RELAY_VENTILADOR_IP`, `RELAY_HUMIDIFICADOR_IP`, `RELAY_INTRACTOR_IP`, `RELAY_EXTRACTOR_IP`; histéresis en `ACTUADOR_HYST_*`. Consigna CO2: `Consignas_getCO2Max()` / `Consignas_setCO2Max()` (también editable en pantalla).
- **WiFi**: `WIFI_SSID`, `WIFI_PASSWORD` y opcionalmente `MDNS_HOSTNAME` en `include/Modulos.h` (sección Red).
- **Login**: `WEB_USERNAME`, `WEB_PASSWORD_HASH`, `SESSION_TIMEOUT_SEC`, `WEB_MAX_SESSIONS` en `include/Modulos.h` (sección Red).

## Licencia

Proyecto de uso libre para cultivo personal / educativo.
