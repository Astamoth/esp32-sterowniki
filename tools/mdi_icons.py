#!/usr/bin/env python3
"""Generator bitmap ikon dla ekranu CO (ticket #49).

Zamienia ikony Material Design Icons (SVG) na maski alfa 8-bit i zapisuje je w firmware/esp32_co_controller/CoIcons.h.
Uzycie:  python3 tools/mdi_icons.py [katalog_z_svg_mdi]
Domyslnie szuka zestawu MDI w pakiecie mkdocs-material (pip install mkdocs-material). Wymaga Pillow oraz rsvg-convert
albo modulu cairosvg (pip install cairosvg). SIZE musi pasowac do ukladu w CoDisplay.h (od 1.3R: 28 px, ticket #49).
Licencja ikon: Pictogrammers Free License (https://pictogrammers.com/docs/general/license/), uzywane tez w Home Assistant.
"""
import glob, io, shutil, subprocess, sys, os
from PIL import Image

SIZE = 28
ICONS = [('power', 'ctrl'), ('wifi', 'wifi'), ('lan-connect', 'mqtt'), ('pump', 'pump')]   # (plik MDI, nazwa w kodzie)

def find_dir():
    if len(sys.argv) > 1:
        return sys.argv[1]
    for p in glob.glob('/usr/**/material/templates/.icons/material', recursive=True):
        return p
    sys.exit('Nie znaleziono ikon MDI; podaj katalog z plikami .svg jako argument.')

def render(svg):
    if shutil.which('rsvg-convert'):
        return subprocess.check_output(['rsvg-convert', '-w', str(SIZE), '-h', str(SIZE), svg])
    import cairosvg
    return cairosvg.svg2png(url=svg, output_width=SIZE, output_height=SIZE)

def main():
    d = find_dir()
    out = ['// WYGENEROWANE przez tools/mdi_icons.py. Nie edytuj recznie.',
           '// Ikony: Material Design Icons (Pictogrammers Free License), maski alfa 8-bit, %dx%d px.' % (SIZE, SIZE),
           '#pragma once', '#include <stdint.h>', '#include <pgmspace.h>', '',
           'constexpr int kIconPx = %d;' % SIZE, '']
    for mdi, name in ICONS:
        svg = os.path.join(d, mdi + '.svg')
        png = render(svg)
        a = Image.open(io.BytesIO(png)).convert('RGBA').split()[3]
        data = list(a.tobytes())
        out.append('// mdi:%s' % mdi)
        out.append('static const uint8_t kIcon_%s[kIconPx * kIconPx] PROGMEM = {' % name)
        for i in range(0, len(data), SIZE):
            out.append('  ' + ', '.join('%3d' % v for v in data[i:i + SIZE]) + ',')
        out.append('};')
        out.append('')
    path = os.path.join(os.path.dirname(__file__), '..', 'firmware', 'esp32_co_controller', 'CoIcons.h')
    open(path, 'w', encoding='utf8').write('\n'.join(out))
    print('Zapisano', os.path.normpath(path))

main()
