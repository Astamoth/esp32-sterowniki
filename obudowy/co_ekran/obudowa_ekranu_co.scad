// Obudowa ekranu sterownika CO: 3,5" TFT SPI ILI9488 (moduł typu MSP3520, 98 x 56,34 mm)
// + pas na radar HLK-LD2410B pod ekranem (radar schowany za przednią ścianką, bez okna).
//
// Układ współrzędnych: X = dłuższy bok ekranu, Y = góra/dół (dół = pas radaru),
// Z = od lica (z = 0, przód) do tyłu. Korpus drukujemy licem na stole, bez podpór.
// Wymiary modułów: rysunek MSP3520_Size.pdf (lcdwiki) i instrukcja HLK-LD2410B.
// Wartości oznaczone [ZMIERZ] trzeba sprawdzić suwmiarką na posiadanym egzemplarzu.
//
// Eksport: openscad -D 'part="korpus"' -o korpus.stl obudowa_ekranu_co.scad
//          part = "korpus" | "pokrywa" | "test" | "zlozenie"

part = "zlozenie";
przekroj_x = 25;   // tylko dla part = "przekroj"

/* ---------- moduł wyświetlacza ---------- */
pcb_w      = 98.0;   // szerokość płytki
pcb_h      = 56.34;  // wysokość płytki
pcb_t      = 1.6;
hole_dx    = 92.0;   // rozstaw otworów montażowych w X [ZMIERZ: środek-środek]
hole_dy    = 49.5;   // rozstaw otworów w Y [ZMIERZ]
glass_w    = 84.96;  // szkło + panel dotyku (obrys)
glass_h    = 55.5;
glass_dx   = 0;      // zmierzone 13.12: szkło 6 mm od krawędzi płytki z obu stron (dystanse kończą się 5,5 mm od krawędzi)
glass_dy   = 0;      // jw. w Y [ZMIERZ]
stack_t    = 4.2;    // grubość od przodu płytki do lica dotyku (5,80 - 1,60) [ZMIERZ]
smd_back   = 3.0;    // elementy SMD z tyłu płytki (max wg rysunku)

/* ---------- okno ekranu ---------- */
win_w      = 77.0;   // pole widoczne dotyku 77,84 x 50,56; nieco mniej, żeby schować ramkę
win_h      = 50.0;
win_dx     = 2.0;    // zmierzone 13.12: L 10, P 14 (od frontu) -> (P - L) / 2; + = w lewo patrząc od frontu
win_dy     = 0;      // zmierzone 13.12: G 3,5, D 3,5
win_chamf  = 1.2;    // fazka okna od frontu
win_sym    = true;   // ramka równej szerokości z obu stron okna (obudowa szersza o 2 x |win_dx|), 13.12

/* ---------- radar LD2410B ---------- */
radar_ext  = 10.0;   // poszerzenie wnętrza w dół (pas radaru)
top_ext    = 10.0;   // pas nad ekranem na górne słupki pokrywy (19.12: słupki za płytką ekranu były za cienkie i pękały)
radar_l    = 35.0;   // 35 x 7 mm wg instrukcji
radar_w    = 7.0;
radar_t    = 1.2;    // grubość płytki radaru [ZMIERZ]
radar_gap  = 12.4;   // antena -> wewnętrzna powierzchnia frontu; instrukcja zaleca 1 lub 1,5 długości
                     // fali (12,4 / 18,6 mm, +-1,2). 0 = radar przyklejony płasko do frontu.
radar_dx   = 0;      // położenie radaru w X

/* ---------- obudowa ---------- */
wall       = 2.2;
front_t    = 2.0;    // grubość frontu (przez nią "patrzy" radar)
clear      = 0.6;    // luz wokół płytki ekranu
glass_gap  = 0.2;    // luz między licem dotyku a frontem
conn_space = 12;     // kątowe goldpiny do środka płytki + Dupont płasko (wystarcza ok. 8, 13.12); niżej koliduje z kołyską radaru
                     // (proste goldpiny z Dupont: ok. 25)
