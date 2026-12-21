"""Copy the approved cards (data/cards/ayah_*.jpg, hadith_*.jpg) into panel/content/ayah and
panel/content/hadith. run.bat then sends them to the board over USB.

Run this only after the cards in data/cards have been checked and approved.
Cards this script put there before (ayah_*.jpg / hadith_*.jpg) are replaced; other files are left alone.
"""
import glob, os, shutil
HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.environ.get('DEEN_DATA', os.path.join(HERE, 'data'))
CONTENT = os.path.join(HERE, '..', '..', 'content')

for kind in ('ayah', 'hadith'):
    out = os.path.join(CONTENT, kind)
    os.makedirs(out, exist_ok=True)
    for old in glob.glob(os.path.join(out, f'{kind}_*.jpg')):
        os.remove(old)
    files = sorted(glob.glob(os.path.join(DATA, 'cards', f'{kind}_*.jpg')))
    for f in files:
        shutil.copy2(f, out)
    print(f'{kind}: {len(files)} cards -> {os.path.normpath(out)}')
