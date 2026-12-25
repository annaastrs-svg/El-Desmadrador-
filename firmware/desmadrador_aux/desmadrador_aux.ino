/*
  ====================================================================
   PIZARRON CIENTIFICO  -  escribes a mano, la CYD resuelve
   (version para la CYD ESP32-2432S028 - todo en una sola placa)
  ====================================================================
  Placa:    CYD ESP32-2432S028 (pantalla ILI9341 + touch XPT2046 ya integrados)
  Buzzer:   OPCIONAL, suena cuando da la respuesta

  ANTES DE SUBIRLO
  1) Placa: Herramientas > Placa > esp32 > "ESP32 Dev Module"
  2) Librerias (Administrar bibliotecas):
       - Adafruit ILI9341
       - Adafruit GFX Library
       - XPT2046_Touchscreen   (Paul Stoffregen)
     (LittleFS ya viene incluida con el paquete de ESP32)
  3) Si no sube: manten presionado el boton BOOT mientras empieza a subir.
     Si no aparece el COM: instala el driver CH340.

  CABLES: NINGUNO. La pantalla y el touch ya vienen conectados a la placa:
     Pantalla: SCK 14, MISO 12, MOSI 13, CS 15, DC 2, luz de fondo 21
     Touch:    CLK 25, MISO 39, MOSI 32, CS 33
     Buzzer (opcional): en el conector CN1 -> S a IO22, VCC a 3V3, GND a GND
        (si no tienes buzzer, pon PIN_BUZZER en -1 y no suena nada)

  COMO SE USA (igual que antes)
   - La primera vez te pide calibrar el touch (3 toques en cruces)
     y luego "ENSENAR": dibujas cada simbolo 2 veces para que
     aprenda TU letra. Se guarda y no lo vuelves a hacer.
     (Como cambiaste de placa, tienes que ensenarle tu letra otra vez.)
   - Escribe la operacion simbolo por simbolo. Despues de cada simbolo
     espera un momento (0.65 s) para que lo reconozca.
     Los simbolos de 2 trazos (+ = x ^ 4) dibujalos rapido, sin pausa.
   - Dibuja "=" al final y te da la respuesta (y suena el buzzer).
   - Simbolos:  0-9  +  -  x (por)  / (entre)  ^ (potencia)  ( )  =
                r = raiz cuadrada (una V con palito)   p = pi
                punto decimal = un toquecito en la pantalla
  ====================================================================
*/

#ifndef HOST_TEST
#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include <XPT2046_Touchscreen.h>
#include <LittleFS.h>
#endif
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* ==================================================================
   PARTE 1: LOGICA PURA (reconocedor de trazos + evaluador de cuentas)
   No usa hardware. Reconocedor tipo "$P Point-Cloud".
   ================================================================== */

#define NPTS 32                       // puntos por simbolo despues de remuestrear
struct Pt  { float x, y; uint8_t id; };   // id = numero de trazo
struct Tpl { char sym; uint8_t strokes; Pt pts[NPTS]; };   // strokes = cuantos trazos uso
struct Rec { char sym, sym2; float d, d2; };   // mejor simbolo, segundo mejor y sus distancias
// (los struct van arriba del todo porque Arduino IDE crea prototipos de funciones antes de ver el resto)

#define SIMBOLOS_EXTRA 1              // 1 = agrega  y (ultima respuesta)  y  e (numero e)
#define SIMBOLOS_TRIG  0              // 1 = agrega  s (sin)  c (cos)  t (tan)   (se confunden mas con 5, ( y +)
#define ANGULOS_EN_GRADOS 1           // 1 = sin/cos/tan en grados, 0 = en radianes
static const char SYMS[] = "0123456789+-x/^()=rp"
#if SIMBOLOS_EXTRA
  "ye"
#endif
#if SIMBOLOS_TRIG
  "sct"
#endif
;
#define N_SYMS       ((int)(sizeof(SYMS) - 1))
#define TPL_PER_SYM  3                // cuantas veces dibujas cada simbolo al ensenar
#define MAX_PER_SYM  6                // maximo guardado por simbolo (va aprendiendo)
#define MAX_TPL      (N_SYMS * MAX_PER_SYM)

static Tpl tpls[MAX_TPL];
static int nTpl = 0;

#define MAXRAW 400                    // maximo de puntos por dibujo

static float dist2d(const Pt& a, const Pt& b) {
  float dx = a.x - b.x, dy = a.y - b.y;
  return sqrtf(dx * dx + dy * dy);
}

// Reparte el dibujo en n puntos igual de separados (respeta los trazos)
static bool resamplePts(const Pt* in, int nIn, Pt* out, int n) {
  if (nIn < 1) return false;
  float len = 0;
  for (int i = 1; i < nIn; i++)
    if (in[i].id == in[i - 1].id) len += dist2d(in[i - 1], in[i]);
  if (len < 1e-3f) {                  // solo un punto
    for (int i = 0; i < n; i++) out[i] = in[0];
    return true;
  }
  float I = len / (n - 1), D = 0;
  int k = 0;
  out[k++] = in[0];
  Pt prev = in[0];
  for (int i = 1; i < nIn && k < n; i++) {
    if (in[i].id == in[i - 1].id) {
      float d = dist2d(prev, in[i]);
      while (d > 0 && D + d >= I && k < n) {
        float t = (I - D) / d;
        Pt q;
        q.x = prev.x + t * (in[i].x - prev.x);
        q.y = prev.y + t * (in[i].y - prev.y);
        q.id = in[i].id;
        out[k++] = q;
        prev = q;
        d = dist2d(prev, in[i]);
        D = 0;
      }
      D += d;
    }
    prev = in[i];
  }
  while (k < n) out[k++] = in[nIn - 1];
  return true;
}

