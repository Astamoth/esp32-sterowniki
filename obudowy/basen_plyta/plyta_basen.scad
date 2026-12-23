// Płyta montażowa sterownika basenu do puszki S-BOX 516 (wymiary zmierzone przez użytkownika 19.12).
// Układ (widok z góry, X w prawo, Y w górę, (0,0) = lewy dolny róg płyty):
//   lewo: 2 uchwyty WAGO 221 (230 V wchodzi z lewej), obok na dole zasilacz 5 V (zaciski w dół), nad nim przekaźniki,
//   prawo dół: ESP32 na płytce z zaciskami, nad nim (15 mm odstępu) czujnik deszczu, INA219, DS18B20.
// Druk płasko, bez podpór, PETG/ASA. Eksport: openscad -o plyta_basen.stl plyta_basen.scad

bridges = true;   // false = wersja bez mostków na opaski (plik plyta_basen_bez_mostkow.stl)
plate_w = 235; plate_h = 130; plate_t = 3;   // 20.12: 3 mm (taniej); sztywność: podkładki 3 mm doklejone od spodu na żebro puszki
$fn = 40;

// mocowanie do kołków puszki: rozstaw 217 x 53 (para lewa i prawa), wkręt ST3,5 x 9,5
box_holes = [for (x = [-108.5, 108.5]) for (y = [-26.5, 26.5]) [plate_w/2 + x, plate_h/2 + y]];
box_hole_d = 3.9;

standoff_h = 5;      // kołki pod płytki (luty od spodu)
standoff_d = 6.5;
pilot29 = 2.6;       // ST2,9 (2,6 sprawdzone w druku 19.12)
pilot22 = 1.8;       // ST2,2

// [x, y lewego dolnego rogu, szer, wys, otwory względne, pilot]
function holes4(w, h, dx, dy) = [[(w-dx)/2, (h-dy)/2], [(w+dx)/2, (h-dy)/2], [(w-dx)/2, (h+dy)/2], [(w+dx)/2, (h+dy)/2]];
relay = [68, 82, 52.6, 44.6, holes4(52.6, 44.6, 46, 37.5), pilot29];
esp_x = relay[0] + relay[2] + 15;
esp   = [esp_x, 6, 77.4, 63.1, holes4(77.4, 63.1, 72, 57.5), pilot29];
top_y = esp[1] + esp[3] + 15;
gap_s = 8;          // odstęp między płytkami czujników (19.12); razem 14+25+21+2x8 = 76 ~ szerokość ESP32
row_x = esp_x + (77.4 - (14 + 25 + 21 + 2*gap_s))/2;
rain  = [row_x, top_y, 14, 32, [[7, 7]], pilot29];                          // otwór 7 mm od dolnej krawędzi
ina   = [row_x + 14 + gap_s, top_y, 25, 23, holes4(25, 23, 20, 17), pilot22];
ds    = [row_x + 14 + 25 + 2*gap_s, top_y, 21, 24, [[(21-15.5)/2, 3], [(21+15.5)/2, 3]], pilot29];  // otwory 3 mm od dolnej krawędzi
modules = [relay, esp, rain, ina, ds];

// WAGO 221: podstawa 67,7 x 17,5, otwory co 46,5 (wkręt ST2,9 x 6,5, podkładki 2,5 mm na wierzchu: 5,5 mm materiału)
wago_x = [24, 48];                 // środki uchwytów
wago_holes = [for (x = wago_x) for (dy = [-23.25, 23.25]) [x, plate_h/2 + dy]];
wago_boss_h = 2.5;

// zasilacz Mean Well RS-15-5 (zmierzony 23.12): obudowa 51 x 62,5, z zaciskami 76; pionowo, zaciski do DOLNEJ krawędzi płyty
// (wtedy 230 V z lewej, 5 V z prawej). Otwory M3: 25 mm od jednego dłuższego boku (od góry płyty: prawy), 8,5 mm od krawędzi z zaciskami, rozstaw 38,5
// śruby M3 DIN 7991 (stożkowe) od spodu płyty, skrócone do 6,5 mm (wchodzą 3,5 mm w zasilacz, max 4)
psu = [68, 1 + 13.5, 51, 62.5];   // [x, y lewego dolnego rogu obudowy, szer, wys]; zaciski od y = 1
psu_holes = [for (dy = [8.5, 8.5 + 38.5]) [psu[0] + psu[2] - 25, psu[1] + dy]];

