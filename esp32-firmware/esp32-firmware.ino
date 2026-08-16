/*
 * Drive Assistant  -  ESP32-Firmware  (Projektname intern: maps_ble_display)
 * ------------------------------------------------------------
 * Copyright (c) 2026 Marius Poehler (poehlermarius@gmail.com)
 * Lizenz: PolyForm Noncommercial 1.0.0 - siehe LICENSE.md im Repo.
 * Kommerzielle Nutzung nur mit separater Lizenz.
 * ------------------------------------------------------------
 * Empfaengt Navigations-Updates per BLE vom Android-Handy und zeigt
 * Richtungspfeil + Entfernung + Strassenname auf einem runden
 * GC9A01-TFT (240x240) an.
 *
 * Touch (CST816 kapazitiv): kurzer Tipp weckt das Display,
 * langes Halten (0,7 s) schaltet es aus, Wischen wechselt die Ansicht.
 *
 * Rolle: BLE Peripheral / GATT-Server. Das Handy verbindet sich und
 *        schreibt Strings im Format  <maneuver>|<distance>|<street>
 *        (siehe PROTOCOL.md).
 *
 * Benoetigte Bibliotheken (Library Manager):
 *   - "NimBLE-Arduino"          von h2zero   -> VERSION 2.x  (API 2.x!)
 *   - "GFX Library for Arduino" von Moononournation  (Arduino_GFX)
 *
 * Hinweis: Dieser Sketch nutzt die NimBLE-2.x-Callback-Signaturen
 * (onConnect/onDisconnect/onWrite mit NimBLEConnInfo). Mit NimBLE 1.x
 * kompiliert er NICHT. Im Library Manager ist 2.x die Standardversion.
 *
 * Board (Arduino IDE):  "ESP32C3 Dev Module"
 *   - USB CDC On Boot: "Enabled"  (sonst kein serieller Monitor ueber USB)
 *   - Flash/PSRAM-Defaults passen i.d.R.
 * Hardware: Fertig-Board ESP32-2424S012 (ESP32-C3 + 1.28" GC9A01, rund).
 * ------------------------------------------------------------
 */

#include <Arduino.h>
#include <Wire.h>
#include <NimBLEDevice.h>
#include <Arduino_GFX_Library.h>
#include "esp_sleep.h"
#include "driver/gpio.h"

// Proportionale Fonts (aus Adafruit GFX kopiert) - deutlich elegantere
// Typografie als der skalierte 6x8-Systemfont.
#include "FreeSansBold24pt7b.h"   // Distanz
#include "FreeSansBold12pt7b.h"   // Titel
#include "FreeSans9pt7b.h"        // Fliesstext / Status

// ===================== Display-Pins =====================
// Fertig-Board "ESP32-2424S012" (ESP32-C3, 1.28" rund, GC9A01).
// Die Verdrahtung ist auf dem Board fest -> diese GPIOs NICHT aendern,
// solange du genau dieses Board nutzt. (Quelle: homeding ESP32-2424S012.)
#define TFT_SCK    6   // SCL/SCLK
#define TFT_MOSI   7   // SDA/MOSI
#define TFT_DC     2   // DC
#define TFT_CS    10   // CS
#define TFT_RST   -1   // auf diesem Board mit dem Board-Reset verbunden -> -1
#define TFT_BL     3   // Backlight (aktiv HIGH)

// --- Falls dein Board NICHT das 2424S012 ist (z.B. Waveshare-C3) ---
// Dann hat es andere GPIOs. Die exakten Pins stehen im Demo-Code des
// Verkaeufers. Bleibt das Display schwarz, zuerst hier die Pins pruefen.

// ===================== Touch-Pins (CST816) =====================
// Kapazitiver Touch auf dem ESP32-2424S012, I2C-Adresse 0x15.
#define TOUCH_SDA   4
#define TOUCH_SCL   5
#define TOUCH_RST   1
#define TOUCH_INT   0   // im Betrieb ungenutzt (wir pollen per I2C),
                        // dient aber als Weckquelle aus dem Deep Sleep
#define CST816_ADDR 0x15

Arduino_DataBus *bus = new Arduino_ESP32SPI(
    TFT_DC, TFT_CS, TFT_SCK, TFT_MOSI, GFX_NOT_DEFINED /* MISO */);
Arduino_GFX *gfx = new Arduino_GC9A01(
    bus, TFT_RST, 0 /* rotation */, true /* IPS */);

#define SCREEN_W 240
#define SCREEN_H 240
#define CX (SCREEN_W / 2)
#define CY (SCREEN_H / 2)

// ===================== Farben =====================
// Palette im Stil von Apples Dark Mode: Schwarz, Weiss, ein gedecktes
// Systemgruen als einziger Akzent, Sekundaertext in warmem Grau.
#define COL_BG        RGB565_BLACK
#define COL_ARROW     0x368B // Akzentgruen (#30D158, Apple systemGreen dark)
#define COL_ARROW_DIM 0x1B45 // halber Akzent (weicher Kanten-Saum)
#define COL_DIST      RGB565_WHITE
#define COL_STREET    0x8C71 // Sekundaergrau (#8E8E93)
#define COL_DIM       0x4208 // Tertiaergrau
#define COL_RED       0xFA27 // gedecktes Rot (#FF453A, Apple systemRed dark)

// ===================== BLE-Konstanten =====================
#define DEVICE_NAME "Drive Assistant"
#define SERVICE_UUID "6e400001-b5a3-f393-e0a9-e50e24dcca9e"
#define NAV_CHAR_UUID "6e400002-b5a3-f393-e0a9-e50e24dcca9e"
#define ICON_CHAR_UUID "6e400003-b5a3-f393-e0a9-e50e24dcca9e"
#define MEDIA_CHAR_UUID "6e400004-b5a3-f393-e0a9-e50e24dcca9e" // Handy -> ESP32: Titelinfo
#define CMD_CHAR_UUID   "6e400005-b5a3-f393-e0a9-e50e24dcca9e" // ESP32 -> Handy: Tasten (Notify)

// ===================== Layout (Navi-Ansicht) =====================
// Icon-Bereich oben, Distanz gross darunter, Strasse am unteren Rand.
#define ICON_W       40                 // Bitmap vom Handy: 40x40 px
#define ICON_H       40
#define ICON_SCALE   3                  // -> 120x120 auf dem Display
#define ICON_CX      CX                 // Zentrum des Icon-Bereichs
#define ICON_CY      84
#define ICON_AREA_X  40                 // zu loeschender Bereich
#define ICON_AREA_Y  16
#define ICON_AREA_W  160
#define ICON_AREA_H  128                // endet exakt an DIST_RECT_Y - der
                                        // Icon-Redraw darf NIE in die
                                        // Distanzzeile hineinloeschen