// Lo hace del mismo tamano y lo centra (asi no importa donde ni que tan grande lo dibujes)
static void normalizePts(Pt* p, int n) {
  float minx = p[0].x, maxx = minx, miny = p[0].y, maxy = miny;
  for (int i = 1; i < n; i++) {
    if (p[i].x < minx) minx = p[i].x;
    if (p[i].x > maxx) maxx = p[i].x;
    if (p[i].y < miny) miny = p[i].y;
    if (p[i].y > maxy) maxy = p[i].y;
  }
  float sc = fmaxf(maxx - minx, maxy - miny);
  if (sc < 1e-3f) sc = 1;
  float cx = 0, cy = 0;
  for (int i = 0; i < n; i++) {
    p[i].x = (p[i].x - minx) / sc;
    p[i].y = (p[i].y - miny) / sc;
    cx += p[i].x;
    cy += p[i].y;
  }
  cx /= n;
  cy /= n;
  for (int i = 0; i < n; i++) { p[i].x -= cx; p[i].y -= cy; }
}

static float cloudDist(const Pt* a, const Pt* b, int n, int start) {
  bool matched[NPTS];
  for (int i = 0; i < n; i++) matched[i] = false;
  float sum = 0;
  int i = start;
  do {
    int idx = -1;
    float mn = 1e18f;
    for (int j = 0; j < n; j++) {
      if (!matched[j]) {
        float dx = a[i].x - b[j].x, dy = a[i].y - b[j].y;
        float d = dx * dx + dy * dy;           // sin raiz: solo para comparar
        if (d < mn) { mn = d; idx = j; }
      }
    }
    matched[idx] = true;
    float w = 1.0f - (float)((i - start + n) % n) / n;
    sum += w * sqrtf(mn);
    i = (i + 1) % n;
  } while (i != start);
  return sum;
}

static float greedyMatch(const Pt* a, const Pt* b, int n) {
  int step = (int)floorf(powf((float)n, 0.5f));
  if (step < 1) step = 1;
  float mn = 1e9f;
  for (int i = 0; i < n; i += step) {
    float d1 = cloudDist(a, b, n, i);
    float d2 = cloudDist(b, a, n, i);
    mn = fminf(mn, fminf(d1, d2));
  }
  return mn;
}

/* ---------- Limpieza del dibujo ----------
   El touch resistivo da picos sueltos y "ganchitos" al apoyar y al levantar.
   Aqui se quitan antes de reconocer: mediana de 3, promedio de 3 y recorte de las puntas. */
static Pt cleanBuf[MAXRAW];
static Pt medBuf[MAXRAW];

static float med3f(float a, float b, float c) {
  return fmaxf(fminf(a, b), fminf(fmaxf(a, b), c));
}

static int cleanStrokes(const Pt* in, int n, Pt* out) {
  int k = 0, s = 0;
  while (s < n) {
    int e = s;
    while (e + 1 < n && in[e + 1].id == in[s].id) e++;
    int m = e - s + 1;                         // puntos de este trazo
    if (m < 5) {                               // trazo cortito: se deja igual
      for (int i = s; i <= e; i++) out[k++] = in[i];
    } else {
      for (int i = 0; i < m; i++) {            // mediana de 3 (quita picos)
        medBuf[i] = in[s + i];
        if (i > 0 && i < m - 1) {
          medBuf[i].x = med3f(in[s + i - 1].x, in[s + i].x, in[s + i + 1].x);
          medBuf[i].y = med3f(in[s + i - 1].y, in[s + i].y, in[s + i + 1].y);
        }
      }
      int cut = (m >= 14) ? 2 : (m >= 8 ? 1 : 0);   // recorta los ganchitos
      for (int i = cut; i < m - cut; i++) {
        Pt q = medBuf[i];
        if (i > 0 && i < m - 1) {              // promedio de 3 (suaviza)
          q.x = (medBuf[i - 1].x + medBuf[i].x + medBuf[i + 1].x) / 3.0f;
          q.y = (medBuf[i - 1].y + medBuf[i].y + medBuf[i + 1].y) / 3.0f;
        }
        out[k++] = q;
      }
    }
    s = e + 1;
  }
  return k;
}

static int strokeCount(const Pt* p, int n) {
  if (n < 1) return 0;
  int c = 1;
  for (int i = 1; i < n; i++) if (p[i].id != p[i - 1].id) c++;
  return c;
}

// Convierte un dibujo en plantilla (limpia, remuestrea, centra y escala)
static bool buildTpl(Tpl& t, char sym, const Pt* raw, int nRaw) {
  int m = cleanStrokes(raw, nRaw, cleanBuf);
  if (m < 1) return false;
  if (!resamplePts(cleanBuf, m, t.pts, NPTS)) return false;
  normalizePts(t.pts, NPTS);
  t.sym = sym;
  t.strokes = (uint8_t)strokeCount(cleanBuf, m);
  return true;
}

/* ---------- Que tan distintos son dos dibujos (menor = mas parecidos) ----------
   forma ($P)  +  orden y direccion del trazo (distingue 2 de 8, 5 de 6, etc.)
   y un castigo si el numero de trazos no coincide. */
