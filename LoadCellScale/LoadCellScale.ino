/*
  LoadCellScale.ino - Arduino Nano + HX711 + load cell (5 kg now, 1 kg later)

  Reads the load cell and prints the weight in grams over Serial (9600 baud)
  a few times per second, and shows it on a screen: either a 16x2 I2C LCD
  or a 0.96" I2C OLED (SSD1306, 128x64). The sketch finds whichever one is
  plugged in by itself.
  The onboard LED (pin 13) blinks on each reading.

  Wiring (see ..\Wiring\LoadCell_Wiring.png for the LCD,
          ..\Wiring\LoadCell_OLED_Wiring.png for the OLED):
    HX711 DT (DOUT) -> Nano D3
    HX711 SCK       -> Nano D2
    HX711 VCC       -> Nano 5V
    HX711 GND       -> Nano GND
    LCD SDA         -> Nano A4
    LCD SCL         -> Nano A5
    LCD VCC         -> Nano 5V
    LCD GND         -> Nano GND
    (OLED: same 4 wires. SDA -> A4, SCL -> A5, VCC -> 5V, GND -> GND.
     Many OLEDs print the pins as GND VCC SCL SDA, so go by the labels.)

  Libraries (Arduino IDE > Tools > Manage Libraries...):
    - "HX711 Arduino Library" by Bogdan Necula (bogde)
    - "LiquidCrystal I2C" by Frank de Brabander   (for the 16x2 LCD)
    - "U8g2" by oliver                             (for the OLED; this sketch
                                                   uses its small U8x8 part)
    Install both screen libraries even if you only use one screen.

  OLED troubleshooting:
    - The sketch looks for the OLED at 0x3C and 0x3D and prints
      "OLED found at 0x.." in the Serial Monitor at startup.
    - "No screen found": check the wiring, then run ..\I2CScanner.
    - If the OLED shows garbage or a shifted picture, your module may use the
      SH1106 chip instead of SSD1306: change U8X8_SSD1306_128X64_NONAME_HW_I2C
      below to U8X8_SH1106_128X64_NONAME_HW_I2C.

  LCD troubleshooting:
    - Backlight on but no text: turn the blue contrast pot on the backpack.
    - The sketch looks for the LCD at 0x27 and 0x3F by itself and prints
      what it found in the Serial Monitor at startup ("LCD found at 0x..").
    - "No LCD found": check SDA->A4, SCL->A5, 5V and GND, then run the
      ..\I2CScanner sketch to see which address (if any) answers.

  Serial Monitor commands (9600 baud, any line ending):
    t  -> tare (set the current load as zero)
    r  -> print the raw reading minus tare (useful for calibration)

  Calibration (do this once, then paste the number below):
    1. Upload this sketch with the scale EMPTY. It tares on startup.
    2. Put a known weight on the scale (e.g. 500 g; below the cell's capacity).
    3. Read the "Weight" value it prints. Then:
         new CALIBRATION_FACTOR = CALIBRATION_FACTOR * shown_grams / real_grams
       Example: factor is 420.0, a 500 g weight shows 1000 g
         -> 420.0 * 1000 / 500 = 840.0
    4. Put the new value in CALIBRATION_FACTOR, upload again, and check.
       If the weight comes out negative, make the factor negative
       (or swap the A+ and A- wires on the HX711).
*/

#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <U8x8lib.h>
#include "HX711.h"

const int HX711_DOUT_PIN = 3;    // HX711 DT  -> D3
const int HX711_SCK_PIN  = 2;    // HX711 SCK -> D2
const int LED_PIN = LED_BUILTIN; // pin 13

// ---- Load cell settings: change BOTH when you swap the load cell ----
// Currently: 1 kg cell.
//   Calibrated 2026-12-09: 969, then fine-tuned to 1004 (box = 56 g on kitchen scale).
//   For better accuracy, re-check with a heavier known weight (200-500 g).
// The old 5 kg cell used capacity 5000 and factor 459.0
//   (calibrated 2026-12-08: 420 * 188 / 172, 172 g kitchen-scale reference).
const float LOAD_CELL_CAPACITY_G = 1000.0;
// Negative because the cell is mounted upside down (load pushes the other way).
// If you re-mount it the right way up, make it positive (1004.0).
float CALIBRATION_FACTOR = -1004.0;  // 1 kg cell: -969 * 58 / 56 (box = 56 g on kitchen scale), 2026-12-09

// Noise handling. A load cell normally jitters by about +/-1 g at rest.
const float ZERO_DEADBAND_G = 1.5;  // readings within +/- this show as 0
const float SMOOTHING = 0.3;        // 0..1, lower = steadier but slower to react
const float JUMP_G = 20.0;          // bigger changes skip smoothing (fast response)
float smoothedGrams = 0.0;