corner_r   = 3;
lid_t      = 3.0;
lid_lip    = 3.0;    // wysokość kołnierza pokrywy
fit        = 0.3;    // luz pasowania pokrywy

screw_pilot = 2.6;   // otwór pod wkręt M3 wkręcany w tworzywo (wkładki: 4,0)
standoff_d  = 5.0;   // (nieużywane od 19.12, dystanse to bloki przy ściankach)
standoff_pilot = 2.6;
lid_pilot   = 2.6;   // otwory pod ST2,9 w słupkach pokrywy
boss_d      = 7.0;
standoff_floor = 1.2;  // pełny materiał frontu pod otworem dystansu (ST2,9x6,5 przez płytkę 1,6 mm sięga z = 1,5)

cable_exit  = "pokrywa";  // "pokrywa" | "dol" | "bok"
cable_w     = 16;
cable_h     = 7;
cable_x     = 0;     // przesunięcie przepustu od środka obudowy (0 = środek; kątowe goldpiny, 13.12)
cable_y     = -5.0;  // = środek obudowy w Y (in_cy)

wall_mount  = true;  // otwory "na dziurkę od klucza" w pokrywie
key_dx      = 70;    // rozstaw otworów do powieszenia
key_y       = 14;

$fn = 48;

/* ---------- wymiary pochodne ---------- */
in_w   = pcb_w + 2*clear + (win_sym ? 2*abs(win_dx) : 0);
in_cx  = win_sym ? win_dx : 0;   // środek obudowy w X = środek okna
in_top = pcb_h/2 + clear + top_ext;
in_bot = -pcb_h/2 - clear - radar_ext;
in_h   = in_top - in_bot;
in_cy  = (in_top + in_bot)/2;
out_w  = in_w + 2*wall;
out_h  = in_h + 2*wall;
pcb_front_z = front_t + glass_gap + stack_t;      // przód płytki ekranu
pcb_back_z  = pcb_front_z + pcb_t;
body_h      = pcb_back_z + conn_space;            // wysokość korpusu (bez pokrywy)
radar_cy    = (-pcb_h/2 - clear + in_bot)/2;      // środek pasa radaru
top_boss_z  = pcb_back_z + smd_back + boss_d;

module rrect(w, h, r) { offset(r) offset(-r) square([w, h], center = true); }

// słupki pokrywy: dolne w pasie radaru (od frontu), górne podwieszone ze skosem 45 st.
bot_boss = [[in_cx + in_w/2 - boss_d/2, radar_cy], [in_cx - in_w/2 + boss_d/2, radar_cy]];
top_boss = [[in_cx + 25, pcb_h/2 + clear + top_ext/2], [in_cx - 25, pcb_h/2 + clear + top_ext/2]];

module bosses() {
  // 19.12: słupki Ø7 pękały przy ST2,9. Teraz słupki Ø8 zlane z narożnikiem (dolne) albo pełne bloki
  // zlane z górną ścianką (górne), otwór 2,4 mm.
  for (p = bot_boss) difference() {
    hull() {
      translate([p[0], p[1], 0]) cylinder(d = boss_d + 1, h = body_h);
      translate([p[0] + (p[0] > in_cx ? 0 : -boss_d/2 - 1), in_bot, 0]) cube([boss_d/2 + 1, 0.5, body_h]);
      translate([p[0] > in_cx ? in_cx + in_w/2 - 0.5 : in_cx - in_w/2, p[1] - boss_d/2, 0]) cube([0.5, boss_d, body_h]);
    }
    translate([p[0], p[1], front_t + 1]) cylinder(d = lid_pilot, h = body_h);
  }
  for (p = top_boss) difference() {
    hull() {
      translate([p[0], p[1], 0]) cylinder(d = boss_d + 1, h = body_h);
      translate([p[0] - boss_d/2, in_top - 0.5, 0]) cube([boss_d, 0.5, body_h]);
    }
    translate([p[0], p[1], front_t + 1]) cylinder(d = lid_pilot, h = body_h);
  }
}