#ifndef K_ORDER
#define K_ORDER    0.0f      // 0 = no importa el orden del trazo (midio mejor asi)
#endif
#ifndef K_STROKES
#define K_STROKES  0.5f       // castigo si el numero de trazos no coincide
#endif
static float tplDist(const Tpl& a, const Tpl& b) {
  float d = greedyMatch(a.pts, b.pts, NPTS);
  if (K_ORDER > 0) {
    float o = 0;
    for (int i = 0; i < NPTS; i++) o += dist2d(a.pts[i], b.pts[i]);
    d += K_ORDER * o;
  }
  int ds = (int)a.strokes - (int)b.strokes;
  if (ds < 0) ds = -ds;
  return d * (1.0f + K_STROKES * ds);
}


static Rec recognize(const Pt* raw, int nRaw) {
  Rec r;
  r.sym = 0; r.sym2 = 0; r.d = 1e9f; r.d2 = 1e9f;
  if (nTpl == 0) return r;
  Tpl c;
  if (!buildTpl(c, '?', raw, nRaw)) return r;
  float best[N_SYMS];
  for (int i = 0; i < N_SYMS; i++) best[i] = 1e9f;
  for (int t = 0; t < nTpl; t++) {
    const char* p = strchr(SYMS, tpls[t].sym);
    if (!p) continue;
    int si = (int)(p - SYMS);
    float d = tplDist(c, tpls[t]);
    if (d < best[si]) best[si] = d;
  }
  for (int i = 0; i < N_SYMS; i++) {
    if (best[i] < r.d) { r.d2 = r.d; r.sym2 = r.sym; r.d = best[i]; r.sym = SYMS[i]; }
    else if (best[i] < r.d2) { r.d2 = best[i]; r.sym2 = SYMS[i]; }
  }
  return r;
}

static bool addTemplate(char sym, const Pt* raw, int nRaw) {
  if (nTpl >= MAX_TPL) return false;
  if (!buildTpl(tpls[nTpl], sym, raw, nRaw)) return false;
  nTpl++;
  return true;
}

// Aprende un dibujo nuevo (nt.sym ya viene puesto). Si ya hay muchos, reemplaza el mas parecido.
static void learnTemplate(const Tpl& nt) {
  int cnt = 0, nearest = -1;
  float nd = 1e9f;
  for (int t = 0; t < nTpl; t++) {
    if (tpls[t].sym != nt.sym) continue;
    cnt++;
    float d = tplDist(nt, tpls[t]);
    if (d < nd) { nd = d; nearest = t; }
  }
  if (cnt < MAX_PER_SYM && nTpl < MAX_TPL) tpls[nTpl++] = nt;
  else if (nearest >= 0) tpls[nearest] = nt;
}

/* ---------- Un trazo ya terminado, ?es parte del mismo simbolo que el dibujo actual? ----------
   Se compara DONDE quedo el trazo completo contra la zona del dibujo actual:
   - si se encima en horizontal (la raya de "=", la vertical de "+", la otra mitad de un 8)
     y no esta muy lejos hacia arriba o abajo, es el MISMO simbolo;
   - si queda al lado (otro numero), es otro simbolo y el anterior se reconoce de inmediato. */
#ifndef GRP_OVL
#define GRP_OVL 0.15f
#endif
static bool strokeBelongs(const Pt* g, int n, const Pt* s, int m) {
  if (n < 1 || m < 1) return false;
  float gx0 = g[0].x, gx1 = gx0, gy0 = g[0].y, gy1 = gy0;
  for (int i = 1; i < n; i++) {
    if (g[i].x < gx0) gx0 = g[i].x;
    if (g[i].x > gx1) gx1 = g[i].x;
    if (g[i].y < gy0) gy0 = g[i].y;
    if (g[i].y > gy1) gy1 = g[i].y;
  }
  float sx0 = s[0].x, sx1 = sx0, sy0 = s[0].y, sy1 = sy0;
  for (int i = 1; i < m; i++) {
    if (s[i].x < sx0) sx0 = s[i].x;
    if (s[i].x > sx1) sx1 = s[i].x;
    if (s[i].y < sy0) sy0 = s[i].y;
    if (s[i].y > sy1) sy1 = s[i].y;
  }
  float gw = gx1 - gx0, gh = gy1 - gy0;
  float ix = fminf(gx1, sx1) - fmaxf(gx0, sx0);              // cuanto se encima en horizontal
  float minw = fmaxf(fminf(gw, sx1 - sx0), 6.0f);
  if (ix <= 0 || ix / minw < GRP_OVL) return false;
  float my = 0.6f * fmaxf(fmaxf(gw, gh), fmaxf(sx1 - sx0, sy1 - sy0)) + 8.0f;
  return sy1 >= gy0 - my && sy0 <= gy1 + my;
}

static void bboxOf(const Pt* p, int n, float* w, float* h) {
  float minx = p[0].x, maxx = minx, miny = p[0].y, maxy = miny;
  for (int i = 1; i < n; i++) {
    if (p[i].x < minx) minx = p[i].x;
    if (p[i].x > maxx) maxx = p[i].x;
    if (p[i].y < miny) miny = p[i].y;
    if (p[i].y > maxy) maxy = p[i].y;
  }
  *w = maxx - minx;
  *h = maxy - miny;
}

/* ---------- Evaluador:  + - x / ^ ( ) r(raiz) p(pi) y multiplicacion implicita ---------- */
static const char* ps;
static int pp;
static bool perr;
static double lastAns = 0;          // la ultima respuesta (simbolo y)

static double parseExpr();
static double parseUnary();

static char peekc() { return ps[pp]; }