#define DIST_CY      168                // optische Mitte der Distanzzeile
#define DIST_RECT_Y  144                // Loeschbereich Distanz
#define DIST_RECT_H  50
#define STREET_CY    207                // optische Mitte der Strassenzeile
#define STREET_RECT_Y 194               // Loeschbereich Strasse
#define STREET_RECT_H 28
#define STREET_MAX_W 150                // nutzbare Breite unten im runden Display

#define FW_VERSION "1.7"

// ===================== Auto-Sleep =====================
// Nach 10 Minuten ohne BLE-Verbindung (und ohne Touch) geht das Geraet in
// den Deep Sleep: Backlight aus, GC9A01 schlafen, Funk aus -> < 1 mA.
// Aufwecken per Beruehrung: der CST816 zieht seinen INT-Pin (GPIO0) bei
// Touch auf LOW, das ist die Deep-Sleep-Weckquelle. Aufwachen = Neustart,
// danach zeigt das Geraet wie gewohnt den Wartebildschirm und advertised.
#define SLEEP_TIMEOUT_MS (10UL * 60UL * 1000UL)
uint32_t g_lastActivity = 0;   // millis() der letzten Verbindung/Beruehrung

// ===================== "Navigation beendet" =====================
// Die App meldet das Token "end", wenn die Maps-Benachrichtigung dauerhaft
// verschwunden ist (Navigation beendet/abgebrochen). Der Screen mit Haken
// bleibt kurz stehen, danach kommt der normale Wartebildschirm.
#define NAV_END_SHOW_MS (30UL * 1000UL)
bool     g_navEnded   = false;
uint32_t g_navEndedAt = 0;

// ===================== Screens (Menue-Grundgeruest) =====================
// Wischen links/rechts blaettert durch die Screens; hoch/runter ist als
// Hook fuer spaetere Menuepunkte vorbereitet (siehe loop()).
enum Screen : uint8_t { SCR_MAIN = 0, SCR_MEDIA, SCR_INFO, SCR_COUNT };
uint8_t g_screen = SCR_MAIN;

// Touch-Gesten (Definition frueh, damit die auto-generierten
// Funktions-Prototypen des Ino-Praeprozessors den Typ schon kennen)
enum TouchEvent : uint8_t {
  TE_NONE, TE_TAP, TE_LONG_PRESS,
  TE_SWIPE_LEFT, TE_SWIPE_RIGHT, TE_SWIPE_UP, TE_SWIPE_DOWN
};
#define SWIPE_MIN_PX 80    // ab dieser Strecke ist es ein Wischen, kein Tipp
                           // (40 war zu empfindlich - loeste beim Tippen aus)
#define LONGPRESS_MS 700   // so lange halten = Long-Press (Display aus)

// ===================== Akku (IP5306 am I2C-Bus) =====================
// Das Board laedt den Akku ueber einen IP5306. Dessen I2C-Variante haengt
// mit am Touch-Bus (Adresse 0x75) und liefert den Fuellstand in
// 25%-Schritten. Ob der Chip antwortet, wird beim Start geprueft -
// die Nicht-I2C-Variante kann keine Akkudaten liefern.
#define IP5306_ADDR 0x75
bool g_ip5306    = false;  // I2C-Variante vorhanden?
int  g_batLevel  = -1;     // 25/50/75/100, -1 = unbekannt
bool g_batCharge = false;

// ===================== Media-Steuerung =====================
// Das Handy schickt "state|title|artist" (state: play/pause/none) auf die
// Media-Charakteristik; Tasten auf dem Musik-Screen gehen als 1-Byte-Notify
// zurueck: 'P' = Play/Pause, 'N' = Naechster, 'V' = Voriger Titel.
String        g_mediaTitle  = "";
String        g_mediaArtist = "";
uint8_t       g_mediaState  = 0;      // 0 = nichts, 1 = Pause, 2 = spielt
volatile bool g_dirtyMedia  = false;
NimBLECharacteristic *g_cmdChar = nullptr;
int16_t       g_tapX = 0, g_tapY = 0; // Position des letzten Tipps

// ===================== Zustand =====================
volatile bool   g_connected = false;
bool            g_backlight = true;    // Display-Beleuchtung an/aus (Touch)
String          g_maneuver  = "";
String          g_distance  = "";
String          g_street    = "";
String          g_lastPayload = "";

// Teil-Neuzeichnen: nur geaenderte Bereiche zeichnen -> kein Flackern
volatile bool   g_dirtyAll    = true;
volatile bool   g_dirtyIcon   = false;
volatile bool   g_dirtyDist   = false;
volatile bool   g_dirtyStreet = false;
bool            g_navShown    = false; // zeigt das Display gerade die Navi-Ansicht?

// Manoever-Icon vom Handy (1 Bit/Pixel, zeilenweise, MSB zuerst)
uint8_t         g_iconBits[ICON_W * ICON_H / 8];
volatile bool   g_iconValid = false;

// Hochskaliertes Icon: Scale3x-Bits + fertiges RGB565-Bild fuer einen
// einzigen Blit (schnell und voellig flickerfrei)
#define BIG_W (ICON_W * ICON_SCALE)     // 120
#define BIG_H (ICON_H * ICON_SCALE)
uint8_t  g_bigBits[BIG_W * BIG_H / 8];
uint16_t g_iconCanvas[BIG_W * BIG_H];   // 28,8 KB - passt locker ins RAM

// ===================== Icon glaetten (Scale3x) =====================
static inline bool iconPx(int x, int y) {
  if (x < 0 || y < 0 || x >= ICON_W || y >= ICON_H) return false;
  int i = y * ICON_W + x;
  return g_iconBits[i >> 3] & (0x80 >> (i & 7));
}
static inline void bigSet(int x, int y) {
  int i = y * BIG_W + x;
  g_bigBits[i >> 3] |= (0x80 >> (i & 7));
}
static inline bool bigPx(int x, int y) {
  if (x < 0 || y < 0 || x >= BIG_W || y >= BIG_H) return false;
  int i = y * BIG_W + x;
  return g_bigBits[i >> 3] & (0x80 >> (i & 7));
}

