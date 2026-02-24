# Plan: Pantalla GMG12864-06D Ver2.2 y tres visualizaciones (KY-040)

## Hardware

- **Pantalla:** GMG12864-06D Ver2.2 (128×64 píxeles, controlador ST7565, SPI 4 hilos).
- **Pines (SPI software,** para no usar I2C ya ocupado por RTC/ENS160/AHT21):
  - SCLK → GPIO 12
  - SDA/DIN → GPIO 13
  - CS → GPIO 14
  - DC/RS → GPIO 27
  - RST → GPIO 26
- **Librería:** U8g2 (constructor `U8G2_ST7565_EA_DOGM128_1_4W_SW_SPI`).
- **Navegación:** KY-040 (ruleta + botón). Girar = cambiar vista o, en vista Consignas, cambiar valor. Pulsar = en Consignas confirmar/entrar en edición.

---

## Las tres visualizaciones

### 1) Estado actual del sistema (vista por defecto)

- **Contenido:** Valores actuales de los sensores.
- **Layout sugerido (128×64):**
  - Línea 1: `LOTEK BAKARREAN` o fecha/hora RTC si hay sitio.
  - Líneas 2–3: Interior: `T: 22.5°C  H: 55%`
  - Línea 4: Exterior: `T: 20.0°C  H: 60%`
  - Línea 5: Suelo (ej. S1: 45% o media de los FC-28).
  - Línea 6: Aire: `AQI: 2  eCO2: 450`
  - Si hay avisos activos: icono o texto `AVISO` en una esquina.
- **Encoder:** Girar = cambiar a siguiente/anterior vista. Botón = sin acción especial (o volver aquí).

### 2) Historial de avisos (fecha y hora)

- **Contenido:** Lista de avisos que se han producido, con fecha y hora (RTC) en el momento del aviso.
- **Datos por aviso:** Tipo (temp alta/baja, hum alta/baja), texto corto, timestamp (ej. `13/02 14:35`).
- **Almacenamiento:** Buffer circular en RAM (ej. últimas 16–24 avisos). Cada entrada: `tipo` (enum) + `fecha/hora` (string o componentes RTC).
- **Registro:** Cuando `Avisos_evaluar` detecta un aviso, se llama a `Pantalla_registrarAviso(tipo)` y se guarda la fecha/hora actual del RTC.
- **Layout:** Lista scrollable. Ejemplo por línea:
  - `13/02 14:35 T>max`
  - `13/02 14:30 H<min`
- **Encoder:** Girar = scroll arriba/abajo en la lista. Botón = volver a vista Estado o salir.

### 3) Cambio de consignas

- **Contenido:** Las cuatro consignas (T min, T max, H min, H max) con valores actuales editables.
- **Comportamiento:**
  - Una consigna está “seleccionada” (invertida o con `>`).
  - Girar ruleta = cambiar el valor de la consigna seleccionada (incremento/decremento, ej. 0.5 °C o 1 %).
  - Pulsar botón = pasar a la siguiente consigna (o confirmar y salir si es la última).
- **Persistencia:** Las consignas deben ser variables (no solo `#define`) para poder editarlas. Opcional: guardar en NVS/Preferences al salir de la vista para que sobrevivan a reinicios.
- **Layout:** Ejemplo:
  - `T min [18.0]°C`
  - `T max [28.0]°C`
  - `H min [40]%`
  - `H max [70]%`
  - Indicador de cuál está seleccionada y valor parpadeante o destacado al editar.

---

## Flujo de navegación (resumen)

| Vista actual | Giro ruleta | Pulsar botón |
|--------------|-------------|--------------|
| 1 Estado     | Ir a vista 2 o 3 (ciclo) | Opcional: ir a Estado |
| 2 Avisos     | Scroll lista arriba/abajo | Volver a Estado (o ciclo vista) |
| 3 Consignas  | Cambiar valor de la consigna seleccionada | Siguiente consigna / confirmar y salir |

- **Cambio de vista:** Solo con la ruleta (o botón largo) para alternar entre 1 ↔ 2 ↔ 3.

---

## Orden de implementación en código

1. **Modulos.h**
   - Añadir sección **Pantalla:** pines LCD, constantes (ej. `PANTALLA_VISTA_ESTADO`, `PANTALLA_VISTA_AVISOS`, `PANTALLA_VISTA_CONSIGNAS`), tamaño del buffer de avisos, `Pantalla_init()`, `Pantalla_actualizar(...)`, `Pantalla_registrarAviso(tipo)`, `Pantalla_setVista`, `Pantalla_getVista`, scroll en avisos.
   - Consignas como variables: `Consignas_getTempMin()` etc. y `Consignas_setTempMin(float)` etc. (o struct con get/set).

2. **Modulos.cpp**
   - Incluir U8g2, crear objeto display (ST7565 SW SPI), `Pantalla_init()`.
   - Buffer de avisos: array de estructuras `{ tipo_aviso, fecha_hora[RTC_ISO_BUF_LEN] }`, índice circular.
   - En `Avisos_evaluar` (o desde `main` tras evaluar): si hay aviso nuevo, llamar `Pantalla_registrarAviso`.
   - Tres funciones de dibujo: `dibujarVistaEstado(...)`, `dibujarVistaAvisos()`, `dibujarVistaConsignas()`.
   - `Pantalla_actualizar(vista, datos_sensores, ...)` que según vista llama a una de las tres.
   - Consignas: variables `float consigna_temp_min` etc., inicializadas con valores por defecto; `Avisos_evaluar` usa esas variables. Funciones get/set. Opcional: Preferences para guardar/cargar.

3. **main.cpp**
   - `Pantalla_init()` en `setup()` (después de RTC/encoder).
   - Variable `vistaActual` (0=Estado, 1=Avisos, 2=Consignas). Encoder rotación → cambiar vista en ciclo.
   - En vista Avisos: encoder → `Pantalla_scrollAvisos(delta)`.
   - En vista Consignas: encoder → cambiar valor de consigna seleccionada; botón → siguiente consigna o confirmar.
   - Cada `loop`: `Pantalla_actualizar(vistaActual, &lecturas, ...)`.

4. **platformio.ini**
   - Añadir dependencia `olikraus/U8g2`.

---

## Resumen

- **Vista 1:** Solo lectura de sensores en pantalla; ruleta cambia de vista.
- **Vista 2:** Historial de avisos con fecha/hora; ruleta hace scroll; registro de avisos con timestamp al producirse.
- **Vista 3:** Consignas editables con ruleta (valor) y botón (siguiente/confirmar); consignas en variables y opcionalmente guardadas en NVS.