static double parsePrimary() {
  char c = peekc();
  if (c == '(') {
    pp++;
    double v = parseExpr();
    if (peekc() == ')') pp++;          // si falta cerrar el parentesis, lo cierra solo
    return v;
  }
  if (c == 'r') {
    pp++;
    double v = parsePrimary();
    if (v < 0) { perr = true; return 0; }
    return sqrt(v);
  }
  if (c == 'p') { pp++; return 3.14159265358979323846; }
  if (c == 'e') { pp++; return 2.71828182845904523536; }
  if (c == 'y') { pp++; return lastAns; }
  if (c == 's' || c == 'c' || c == 't') {          // sin, cos, tan
    pp++;
    double v = parsePrimary();
    if (perr) return 0;
#if ANGULOS_EN_GRADOS
    v = v * 3.14159265358979323846 / 180.0;
#endif
    if (c == 's') return sin(v);
    if (c == 'c') return cos(v);
    if (fabs(cos(v)) < 1e-12) { perr = true; return 0; }
    return tan(v);
  }
  if ((c >= '0' && c <= '9') || c == '.') {
    char buf[24];
    int k = 0;
    while ((peekc() >= '0' && peekc() <= '9') || peekc() == '.') {
      if (k < 22) buf[k++] = peekc();
      pp++;
    }
    buf[k] = 0;
    return atof(buf);
  }
  perr = true;
  return 0;
}

static double parsePow() {
  double b = parsePrimary();
  if (!perr && peekc() == '^') {
    pp++;
    double e = parseUnary();
    return pow(b, e);
  }
  return b;
}

static double parseUnary() {
  if (peekc() == '-') { pp++; return -parseUnary(); }
  if (peekc() == '+') { pp++; return parseUnary(); }
  return parsePow();
}

static double parseTerm() {
  double v = parseUnary();
  while (!perr) {
    char c = peekc();
    if (c == 'x' || c == '*') { pp++; v *= parseUnary(); }
    else if (c == '/') {
      pp++;
      double d = parseUnary();
      if (d == 0) { perr = true; return 0; }
      v /= d;
    }
    else if (c == '(' || c == 'p' || c == 'r' || c == 'e' || c == 'y' || c == 's' || c == 'c' || c == 't' || (c >= '0' && c <= '9')) {
      v *= parsePow();                 // 2(3+4)  2p  3r9
    }
    else break;
  }
  return v;
}

static double parseExpr() {
  double v = parseTerm();
  while (!perr) {
    char c = peekc();
    if (c == '+') { pp++; v += parseTerm(); }
    else if (c == '-') { pp++; v -= parseTerm(); }
    else break;
  }
  return v;
}

static bool evalExpr(const char* s, double* out) {
  char buf[48];
  int n = 0;
  for (; s[n] && s[n] != '=' && n < 46; n++) buf[n] = s[n];
  buf[n] = 0;
  if (n == 0) return false;
  ps = buf;
  pp = 0;
  perr = false;
  double v = parseExpr();
  if (perr || peekc() != 0) return false;
  if (v != v || fabs(v) > 1e300) return false;
  *out = v;
  return true;
}

/* ==================================================================
   PARTE 2: HARDWARE (pantalla, touch, buzzer, memoria)
   ================================================================== */
#ifndef HOST_TEST

// ---- pines de la CYD (ya vienen conectados en la placa) ----
#define PIN_TFT_SCK   14
#define PIN_TFT_MISO  12
#define PIN_TFT_MOSI  13
#define PIN_TFT_CS    15
#define PIN_TFT_DC     2
#define PIN_TFT_BL    21
#define PIN_T_CLK     25
#define PIN_T_MISO    39
#define PIN_T_MOSI    32
#define PIN_T_CS      33
#define PIN_BUZZER    22     // pon -1 si no tienes buzzer

// ---- ajustes que puedes cambiar ----
#define GROUP_PAUSE_MS 800     // pausa para dar por terminado un simbolo
#define REJECT_DIST    2.2f    // mas alto = acepta dibujos mas feos
#define PREGUNTAR_SI_DUDA 1    // 1 = si dudo entre 2 simbolos te pregunto (y aprendo de tu respuesta)
#define AMBIG_RATIO    1.25f   // mas alto = pregunta mas seguido
#define TFT_ROTATION   1       // si sale de cabeza, cambia a 3
#define TFT_INVERT     0       // si los colores salen invertidos, pon 1

SPIClass tftSPI(HSPI);      // la pantalla usa HSPI
SPIClass touchSPI(VSPI);    // el touch usa VSPI
Adafruit_ILI9341 tft(&tftSPI, PIN_TFT_DC, PIN_TFT_CS, -1);
XPT2046_Touchscreen ts(PIN_T_CS);

// ---- colores y zonas de la pantalla (320 x 240) ----
#define BLACK   ILI9341_BLACK
#define WHITE   ILI9341_WHITE
#define GREEN   ILI9341_GREEN
#define RED     ILI9341_RED
#define YELLOW  ILI9341_YELLOW
#define CYAN    ILI9341_CYAN
#define GREY    ILI9341_DARKGREY
#define NAVY    ILI9341_NAVY
const int W = 320, H = 240;
const int BAR_H = 30;                 // barra de arriba (operacion)
const int CAN_Y0 = 30, CAN_Y1 = 184;  // pizarron
const int RES_Y = 187;                // barra de resultado
const int RES_H = 24;
const int BTN_Y = 214, BTN_H = 26;    // botones

// ---- estado ----
enum Mode { M_CALC, M_TEACH, M_ASK, M_MENU };
static Mode mode = M_CALC;
static int teachIdx = 0, teachTotal = 0;
static Tpl pendTpl;                 // dibujo en duda (modo M_ASK)
static char pendA = 0, pendB = 0;
static uint32_t lastGoodMs = 0;
static bool skipNext = false;