// Scale3x (AdvMAME3x): skaliert 40x40 -> 120x120 und macht dabei aus
// Treppenstufen runde Diagonalen - statt 3x3-Kloetzen pro Quellpixel.
void scale3xIcon() {
  memset(g_bigBits, 0, sizeof(g_bigBits));
  for (int y = 0; y < ICON_H; y++) {
    for (int x = 0; x < ICON_W; x++) {
      bool A = iconPx(x - 1, y - 1), B = iconPx(x, y - 1), C = iconPx(x + 1, y - 1);
      bool D = iconPx(x - 1, y),     E = iconPx(x, y),     F = iconPx(x + 1, y);
      bool G = iconPx(x - 1, y + 1), H = iconPx(x, y + 1), I = iconPx(x + 1, y + 1);
      bool e0 = E, e1 = E, e2 = E, e3 = E, e5 = E, e6 = E, e7 = E, e8 = E;
      if (B != H && D != F) {
        e0 = (D == B) ? D : E;
        e1 = ((D == B && E != C) || (B == F && E != A)) ? B : E;
        e2 = (B == F) ? F : E;
        e3 = ((D == B && E != G) || (D == H && E != A)) ? D : E;
        e5 = ((B == F && E != I) || (H == F && E != C)) ? F : E;
        e6 = (D == H) ? D : E;
        e7 = ((D == H && E != I) || (H == F && E != G)) ? H : E;
        e8 = (H == F) ? F : E;
      }
      int bx = x * 3, by = y * 3;
      if (e0) bigSet(bx, by);     if (e1) bigSet(bx + 1, by);     if (e2) bigSet(bx + 2, by);
      if (e3) bigSet(bx, by + 1); if (E)  bigSet(bx + 1, by + 1); if (e5) bigSet(bx + 2, by + 1);
      if (e6) bigSet(bx, by + 2); if (e7) bigSet(bx + 1, by + 2); if (e8) bigSet(bx + 2, by + 2);
    }
  }
}

// Geglaettete Bits einfaerben: Pfeil voll gruen, direkt angrenzende
// Pixel bekommen einen Halbton-Saum (wirkt wie Anti-Aliasing).
void renderIconCanvas() {
  for (int y = 0; y < BIG_H; y++) {
    for (int x = 0; x < BIG_W; x++) {
      uint16_t c = COL_BG;
      if (bigPx(x, y)) {
        c = COL_ARROW;
      } else if (bigPx(x - 1, y) || bigPx(x + 1, y) ||
                 bigPx(x, y - 1) || bigPx(x, y + 1)) {
        c = COL_ARROW_DIM;
      }
      g_iconCanvas[y * BIG_W + x] = c;
    }
  }
}

// ---- Manoever-Token -> Pfeilwinkel (Grad, 0 = gerade hoch) ----
// gibt true zurueck, wenn ein normaler gerichteter Pfeil gezeichnet wird
bool maneuverAngle(const String &m, float &angleOut) {
  if (m == "straight")     { angleOut =    0; return true; }
  if (m == "slight-right") { angleOut =   45; return true; }
  if (m == "turn-right")   { angleOut =   90; return true; }
  if (m == "sharp-right")  { angleOut =  135; return true; }
  if (m == "uturn")        { angleOut =  180; return true; }
  if (m == "sharp-left")   { angleOut = -135; return true; }
  if (m == "turn-left")    { angleOut =  -90; return true; }
  if (m == "slight-left")  { angleOut =  -45; return true; }
  if (m == "merge")        { angleOut =   30; return true; }
  return false; // roundabout / arrive / unknown -> Sondersymbol
}

// ---- einen Punkt um (cx0,cy0) rotieren (Bildschirm-Y zeigt nach unten,
//      d.h. positiver Winkel = im Uhrzeigersinn auf dem Display) ----
void rotate(int16_t cx0, int16_t cy0, float x, float y, float rad,
            int16_t &ox, int16_t &oy) {
  float c = cos(rad), s = sin(rad);
  ox = (int16_t)lround(cx0 + (x * c - y * s));
  oy = (int16_t)lround(cy0 + (x * s + y * c));
}

// ---- gerichteten Pfeil zeichnen (Fallback ohne Handy-Icon) ----
void drawArrow(int16_t cx0, int16_t cy0, float scale, float angleDeg,
               uint16_t color) {
  float rad = angleDeg * PI / 180.0;

  // Pfeil-Geometrie in lokalen Koordinaten (Mittelpunkt 0,0, Spitze oben = -y)
  const float tipX = 0,             tipY = -78 * scale;
  const float hlX  = -46 * scale,   hlY  = -18 * scale;
  const float hrX  =  46 * scale,   hrY  = -18 * scale;
  const float sLX  = -18 * scale,   sRX  =  18 * scale;
  const float sTY  = -22 * scale,   sBY  =  64 * scale;

  int16_t ax, ay, bx, by, cx_, cy_, dx, dy;

  // Kopf
  rotate(cx0, cy0, tipX, tipY, rad, ax, ay);
  rotate(cx0, cy0, hlX,  hlY,  rad, bx, by);
  rotate(cx0, cy0, hrX,  hrY,  rad, cx_, cy_);
  gfx->fillTriangle(ax, ay, bx, by, cx_, cy_, color);

  // Schaft: Eckpunkte (links-oben, rechts-oben, rechts-unten, links-unten)
  rotate(cx0, cy0, sLX, sTY, rad, ax, ay);
  rotate(cx0, cy0, sRX, sTY, rad, bx, by);
  rotate(cx0, cy0, sRX, sBY, rad, cx_, cy_);
  rotate(cx0, cy0, sLX, sBY, rad, dx, dy);
  gfx->fillTriangle(ax, ay, bx, by, cx_, cy_, color);
  gfx->fillTriangle(ax, ay, cx_, cy_, dx, dy, color);
}

// ---- Kreisverkehr-Symbol ----
void drawRoundabout(int16_t cx0, int16_t cy0, uint16_t color) {
  gfx->drawCircle(cx0, cy0, 28, color);
  gfx->drawCircle(cx0, cy0, 27, color);
  // Ausfahrt-Pfeil nach rechts oben
  drawArrow(cx0, cy0, 0.5f, 60, color);
}

// ---- Ziel erreicht ----
void drawArrive(int16_t cx0, int16_t cy0, uint16_t color) {
  gfx->fillCircle(cx0, cy0, 24, color);
  gfx->fillCircle(cx0, cy0, 13, COL_BG);
  gfx->fillCircle(cx0, cy0, 5, color);
}

