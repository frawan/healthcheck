import sqlite3, re
import os
DATA = os.environ.get('DEEN_DATA', os.path.join(os.path.dirname(os.path.abspath(__file__)), 'data'))
DB = os.path.join(DATA, 'node_modules/hadith/data/hadith.db')
c = sqlite3.connect(DB)
def ar_row(urn):
    return c.execute("select * from hadith_content where c0=?", (urn,)).fetchone()
def find(phrase, ref_prefix=None, limit=6):
    rows = c.execute("select * from hadith_en_content where c4 like ? or c5 like ?", (f'%{phrase}%', f'%{phrase}%')).fetchall()
    out = []
    for x in rows:
        ref = (x[9] or '').split('\n')[0]
        if ref_prefix and not ref.startswith(ref_prefix): continue
        out.append(dict(id=x[0], ar_urn=x[1], ref=ref, en_pre=x[4], en=x[5], grade=x[8], ar=ar_row(x[1])))
    return out[:limit]