module standoffs() {
  // 19.12: okrągłe dystanse Ø5 (ścianka 1,2 mm) pękały przy ST2,9. Teraz blok od krawędzi szkła do ścianki
  // obudowy (zlewa się ze ścianką), 8 mm wysoki w Y: wokół otworu min. 2,6 mm materiału od strony szkła.
  for (sx = [-1, 1], sy = [-1, 1]) difference() {
    translate([sx > 0 ? glass_w/2 + 0.4 : -80, sy*hole_dy/2 - 4, 0])
      cube([sx > 0 ? 80 : 80 - glass_w/2 - 0.4, 8, pcb_front_z]);
    translate([sx*hole_dx/2, sy*hole_dy/2, standoff_floor]) cylinder(d = standoff_pilot, h = pcb_front_z);   // ST2,9x6,5
  }
}

module radar_cradle() {
  cw = radar_l + 0.4; ch = radar_w + 0.4; cwall = 1.2;
  ht = front_t + radar_gap + radar_t + 1.0;
  translate([radar_dx, radar_cy, 0]) {
    difference() {
      translate([0, 0, ht/2]) cube([cw + 2*cwall, ch + 2*cwall, ht], center = true);
      translate([0, 0, ht/2 + 1]) cube([cw, ch, ht + 4], center = true);
    }
    // narożne podpórki: płytka radaru leży na nich antenami do frontu
    if (radar_gap > 0)
      for (sx = [-1, 1], sy = [-1, 1])
        translate([sx*(cw/2 - 1.5), sy*(ch/2 - 0.6), (front_t + radar_gap)/2])
          cube([3, 1.2, front_t + radar_gap], center = true);
  }
}

module window_cut() {
  translate([win_dx, win_dy, 0]) {
    translate([0, 0, -1]) linear_extrude(front_t + 2) square([win_w, win_h], center = true);
    // fazka od frontu
    hull() {
      translate([0, 0, -0.01]) linear_extrude(0.01) square([win_w + 2*win_chamf, win_h + 2*win_chamf], center = true);
      translate([0, 0, win_chamf]) linear_extrude(0.01) square([win_w, win_h], center = true);
    }
  }
}

module cable_cut_wall() {
  if (cable_exit == "dol")
    translate([radar_dx + radar_l/2 + 12, in_bot - wall/2, body_h - cable_h/2])
      cube([cable_w, wall + 2, cable_h + 0.02], center = true);
  if (cable_exit == "bok")
    translate([in_cx - in_w/2 - wall/2, 0, body_h - cable_h/2])
      cube([wall + 2, cable_w, cable_h + 0.02], center = true);
}

module korpus() {
  difference() {
    translate([in_cx, in_cy, 0]) linear_extrude(body_h) rrect(out_w, out_h, corner_r);
    translate([in_cx, in_cy, front_t]) linear_extrude(body_h) rrect(in_w, in_h, max(0.5, corner_r - wall));
    window_cut();
    cable_cut_wall();
  }
  intersection() {
    translate([in_cx, in_cy, 0]) linear_extrude(body_h) rrect(in_w + 0.01, in_h + 0.01, max(0.5, corner_r - wall));
    union() { standoffs(); bosses(); radar_cradle(); }
  }
}

module keyhole() {
  // łeb wkręta do 7,5 mm, trzpień do 4 mm; wieszamy przesuwając obudowę w dół
  translate([0, 0, -1]) linear_extrude(lid_t + 2) {
    circle(d = 8);
    hull() { circle(d = 4.2); translate([0, 7]) circle(d = 4.2); }
  }
}

