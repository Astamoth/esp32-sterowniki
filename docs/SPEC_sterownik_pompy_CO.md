# Specyfikacja: sterownik pompy CO (kuchnia kaflowa z płaszczem wodnym)

Status: **ustalenia zatwierdzone przez użytkownika; do potwierdzenia tylko przydział pinów (sekcja 5)**.

## 1. Sprzęt i środowisko

- Układ: kuchnia kaflowa z płaszczem wodnym, drewno ładowane ręcznie, instalacja zalana glikolem.
- Płytka: nanoESP32-C6 v1.0 (moduł ESP32-C6-WROOM-1). Unikamy pinów strapping GPIO4, 5, 8, 9, 15, USB GPIO12, 13 i konsoli UART GPIO16, 17. Piny wybrane na podstawie zdjęcia nadruku (oznaczenia = numery GPIO): **przekaźnik GPIO0, DS18B20 GPIO2** (GPIO1 i GPIO3 zapasowe; zbliżenie potwierdziło, że obok GPIO0 jest pin GPIO1). Zasilanie: 3V3 do pull-upu DS18B20, 5V do modułu przekaźnika (zależnie od modułu), wspólna masa.
- Dwa czujniki DS18B20 na wspólnej magistrali 1-Wire (GPIO2, jeden pull-up 4,7 kΩ): **zasilanie** (steruje pompą) i **powrót** (tylko odczyt, zob. sekcja 7). Role przypisane po unikalnych adresach czujników.
- Jeden przekaźnik aktywny HIGH sterujący pompą obiegową. **Potwierdzone: styk NO** (HIGH = pompa ON, reset lub brak zasilania = pompa OFF, zgodnie z zasadą „po restarcie pompa OFF”).
- Moduł przekaźnika (bez wyboru poziomu, aktywny HIGH) sprawdzony na płytce 25.11: GPIO0 HIGH = załączony, po resecie wyłączony, bez dodatkowych kliknięć przy resecie i wgrywaniu.
- Sterownik i pompa mają zasilanie awaryjne utrzymujące pracę do wypalenia się paliwa.
- Brak niezależnych zabezpieczeń sprzętowych (decyzja użytkownika: przy awarii przestajemy dokładać paliwo).

## 2. Logika sterowania (autonomiczna, niezależna od Wi-Fi, MQTT i HA)

