# Obudowa ekranu sterownika CO (ILI9488 3,5" + radar LD2410B)

Pliki: `obudowa_ekranu_co.scad` (źródło, parametry na górze), `korpus.stl`, `pokrywa.stl`, `test.stl`, `podglad.png`.
Wymiary zewnętrzne przy domyślnych parametrach: **107,6 × 81,9 × 23 mm** (od 19.12: pas 10 mm nad ekranem na górne słupki; ramka 16 mm u góry i u dołu).

## Budowa
- **Korpus**: front 2 mm z oknem 77 × 50 mm (fazka od frontu), ramka po lewej i prawej równa (14,1 mm; `win_sym`), 4 dystanse pod otwory ekranu (wkręty ST2,9×6,5 z łbem walcowym od tyłu
  płytki, wkręcane w tworzywo), pas 10 mm pod ekranem z kołyską na LD2410B (antena do frontu, bez okna).
- **Radar**: leży na 4 narożnych podpórkach, antena 12,4 mm za frontem (zalecenie z instrukcji Hi-Link: 1 lub 1,5 długości
  fali, ±1,2 mm). Zabezpieczyć kroplą kleju na gorąco. `radar_gap = 0` = radar przyklejony płasko do frontu.
- **Pokrywa**: 4 wkręty ST2,9×9,5 z łbem stożkowym (DIN 7982) (2 w pasie radaru, 2 górne słupki), kołnierz centrujący, przepust na przewody
  16 × 7 mm na środku, 2 otwory „na dziurkę od klucza” do powieszenia (łeb wkręta ≤ 7,5 mm, trzpień ≤ 4 mm).
- Za płytką ekranu 12 mm (`conn_space`, minimum ze względu na kołyskę radaru): kątowe goldpiny skierowane **do środka płytki** (na zewnątrz nie zmieszczą się, luz do ścianki to 0,6 mm), wtyki Dupont leżą płasko. Przy prostych goldpinach ustaw ok. 25.

## Druk
- Korpus licem na stole, pokrywa zewnętrzną stroną na stole, bez podpór. Zlecając druk: min. 4 obrysy (perimeters), wypełnienie 40%.
- Materiał: PETG lub ASA (obok pieca). Bez filamentów z włóknem węglowym, metalicznych i przewodzących, bo tłumią radar.
- Najpierw `test.stl` (sam front z dystansami, ok. 8 mm wysokości): sprawdza otwory, okno i kołyskę radaru.

## Do zmierzenia suwmiarką (parametry [ZMIERZ] w pliku .scad)
1. Rozstaw otworów ekranu środek-środek: `hole_dx` (92,0), `hole_dy` (49,5).
2. Wymiary płytki: `pcb_w` (98,0), `pcb_h` (56,34).
3. Położenie środka pola obrazu względem środka płytki: `win_dx = 2,0`, `win_dy = 0` (zmierzone 13.12: L 10, P 14, G 3,5, D 3,5 mm).
4. Grubość od przodu płytki do lica dotyku: `stack_t` (4,2).
5. Grubość płytki LD2410B: `radar_t` (1,2).
6. Wysokość kątowych goldpinów z wtykami nad tyłem płytki (zapas do pokrywy: `conn_space` = 12; zmierzone 13.12: wystarcza ok. 8).
7. Złącze ekranu po prawej patrząc od frontu (13.12); przepust 16 × 7 mm na środku pokrywy.

## Źródła wymiarów
- Rysunek modułu MSP3520 (lcdwiki, MSP3520_Size.pdf): płytka 98 × 56,34, otwory 4 × Ø3,2 w rozstawie 92 × 49,5,
  szkło 84,96 × 55,5, pole aktywne 73,44 × 48,96, grubość bez złącza 5,8, ze złączem 14,18. Położenia szkła i pola obrazu
  względem płytki nie są na rysunku jednoznacznie opisane, dlatego domyślnie wyśrodkowane.
- Instrukcja HLK-LD2410B: 35 × 7 mm, obudowa bez metalu, osłona płaska i równoległa do anteny.

Eksport: `openscad -D 'part="korpus"' -o korpus.stl obudowa_ekranu_co.scad` (part: korpus, pokrywa, test, zlozenie).