// ---- unbekannt ----
void drawUnknown(int16_t cx0, int16_t cy0, uint16_t color) {
  int16_t x1, y1; uint16_t w, h;
  gfx->setFont(&FreeSansBold24pt7b);
  gfx->setTextSize(1);
  gfx->getTextBounds("?", 0, 0, &x1, &y1, &w, &h);
  gfx->setTextColor(color);
  gfx->setCursor(cx0 - w / 2 - x1, cy0 - y1 - h / 2);
  gfx->print("?");
}

// ---- Text horizontal UND vertikal zentriert um centerY zeichnen ----
// (GFX-Fonts positionieren an der Baseline; hier wird die optische
// Textbox-Mitte auf centerY gelegt - Layouts bleiben dadurch ruhig.)
void drawTextC(const String &s, int16_t centerY, const GFXfont *font,
               uint16_t color) {
  int16_t x1, y1; uint16_t w, h;
  gfx->setFont(font);
  gfx->setTextSize(1);
  gfx->getTextBounds(s, 0, 0, &x1, &y1, &w, &h);
  gfx->setTextColor(color);
  gfx->setCursor(CX - w / 2 - x1, centerY - y1 - h / 2);
  gfx->print(s);
}

// ---- Strassenname kuerzen, bis er in maxW Pixel passt ----
String fitStreet(String s, const GFXfont *font, uint16_t maxW) {
  int16_t x1, y1; uint16_t w, h;
  gfx->setFont(font);
  gfx->setTextSize(1);
  gfx->getTextBounds(s, 0, 0, &x1, &y1, &w, &h);
  if (w <= maxW) return s;
  while (s.length() > 1) {
    s.remove(s.length() - 1);
    gfx->getTextBounds(s + "...", 0, 0, &x1, &y1, &w, &h);
    if (w <= maxW) break;
  }
  return s + "...";
}

// ===================== Wartebildschirm =====================
// Apple-Understatement: viel Schwarz, ruhige Typografie, ein hauchduenner
// weisser Bogen, der langsam am Rand rotiert (wie ein iOS-Spinner).
// Der Verbindungsstatus steckt dezent in der Farbe der Statuszeile.
#define SPIN_R     104     // Radius des Spinners
#define SPIN_LEN   90      // Bogenlaenge in Grad
#define SPIN_STEP  2       // Grad pro Frame (Positionen auf 1-Grad-Raster,
                           // dadurch ueberschreibt jeder Frame die alten
                           // Punkte exakt - keine Pixelreste)

int      g_spinDeg   = 0;
uint32_t g_lastFrame = 0;

void spinPoint(int deg, int16_t &x, int16_t &y) {
  float rad = deg * PI / 180.0f;
  x = CX + (int16_t)lround(sin(rad) * SPIN_R);
  y = CY - (int16_t)lround(cos(rad) * SPIN_R);
}

// neutrales Grau (v = 0..255) als RGB565
static inline uint16_t grey565(uint8_t v) {
  return ((v & 0xF8) << 8) | ((v & 0xFC) << 3) | (v >> 3);
}

void drawWaiting() {
  gfx->fillScreen(COL_BG);
  drawTextC("Drive Assistant", CY - 14, &FreeSansBold12pt7b, COL_DIST);
  if (g_connected)
    drawTextC("Warte auf Google Maps", CY + 18, &FreeSans9pt7b, COL_ARROW);
  else
    drawTextC("Suche dein Handy", CY + 18, &FreeSans9pt7b, COL_STREET);
}

// ---- "Navigation beendet": gruener Kreis mit Haken + Text ----
void drawEnded() {
  gfx->fillScreen(COL_BG);
  const int16_t ccy = CY - 36;
  gfx->fillCircle(CX, ccy, 40, COL_ARROW);
  // Haken in Hintergrundfarbe (dick: mehrere vertikal versetzte Linien)
  for (int8_t o = -2; o <= 2; o++) {
    gfx->drawLine(CX - 18, ccy + 2 + o, CX - 6, ccy + 14 + o, COL_BG);
    gfx->drawLine(CX - 6,  ccy + 14 + o, CX + 19, ccy - 11 + o, COL_BG);
  }
  drawTextC("Navigation beendet", CY + 34, &FreeSans9pt7b, COL_DIST);
}

// Wird nur im Wartebildschirm aufgerufen (ca. alle 30 ms ein Frame).
void animateWaiting() {
  uint32_t now = millis();
  if (now - g_lastFrame < 30) return;
  g_lastFrame = now;

  int16_t x, y;

  // frei werdende Positionen hinter dem Bogenende loeschen
  for (int k = 1; k <= SPIN_STEP; k++) {
    spinPoint(g_spinDeg - SPIN_LEN - k, x, y);
    gfx->fillCircle(x, y, 2, COL_BG);
  }

  g_spinDeg = (g_spinDeg + SPIN_STEP) % 360;

  // hauchduenner Bogen, hinten dunkel -> vorne weiss auslaufend
  for (int i = 0; i <= SPIN_LEN; i++) {
    spinPoint(g_spinDeg - (SPIN_LEN - i), x, y);
    gfx->fillCircle(x, y, 1, grey565(20 + (uint8_t)((235 * i) / SPIN_LEN)));
  }
}

// ===================== Info-/Status-Screen =====================
// Erreichbar per Wischen links/rechts. Zeigt Akku, Verbindung, Version.
void drawBatterySymbol(int16_t cx0, int16_t cy0) {
  // schlank und dezent wie das iOS-Batteriesymbol
  const int16_t w = 56, h = 26;
  const int16_t x0 = cx0 - w / 2, y0 = cy0 - h / 2;
  gfx->drawRoundRect(x0, y0, w, h, 7, COL_STREET);
  gfx->fillRoundRect(x0 + w + 2, cy0 - 4, 3, 8, 1, COL_STREET);   // Nase
  if (g_batLevel > 0) {
    uint16_t c = (g_batLevel > 50) ? COL_ARROW
               : (g_batLevel > 25) ? 0xFE60 /*gedecktes Gelb #FFD60A*/ : COL_RED;
    int16_t fill = (int16_t)((w - 6) * g_batLevel / 100);
    gfx->fillRoundRect(x0 + 3, y0 + 3, fill, h - 6, 5, c);
  } else if (!g_ip5306) {
    // kein Akku-IC: Symbol bleibt leer, nur ein dezenter Strich
    gfx->fillRect(x0 + 10, cy0 - 1, w - 20, 2, COL_DIM);
  }
  if (g_batCharge) {                                       // Blitz beim Laden
    gfx->fillTriangle(cx0 + 5, y0 - 3, cx0 - 6, cy0 + 3, cx0 + 1, cy0 + 3, COL_DIST);
    gfx->fillTriangle(cx0 - 5, y0 + h + 3, cx0 + 6, cy0 - 3, cx0 - 1, cy0 - 3, COL_DIST);
  }
}

