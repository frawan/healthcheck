"""Check every text against the datasets and write deen_content.json."""
import json, os, re, sys, unicodedata
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from content import AYAHS, HADITH
from hdb import c, ar_row, DATA
Q = DATA + '/node_modules/quran-json/dist/'
qur = json.load(open(Q+'quran_ur.json')); qen = json.load(open(Q+'quran_en.json'))
norm = lambda s: unicodedata.normalize('NFC', re.sub(r'\s+', ' ', re.sub('[\u200e\u200f]', '', s)).strip())
out = dict(ayahs=[], hadith=[]); bad = 0
for title, refs in AYAHS:
    vs = []
    for s, a in refs:
        v = qur[s-1]['verses'][a-1]; e = qen[s-1]['verses'][a-1]
        vs.append(dict(s=s, a=a, ar=v['text'], ur=v['translation'], en=e['translation']))
    nm = qur[refs[0][0]-1]['transliteration']
    r = f"{nm} {refs[0][0]}:{refs[0][1]}" + (f"-{refs[-1][1]}" if len(refs) > 1 else "")
    out['ayahs'].append(dict(title=title, ref=r, verses=vs))
for h in HADITH:
    x = c.execute("select * from hadith_en_content where c8 like ? or c8 = ?", (h['ref']+'\n%', h['ref'])).fetchone()
    a = ar_row(x[1]); ar_src = norm(a[8]); en_src = norm(x[5])
    for seg in h.get('ar_check', [h['ar']]):
        if norm(seg) not in ar_src: print('AR MISMATCH', h['ref'], seg); bad += 1
    for seg in h.get('en_check', [h['en']]):
        if norm(seg) not in en_src: print('EN MISMATCH', h['ref'], seg); bad += 1
    out['hadith'].append(dict(ref=h['ref'].replace(',', ''), topic=h['topic'], part=h.get('part', False),
        grade=x[8].strip(), ar=norm(h['ar']), en=h['en'], ur=h['ur'], ar_full=ar_src, en_full=en_src))
json.dump(out, open(os.path.join(DATA, 'deen_content.json'), 'w'), ensure_ascii=False, indent=1)
print(len(out['ayahs']), 'ayah cards,', len(out['hadith']), 'hadith,', bad, 'mismatches')