// nóżki na poziomym żebrze puszki (żebra 7 mm, kołki 10 mm -> 3 mm) [sprawdź położenie żebra]
feet = [[plate_w/2 - 50, plate_h/2], [plate_w/2 + 50, plate_h/2]];

// mostki na trytytki (na wierzchu płyty): prześwit 3,2 mm szer., 1-2,6 mm wys. (dach 45 st.), mostek 4 x 5,6 x 3,8 mm
// [x, y, obrót]: 0 = przewody biegną pionowo (w osi Y), 90 = przewody biegną poziomo (w osi X)
ties = concat(
  [for (y = [20, 45, 70, 95, 115]) [62, y, 0]],                        // między WAGO a przekaźnikami
  [for (y = [15, 35, 55, 88, 105]) [128, y, 0]],                        // jedna linia: zasilacz/przekaźniki | ESP32/czujniki
  [for (y = [15, 28, 52, 65, 78, 115]) [222.5, y, 0]],                  // prawa krawędź, wyjście do czujników
  [for (x = [146, 166, 186, 206]) [x, (esp[1] + esp[3] + top_y)/2, 90]]   // między ESP32 a czujnikami
);

difference() {
  union() {
    cube([plate_w, plate_h, plate_t]);
    for (m = modules) for (h = m[4]) translate([m[0] + h[0], m[1] + h[1], plate_t - 0.01]) cylinder(d = standoff_d, h = standoff_h);
    for (h = wago_holes) translate([h[0], h[1], plate_t - 0.01]) cylinder(d = 7, h = wago_boss_h);   // podkładki na wierzchu
    if (bridges) for (t = ties) translate([t[0], t[1], plate_t - 0.01]) rotate([0, 0, t[2]]) tie_bridge();
  }
  for (h = box_holes) translate([h[0], h[1], -5]) cylinder(d = box_hole_d, h = 20);
  for (m = modules) for (h = m[4]) translate([m[0] + h[0], m[1] + h[1], -1]) cylinder(d = m[5], h = 20);
  for (h = wago_holes) translate([h[0], h[1], -1]) cylinder(d = pilot29, h = 20);   // przelotowy (ST2,9x6,5 wchodzi na 4,5 z 5,5 mm)
  for (h = psu_holes) translate([h[0], h[1], 0]) {   // M3 DIN 7991 od spodu: przelot 3,4 + stożek 90 st. pod łeb 6
    translate([0, 0, -1]) cylinder(d = 3.4, h = 20);
    translate([0, 0, -0.01]) cylinder(d1 = 6.6, d2 = 3.4, h = 1.6);
  }
  // oznaczenia stron
  translate([4, 4, plate_t - 0.6]) linear_extrude(1) text("230V", size = 5);
  translate([plate_w - 28, 120, plate_t - 0.6]) linear_extrude(1) text("SENS", size = 5);
}

module tie_bridge() {   // trytytka przechodzi w osi X; tunel z dachem 45 st. (bez przewieszeń, druk bez podpór)
  difference() {
    translate([-2, -2.8, 0]) cube([4, 5.6, 3.8]);
    rotate([90, 0, 90]) translate([0, 0, -3]) linear_extrude(6)
      polygon([[-1.6, -1], [1.6, -1], [1.6, 1.0], [0, 2.6], [-1.6, 1.0]]);
  }
}

// atrapy (tylko podgląd: part=0)
show = false;
if (show) {
  for (m = modules) color("darkgreen", 0.6) translate([m[0], m[1], plate_t + standoff_h]) cube([m[2], m[3], 1.6]);
  for (x = wago_x) color("orange", 0.6) translate([x - 8.75, plate_h/2 - 33.85, plate_t + wago_boss_h]) cube([17.5, 67.7, 29]);
  if (bridges) for (t = ties) color("red") translate([t[0], t[1], plate_t + 0.1]) rotate([0, 0, t[2]]) tie_bridge();
  color("gray", 0.4) translate([psu[0], psu[1], plate_t]) cube([psu[2], psu[3], 28]);
  color("green", 0.6) translate([psu[0], psu[1] - 13.5, plate_t]) cube([psu[2], 13.5, 15]);
}
echo(esp_x = esp_x, top_y = top_y, psu_holes = psu_holes);