// Auto-zero tracking: if the empty scale drifts a few grams (warm-up,
// temperature, the mount settling), it is slowly pulled back to 0.
// It only acts when the reading is near zero AND steady for a while,
// so a real weight is never zeroed away. Send 't' for a full manual tare.
const float AUTO_ZERO_BAND_G = 3.0;      // only correct drift within +/- this
const float AUTO_ZERO_STABLE_G = 0.5;    // max change between readings to count as steady
const unsigned long AUTO_ZERO_MS = 3000; // must be steady this long before correcting
const float AUTO_ZERO_RATE = 0.5;        // fraction of the drift removed per correction
float lastRaw = 0.0;
unsigned long steadySince = 0;

// Common addresses for PCF8574 LCD backpacks. The first one that answers is used.
const uint8_t LCD_ADDRESSES[] = {0x27, 0x3F};

// Common addresses for 0.96" SSD1306 OLEDs (0x3C on almost all of them).
const uint8_t OLED_ADDRESSES[] = {0x3C, 0x3D};

HX711 scale;
LiquidCrystal_I2C* lcd = nullptr;  // created in setup() once the address is known
U8X8_SSD1306_128X64_NONAME_HW_I2C oled(U8X8_PIN_NONE);  // text-only, uses little RAM
bool oledFound = false;

// Returns true if a device answers at this I2C address.
bool i2cDevicePresent(uint8_t address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}

// Finds the screen: LCD first, then OLED. Uses the first one that answers.
void setupDisplay() {
  Wire.begin();
  for (uint8_t i = 0; i < sizeof(LCD_ADDRESSES); i++) {
    if (i2cDevicePresent(LCD_ADDRESSES[i])) {
      Serial.print("LCD found at 0x");
      Serial.println(LCD_ADDRESSES[i], HEX);
      lcd = new LiquidCrystal_I2C(LCD_ADDRESSES[i], 16, 2);
      lcd->init();
      lcd->backlight();
      return;
    }
  }
  for (uint8_t i = 0; i < sizeof(OLED_ADDRESSES); i++) {
    if (i2cDevicePresent(OLED_ADDRESSES[i])) {
      Serial.print("OLED found at 0x");
      Serial.println(OLED_ADDRESSES[i], HEX);
      oled.setI2CAddress(OLED_ADDRESSES[i] * 2);  // U8x8 wants the 8-bit address
      oled.begin();
      oled.setFont(u8x8_font_chroma48medium8_r);  // 16 columns x 8 rows
      oledFound = true;
      return;
    }
  }
  Serial.println("No screen found (LCD 0x27/0x3F, OLED 0x3C/0x3D).");
  Serial.println("Check SDA->A4, SCL->A5, 5V, GND, or run the I2CScanner sketch.");
  Serial.println("Continuing with Serial only.");
}

void clearDisplay() {
  if (lcd) lcd->clear();
  if (oledFound) oled.clearDisplay();
}

// Writes two 16-character rows without clearing first (no flicker).
// Pass rows already padded with spaces to 16 characters.
void showRows(const char* row1, const char* row2) {
  if (lcd) {
    lcd->setCursor(0, 0);
    lcd->print(row1);
    lcd->setCursor(0, 1);
    lcd->print(row2);
  }
  if (oledFound) {
    oled.drawString(0, 0, row1);
    oled.drawString(0, 3, row2);
    oled.drawString(0, 4, "                ");  // wipe the lower half of the big number
  }
}

// Gently shifts the zero point when the empty scale has drifted.
void updateAutoZero(float raw) {
  bool nearZero = fabs(smoothedGrams) < AUTO_ZERO_BAND_G;
  bool steady = fabs(raw - lastRaw) < AUTO_ZERO_STABLE_G;
  lastRaw = raw;

  if (!(nearZero && steady)) {
    steadySince = 0;
    return;
  }
  if (steadySince == 0) {
    steadySince = millis();
    return;
  }
  if (millis() - steadySince >= AUTO_ZERO_MS) {
    // get_units() = (reading - offset) / scale, so moving the offset by
    // grams * scale removes that many grams from the result.
    float correction = smoothedGrams * AUTO_ZERO_RATE;
    scale.set_offset(scale.get_offset() + (long)(correction * scale.get_scale()));
    smoothedGrams -= correction;
    lastRaw -= correction;
    steadySince = millis();
  }
}

// Shows two lines on the screen, clearing whatever was there.
void showMessage(const char* line1, const char* line2) {
  if (lcd) {
    lcd->clear();
    lcd->setCursor(0, 0);
    lcd->print(line1);
    lcd->setCursor(0, 1);
    lcd->print(line2);
  }
  if (oledFound) {
    oled.clearDisplay();
    oled.drawString(0, 2, line1);
    oled.drawString(0, 4, line2);
  }
}

// Stability check for the display: the weight counts as settled once
// STABLE_READINGS readings in a row each changed by less than the tolerance.
// (Each reading takes about 1 s with the HX711 at 10 samples/s.)
const float STABLE_TOLERANCE_G = 1.0;     // minimum tolerance in grams
const float STABLE_TOLERANCE_PCT = 0.3;   // or this % of the weight, if larger
const uint8_t STABLE_READINGS = 2;
float prevStableRaw = 0.0;
uint8_t steadyCount = 0;