static Pt raw[MAXRAW];
static int nRaw = 0;
static uint8_t strokeId = 0;
static bool penDown = false, startedInCanvas = false, haveLast = false, strokeHasPts = false;
static int lastX = 0, lastY = 0;
static uint32_t lastTouchMs = 0, lastLiftMs = 0;

static char expr[40];
static int nExpr = 0;
static bool solved = false;

// ---- calibracion del touch ----
struct Cal { uint32_t magic; int32_t swp; float ax, bx, ay, by; };
#define CAL_MAGIC 0xCA11B002
static Cal cal = { 0, 0, 320.0f / 4096, 0, 240.0f / 4096, 0 };

// ---- sonido (con PWM del ESP32; sirve en el paquete esp32 version 2 y 3) ----
static void buzzOn(int f) {
  if (PIN_BUZZER < 0) return;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWriteTone(PIN_BUZZER, f);
#else
  ledcWriteTone(0, f);
#endif
}
static void buzzOff() { buzzOn(0); }
static void buzzInit() {
  if (PIN_BUZZER < 0) return;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(PIN_BUZZER, 2000, 8);
#else
  ledcSetup(0, 2000, 8);
  ledcAttachPin(PIN_BUZZER, 0);
#endif
  buzzOff();
}
static void beepOK() {
  buzzOn(1800); delay(90);
  buzzOff();    delay(20);
  buzzOn(2600); delay(160);
  buzzOff();
}
static void beepErr() {
  buzzOn(300); delay(250);
  buzzOff();
}
static void beepTick() {
  buzzOn(3000); delay(20);
  buzzOff();
}

// ---- guardar / cargar (memoria flash) ----
#define TPL_MAGIC 0x504E5A03
struct TplHdr { uint32_t magic; int32_t n; };

static void saveCal() {
  File f = LittleFS.open("/cal.bin", "w");
  if (!f) return;
  f.write((const uint8_t*)&cal, sizeof(cal));
  f.close();
}
static bool loadCal() {
  File f = LittleFS.open("/cal.bin", "r");
  if (!f) return false;
  Cal c;
  int n = f.read((uint8_t*)&c, sizeof(c));
  f.close();
  if (n != (int)sizeof(c) || c.magic != CAL_MAGIC) return false;
  cal = c;
  return true;
}
static void saveTemplates() {
  File f = LittleFS.open("/tpl.bin", "w");
  if (!f) return;
  TplHdr h = { TPL_MAGIC, nTpl };
  f.write((const uint8_t*)&h, sizeof(h));
  f.write((const uint8_t*)tpls, sizeof(Tpl) * nTpl);
  f.close();
}
static bool loadTemplates() {
  nTpl = 0;
  File f = LittleFS.open("/tpl.bin", "r");
  if (!f) return false;
  TplHdr h;
  if (f.read((uint8_t*)&h, sizeof(h)) != (int)sizeof(h) || h.magic != TPL_MAGIC || h.n <= 0 || h.n > MAX_TPL) {
    f.close();
    return false;
  }
  int need = sizeof(Tpl) * h.n;
  if (f.read((uint8_t*)tpls, need) != need) { f.close(); return false; }
  f.close();
  nTpl = h.n;
  return true;
}

// ---- touch ----
static bool readRaw(int& rx, int& ry) {
  if (!ts.touched()) return false;
  TS_Point p = ts.getPoint();
  rx = p.x;
  ry = p.y;
  return true;
}

static int med3i(int a, int b, int c) {
  if (a > b) { int t = a; a = b; b = t; }
  if (b > c) { int t = b; b = c; c = t; }
  if (a > b) b = a;
  return b;
}

// Lee 3 veces y se queda con la mediana; si las 3 no coinciden, ignora el toque (ruido)
static bool getTouch(int& x, int& y) {
  int rx[3], ry[3];
  for (int k = 0; k < 3; k++) {
    if (!readRaw(rx[k], ry[k])) return false;
  }
  int mnx = min(rx[0], min(rx[1], rx[2])), mxx = max(rx[0], max(rx[1], rx[2]));
  int mny = min(ry[0], min(ry[1], ry[2])), mxy = max(ry[0], max(ry[1], ry[2]));
  if (mxx - mnx > 160 || mxy - mny > 160) return false;     // lecturas que no coinciden = ruido
  int mx = med3i(rx[0], rx[1], rx[2]);
  int my = med3i(ry[0], ry[1], ry[2]);
  float a = cal.swp ? my : mx;
  float b = cal.swp ? mx : my;
  x = (int)(cal.ax * a + cal.bx);
  y = (int)(cal.ay * b + cal.by);
  if (x < 0) x = 0;
  if (x > W - 1) x = W - 1;
  if (y < 0) y = 0;
  if (y > H - 1) y = H - 1;
  return true;
}

static void drawCross(int x, int y) {
  tft.drawLine(x - 10, y, x + 10, y, WHITE);
  tft.drawLine(x, y - 10, x, y + 10, WHITE);
  tft.drawCircle(x, y, 5, YELLOW);
}

static void tapTarget(int tx, int ty, int& rx, int& ry) {
  tft.fillScreen(BLACK);
  drawCross(tx, ty);
  tft.setTextSize(1);
  tft.setTextColor(WHITE);
  tft.setCursor(70, 112);
  tft.print("Toca la cruz y suelta");
  int x = 0, y = 0;
  while (!readRaw(x, y)) delay(5);
  long sx = 0, sy = 0;
  int n = 0;
  uint32_t t0 = millis();
  while (readRaw(x, y) && n < 30) {
    if (millis() - t0 > 80) { sx += x; sy += y; n++; }
    delay(8);
  }
  if (n == 0) { sx = x; sy = y; n = 1; }
  rx = sx / n;
  ry = sy / n;
  uint32_t quiet = millis();
  while (millis() - quiet < 250) {
    if (readRaw(x, y)) quiet = millis();
    delay(5);
  }
  beepTick();
}

