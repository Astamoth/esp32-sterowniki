# Płyta montażowa sterownika basenu (puszka S-BOX 516)

Pliki: `plyta_basen.scad` (źródło, parametry na górze), `plyta_basen.stl` (z mostkami na opaski), `plyta_basen_bez_mostkow.stl`
(bez mostków, tańszy druk; opaski na samoprzylepnych uchwytach), `podglad_plyta.png`. Projekt prototypowy.

## Wymiary i mocowanie
- Płyta 235 × 130 × 3 mm. Od spodu doklejone podkładki 3 mm na środkowe żebro puszki (ok. ±50 mm od środka).
- Do puszki: 4 otwory Ø3,9 w rozstawie 217 × 53 (lewa i prawa para kołków), wkręty ST3,5 × 9,5 z łbem soczewkowym.

## Układ (widok z góry)
- Lewo: 2 uchwyty WAGO 221 (podstawa 67,7 × 17,5, otwory co 46,5) na podkładkach 2,5 mm; 230 V wchodzi z lewej.
- Środek: zasilacz Mean Well RS-15-5 (51 × 62,5, z zaciskami 76) pionowo, zaciskami do dolnej krawędzi płyty
  (230 V po lewej, 5 V po prawej); nad nim płytka przekaźników 52,6 × 44,6 (otwory 46 × 37,5).
- Prawo: ESP32 na płytce z zaciskami 77,4 × 63,1 (otwory 72 × 57,5), nad nim (15 mm odstępu, 8 mm między płytkami)
  czujnik deszczu, INA219, DS18B20. Wyjścia niskonapięciowe w prawo.

## Wkręty
- Moduły i WAGO: ST2,9 × 6,5 soczewkowe (otwory 2,6 mm, przelotowe), INA219: ST2,2 × 4,5 (otwory 1,8 mm).
- Zasilacz: 2 × M3 DIN 7991 (stożkowe) od spodu, w otwory 3,4 mm z fazą 90°; skrócone do 6,5 mm
  (wchodzą 3,5 mm w zasilacz, producent dopuszcza maks. 4 mm). Otwory 25 mm od boku od strony ESP.

## Druk
- Płasko, spód na stole, bez podpór. PETG lub ASA, min. 4 obrysy, wypełnienie 40%.
- Mostki na opaski (dach 45°) drukarnie i tak wyceniają z podporami, stąd wersja bez mostków.

Eksport: `openscad -o plyta_basen.stl plyta_basen.scad`, `openscad -D bridges=false -o plyta_basen_bez_mostkow.stl plyta_basen.scad`.