Parametry w firmware (nie edytowalne z HA): histereza 2 K, minimalny czas pracy 60 s, alarm przegrzania 80 °C.
Jedyna nastawa użytkownika: temperatura załączania (domyślnie 30 °C), zapisywana w pamięci stałej (NVS); zmieniana z HA albo z dotyku ekranu (od 1.6R). Koniec aktualizacji OTA zapisuje oczekującą zmianę od razu (#96).

Kolejność reguł (pierwsza spełniona wygrywa), z podanym powodem pracy:

| Priorytet | Warunek | Pompa | Powód |
|---|---|---|---|
| 1 | Awaria czujnika | ON | `SENSOR_FAIL` |
| 2 | Manual override włączony | ON | `MANUAL` |
| 3 | Ochrona przed zakleszczeniem trwa | ON | `ANTI_SEIZE` |
| 4 | Temperatura ≥ temperatura załączania | ON | `TEMPERATURE` |
| 5 | Pompa pracuje, temperatura > (załączanie − histereza) | ON (bez zmian) | `TEMPERATURE` |
| 6 | Pompa pracuje krócej niż 60 s | ON | `MIN_RUN` |
| 7 | Pozostałe przypadki | OFF | `OFF` |

`OVERHEAT` (≥ 80 °C) **nie jest powodem pracy pompy** (decyzja użytkownika): przy ≥ 80 °C pompa i tak pracuje z powodu `TEMPERATURE` (nastawa ≤ 40 °C), więc osobna reguła byłaby nadmiarowa. `OVERHEAT` jest wyłącznie flagą „Problem sterownika” z push.

- Brak minimalnego czasu postoju: gdy temperatura wzrośnie powyżej nastawy, pompa włącza się od razu.
- **Po restarcie:** pompa OFF do pierwszego poprawnego odczytu temperatury, potem decyduje logika. Manual override po restarcie jest wyłączony (potwierdzone).
- **Awaria czujnika** (logika potwierdzona: 3 kolejne nieudane odczyty, odczyt co 5 s; odczyty -127 °C i 85 °C po resecie czujnika są nieważne): pompa ON, powiadomienie push. Powrót do normalnej logiki po poprawnym odczycie.
- **Ochrona przed zakleszczeniem:** w tle, bez konfiguracji z HA. Po 7 dobach bez pracy pompy załączenie na 60 s. Licznik bezczynności jest zapisywany w NVS co godzinę. **Zatwierdzony wariant A:** liczymy tylko czas, gdy sterownik jest zasilony (bez zegara czasu rzeczywistego i NTP); przerwa w zasilaniu wydłuża okres do ochrony o swój czas. Każda praca pompy zeruje licznik.
- Nie robimy: harmonogramu, ochrony przed zamarzaniem (glikol), wspólnego niezależnego zabezpieczenia sprzętowego.

## 3. Encje w Home Assistant

| Grupa | Encja | Typ |
|---|---|---|
| Sterowanie | Manualne włączenie pompy (manual override) | `switch` (ON = pompa wymuszona, OFF = Auto) |
| Konfiguracja | Temperatura załączania pompy | `number` (zakres 20–40 °C, **krok 0,1 °C zatwierdzony**; wartość przechowywana jako liczba całkowita w dziesiątych częściach stopnia; zapis do NVS z opóźnieniem po ostatniej zmianie) |
| Diagnostyka | 14 encji standardowych | jak w nawadnianiu (uptime, heap, Wi-Fi, powód resetu, licznik startów, najdłuższa pętla, problem i opis, reconnect MQTT, odrzucone polecenia, ...) |
| Stan | Stan i powód pracy pompy | `sensor` tekstowy (od #85 zwykły sensor, nie diagnostyka): `OFF`, `SENSOR_FAIL`, `MANUAL`, `ANTI_SEIZE`, `TEMPERATURE`, `MIN_RUN` |
| Pomiary | Temperatura zasilania | `sensor`, °C (potwierdzone) |
| Pomiary | Temperatura powrotu | `sensor`, °C (potwierdzone, tylko odczyt) |
| Pomiary | Różnica temperatur ΔT (zasilanie − powrót) | `sensor`, K (potwierdzone) |

Powiadomienia push: istniejąca automatyzacja dla „Problem sterownika” (B-14) obsłuży awarię czujnika i przegrzanie, jeśli projekt zgłosi je jako flagi problemu (`SENSOR_FAIL`, `OVERHEAT`). Potwierdzone: przegrzanie i awaria czujnika wysyłają push.

## 4. Wymagania dla biblioteki (wejdą do 1.2.0)

1. Polecenia liczbowe w `CcMqttSession` (dziś tylko włącz/wyłącz).
2. `CcHaDiscovery`: encja `number` (min, max, krok, tryb) oraz możliwość podania stanu `switch` bez przeciążania pola `optimistic`.
3. Trwałe ustawienia w NVS (`CcSettings`): wartość domyślna, zakres, walidacja, zapis tylko przy zmianie i z opóźnieniem.
4. Trwałe liczniki (bezczynność, godziny pracy, liczba załączeń) z okresowym zapisem do NVS.
5. Helper czujnika temperatury DS18B20: sprawdzanie poprawności (-127 °C, 85 °C), licznik kolejnych błędów, wiek odczytu; wybór biblioteki OneWire działającej na ESP32-C6 (B-30).
6. `CcSelfDiag`: flagi aplikacyjne zgłaszane przez projekt (np. `SENSOR_FAIL`, `OVERHEAT`) z opisem w „Opis problemu sterownika”.
7. Zgodność z ESP32-C6 (B-30).

## 5. Otwarte kwestie

Rozstrzygnięte: ochrona przed zakleszczeniem = wariant A; krok nastawy 0,1 °C; płytka nanoESP32-C6 v1.0.

Piny: przekaźnik GPIO0, DS18B20 GPIO2 (według zdjęcia nadruku płytki). Brak otwartych kwestii poza ostatecznym potwierdzeniem użytkownika, że szczegóły są ustalone.

## 6. Wyświetlacz (zatwierdzony zakres tej iteracji)

- Moduł: 3,5" TFT SPI 480×320, ILI9488, z dotykiem (XPT2046) i czytnikiem SD (SD nieużywany).
- **Biblioteka: LovyanGFX** (wybór użytkownika). Przed wdrożeniem trzeba sprawdzić próbną kompilacją, że działa z ESP32-C6 i Arduino-ESP32 3.x (TFT_eSPI nie kompiluje się na C6).
- **Zakres tej iteracji (zatwierdzony):** uruchomienie wyświetlacza i pokazanie **temperatury z czujnika (zasilanie) oraz aktualnej nastawy** (statyczne odczyty, odświeżane tylko po zmianie). Stanu pompy na ekranie nie pokazujemy. **Bez dotyku** (okablowanie gotowe; dotyk od 1.6R, niżej).
- **Kolejna iteracja (plan):** dodatkowo odczyty ze sterownika basenowego (temperatura, wilgotność, ciśnienie) przez subskrypcję jego tematów MQTT. Wymaga w bibliotece subskrypcji tematów zewnętrznych i obsługi „brak danych” (zob. B-32).
- **Podświetlenie:** sterowane czujnikiem obecności LD2410B (#54) od samego startu (#89): po restarcie bez ruchu gaśnie po 5 s, przy obecności świeci i gaśnie 5 s po zgaśnięciu wyjścia czujnika (LD2410B sam trzyma je ok. 5 s po ruchu, więc razem ok. 10 s). Przełącznik HA „Podświetlenie ekranu CO” (`co/podswietlenie`): ON = świeci zawsze, OFF = według czujnika; po restarcie zawsze OFF. Awarii czujnika nie da się wykryć (#78): obejście to przełącznik ON.
- **Dotyk (1.6R, #101):** dotknięcie nastawy (prawa część wiersza „piec CO”, z ikonami) otwiera ekran nastawy: nastawa dużymi cyframi i strzałki w górę i w dół (krok `SETPOINT_STEP`, domyślnie 0,5 °C, zakres 20–40 °C, przytrzymanie powtarza). Strzałki zmieniają tylko wartość roboczą. Po 10 s bez dotyku (`SETPOINT_EDIT_TIMEOUT_MS`) nastawa jest zapisywana tą samą ścieżką co z HA (publikacja `co/nastawa`, zapis do NVS po kolejnych 10 s) i wraca ekran główny; bez zmiany wartości nic nie jest zapisywane. Bez przycisku „Anuluj” (wycofanie strzałkami). Przy wygaszonym podświetleniu dotyk tylko budzi ekran; nacisk i otwarty ekran nastawy liczą się jak obecność. Nacisk dłuższy niż 20 s (`TOUCH_STUCK_MS`, zawieszony dotyk) zamyka ekran nastawy bez zapisu, jest ignorowany do puszczenia i nie liczy się jak obecność (podświetlenie gaśnie według czujnika). Kalibracja jednorazowa szkicem `firmware/esp32_co_touch_calibration` (stałe `TOUCH_CALIBRATION`); bez kalibracji dotyk jest wyłączony. Dotyk zmienia wyłącznie nastawę, na równi z HA.
- Wyświetlacz nie może wpływać na sterowanie pompą: rysowanie nieblokujące dłużej niż próg pętli, błąd wyświetlacza nie zatrzymuje logiki.
- Okablowanie **kompletne, razem z dotykiem** (decyzja użytkownika), aby później nie przerabiać:

| Pin modułu | Pin ESP32-C6 |
|---|---|
| SCK i T_CLK | GPIO21 |
| SDI(MOSI) i T_DIN | GPIO19 |
| T_DO | GPIO20 (od 1.6R wymagane dla dotyku; SDO(MISO) ekranu zostaw niepodłączone) |
| CS | GPIO18 |
| DC/RS | GPIO22 |
| RESET | GPIO23 |
| LED | GPIO1 (HIGH, na stałe) |
| T_CS | GPIO10 |
| T_IRQ | GPIO11 |
| VCC / GND | 5V / GND |

  Dotyk wymaga pięciu przewodów: T_CLK (razem z SCK, GPIO21), T_DIN (razem z SDI/MOSI, GPIO19), T_DO (GPIO20), T_CS (GPIO10), T_IRQ (GPIO11). SDO(MISO) ekranu nie podłączamy: firmware nic z ekranu nie czyta (`readable = false`), a w części modułów ILI9488 to wyjście nie zwalnia linii przy nieaktywnym CS i zakłóca odczyt dotyku.
  (Czujnik powrotu na ekranie nie jest pokazywany: decyzja użytkownika.) SD_* niepodłączone. W oprogramowaniu GPIO10 (T_CS) ustawiamy na HIGH od startu, żeby kontroler dotyku nie był aktywny na wspólnej magistrali przed inicjalizacją ekranu; od 1.6R (#101) dotyk obsługuje LovyanGFX (MISO GPIO20, odczyt tylko przy T_IRQ = LOW).

## 7. Czujnik powrotu (zatwierdzony zakres)

- **Teraz:** drugi DS18B20 na powrocie (czujnik przylgowy z pastą termoprzewodzącą i izolacją, blisko pieca). Firmware publikuje temperaturę powrotu i ΔT. **Logika pompy nie zmienia się**, nadal opiera się wyłącznie na temperaturze zasilania.
- Awaria czujnika powrotu nie wpływa na pompę: zgłaszana tylko informacyjnie (bez push), ΔT niedostępne.
- Ekran: bez odczytu powrotu.
- **Później, po zebraniu danych z pracy (decyzja użytkownika):**
  - alarm „brak przepływu” (pompa pracuje, zasilanie gorące, powrót nie rośnie, duże ΔT) z push, progi z danych;
  - parametr „nasycenie układu” (małe ΔT przy wysokiej temperaturze zasilania), wykorzystywany przez automatyzację w HA do chwilowego mocniejszego otwarcia zaworów termostatycznych na grzejnikach (ochrona przed przegrzaniem). Rekomendacja: na początku liczyć go w HA z ΔT i temperatury zasilania, bo progi można stroić bez wgrywania firmware; do firmware przenieść tylko, jeśli zajdzie potrzeba.
- **Istniejące automatyzacje HA użytkownika zależą od encji temperatury zasilania** (push „dorzuć drewna” przy trendzie spadkowym przez 5 minut i przy spadku poniżej 55 °C). Wymaganie: nazwa encji, jednostka i regularne odświeżanie pomiaru (publikacja cykliczna, bez wstrzymywania niezmienionych wartości) muszą pozwolić na niezmienione działanie trendu i progu.
