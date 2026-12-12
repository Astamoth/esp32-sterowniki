#pragma once
// Logika pomiaru poziomu szamba (bez zaleznosci od Arduino; testy na komputerze: tests/szambo_level).
//  - przeliczenie czasu echa na odleglosc,
//  - filtr bloku probek: odrzucenie brakow echa i wartosci poza zakresem, mediana, srednia z probek w pasie wokol mediany,
//  - przeliczenie odleglosci na poziom, napelnienie i objetosc (zbiornik o stalym przekroju),
//  - walidacja ukladu pol geometrii i harmonogram po zmianie interwalu (ustawienia z HA, #90).
#include <stdint.h>
#include <stddef.h>

#ifndef SZ_MAX_SAMPLES
#define SZ_MAX_SAMPLES 32
#endif

// Wynik bloku pomiarowego.
enum class SzStatus : uint8_t {
  None = 0,       // jeszcze nie bylo pomiaru
  Ok,             // wynik wiarygodny
  NoEcho,         // za malo probek z echem
  OutOfRange,     // echo jest, ale za malo probek w zakresie DIST_MIN..DIST_MAX
  Spread          // probek w zakresie dosc, ale za duzy rozrzut wokol mediany
};

inline const char* szStatusText(SzStatus s) {
  switch (s) {
    case SzStatus::Ok: return "OK";
    case SzStatus::NoEcho: return "BRAK_ECHA";
    case SzStatus::OutOfRange: return "POZA_ZAKRESEM";
    case SzStatus::Spread: return "ROZRZUT";
    default: return "BRAK_POMIARU";
  }
}

struct SzFilterParams {
  float minCm = 20.0f;          // ponizej = martwa strefa czujnika (odrzucone)
  float maxCm = 300.0f;         // powyzej = odbicie z dalej niz dno (odrzucone)
  float spreadCm = 3.0f;        // pas wokol mediany, z ktorego liczona jest srednia
  uint8_t minGood = 8;          // minimalna liczba probek w pasie, zeby blok byl dobry
};

struct SzBlockResult {
  SzStatus status = SzStatus::None;
  float distanceCm = 0;         // wynik (tylko gdy status == Ok)
  uint8_t total = 0;            // liczba strzalow w bloku
  uint8_t echoes = 0;           // strzaly z echem
  uint8_t inRange = 0;          // z echem i w zakresie
  uint8_t good = 0;             // w pasie wokol mediany (uzyte do sredniej)
  bool ok() const { return status == SzStatus::Ok; }
};

// Czas echa (us, w obie strony) -> odleglosc w cm. 0 us = brak echa -> wynik ujemny.
inline float szEchoToCm(uint32_t echoUs, float soundMps = 343.0f) {
  if (echoUs == 0) return -1.0f;
  return (float)echoUs * soundMps / 20000.0f;   // us * m/s / 2 (tam i z powrotem) -> cm
}

// Filtr bloku. samples: odleglosci w cm, wartosc < 0 = brak echa. Zwraca wynik; tablica wejsciowa nie jest zmieniana.
inline SzBlockResult szFilterBlock(const float* samples, size_t n, const SzFilterParams& p) {
  SzBlockResult r;
  if (n > SZ_MAX_SAMPLES) n = SZ_MAX_SAMPLES;
  r.total = (uint8_t)n;
  float v[SZ_MAX_SAMPLES];
  size_t m = 0;
  for (size_t i = 0; i < n; i++) {
    if (samples[i] < 0) continue;
    r.echoes++;
    if (samples[i] < p.minCm || samples[i] > p.maxCm) continue;
    v[m++] = samples[i];
  }
  r.inRange = (uint8_t)m;
  if (r.echoes < p.minGood) { r.status = SzStatus::NoEcho; return r; }
  if (m < p.minGood) { r.status = SzStatus::OutOfRange; return r; }

  // sortowanie przez wstawianie (maks. 32 elementy)
  for (size_t i = 1; i < m; i++) {
    float x = v[i];
    size_t j = i;
    while (j > 0 && v[j - 1] > x) { v[j] = v[j - 1]; j--; }
    v[j] = x;
  }
  float median = (m % 2) ? v[m / 2] : 0.5f * (v[m / 2 - 1] + v[m / 2]);
  float sum = 0;
  uint8_t good = 0;
  for (size_t i = 0; i < m; i++) {
    float d = v[i] - median;
    if (d < 0) d = -d;
    if (d <= p.spreadCm) { sum += v[i]; good++; }
  }
  r.good = good;
  if (good < p.minGood) { r.status = SzStatus::Spread; return r; }
  r.distanceCm = sum / good;
  r.status = SzStatus::Ok;
  return r;
}

// Geometria zbiornika (ustawienia z HA, #90). Zbiornik o stalym przekroju: objetosc proporcjonalna do poziomu.
// Model taki sam jak encje konfiguracji: odleglosc glowicy od dna i poziom cieczy przy 100 % (oba od dna).
struct SzTank {
  float bottomCm = 145.0f;       // glowica czujnika -> dno
  float fullCm = 120.0f;         // poziom cieczy przy 100 % (nad dnem)
  float capacityL = 10000.0f;    // pojemnosc przy 100 %
};

struct SzLevel {
  float levelCm = 0;      // wysokosc cieczy nad dnem (>= 0)
  float percent = 0;      // 0..; powyzej 100 = ciecz ponad przyjete maksimum (bez obcinania od gory)
  float volumeM3 = 0;
};

inline SzLevel szLevelFromDistance(float distanceCm, const SzTank& t) {
  SzLevel l;
  float level = t.bottomCm - distanceCm;
  if (level < 0) level = 0;
  l.levelCm = level;
  float frac = t.fullCm > 0 ? level / t.fullCm : 0;
  l.percent = frac * 100.0f;
  l.volumeM3 = frac * t.capacityL / 1000.0f;
  return l;
}

// Uklad pol geometrii (#90): przy 100 % glowica musi byc co najmniej deadZoneCm nad ciecza (martwa strefa czujnika;
// filtr przyjmuje odczyt rowny granicy, dlatego warunek wlacznie). Zakresy pojedynczych pol sprawdza CcSettings.
inline bool szGeometryValid(int32_t bottomCm, int32_t fullCm, int32_t deadZoneCm) {
  return fullCm > 0 && bottomCm - fullCm >= deadZoneCm;
}

// Start nastepnego bloku po zmianie interwalu (#90), gdy ostatni blok byl dobry: koniec tego bloku + nowy interwal;
// jesli ten czas juz minal, od razu. Arytmetyka bez znaku: odporna na przepelnienie millis().
inline uint32_t szNextBlockAt(uint32_t lastBlockAt, uint32_t intervalMs, uint32_t now) {
  if (now - lastBlockAt >= intervalMs) return now;
  return lastBlockAt + intervalMs;
}

// Licznik kolejnych blednych blokow i flaga awarii czujnika (z progiem).
struct SzFailCounter {
  uint8_t limit = 6;
  uint16_t consecutive = 0;
  bool failed() const { return consecutive >= limit; }
  // Zwraca true, gdy zmienil sie stan flagi awarii.
  bool update(bool blockOk) {
    bool before = failed();
    if (blockOk) consecutive = 0;
    else if (consecutive < 0xFFFF) consecutive++;
    return before != failed();
  }
};
