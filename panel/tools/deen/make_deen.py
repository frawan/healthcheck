"""Pack the rendered cards (data/cards/*.jpg) into status_panel/deen.h (ignored by git)."""
import glob, os
HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.environ.get('DEEN_DATA', os.path.join(HERE, 'data'))
OUT = os.path.join(HERE, '..', '..', 'status_panel', 'deen.h')

def arr(name, b):
    rows = [','.join(f'0x{x:02x}' for x in b[i:i+24]) for i in range(0, len(b), 24)]
    return f'static const uint8_t {name}[] = {{\n  ' + ',\n  '.join(rows) + '\n};\n'

lines = ['// Made by panel/tools/deen/make_deen.py - do not edit. Ignored by git.',
         '// Ayah of the day + Hadith for kids cards (480x320 JPG), one of each per day.',
         '#pragma once', '#include <stdint.h>', 'struct DeenCard { const uint8_t* data; uint32_t len; };', '']
total = 0
for kind, NAME in (('ayah', 'AYAH'), ('hadith', 'HADITH')):
    files = sorted(glob.glob(os.path.join(DATA, 'cards', f'{kind}_*.jpg')))
    for i, f in enumerate(files):
        b = open(f, 'rb').read(); total += len(b)
        lines.append(arr(f'{kind}_{i}', b))
    lines.append(f'#define DEEN_{NAME}_N {len(files)}')
    lines.append(f'static const DeenCard DEEN_{NAME}[] = {{ ' + ', '.join(f'{{{kind}_{i}, sizeof({kind}_{i})}}' for i in range(len(files))) + ' };\n')
open(OUT, 'w').write('\n'.join(lines))
print(f'wrote {os.path.normpath(OUT)}: {total/1024:.0f} KB of cards')
print('With photos.h too, keep the total under about 1.8 MB (Huge APP partition).')