static void calibrate() {
  int r1x, r1y, r2x, r2y, r3x, r3y;
  tapTarget(10, 10, r1x, r1y);
  tapTarget(W - 10, 10, r2x, r2y);
  tapTarget(W - 10, H - 10, r3x, r3y);
  cal.swp = (abs(r2y - r1y) > abs(r2x - r1x)) ? 1 : 0;
  float a1, a2, b0, b3;
  if (!cal.swp) { a1 = r1x; a2 = r2x; b0 = (r1y + r2y) / 2.0f; b3 = r3y; }
  else          { a1 = r1y; a2 = r2y; b0 = (r1x + r2x) / 2.0f; b3 = r3x; }
  float da = a2 - a1, db = b3 - b0;
  if (fabsf(da) < 50 || fabsf(db) < 50) {      // toques malos, repetir
    tft.fillScreen(BLACK);
    tft.setCursor(40, 110);
    tft.setTextColor(RED);
    tft.print("Calibracion mala, otra vez");
    delay(1200);
    calibrate();
    return;
  }
  cal.ax = (W - 20) / da;
  cal.bx = 10 - cal.ax * a1;
  cal.ay = (H - 20) / db;
  cal.by = 10 - cal.ay * b0;
  cal.magic = CAL_MAGIC;
  saveCal();
}

// ---- dibujo de la interfaz ----
static void putGlyph(char c) {
  if (c == 'r') tft.write((uint8_t)251);        // raiz
  else if (c == 'p') tft.write((uint8_t)227);   // pi
  else tft.write((uint8_t)c);
}

static void clearBoard() {
  tft.fillRect(0, CAN_Y0, W, CAN_Y1 - CAN_Y0 + 1, BLACK);
  tft.drawRect(0, CAN_Y0, W, CAN_Y1 - CAN_Y0 + 1, GREY);
}

static void showExpr() {
  tft.fillRect(0, 0, W, BAR_H, BLACK);
  tft.setTextSize(2);
  tft.setTextColor(CYAN);
  tft.setCursor(4, 8);
  int start = nExpr > 25 ? nExpr - 25 : 0;      // si es larga, muestra el final
  for (int i = start; i < nExpr; i++) putGlyph(expr[i]);
}

static void showResult(const char* s, uint16_t color) {
  tft.fillRect(0, RES_Y, W, RES_H, BLACK);
  tft.setTextSize(2);
  tft.setTextColor(color);
  tft.setCursor(4, RES_Y + 4);
  tft.print(s);
}

static void showMsg(const char* s) {
  tft.fillRect(0, RES_Y, W, RES_H, BLACK);
  tft.setTextSize(1);
  tft.setTextColor(YELLOW);
  tft.setCursor(4, RES_Y + 8);
  tft.print(s);
}

static void drawButton(int x, int w, const char* label) {
  tft.fillRoundRect(x, BTN_Y, w, BTN_H, 5, NAVY);
  tft.drawRoundRect(x, BTN_Y, w, BTN_H, 5, CYAN);
  tft.setTextSize(2);
  tft.setTextColor(WHITE);
  int len = strlen(label);
  tft.setCursor(x + (w - 12 * len) / 2, BTN_Y + 5);
  tft.print(label);
}

static void drawCalcButtons() {
  tft.fillRect(0, BTN_Y, W, BTN_H, BLACK);
  drawButton(0, 104, "BORRAR");
  drawButton(108, 104, "ENSENAR");
  drawButton(216, 104, "ATRAS");
}

static void glyphLabel(char c, char* out) {
  out[0] = (c == 'r') ? (char)251 : (c == 'p') ? (char)227 : c;
  out[1] = 0;
}

static void drawAskButtons() {
  char a[2], b[2];
  glyphLabel(pendA, a);
  glyphLabel(pendB, b);
  tft.fillRect(0, BTN_Y, W, BTN_H, BLACK);
  drawButton(0, 104, a);
  drawButton(108, 104, b);
  drawButton(216, 104, "NINGUNO");
  showMsg("Dudo: toca cual dibujaste");
}

static void drawUI() {
  tft.fillScreen(BLACK);
  clearBoard();
  if (mode == M_CALC) {
    drawCalcButtons();
    showExpr();
  } else if (mode == M_MENU) {
    tft.fillRect(0, BTN_Y, W, BTN_H, BLACK);
    drawButton(0, 104, "NUEVO");
    drawButton(108, 104, "MAS");
    drawButton(216, 104, "VOLVER");
    showMsg("NUEVO: borra y reaprende | MAS: agrega ejemplos");
  } else {
    drawButton(108, 104, "CANCELAR");
  }
}

static const char* symHint(char c) {
  switch (c) {
    case '+': return "suma: una cruz (2 trazos)";
    case '-': return "resta: una raya horizontal";
    case 'x': return "por: una X (2 trazos)";
    case '/': return "entre: una diagonal /";
    case '^': return "potencia: un techito ^ (2 trazos)";
    case '(': return "parentesis que abre";
    case ')': return "parentesis que cierra";
    case '=': return "igual: dos rayas (2 trazos)";
    case 'r': return "raiz: una V con palito";
    case 'p': return "pi";
    case 'y': return "y: la ultima respuesta";
    case 'e': return "e: numero de Euler";
    case 's': return "s: seno (escribe s30)";
    case 'c': return "c: coseno";
    case 't': return "t: tangente";
    default:  return "numero";
  }
}