void drawInfo() {
  gfx->fillScreen(COL_BG);
  drawTextC("Status", 46, &FreeSansBold12pt7b, COL_DIST);

  drawBatterySymbol(CX, 96);
  String bat;
  if (!g_ip5306)            bat = "Akku n/a (USB)";
  else if (g_batLevel < 0)  bat = "Akku unbekannt";
  else {
    bat = "Akku " + String(g_batLevel) + "%";
    if (g_batCharge) bat += " - laedt";
  }
  drawTextC(bat, 130, &FreeSans9pt7b, COL_STREET);

  drawTextC(g_connected ? "Verbunden" : "Getrennt",
            158, &FreeSans9pt7b, g_connected ? COL_ARROW : COL_RED);
  drawTextC(String("v") + FW_VERSION, 184, &FreeSans9pt7b, COL_DIM);
}

// ===================== Musik-Screen =====================
// Titel + Interpret oben, darunter drei Touch-Buttons:
// zurueck | Play/Pause | weiter. Die Tastenzonen wertet mediaTap() aus.
#define MEDIA_BTN_CY   172   // Mittellinie der Buttonreihe
#define MEDIA_BTN_TOP  138   // Tastenzone von..bis (fuer mediaTap)
#define MEDIA_BTN_BOT  214

void drawMedia() {
  gfx->fillScreen(COL_BG);
  drawTextC("Musik", 44, &FreeSansBold12pt7b, COL_DIST);

  if (g_mediaState == 0) {
    drawTextC("Keine Wiedergabe", CY + 10, &FreeSans9pt7b, COL_STREET);
    return;
  }

  drawTextC(fitStreet(g_mediaTitle.length() ? g_mediaTitle : "Unbekannt",
                      &FreeSans9pt7b, 190), 88, &FreeSans9pt7b, COL_DIST);
  drawTextC(fitStreet(g_mediaArtist, &FreeSans9pt7b, 180),
            114, &FreeSans9pt7b, COL_STREET);

  const int16_t y = MEDIA_BTN_CY;
  // zurueck (zwei Dreiecke nach links)
  gfx->fillTriangle(72, y - 12, 72, y + 12, 54, y, COL_STREET);
  gfx->fillTriangle(56, y - 12, 56, y + 12, 38, y, COL_STREET);
  // Play/Pause im Kreis
  gfx->drawCircle(CX, y, 28, COL_ARROW);
  gfx->drawCircle(CX, y, 27, COL_ARROW);
  if (g_mediaState == 2) {  // spielt -> Pause-Balken
    gfx->fillRect(CX - 11, y - 13, 8, 26, COL_ARROW);
    gfx->fillRect(CX + 3,  y - 13, 8, 26, COL_ARROW);
  } else {                  // pausiert -> Play-Dreieck
    gfx->fillTriangle(CX - 8, y - 13, CX - 8, y + 13, CX + 14, y, COL_ARROW);
  }
  // weiter (zwei Dreiecke nach rechts)
  gfx->fillTriangle(168, y - 12, 168, y + 12, 186, y, COL_STREET);
  gfx->fillTriangle(184, y - 12, 184, y + 12, 202, y, COL_STREET);
}

// Tipp auf dem Musik-Screen -> Kommando als BLE-Notify ans Handy
void mediaTap(int16_t x, int16_t y) {
  if (g_mediaState == 0) return;                    // nichts zu steuern
  if (y < MEDIA_BTN_TOP || y > MEDIA_BTN_BOT) return;
  char cmd;
  if (x < 90)       cmd = 'V';                      // voriger Titel
  else if (x < 150) cmd = 'P';                      // Play/Pause
  else              cmd = 'N';                      // naechster Titel
  if (g_cmdChar && g_connected) {
    g_cmdChar->setValue((uint8_t *)&cmd, 1);
    g_cmdChar->notify();
    Serial.printf("[MEDIA] Kommando '%c'\n", cmd);
  }
}

// ---- Icon-Bereich: Handy-Bitmap, sonst Vektor-Fallback ----
void drawIconRegion() {
  if (g_iconValid) {
    // 40x40-Bitmap mit Scale3x glaetten, einfaerben, in einem Blit zeichnen.
    // Der Blit deckt sein Rechteck selbst ab - nur die Raender des
    // Icon-Bereichs drumherum loeschen (sonst blitzt das Icon schwarz auf).
    const int16_t x0 = ICON_CX - BIG_W / 2, y0 = ICON_CY - BIG_H / 2;
    gfx->fillRect(ICON_AREA_X, ICON_AREA_Y, x0 - ICON_AREA_X, ICON_AREA_H, COL_BG);
    gfx->fillRect(x0 + BIG_W, ICON_AREA_Y,
                  ICON_AREA_X + ICON_AREA_W - (x0 + BIG_W), ICON_AREA_H, COL_BG);
    gfx->fillRect(x0, ICON_AREA_Y, BIG_W, y0 - ICON_AREA_Y, COL_BG);
    gfx->fillRect(x0, y0 + BIG_H, BIG_W,
                  ICON_AREA_Y + ICON_AREA_H - (y0 + BIG_H), COL_BG);
    scale3xIcon();
    renderIconCanvas();
    gfx->draw16bitRGBBitmap(x0, y0, g_iconCanvas, BIG_W, BIG_H);
    return;
  }

  gfx->fillRect(ICON_AREA_X, ICON_AREA_Y, ICON_AREA_W, ICON_AREA_H, COL_BG);

  // Fallback: Vektor-Symbol aus dem Manoever-Token
  float angle;
  if (g_maneuver == "roundabout")      drawRoundabout(ICON_CX, ICON_CY, COL_ARROW);
  else if (g_maneuver == "arrive")     drawArrive(ICON_CX, ICON_CY, COL_ARROW);
  else if (maneuverAngle(g_maneuver, angle))
                                       drawArrow(ICON_CX, ICON_CY, 0.8f, angle, COL_ARROW);
  else                                 drawUnknown(ICON_CX, ICON_CY, COL_ARROW);
}

void drawDistRegion() {
  gfx->fillRect(20, DIST_RECT_Y, SCREEN_W - 40, DIST_RECT_H, COL_BG);
  if (g_distance.length())
    drawTextC(g_distance, DIST_CY, &FreeSansBold24pt7b, COL_DIST);
}

