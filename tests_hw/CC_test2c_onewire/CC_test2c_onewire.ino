// TEST 2c dla ESP32-C6: własny, minimalny sterownik 1-Wire + DS18B20 na GPIO2 (bez bibliotek OneWire).
// Powód: OneWire 2.3.8 nie kompiluje się na ESP32-C6 (inna struktura rejestrów GPIO).
// Szkic wypisuje adresy wszystkich DS18B20 na magistrali, sprawdza CRC i temperatury co 5 s.
// To NIE jest firmware sterownika, tylko szkic diagnostyczny.
#include <Arduino.h>

// Struktura przed funkcjami (inaczej automatyczne prototypy Arduino jej nie widza)
struct OwSearch { uint8_t rom[8]; int lastDiscrepancy = 0; bool lastDevice = false; };

static const int PIN_OW = 2;

// ---------- minimalny 1-Wire (bit-banging, otwarty dren, zewnętrzny pull-up 4,7 kΩ) ----------
static portMUX_TYPE owMux = portMUX_INITIALIZER_UNLOCKED;

static inline void owLow()     { digitalWrite(PIN_OW, LOW); }
static inline void owRelease() { digitalWrite(PIN_OW, HIGH); }   // otwarty dren: HIGH = zwolnienie linii
static inline int  owRead()    { return digitalRead(PIN_OW); }

static bool owReset() {
  owLow();
  delayMicroseconds(480);
  bool present;
  portENTER_CRITICAL(&owMux);
  owRelease();
  delayMicroseconds(70);
  present = (owRead() == LOW);
  portEXIT_CRITICAL(&owMux);
  delayMicroseconds(410);
  return present && (owRead() == HIGH);   // linia musi wrócić do stanu wysokiego (brak zwarcia)
}

static void owWriteBit(int b) {
  portENTER_CRITICAL(&owMux);
  owLow();
  delayMicroseconds(b ? 6 : 60);
  owRelease();
  delayMicroseconds(b ? 64 : 10);
  portEXIT_CRITICAL(&owMux);
}

static int owReadBit() {
  int v;
  portENTER_CRITICAL(&owMux);
  owLow();
  delayMicroseconds(3);
  owRelease();
  delayMicroseconds(10);
  v = owRead();
  delayMicroseconds(53);
  portEXIT_CRITICAL(&owMux);
  return v;
}

static void owWriteByte(uint8_t v) { for (int i = 0; i < 8; i++) { owWriteBit(v & 1); v >>= 1; } }
static uint8_t owReadByte() { uint8_t v = 0; for (int i = 0; i < 8; i++) v |= (owReadBit() << i); return v; }

static uint8_t crc8(const uint8_t* d, int n) {
  uint8_t crc = 0;
  while (n--) {
    uint8_t b = *d++;
    for (int i = 0; i < 8; i++) {
      uint8_t mix = (crc ^ b) & 1;
      crc >>= 1;
      if (mix) crc ^= 0x8C;
      b >>= 1;
    }
  }
  return crc;
}

// Wyszukiwanie ROM (algorytm Maxim AN187)

static bool owSearchNext(OwSearch& s) {
  if (s.lastDevice) return false;
  if (!owReset()) { s.lastDiscrepancy = 0; s.lastDevice = false; return false; }
  int idBit, cmpBit, lastZero = 0, bitNum = 1;
  uint8_t mask = 1, rom_byte = 0;
  int idx = 0;
  owWriteByte(0xF0);
  do {
    idBit = owReadBit();
    cmpBit = owReadBit();
    if (idBit == 1 && cmpBit == 1) return false;   // brak urządzeń / błąd
    int dir;
    if (idBit != cmpBit) {
      dir = idBit;
    } else {
      if (bitNum < s.lastDiscrepancy) dir = (s.rom[idx] & mask) ? 1 : 0;
      else dir = (bitNum == s.lastDiscrepancy) ? 1 : 0;
      if (dir == 0) lastZero = bitNum;
    }
    if (dir) s.rom[idx] |= mask; else s.rom[idx] &= ~mask;
    owWriteBit(dir);
    bitNum++;
    mask <<= 1;
    if (mask == 0) { idx++; mask = 1; }
  } while (idx < 8);
  (void)rom_byte;
  s.lastDiscrepancy = lastZero;
  if (lastZero == 0) s.lastDevice = true;
  return crc8(s.rom, 7) == s.rom[7];
}