static void drawTeachPrompt() {
  char sym = SYMS[teachIdx % N_SYMS];
  tft.fillRect(0, 0, W, BAR_H, BLACK);
  tft.setTextSize(2);
  tft.setTextColor(YELLOW);
  tft.setCursor(4, 8);
  tft.print("DIBUJA:");
  tft.setTextSize(3);
  tft.setTextColor(WHITE);
  tft.setCursor(110, 4);
  putGlyph(sym);
  char b[16];
  snprintf(b, sizeof(b), "%d/%d", teachIdx + 1, teachTotal);
  tft.setTextSize(2);
  tft.setTextColor(CYAN);
  tft.setCursor(220, 8);
  tft.print(b);
  showMsg(symHint(sym));
}

// ---- acciones ----
static void startTeach(bool fresh) {
  if (fresh) { nTpl = 0; teachTotal = N_SYMS * TPL_PER_SYM; }
  else teachTotal = N_SYMS;
  teachIdx = 0;
  mode = M_TEACH;
  nRaw = 0;
  strokeId = 0;
  drawUI();
  drawTeachPrompt();
}

static void clearAll() {
  nExpr = 0;
  expr[0] = 0;
  solved = false;
  nRaw = 0;
  strokeId = 0;
  clearBoard();
  showExpr();
  showResult("", WHITE);
}

static void acceptSymbol(char c);

static void onButton(int x) {
  int idx = x < 106 ? 0 : (x < 214 ? 1 : 2);
  if (mode == M_CALC) {
    if (idx == 0) clearAll();
    else if (idx == 1) { mode = M_MENU; nRaw = 0; strokeId = 0; drawUI(); }
    else if (nRaw > 0) {                        // ATRAS: cancela lo que estas dibujando
      nRaw = 0;
      strokeId = 0;
      clearBoard();
      showMsg("Dibujo cancelado");
    } else {                                    // ATRAS: quita el ultimo simbolo
      if (nExpr > 0) nExpr--;
      expr[nExpr] = 0;
      solved = false;
      clearBoard();
      showExpr();
      showResult("", WHITE);
    }
  } else if (mode == M_MENU) {
    if (idx == 0) startTeach(true);
    else if (idx == 1) startTeach(false);
    else { mode = M_CALC; drawUI(); }
  } else if (mode == M_ASK) {
    if (idx < 2) {
      Tpl t = pendTpl;
      t.sym = idx == 0 ? pendA : pendB;
      learnTemplate(t);
      saveTemplates();
      mode = M_CALC;
      drawCalcButtons();
      acceptSymbol(t.sym);
    } else {
      mode = M_CALC;
      drawCalcButtons();
      showMsg("Descartado");
    }
    clearBoard();
    lastLiftMs = millis();
  } else if (idx == 1) {          // CANCELAR (ensenar)
    loadTemplates();
    mode = M_CALC;
    nRaw = 0;
    strokeId = 0;
    drawUI();
    if (nTpl == 0) showMsg("Aun no sabe tu letra: toca ENSENAR");
  }
  delay(200);
}

static void solve() {
  double v;
  char out[40];
  expr[nExpr] = 0;
  if (evalExpr(expr, &v)) {
    lastAns = v;
    snprintf(out, sizeof(out), "= %.10g", v);
    showResult(out, GREEN);
    beepOK();
  } else {
    showResult("Error", RED);
    beepErr();
  }
  solved = true;
}

static void acceptSymbol(char c) {
  if (c == '=') {
    solve();
  } else {
    if (nExpr < 38) { expr[nExpr++] = c; expr[nExpr] = 0; }
    showExpr();
    showResult("", WHITE);
  }
}

static void finishGroup() {
  float bw, bh;
  bboxOf(raw, nRaw, &bw, &bh);

  if (mode == M_TEACH) {
    char sym = SYMS[teachIdx % N_SYMS];
    if (bw < 12 && bh < 12) {                  // muy chico, repetir
      showMsg("Muy chico, dibujalo mas grande");
      clearBoard();
      nRaw = 0;
      strokeId = 0;
      return;
    }
    Tpl t;
    if (buildTpl(t, sym, raw, nRaw)) {
      if (teachTotal == N_SYMS * TPL_PER_SYM) { if (nTpl < MAX_TPL) tpls[nTpl++] = t; }
      else learnTemplate(t);
    }
    teachIdx++;
    clearBoard();
    nRaw = 0;
    strokeId = 0;
    beepTick();
    if (teachIdx >= teachTotal) {
      saveTemplates();
      mode = M_CALC;
      drawUI();
      showMsg("Listo! Ya sabe tu letra. Escribe una cuenta");
      beepOK();
    } else {
      drawTeachPrompt();
    }
    return;
  }

  if (bw < 9 && bh < 9) {                      // un toquecito = punto decimal
    nRaw = 0;
    strokeId = 0;
    acceptSymbol('.');
    return;
  }
  Rec r = recognize(raw, nRaw);
  Serial.printf("simbolo: %c (%.2f)  segundo: %c (%.2f)  trazos: %d\n",
                r.sym ? r.sym : '?', r.d, r.sym2 ? r.sym2 : '?', r.d2, (int)strokeId);
  bool doAsk = PREGUNTAR_SI_DUDA && r.sym && r.sym2 && r.d <= REJECT_DIST * 1.6f &&
               r.d2 < r.d * AMBIG_RATIO;
  if (doAsk && !buildTpl(pendTpl, '?', raw, nRaw)) doAsk = false;
  nRaw = 0;
  strokeId = 0;

  if (r.sym == 0) {
    showMsg("Aun no sabe tu letra: toca ENSENAR");
    beepErr();
    return;
  }
  if (doAsk) {
    pendA = r.sym;
    pendB = r.sym2;
    mode = M_ASK;
    drawAskButtons();
    beepTick();
    return;
  }
  if (r.d > REJECT_DIST) {
    showMsg("No te entendi, intenta otra vez");
    beepErr();
    return;
  }
  acceptSymbol(r.sym);
}

