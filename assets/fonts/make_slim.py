# Makes Inter-slim.ttf, the font the program carries, from Inter[opsz,wght].ttf. Every character stays, and draws to
# the same pixels at what render.cpp asks for: weights 400 to 600, optical sizes 14 to 28, Windows' default features.
# To run after a change of the source font (needs fontTools; the same input gives the same bytes):
#     python -I assets/fonts/make_slim.py
# A weight under 400 is not in the slim font. SIL OFL 1.1 (Inter-OFL.txt), with no reserved name.
import io
from pathlib import Path

from fontTools import subset
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer

HERE = Path(__file__).parent
SOURCE = HERE / 'Inter[opsz,wght].ttf'
TARGET = HERE / 'Inter-slim.ttf'
# What DirectWrite turns on by itself. Stylistic sets and figure styles it turns on only when asked, and nobody asks.
FEATURES = ['calt', 'ccmp', 'clig', 'kern', 'liga', 'locl', 'mark', 'mkmk', 'rclt', 'rlig', 'rvrn', 'dist']


def load():
    return TTFont(SOURCE, recalcTimestamp=False)


# 1. The thin end of the weight axis goes. The instancer rewrites the tables that hang on the axis; the outline deltas
#    that remain are put back as the source has them, as its own rounding of them moves pixels.
source = load()
source.ensureDecompiled()
deltas = {glyph: [t for t in tuples if t.axes.get('wght', (0, 0, 0))[1] >= 0]
          for glyph, tuples in source['gvar'].variations.items()}
font = instancer.instantiateVariableFont(load(), {'wght': (400, 900)},   # narrower at the top moves pixels too
                                         overlap=instancer.OverlapMode.KEEP_AND_DONT_SET_FLAGS)
font['gvar'].variations = deltas
saved = io.BytesIO()
font.save(saved)
saved.seek(0)
font = TTFont(saved, recalcTimestamp=False)

# 2. Glyph names and the features nobody asks for.
options = subset.Options(recalc_timestamp=False, notdef_outline=True, recommended_glyphs=True, hinting=True,
                         layout_scripts=['*'], layout_features=FEATURES, glyph_names=False, legacy_cmap=False,
                         symbol_cmap=False, drop_tables=['DSIG'])
subsetter = subset.Subsetter(options)
subsetter.populate(unicodes=sorted(load().getBestCmap()))
subsetter.subset(font)
font.save(TARGET)

assert set(TTFont(TARGET).getBestCmap()) == set(load().getBestCmap()), 'a character was lost'
print(f'{TARGET.name}: {SOURCE.stat().st_size:,} to {TARGET.stat().st_size:,} bytes')