static void owMatchRom(const uint8_t* rom) {
  owWriteByte(0x55);
  for (int i = 0; i < 8; i++) owWriteByte(rom[i]);
}

// ---------- test ----------
static uint8_t roms[8][8];
static int romCount = 0;

static void printRom(const uint8_t* r) {
  for (int i = 0; i < 8; i++) Serial.printf("%02X%s", r[i], i < 7 ? ":" : "");
}

static void scanBus() {
  romCount = 0;
  OwSearch s;
  memset(s.rom, 0, 8);
  while (romCount < 8 && owSearchNext(s)) {
    memcpy(roms[romCount++], s.rom, 8);
  }
  Serial.printf("Znaleziono urzadzen: %d\n", romCount);
  for (int i = 0; i < romCount; i++) {
    Serial.printf("  [%d] ROM ", i);
    printRom(roms[i]);
    Serial.printf("  rodzina 0x%02X%s\n", roms[i][0], roms[i][0] == 0x28 ? " (DS18B20)" : "");
  }
}

void setup() {
  pinMode(PIN_OW, OUTPUT_OPEN_DRAIN);
  owRelease();
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);
  delay(1500);
  Serial.println();
  Serial.println("=== TEST 2c: wlasny 1-Wire na GPIO2 ===");
  bool present = owReset();
  Serial.printf("Impuls obecnosci: %s\n", present ? "TAK" : "NIE (sprawdz pull-up 4,7k do 3V3, okablowanie, GND)");
  if (present) scanBus();
}

void loop() {
  static uint32_t last = 0, n = 0;
  if (millis() - last < 5000) { delay(10); return; }
  last = millis();

  if (!owReset()) {
    Serial.println("BRAK czujnikow (brak impulsu obecnosci). Ponowny skan za 5 s.");
    return;
  }
  if (romCount == 0) scanBus();

  // start konwersji u wszystkich czujników naraz
  owWriteByte(0xCC);   // SKIP ROM
  owWriteByte(0x44);   // CONVERT T
  uint32_t t0 = millis();
  delay(800);          // 12 bit = max 750 ms (w firmware zrobimy to asynchronicznie)
  uint32_t dt = millis() - t0;

  Serial.printf("[%lu] konwersja %lu ms |", (unsigned long)(++n), (unsigned long)dt);
  for (int i = 0; i < romCount; i++) {
    if (!owReset()) { Serial.print(" [brak odpowiedzi]"); continue; }
    owMatchRom(roms[i]);
    owWriteByte(0xBE);   // READ SCRATCHPAD
    uint8_t sp[9];
    for (int k = 0; k < 9; k++) sp[k] = owReadByte();
    bool crcOk = (crc8(sp, 8) == sp[8]);
    int16_t raw = (int16_t)((sp[1] << 8) | sp[0]);
    float c = raw / 16.0f;
    Serial.print(" [");
    printRom(roms[i]);
    Serial.printf("] %.2f C", c);
    if (!crcOk) Serial.print(" (BLAD CRC)");
    else if (c == 85.0f) Serial.print(" (85 C = wartosc po resecie, odczyt niewazny)");
    else if (c <= -127.0f) Serial.print(" (-127 C = brak odpowiedzi)");
    Serial.printf(" res=%d bit", 9 + ((sp[4] >> 5) & 3));
  }
  Serial.println();
}