static void addPoint(int x, int y) {
  if (nRaw == 0 && solved) {                   // empieza una cuenta nueva
    clearAll();
  }
  if (haveLast) {
    tft.drawLine(lastX, lastY, x, y, WHITE);
    tft.drawLine(lastX + 1, lastY, x + 1, y, WHITE);
  } else {
    tft.fillCircle(x, y, 1, WHITE);
  }
  haveLast = true;
  lastX = x;
  lastY = y;
  if (nRaw < MAXRAW) {
    bool first = (nRaw == 0) || (raw[nRaw - 1].id != strokeId);
    bool far = first;
    if (!first) {
      float dx = x - raw[nRaw - 1].x, dy = y - raw[nRaw - 1].y;
      far = (dx * dx + dy * dy) >= 6.25f;      // >= 2.5 px
    }
    if (far) {
      raw[nRaw].x = x;
      raw[nRaw].y = y;
      raw[nRaw].id = strokeId;
      nRaw++;
      strokeHasPts = true;
    }
  }
}

/* ==================================================================
   setup / loop
   ================================================================== */
void setup() {
  Serial.begin(115200);
  buzzInit();

  pinMode(PIN_TFT_BL, OUTPUT);
  digitalWrite(PIN_TFT_BL, HIGH);          // enciende la luz de fondo

  tftSPI.begin(PIN_TFT_SCK, PIN_TFT_MISO, PIN_TFT_MOSI, PIN_TFT_CS);
  tft.begin();
  tft.cp437(true);
  tft.setTextWrap(false);
  tft.setRotation(TFT_ROTATION);
  if (TFT_INVERT) tft.invertDisplay(true);

  touchSPI.begin(PIN_T_CLK, PIN_T_MISO, PIN_T_MOSI, PIN_T_CS);
  ts.begin(touchSPI);

  if (!LittleFS.begin(true)) {             // true = se formatea sola si hace falta
    Serial.println("LittleFS fallo");
  }

  tft.fillScreen(BLACK);
  tft.setTextColor(CYAN);
  tft.setTextSize(3);
  tft.setCursor(20, 80);
  tft.print("PIZARRON");
  tft.setCursor(20, 112);
  tft.print("CIENTIFICO");
  tft.setTextSize(1);
  tft.setTextColor(WHITE);
  tft.setCursor(20, 160);
  tft.print("Toca la pantalla ahora para recalibrar");

  bool haveCal = loadCal();
  bool force = false;
  uint32_t t0 = millis();
  int x, y;
  while (millis() - t0 < 1800) {
    if (readRaw(x, y)) { force = true; break; }
    delay(10);
  }
  if (!haveCal || force) {
    delay(300);
    calibrate();
  }

  loadTemplates();
  if (nTpl < N_SYMS) {
    startTeach(true);
  } else {
    mode = M_CALC;
    drawUI();
    showMsg("Dibuja una cuenta y termina con =");
  }
}

// Al terminar un trazo: si cae en otro lado (otro numero), el dibujo anterior se reconoce ya
static void onStrokeEnd() {
  if (mode != M_CALC || nRaw < 2) return;
  int ls = nRaw - 1;
  while (ls > 0 && raw[ls - 1].id == raw[nRaw - 1].id) ls--;
  if (ls == 0) return;                          // es el primer trazo
  if (strokeBelongs(raw, ls, raw + ls, nRaw - ls)) return;
  int m = nRaw - ls;
  static Pt keep[MAXRAW];
  for (int i = 0; i < m; i++) { keep[i] = raw[ls + i]; keep[i].id = 0; }
  nRaw = ls;
  finishGroup();                                // reconoce lo anterior
  if (mode == M_CALC) {                         // (si pregunto, el trazo nuevo se descarta)
    for (int i = 0; i < m; i++) raw[i] = keep[i];
    nRaw = m;
    strokeId = 1;
  }
}

void loop() {
  uint32_t now = millis();
  int x, y;
  if (getTouch(x, y)) {
    lastTouchMs = now;
    if (!penDown) {                            // acaba de tocar
      penDown = true;
      haveLast = false;
      skipNext = true;                         // la primera lectura suele estar corrida
      startedInCanvas = (y >= CAN_Y0 && y <= CAN_Y1) && (mode == M_CALC || mode == M_TEACH);
      if (!startedInCanvas && y >= BTN_Y) onButton(x);
    } else if (skipNext) {
      skipNext = false;
    } else if (startedInCanvas && y >= CAN_Y0 && y <= CAN_Y1) {
      bool jump = haveLast && (abs(x - lastX) > 70 || abs(y - lastY) > 70);   // salto raro = ruido
      if (!jump) addPoint(x, y);
    }
  } else if (penDown && now - lastTouchMs > 40) {   // levanto el dedo
    penDown = false;
    haveLast = false;
    startedInCanvas = false;
    if (strokeHasPts) {
      strokeId++;
      lastLiftMs = now;
      strokeHasPts = false;
      onStrokeEnd();
    }
  }
  if (mode != M_ASK && mode != M_MENU && !penDown && nRaw > 0 && now - lastLiftMs > GROUP_PAUSE_MS) finishGroup();
}

#endif  // HOST_TEST