void drawStreetRegion() {
  gfx->fillRect(30, STREET_RECT_Y, SCREEN_W - 60, STREET_RECT_H, COL_BG);
  if (g_street.length())
    drawTextC(fitStreet(g_street, &FreeSans9pt7b, STREET_MAX_W),
              STREET_CY, &FreeSans9pt7b, COL_STREET);
}

// Zeichnet nur, was sich geaendert hat (kein Vollbild-Flackern).
void redraw() {
  // Info-Screen: nur bei Vollbild-Aenderung neu zeichnen; Navi-Flags
  // laufen im Hintergrund weiter und greifen nach dem Zurueckwischen.
  if (g_screen == SCR_INFO) {
    if (g_dirtyAll) drawInfo();
    g_dirtyAll = g_dirtyIcon = g_dirtyDist = g_dirtyStreet = false;
    g_dirtyMedia = false;
    g_navShown = false;   // Zurueckwischen -> Haupt-Screen komplett neu
    return;
  }
  if (g_screen == SCR_MEDIA) {
    if (g_dirtyAll || g_dirtyMedia) drawMedia();
    g_dirtyAll = g_dirtyIcon = g_dirtyDist = g_dirtyStreet = false;
    g_dirtyMedia = false;
    g_navShown = false;
    return;
  }
  g_dirtyMedia = false;  // Musik-Updates interessieren nur den Musik-Screen

  bool hasNav = g_maneuver.length() > 0 &&
                g_maneuver != "clear" && g_maneuver != "end";

  if (!hasNav) {
    if (g_navEnded) drawEnded();
    else            drawWaiting();
    g_navShown = false;
  } else if (g_dirtyAll || !g_navShown) {
    gfx->fillScreen(COL_BG);
    drawIconRegion();
    drawDistRegion();
    drawStreetRegion();
    g_navShown = true;
  } else {
    if (g_dirtyIcon)   drawIconRegion();
    if (g_dirtyDist)   drawDistRegion();
    if (g_dirtyStreet) drawStreetRegion();
  }

  g_dirtyAll = g_dirtyIcon = g_dirtyDist = g_dirtyStreet = false;
}

// ===================== Payload parsen =====================
void applyPayload(const String &payload) {
  if (payload == g_lastPayload) return; // nichts Neues
  g_lastPayload = payload;

  // Format: maneuver|distance|street
  int p1 = payload.indexOf('|');
  int p2 = (p1 >= 0) ? payload.indexOf('|', p1 + 1) : -1;

  String m, d, s;
  if (p1 >= 0) {
    m = payload.substring(0, p1);
    d = (p2 >= 0) ? payload.substring(p1 + 1, p2) : payload.substring(p1 + 1);
    s = (p2 >= 0) ? payload.substring(p2 + 1) : "";
  }                        // p1 < 0: ungueltig -> alles leer -> Wartebildschirm
  m.trim(); d.trim(); s.trim();

  bool wasNav = g_maneuver.length() > 0 &&
                g_maneuver != "clear" && g_maneuver != "end";
  bool isNav  = m.length() > 0 && m != "clear" && m != "end";

  // "end" nur beachten, wenn gerade wirklich navigiert wurde - das
  // Nachsenden des letzten Payloads beim Reconnect (kann noch "end" sein)
  // soll keinen alten Ende-Screen hervorzaubern.
  if (m == "end" && wasNav) {
    g_navEnded   = true;
    g_navEndedAt = millis();
  }
  if (isNav) g_navEnded = false;

  if (m != g_maneuver) g_dirtyIcon   = true;
  if (d != g_distance) g_dirtyDist   = true;
  if (s != g_street)   g_dirtyStreet = true;
  g_maneuver = m; g_distance = d; g_street = s;

  if (wasNav != isNav) g_dirtyAll = true;  // Ansichtswechsel -> Vollbild
  if (!isNav) g_iconValid = false;         // Navi zu Ende -> Icon verwerfen

  Serial.printf("[NAV] m='%s' d='%s' s='%s'\n",
                g_maneuver.c_str(), g_distance.c_str(), g_street.c_str());
}

// ===================== BLE-Callbacks =====================
class ServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer *s, NimBLEConnInfo &info) override {
    g_connected = true; g_dirtyAll = true;
    Serial.println("[BLE] verbunden");
  }
  void onDisconnect(NimBLEServer *s, NimBLEConnInfo &info, int reason) override {
    g_connected = false; g_dirtyAll = true;
    g_lastPayload = "";          // beim Reconnect neu zeichnen
    g_maneuver = "";
    g_iconValid = false;
    Serial.println("[BLE] getrennt -> Advertising erneut");
    NimBLEDevice::startAdvertising();
  }
};

class NavCharCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic *c, NimBLEConnInfo &info) override {
    applyPayload(String(c->getValue().c_str()));
  }
};

class IconCharCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic *c, NimBLEConnInfo &info) override {
    NimBLEAttValue v = c->getValue();
    // 'I',0,0 = Icon verwerfen -> Vektor-Fallback zeichnen (z.B. Testpaket)
    if (v.size() >= 3 && v[0] == 'I' && v[1] == 0 && v[2] == 0) {
      g_iconValid = false;
      g_dirtyIcon = true;
      Serial.println("[NAV] Icon geloescht (Vektor-Fallback)");
      return;
    }
    // Format: 'I', Breite, Hoehe, danach Breite*Hoehe/8 Byte Pixeldaten
    if (v.size() >= 3 + sizeof(g_iconBits) &&
        v[0] == 'I' && v[1] == ICON_W && v[2] == ICON_H) {
      memcpy(g_iconBits, v.data() + 3, sizeof(g_iconBits));
      g_iconValid = true;
      g_dirtyIcon = true;
      Serial.println("[NAV] Icon empfangen");
    } else {
      Serial.printf("[NAV] Icon verworfen (len=%u)\n", (unsigned)v.size());
    }
  }
};

class MediaCharCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic *c, NimBLEConnInfo &info) override {
    // Format: state|title|artist   (state: play / pause / none)
    String v = String(c->getValue().c_str());
    int p1 = v.indexOf('|');
    int p2 = (p1 >= 0) ? v.indexOf('|', p1 + 1) : -1;
    String st = (p1 >= 0) ? v.substring(0, p1) : v;
    String ti = (p2 >= 0) ? v.substring(p1 + 1, p2) : "";
    String ar = (p2 >= 0) ? v.substring(p2 + 1) : "";
    ti.trim(); ar.trim();