// Returns true when the weight has settled.
bool updateStability(float raw) {
  float tolerance = max(STABLE_TOLERANCE_G, fabs(raw) * STABLE_TOLERANCE_PCT / 100.0);
  if (fabs(raw - prevStableRaw) < tolerance) {
    if (steadyCount < STABLE_READINGS) steadyCount++;
  } else {
    steadyCount = 0;
  }
  prevStableRaw = raw;
  return steadyCount >= STABLE_READINGS;
}

// Shows the weight: "Weight:" when settled, "Measuring..." while it moves.
// Rows are padded so old characters are overwritten (no flicker).
// On the OLED the number is drawn double size (8 big characters per row).
void showWeight(float grams, bool stable) {
  const char* title = stable ? "Weight:         " : "Measuring...    ";
  if (lcd) {
    char number[12];
    dtostrf(grams, 8, 0, number);  // whole grams, e.g. "     123"
    lcd->setCursor(0, 0);
    lcd->print(title);
    lcd->setCursor(0, 1);
    lcd->print(number);
    lcd->print(" g      ");
  }
  if (oledFound) {
    char big[12];
    dtostrf(grams, 6, 0, big);     // e.g. "   123"
    strcat(big, " g");             // 8 characters = full width at double size
    oled.drawString(0, 0, title);
    oled.draw2x2String(0, 3, big); // uses rows 3 and 4
  }
}

void setup() {
  Serial.begin(9600);
  pinMode(LED_PIN, OUTPUT);

  setupDisplay();
  showMessage("Load cell scale", "Starting...");

  Serial.println("Load cell scale starting...");
  scale.begin(HX711_DOUT_PIN, HX711_SCK_PIN);

  if (!scale.wait_ready_timeout(2000)) {
    Serial.println("HX711 not found. Check the DT/SCK wiring and power.");
    showMessage("HX711 not found", "Check wiring");
    delay(2000);
  }

  scale.set_scale(CALIBRATION_FACTOR);
  Serial.println("Taring... keep the scale empty.");
  showMessage("Taring...", "Keep it empty");
  scale.tare(20);  // average 20 readings for the zero point
  Serial.println("Ready. Send 't' to tare, 'r' for a raw reading.");
  clearDisplay();
}

void loop() {
  handleSerialCommands();

  if (scale.wait_ready_timeout(500)) {
    float raw = scale.get_units(10);  // average of 10 readings

    // Smooth small changes; follow big changes (adding/removing weight) at once.
    if (fabs(raw - smoothedGrams) > JUMP_G) {
      smoothedGrams = raw;
    } else {
      smoothedGrams += SMOOTHING * (raw - smoothedGrams);
    }

    bool stable = updateStability(raw);
    updateAutoZero(raw);

    float grams = smoothedGrams;
    if (fabs(grams) < ZERO_DEADBAND_G) grams = 0.0;  // hide jitter around zero

    if (grams > LOAD_CELL_CAPACITY_G) {
      // Over the rated capacity: remove weight before the cell is damaged.
      Serial.print("OVERLOAD! Max ");
      Serial.print(LOAD_CELL_CAPACITY_G, 0);
      Serial.print(" g   (unfiltered: ");
      Serial.print(raw, 1);
      Serial.println(")");
      char line2[17];
      // Padded with spaces and cut at 16 chars so old text is overwritten.
      snprintf(line2, sizeof(line2), "Max %ld g          ", (long)LOAD_CELL_CAPACITY_G);
      showRows("OVERLOAD!       ", line2);
    } else if (grams < 0) {
      // Clearly negative: the cell is loaded the wrong way or mounted badly.
      Serial.print("Invalid scale position   (unfiltered: ");
      Serial.print(raw, 1);
      Serial.println(")");
      // Overwrite both rows with padding instead of clear(), to avoid flicker.
      showRows("Invalid scale   ", "position        ");
    } else {
      Serial.print(stable ? "Weight: " : "Measuring... ");
      Serial.print(grams, 1);
      Serial.print(" g   (unfiltered: ");
      Serial.print(raw, 1);
      Serial.println(")");
      showWeight(grams, stable);
    }
    digitalWrite(LED_PIN, !digitalRead(LED_PIN));
  } else {
    Serial.println("HX711 not ready. Check the wiring.");
    showMessage("HX711 not ready", "Check wiring");
  }

  delay(200);
}

void handleSerialCommands() {
  while (Serial.available() > 0) {
    char c = Serial.read();
    if (c == 't' || c == 'T') {
      Serial.println("Taring...");
      showMessage("Taring...", "");
      scale.tare(20);
      smoothedGrams = 0.0;
      lastRaw = 0.0;
      steadySince = 0;
      prevStableRaw = 0.0;
      steadyCount = 0;
      Serial.println("Tare done.");
    } else if (c == 'r' || c == 'R') {
      Serial.print("Raw (minus tare): ");
      Serial.println(scale.get_value(10), 0);
    }
  }
}
