# Ayah of the day and Hadith for kids

The panel shows one Ayah card and one Hadith card per day (picked by date), in the normal 10-second rotation.
The board can't shape Arabic or Urdu text, so each card is drawn here as a 480 x 320 picture. run.bat copies
the approved cards from `panel/content/ayah` and `panel/content/hadith` to the board over USB (panel README, Step 4).

**Every card must be approved (by Farrukh or the Alim) before it goes on the board.**

## Sources

- Quran: `quran-json` 3.1.2 (Uthmani text from The Noble Qur'an Encyclopedia; Urdu: Abul A'la Maududi; English: Saheeh International, via tanzil.net).
- Hadith: `hadith` 1.3.0 (Arabic text, English translation, grade and reference).
- Urdu for the hadith is a simple meaning written for children (not a published translation) and needs checking.
- Fonts: KFGQPC Uthmanic Script HAFS (Quran), Amiri (hadith Arabic), Noto Nastaliq Urdu, Nunito. Not stored in git.

## Steps (Linux or WSL: Pillow needs libraqm for Arabic/Urdu shaping)

1. `./get_data.sh` - datasets and fonts into `data/`.
2. Edit the list in `content.py` if needed.
3. `python3 build_content.py` - checks every Arabic and English text word-for-word against the datasets.
   It must end with `0 mismatches`.
4. `python3 render.py` - draws the cards into `data/cards/`.
5. Check the cards in `data/cards/`. **Only after they are approved:** `python3 make_deen.py` copies them into
   `panel/content/ayah` and `panel/content/hadith`. run.bat sends them to the board.