    uint8_t state = (st == "play") ? 2 : (st == "pause") ? 1 : 0;
    if (state != g_mediaState || ti != g_mediaTitle || ar != g_mediaArtist) {
      g_mediaState  = state;
      g_mediaTitle  = ti;
      g_mediaArtist = ar;
      g_dirtyMedia  = true;
      Serial.printf("[MEDIA] state=%u '%s' - '%s'\n",
                    state, ti.c_str(), ar.c_str());
    }
  }
};

// ===================== Touch (CST816) =====================
void touchInit() {
  pinMode(TOUCH_RST, OUTPUT);
  digitalWrite(TOUCH_RST, LOW);
  delay(10);
  digitalWrite(TOUCH_RST, HIGH);
  delay(60);                       // Controller braucht kurz zum Hochfahren
  Wire.begin(TOUCH_SDA, TOUCH_SCL);
  Wire.setClock(400000);
  Serial.println("[TOUCH] CST816 init");
}

// Ein Register des CST816 lesen (0 bei Fehler)
uint8_t touchReadReg(uint8_t reg) {
  Wire.beginTransmission(CST816_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return 0;
  Wire.requestFrom((int)CST816_ADDR, 1);
  return Wire.available() ? Wire.read() : 0;
}

// ---- Gesten: Tipp und Wischen in 4 Richtungen ----
// Beim Aufsetzen wird die Startposition gemerkt, beim Loslassen aus der
// Gesamtbewegung die Geste bestimmt. Basis fuer das Menue.
// (Enum-Definition steht oben bei den Screens - der Arduino-Praeprozessor
// braucht sie vor den auto-generierten Funktions-Prototypen.)
TouchEvent touchPoll() {
  static bool     wasTouched = false;
  static bool     longFired  = false;    // Long-Press schon gemeldet?
  static uint32_t pressStart = 0;
  static int16_t  startX = 0, startY = 0, lastX = 0, lastY = 0;

  // Register 0x02..0x06: FingerNum, XH, XL, YH, YL
  Wire.beginTransmission(CST816_ADDR);
  Wire.write(0x02);
  if (Wire.endTransmission(false) != 0) return TE_NONE;
  Wire.requestFrom((int)CST816_ADDR, 5);
  if (Wire.available() < 5) return TE_NONE;
  uint8_t n  = Wire.read();
  uint8_t xh = Wire.read(), xl = Wire.read();
  uint8_t yh = Wire.read(), yl = Wire.read();
  bool now = (n > 0);
  int16_t x = ((xh & 0x0F) << 8) | xl;
  int16_t y = ((yh & 0x0F) << 8) | yl;

  TouchEvent ev = TE_NONE;
  if (now && !wasTouched) {              // Finger aufgesetzt
    startX = lastX = x;
    startY = lastY = y;
    pressStart = millis();
    longFired  = false;
  } else if (now) {                      // Finger liegt auf / bewegt sich
    lastX = x;
    lastY = y;
    // Long-Press feuert schon WAEHREND des Haltens (fuehlt sich direkter
    // an als beim Loslassen) - aber nur, solange der Finger ruhig liegt.
    int16_t dx = lastX - startX, dy = lastY - startY;
    if (!longFired && abs(dx) < SWIPE_MIN_PX && abs(dy) < SWIPE_MIN_PX &&
        millis() - pressStart >= LONGPRESS_MS) {
      ev = TE_LONG_PRESS;
      longFired = true;                  // Loslassen erzeugt dann kein Tap
    }
  } else if (wasTouched) {               // Finger losgelassen -> auswerten
    if (!longFired) {
      int16_t dx = lastX - startX, dy = lastY - startY;
      if (abs(dx) < SWIPE_MIN_PX && abs(dy) < SWIPE_MIN_PX) {
        ev = TE_TAP;
        g_tapX = startX;             // wo wurde getippt? (Musik-Buttons)
        g_tapY = startY;
      }
      else if (abs(dx) > abs(dy))
        ev = (dx > 0) ? TE_SWIPE_RIGHT : TE_SWIPE_LEFT;
      else
        ev = (dy > 0) ? TE_SWIPE_DOWN : TE_SWIPE_UP;
    }
  }
  wasTouched = now;
  return ev;
}

// ===================== Akku (IP5306) =====================
uint8_t ip5306Read(uint8_t reg) {
  Wire.beginTransmission(IP5306_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return 0;
  Wire.requestFrom((int)IP5306_ADDR, 1);
  return Wire.available() ? Wire.read() : 0;
}

void batteryInit() {
  Wire.beginTransmission(IP5306_ADDR);
  g_ip5306 = (Wire.endTransmission() == 0);
  Serial.printf("[BAT] IP5306 (I2C) %s\n",
                g_ip5306 ? "gefunden -> Akkuanzeige aktiv"
                         : "antwortet nicht -> keine Akkudaten verfuegbar");
}

// liefert true, wenn sich Fuellstand oder Ladestatus geaendert haben
bool batteryPoll() {
  if (!g_ip5306) return false;
  uint8_t v = ip5306Read(0x78) & 0xF0;   // Fuellstands-Bits
  int lvl = (v == 0x00) ? 100 :
            (v == 0x80) ?  75 :
            (v == 0xC0) ?  50 :
            (v == 0xE0) ?  25 : -1;
  bool chg = ip5306Read(0x70) & 0x08;    // laedt gerade?
  if (lvl == g_batLevel && chg == g_batCharge) return false;
  g_batLevel = lvl;
  g_batCharge = chg;
  return true;
}

void setBacklight(bool on) {
  g_backlight = on;
  digitalWrite(TFT_BL, on ? HIGH : LOW);
  Serial.printf("[TOUCH] Display %s\n", on ? "AN" : "AUS");
}

// ===================== Deep Sleep =====================
void goToSleep() {
  Serial.println("[PWR] 10 min ohne Verbindung -> Deep Sleep (Wecken per Touch)");
  Serial.flush();

  setBacklight(false);
  gfx->displayOff();               // GC9A01 in den Sleep-Modus
  NimBLEDevice::deinit(true);      // Funk sauber herunterfahren

  // Backlight-Pin im Deep Sleep festhalten, sonst koennte er floaten
  // und die Beleuchtung schwach glimmen lassen.
  gpio_hold_en((gpio_num_t)TFT_BL);
  gpio_deep_sleep_hold_en();

  // CST816 zieht INT (GPIO0) bei Beruehrung auf LOW -> Weckquelle.
  // WICHTIG: Der CST816 treibt INT im Leerlauf nicht aktiv HIGH (bzw.
  // schaltet den Treiber in seinem eigenen Standby ab) -> ohne Pull-up
  // floatet die Leitung auf LOW und weckt den ESP sofort wieder.
  // Interne Pull-ups auf GPIO0-5 bleiben im Deep Sleep aktiv.
  pinMode(TOUCH_INT, INPUT_PULLUP);
  gpio_pullup_en((gpio_num_t)TOUCH_INT);
  gpio_pulldown_dis((gpio_num_t)TOUCH_INT);
  delay(20);
  Serial.printf("[PWR] INT-Pegel vor Sleep: %d\n", digitalRead(TOUCH_INT));
  Serial.flush();
  esp_deep_sleep_enable_gpio_wakeup(1ULL << TOUCH_INT, ESP_GPIO_WAKEUP_GPIO_LOW);
  esp_deep_sleep_start();          // kehrt nicht zurueck (Wecken = Reboot)
}

// ===================== Setup / Loop =====================
void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("\n[BOOT] maps_ble_display");
  if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_GPIO)
    Serial.println("[PWR] Aufgewacht durch Touch");

  // Display + Backlight (Hold aus einem evtl. Deep Sleep wieder loesen)
  gpio_hold_dis((gpio_num_t)TFT_BL);
  pinMode(TFT_BL, OUTPUT);
  if (!gfx->begin()) {
    Serial.println("[GFX] begin() fehlgeschlagen!");
  }
  gfx->fillScreen(COL_BG);
  redraw();
  setBacklight(true);

  // Touch + Akku-IC (haengen am selben I2C-Bus)
  touchInit();
  batteryInit();
  batteryPoll();

  // BLE
  NimBLEDevice::init(DEVICE_NAME);
  NimBLEDevice::setMTU(256);

  NimBLEServer *server = NimBLEDevice::createServer();
  server->setCallbacks(new ServerCallbacks());

  NimBLEService *service = server->createService(SERVICE_UUID);
  NimBLECharacteristic *navChar = service->createCharacteristic(
      NAV_CHAR_UUID,
      NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
  navChar->setCallbacks(new NavCharCallbacks());
  NimBLECharacteristic *iconChar = service->createCharacteristic(
      ICON_CHAR_UUID,
      NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
  iconChar->setCallbacks(new IconCharCallbacks());
  NimBLECharacteristic *mediaChar = service->createCharacteristic(
      MEDIA_CHAR_UUID,
      NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
  mediaChar->setCallbacks(new MediaCharCallbacks());
  g_cmdChar = service->createCharacteristic(
      CMD_CHAR_UUID, NIMBLE_PROPERTY::NOTIFY);
  service->start();

  // 31-Byte-Limit pro Paket: 128-Bit-UUID (18 B) ins Hauptpaket,
  // der Name ("Drive Assistant") passt daneben nicht mehr -> in die Scan Response.
  NimBLEAdvertising *adv = NimBLEDevice::getAdvertising();
  adv->enableScanResponse(true);
  NimBLEAdvertisementData advData;
  advData.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
  advData.setCompleteServices(NimBLEUUID(SERVICE_UUID));
  NimBLEAdvertisementData scanData;
  scanData.setName(DEVICE_NAME);
  adv->setAdvertisementData(advData);
  adv->setScanResponseData(scanData);
  NimBLEDevice::startAdvertising();

  Serial.println("[BLE] Advertising als 'Drive Assistant'");

  g_lastActivity = millis();   // Sleep-Timer startet ab jetzt
}

void loop() {
  // ---- Touch: Tipp = Display an, Long-Press = Display aus,
  //      Wischen = Screens wechseln ----
  TouchEvent ev = touchPoll();
  if (ev != TE_NONE) g_lastActivity = millis();   // Beruehrung haelt wach
  switch (ev) {
    case TE_TAP:
      // Tipp weckt nur noch auf - Ausschalten geht ausschliesslich per
      // Long-Press (versehentliches Antippen soll das Display nicht killen).
      if (!g_backlight) {
        setBacklight(true);
        g_dirtyAll = true;               // beim Einschalten neu zeichnen
      } else if (g_screen == SCR_MEDIA) {
        mediaTap(g_tapX, g_tapY);        // Musik-Buttons auswerten
      }
      break;
    case TE_LONG_PRESS:
      if (g_backlight) setBacklight(false);
      break;
    case TE_SWIPE_LEFT:
      if (g_backlight) {
        g_screen = (g_screen + 1) % SCR_COUNT;
        g_dirtyAll = true;
        Serial.printf("[UI] Screen %u\n", g_screen);
      }
      break;
    case TE_SWIPE_RIGHT:
      if (g_backlight) {
        g_screen = (g_screen + SCR_COUNT - 1) % SCR_COUNT;
        g_dirtyAll = true;
        Serial.printf("[UI] Screen %u\n", g_screen);
      }
      break;
    case TE_SWIPE_UP:
    case TE_SWIPE_DOWN:
      // Hook fuer kuenftige Menuepunkte (z.B. Helligkeit, Einstellungen)
      Serial.println("[UI] Wischen hoch/runter (noch unbelegt)");
      break;
    default:
      break;
  }

  // ---- Auto-Sleep: 10 min ohne Verbindung und ohne Touch -> Deep Sleep ----
  if (g_connected) g_lastActivity = millis();
  else if (millis() - g_lastActivity > SLEEP_TIMEOUT_MS) goToSleep();

  // ---- Ende-Screen nach Ablauf wieder durch Wartebildschirm ersetzen ----
  if (g_navEnded && millis() - g_navEndedAt > NAV_END_SHOW_MS) {
    g_navEnded = false;
    g_dirtyAll = true;
  }

  // ---- Akku alle 2 s abfragen; Info-Screen bei Aenderung auffrischen ----
  static uint32_t lastBat = 0;
  if (millis() - lastBat > 2000) {
    lastBat = millis();
    if (batteryPoll() && g_screen == SCR_INFO) g_dirtyAll = true;
  }

  // ---- Zeichnen (nur bei eingeschaltetem Display) ----
  // (g_dirtyMedia zaehlt nur auf dem Musik-Screen - sonst wuerde jedes
  // Titel-Update die Navi-Ansicht unnoetig neu zeichnen)
  if (g_backlight &&
      (g_dirtyAll || g_dirtyIcon || g_dirtyDist || g_dirtyStreet ||
       (g_dirtyMedia && g_screen == SCR_MEDIA))) {
    redraw();
  }

  // Wartebildschirm-Animation (nur auf dem Haupt-Screen,
  // nicht waehrend der Ende-Screen steht)
  if (g_backlight && g_screen == SCR_MAIN && !g_navShown && !g_navEnded) {
    animateWaiting();
  }
  delay(10);
}