module pokrywa() {
  // modelowana tak, jak leży na stole: zewnętrzna strona na dole
  difference() {
    union() {
      translate([-in_cx, in_cy, 0]) linear_extrude(lid_t) rrect(out_w, out_h, corner_r);
      // kołnierz centrujący
      translate([-in_cx, in_cy, lid_t]) linear_extrude(lid_lip) difference() {
        rrect(in_w - 2*fit, in_h - 2*fit, max(0.5, corner_r - wall));
        rrect(in_w - 2*fit - 2.4, in_h - 2*fit - 2.4, max(0.5, corner_r - wall - 1.2));
      }
    }
    // otwory na wkręty M3 z łbem stożkowym (pokrywa: lustro w X, bo leży odwrócona)
    for (p = concat(bot_boss, top_boss)) translate([-p[0], p[1], 0]) {
      translate([0, 0, -1]) cylinder(d = 3.4, h = lid_t + lid_lip + 2);
      translate([0, 0, -0.01]) cylinder(d1 = 6.4, d2 = 3.2, h = 1.7);
    }
    // kołnierz nie może kolidować ze słupkami ani skosami górnych słupków: wycięcie od słupka do ścianki
    for (p = bot_boss) translate([-p[0], p[1], lid_t]) hull() {
      cylinder(d = boss_d + 1 + 2*fit, h = lid_lip + 1);
      translate([-sign(p[0] - in_cx)*10, 0, 0]) cylinder(d = boss_d + 1 + 2*fit, h = lid_lip + 1);
      translate([0, -10, 0]) cylinder(d = boss_d + 1 + 2*fit, h = lid_lip + 1);
    }
    for (p = top_boss) translate([-p[0], p[1], lid_t]) hull() {
      cylinder(d = boss_d + 1 + 2*fit, h = lid_lip + 1);
      translate([0, 10, 0]) cylinder(d = boss_d + 1 + 2*fit, h = lid_lip + 1);
    }
    if (cable_exit == "pokrywa")
      translate([-(in_cx + cable_x), cable_y, -1]) linear_extrude(lid_t + lid_lip + 2) rrect(cable_w, cable_h, 2);
    if (wall_mount) for (sx = [-1, 1]) translate([-in_cx + sx*key_dx/2, key_y, 0]) keyhole();
  }
  // wycięcia w kołnierzu przy słupkach dolnych (w narożach pasa radaru)
}

module test_ramka() {
  // szybki wydruk próbny: front z oknem, dystanse ekranu i podstawa kołyski radaru
  intersection() { korpus(); translate([-200, -200, 0]) cube([400, 400, pcb_front_z + 1.5]); }
}

module ekran_atrapa() {
  color("darkgreen") translate([-pcb_w/2, -pcb_h/2, pcb_front_z]) cube([pcb_w, pcb_h, pcb_t]);
  color("black") translate([glass_dx - glass_w/2, glass_dy - glass_h/2, front_t + glass_gap]) cube([glass_w, glass_h, stack_t]);
  color("steelblue") translate([radar_dx - radar_l/2, radar_cy - radar_w/2, front_t + radar_gap]) cube([radar_l, radar_w, radar_t]);
}

if (part == "korpus") korpus();
else if (part == "pokrywa") pokrywa();
else if (part == "test") test_ramka();
else if (part == "kolizja_ekran") intersection() { korpus(); ekran_atrapa(); }
else if (part == "kolizja_pokrywa") intersection() { korpus(); translate([0, 0, body_h + lid_t]) mirror([0, 0, 1]) mirror([1, 0, 0]) pokrywa(); }
else if (part == "przekroj") intersection() {   // podgląd: przekrój przez górny słupek i radar
  union() { korpus(); ekran_atrapa(); translate([0, 0, body_h + lid_t]) mirror([0, 0, 1]) mirror([1, 0, 0]) pokrywa(); }
  translate([przekroj_x, -100, -1]) cube([1, 200, 200]);
}
else {
  korpus();
  ekran_atrapa();
  % translate([0, 0, body_h + lid_t]) mirror([0, 0, 1]) mirror([1, 0, 0]) pokrywa();
}

echo(str("Wymiary zewnętrzne: ", out_w, " x ", out_h, " x ", body_h + lid_t, " mm"));
