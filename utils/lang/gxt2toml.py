#!/usr/bin/env python3
"""Convert Vice City ``.gxt`` text tables into the project's ``gamefiles/lang/<code>.toml``.

The tool runs outside the game: it reads a GXT (and, for Japanese, the glyph
atlas) and writes TOML.  No engine code, no build step.

    python utils/lang/gxt2toml.py --lang en-us --gxt-dir /path/to/gta-vc/text
    python utils/lang/gxt2toml.py --lang ja-jp --gxt TEXT/Japanese.gxt \
        --atlas MODELS/FONTS.TXD
    python utils/lang/gxt2toml.py --all --gxt-dir /path/to/gta-vc

README.md next to this file documents the format, the per-language sources and
what the Japanese derivation assumes.
"""

import argparse
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
SOURCES = os.path.join(HERE, 'sources')
# The tables are game data, not source: they are installed next to the other
# gamefiles and live there in the repository too.
LANG_DIR = os.path.join(REPO, 'gamefiles', 'lang')

# ---------------------------------------------------------------------------
# The GXT container.
#
# A retail table is a run of chunks: a four byte magic, a little endian int32
# size and that many bytes of payload.  src/text/Text.cpp reads TABL, TKEY and
# TDAT for the table itself:
#
#   TABL  n * 12 bytes:  char szMissionName[8]; uint32 offset   (a mission table)
#   TKEY  n * 12 bytes:  uint32 valueOffset;    char key[8]
#   TDAT  the wide characters the keys point at
#
# The key entry is offset first, key second.  src/text/Text.h declares
# CKeyEntry as `uint32 valueOffset; char key[8];` and CKeyArray::Load reads the
# chunk straight into that array, so the first four bytes on disk are the offset
# into TDAT and the next eight are the key.  (Without FIX_BUGS the first field
# is a `wchar *value` instead and CKeyArray::Update fills it in, which is why the
# bytes can be read as an offset in either build.)
#
# The main table has no name in front of its TKEY.  Every other table is named
# by the eight bytes right before its TKEY and found through TABL; its offset
# points at that name.
# ---------------------------------------------------------------------------

CHUNK = struct.Struct('<4si')


class GxtError(Exception):
    pass


class Gxt(object):
    """The main key/value table of a .gxt, plus the mission tables."""

    def __init__(self, path):
        self.path = path
        with open(path, 'rb') as f:
            self.data = f.read()
        if len(self.data) < 16:
            raise GxtError('%s is too small to be a GXT' % path)
        self.keys = []
        self.mission = []       # [(table name, key, codes), ...]
        self._parse()

    def _chunk(self, offset):
        if offset + CHUNK.size > len(self.data):
            raise GxtError('%s: chunk header past the end at 0x%x' % (self.path, offset))
        magic, size = CHUNK.unpack_from(self.data, offset)
        magic = magic.decode('latin-1')
        if size < 0 or offset + CHUNK.size + size > len(self.data):
            raise GxtError('%s: %s chunk at 0x%x claims %d bytes, past the end'
                           % (self.path, magic, offset, size))
        return magic, size, offset + CHUNK.size

    def _keys_and_data(self, offset):
        magic, size, body = self._chunk(offset)
        if magic != 'TKEY':
            raise GxtError('%s: expected a TKEY chunk at 0x%x, found %r'
                           % (self.path, offset, magic))
        entries = []
        for i in range(size // 12):
            value_offset, raw = struct.unpack_from('<I8s', self.data, body + i * 12)
            entries.append((raw.split(b'\x00', 1)[0].decode('latin-1'), value_offset))
        magic, size, body = self._chunk(body + (size // 12) * 12)
        if magic != 'TDAT':
            raise GxtError('%s: expected a TDAT chunk, found %r' % (self.path, magic))
        return entries, self.data[body:body + size]

    @staticmethod
    def _decode(entries, data):
        out = []
        for key, offset in entries:
            codes = []
            pos = offset
            while pos + 2 <= len(data):
                (code,) = struct.unpack_from('<H', data, pos)
                pos += 2
                if code == 0:
                    break
                codes.append(code)
            out.append((key, codes))
        return out

    def _parse(self):
        offset = 0
        mission_offsets = []
        have_data = False
        while offset + CHUNK.size <= len(self.data) and not have_data:
            magic, size, body = self._chunk(offset)
            if magic == 'TABL':
                for i in range(size // 12):
                    name, off = struct.unpack_from('<8sI', self.data, body + i * 12)
                    mission_offsets.append((name.split(b'\x00', 1)[0].decode('latin-1'), off))
            elif magic == 'TKEY' and not self.keys:
                entries, data = self._keys_and_data(offset)
                self.keys = self._decode(entries, data)
                have_data = True
                break
            offset = body + size
        if not self.keys:
            raise GxtError('%s: no TKEY/TDAT pair found' % self.path)

        for name, off in mission_offsets:
            if off <= 8 or off >= len(self.data):
                continue        # "MAIN" points at the main TKEY, not at a name
            try:
                magic, size, body = self._chunk(off)
                if magic != 'TKEY':
                    continue
                entries, data = self._keys_and_data(off)
            except GxtError:
                continue
            for key, codes in self._decode(entries, data):
                self.mission.append((name, key, codes))


# ---------------------------------------------------------------------------
# Code -> text, one mapping per kind of table.
# ---------------------------------------------------------------------------

# The EFIGS font2 atlas (MODELS/FONTS.TXD) keeps its accented glyphs in one
# block that starts at cell 96, i.e. code 128: CFont::PrintChar picks the glyph
# with `xoff = c % 16, yoff = c / 16`, so the block was read off the texture at
# cells 96..143.  The German table replaces four of those cells.
LATIN = {}
for _i, _ch in enumerate(u'\u00c0\u00c1\u00c2\u00c3\u00c6\u00c7\u00c8\u00c9\u00ca\u00cb'
                          u'\u00cc\u00cd\u00ce\u00cf\u00d2\u00d3\u00d4\u00d5\u00d9\u00da'
                          u'\u00db\u00dc'):
    LATIN[128 + _i] = _ch               # 128..149  A-grave .. U-umlaut
LATIN[150] = u'\u00df'                  # sharp s
for _i, _ch in enumerate(u'\u00e0\u00e1\u00e2\u00e3\u00e6\u00e7\u00e8\u00e9\u00ea\u00eb'
                          u'\u00ec\u00ed\u00ee\u00ef\u00f2\u00f3\u00f4\u00f5\u00f9\u00fa'
                          u'\u00fb\u00fc'):
    LATIN[151 + _i] = _ch               # 151..172  a-grave .. u-umlaut
LATIN[173] = u'\u00f1'                  # n-tilde
LATIN[174] = u'\u00d1'                  # N-tilde
LATIN[175] = u'\u00bf'                  # inverted question mark
LATIN[176] = u'\u00a1'                  # inverted exclamation mark

# The German table is mostly ASCII with a handful of real umlauts; its font puts
# them in the cells the EFIGS atlas uses for Portuguese vowels.
GERMAN_EXTRA = {131: u'\u00c4', 145: u'\u00d6', 154: u'\u00e4', 168: u'\u00f6'}

# The Polish font (MODELS/FONTS.TXD of the Polish release) keeps the accent block
# in the same place but puts the nine Polish letters in each case run, in this
# order.  It was read off the table's own words: code 130 is the L-stroke of
# "G\u0141\u00d3WNE MENU" and 153 the l-stroke of "Ca\u0142kowity czas grania", 128 the S-acute of
# "JESTE\u015a", and the rest follow from words every key repeats.  The tenth cell
# of each run (132, 155) is not used by any string.
POLISH_EXTRA = {
    128: u'\u015a', 129: u'\u0179', 130: u'\u0141', 131: u'\u0104', 133: u'\u0106',
    134: u'\u0118', 135: u'\u0143', 136: u'\u00d3', 137: u'\u017b',
    151: u'\u015b', 152: u'\u017a', 153: u'\u0142', 154: u'\u0105', 156: u'\u0107',
    157: u'\u0119', 158: u'\u0144', 159: u'\u00f3', 160: u'\u017c',
}

# The Russian font (MODELS/FONTS_R.TXD) is a patched font2: the Latin cells hold
# the Cyrillic letters that look like them and the rest sit in cells 96..143
# (codes 128..175) in alphabet order, which the texture's Cyrillic block shows
# directly.  The table below was checked against the table's own text.
RUSSIAN_LOOKALIKE = {
    u'a': u'\u0430', u'c': u'\u0441', u'e': u'\u0435', u'k': u'\u043a',
    u'o': u'\u043e', u'p': u'\u0440', u'x': u'\u0445', u'y': u'\u0442',
    u'A': u'\u0410', u'B': u'\u0412', u'C': u'\u0421', u'E': u'\u0415',
    u'H': u'\u041d', u'K': u'\u041a', u'M': u'\u041c', u'O': u'\u041e',
    u'P': u'\u0420', u'T': u'\u0422', u'X': u'\u0425', u'Y': u'\u0423',
}
RUSSIAN = {}
for _i, _ch in enumerate(u'\u0411\u0412\u0413\u0414\u0416\u0417\u0418\u0419\u041b'
                          u'\u041c\u041d\u041f\u0423\u0424\u0426\u0427\u0428\u0429'
                          u'\u042b\u042c\u042d\u042e\u042f'):
    RUSSIAN[128 + _i] = _ch             # 128..150  B .. Ya, uppercase
for _i, _ch in enumerate(u'\u0431\u0432\u0433\u0434\u0436\u0437\u0438\u0439\u043b'
                          u'\u043c\u043d\u043f\u0443\u0444\u0446\u0447\u0448\u0449'):
    RUSSIAN[151 + _i] = _ch             # 151..168  b .. shch, lowercase
# the tail of the block, read off MODELS/FONTS_R.TXD: the glyphs at codes
# 169..175 are ы ь э ю Я я ъ, in that order
for _code, _ch in zip(range(169, 176),
                      u'\u044b\u044c\u044d\u044e\u042f\u044f\u044a'):
    RUSSIAN[_code] = _ch

# The Japanese table stores atlas cells, not characters: the wchar is the cell
# plus a space (CFont::JapaneseDrawsLatin subtracts the same space).  Cells
# 0..95 are ASCII, 96..1316 are the character run in sources/ja-jp.charset.txt.
JP_SPACE_CELL = 0x20
JP_FIRST_CELL = 96
JP_COLUMNS = 56
JP_ROWS = 28
JP_CELL_PX = 18


def charset_path():
    return os.path.join(SOURCES, 'ja-jp.charset.txt')


def decode_latin(codes, german=False, polish=False):
    """The Latin table, with the German or the Polish font's own accent block."""
    extra = POLISH_EXTRA if polish else GERMAN_EXTRA if german else {}
    out = []
    for code in codes:
        if code < 128:
            out.append(chr(code))
        elif code in extra:
            out.append(extra[code])
        elif code in LATIN:
            out.append(LATIN[code])
        else:
            out.append(u'\ufffd')
    return u''.join(out)


def _words(text):
    """Split into (letters, separator) runs so a Latin word can stay Latin."""
    parts = []
    word = []
    for ch in text:
        if ch.isalpha():
            word.append(ch)
        else:
            if word:
                parts.append(u''.join(word))
                word = []
            parts.append(ch)
    if word:
        parts.append(u''.join(word))
    return parts


RUSSIAN_TOKEN = None       # compiled lazily in decode_russian


def decode_russian(codes):
    global RUSSIAN_TOKEN
    raw = []
    for code in codes:
        if code < 128:
            raw.append(chr(code))
        elif code in RUSSIAN:
            raw.append(RUSSIAN[code])
        else:
            raw.append(u'\ufffd')
    text = u''.join(raw)
    if RUSSIAN_TOKEN is None:
        import re
        RUSSIAN_TOKEN = re.compile(u'~[^~]*~')

    # a ~format~ token has to stay exactly as it is: convert the runs between
    # the tokens and copy the tokens through
    out = []
    position = 0
    for match in RUSSIAN_TOKEN.finditer(text):
        out.append(_russian_words(text[position:match.start()]))
        out.append(match.group(0))
        position = match.end()
    out.append(_russian_words(text[position:]))
    return u''.join(out)


def _russian_words(text):
    out = []
    for piece in _words(text):
        if any(u'\u0400' <= ch <= u'\u04ff' for ch in piece) or \
                (piece and all(ch in RUSSIAN_LOOKALIKE for ch in piece)):
            # a Latin letter inside a Cyrillic string is a look-alike: the
            # Russian font has no Latin glyphs, so 'p' is р and 'y' is т.
            # A whole Latin word (a name, a key name) is left alone.
            out.append(u''.join(RUSSIAN_LOOKALIKE.get(ch, ch) for ch in piece))
        else:
            out.append(piece)
    return u''.join(out)


class Charset(object):
    """The atlas order, one character per line, read from sources/."""

    def __init__(self, path):
        self.path = path
        with open(path, 'r', encoding='utf-8') as f:
            lines = [line.rstrip('\n') for line in f]
        while lines and lines[-1] == '':
            lines.pop()
        if not lines:
            raise GxtError('%s is empty' % path)
        for i, ch in enumerate(lines):
            if len(ch) != 1:
                raise GxtError('%s line %d is not one character: %r'
                               % (path, i + 1, ch))
        self.chars = lines
        self.last_cell = JP_FIRST_CELL + len(lines) - 1
        self._index = {}
        for i, ch in enumerate(lines):
            if ch != u'?':
                self._index.setdefault(ch, JP_FIRST_CELL + i)

    def char_of(self, cell):
        if cell < JP_FIRST_CELL:
            return chr(cell + JP_SPACE_CELL)
        index = cell - JP_FIRST_CELL
        if 0 <= index < len(self.chars):
            ch = self.chars[index]
            return None if ch == u'?' else ch
        return None

    def cell_of(self, ch):
        if 0x20 <= ord(ch) < 0x80:
            return ord(ch) - JP_SPACE_CELL
        return self._index.get(ch)

    def decode(self, codes):
        out = []
        for code in codes:
            # the Japanese table marks a '~' token with the top bit, and
            # CData::Load takes that bit off before anything reads the string
            cell = (code & 0x7fff) - JP_SPACE_CELL
            ch = self.char_of(cell)
            out.append(ch if ch is not None else u'\ufffd')
        return u''.join(out)


def decode_utf16(codes):
    return u''.join(chr(code) for code in codes)


# ---------------------------------------------------------------------------
# Reading one texture of a TXD, only as far as the Japanese checks need it.
# ---------------------------------------------------------------------------

def read_txd_texture(path, wanted):
    """Return (width, height, cells) for texture `wanted`, or None.

    `cells` is the raw coverage byte of every pixel, or None when the pixel
    format is not one this reader knows (the Japanese atlas is an 8 bit
    palettised texture, which is all the check needs).
    """
    with open(path, 'rb') as f:
        data = f.read()
    offset = 0x1c
    while offset + CHUNK.size <= len(data):
        magic, size = CHUNK.unpack_from(data, offset)
        if magic != b'\x15\x00\x00\x00':
            break
        base = offset + 8 + 4 + 8
        name = data[base + 12:base + 44].split(b'\x00', 1)[0].decode('latin-1')
        raster_format, d3d_format, width, height, depth, mips, rtype, flags = \
            struct.unpack_from('<IIHHBBBB', data, base + 76)
        if name.lower() == wanted.lower():
            body = base + 92
            if depth == 8:
                body += 1024          # the palette in front of the pixels
            if depth not in (8,):
                return (width, height, None)
            size_field = struct.unpack_from('<I', data, body)[0]
            pixels = data[body + 4:body + 4 + size_field]
            if len(pixels) < width * height:
                return (width, height, None)
            return (width, height, pixels[:width * height])
        offset += 8 + size
    return None


# ---------------------------------------------------------------------------
# TOML
# ---------------------------------------------------------------------------

def toml_string(value):
    out = []
    for ch in value:
        if ch == u'\\':
            out.append(u'\\\\')
        elif ch == u'"':
            out.append(u'\\"')
        elif ch == u'\n':
            out.append(u'\\n')
        elif ch == u'\r':
            out.append(u'\\r')
        elif ch == u'\t':
            out.append(u'\\t')
        elif ord(ch) < 0x20 or ord(ch) == 0x7f:
            out.append(u'\\u%04X' % ord(ch))
        else:
            out.append(ch)
    return u'"' + u''.join(out) + u'"'


BARE_KEY = set('abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-')


def toml_key(key):
    if key and all(ch in BARE_KEY for ch in key):
        return key
    return toml_string(key)


def write_toml(path, meta, text, header, names=None, fork=None):
    lines = [u'# ' + line if line else u'#' for line in header.splitlines()]
    lines.append(u'')
    lines.append(u'[meta]')
    for key in ('code', 'name', 'font', 'font_weight', 'bitmap', 'texture', 'cells', 'columns',
                'rows', 'source', 'note'):
        if meta.get(key) is not None:
            value = meta[key]
            if key in ('columns', 'rows'):
                lines.append(u'%-9s = %d' % (key, value))
            else:
                lines.append(u'%-9s = %s' % (key, toml_string(value)))
    if names:
        lines.append(u'')
        lines.append(u'# What this language calls the others, for the menu of the')
        lines.append(u'# language that is selected. A code that is not here shows')
        lines.append(u'# the language\'s own name instead.')
        lines.append(u'[names]')
        for code in sorted(names):
            lines.append(u'%-9s = %s' % (toml_key(code), toml_string(names[code])))
    lines.append(u'')
    lines.append(u'[text]')
    for key in sorted(text):
        lines.append(u'%-14s = %s' % (toml_key(key), toml_string(text[key])))
    if fork:
        lines.append(u'')
        lines.append(u'# Strings this fork added: the retail table has no entry for')
        lines.append(u'# them, so they are written here. A language that does not')
        lines.append(u'# translate one reads the en-us value.')
        for key in sorted(fork[0]):
            lines.append(u'%-14s = %s' % (toml_key(key), toml_string(fork[0][key])))
    if fork:
        lines.append(u'')
        lines.append(u'# Keys the console release had and the PC table never did; the')
        lines.append(u'# engine still asks for them.')
        for key in sorted(fork[1]):
            lines.append(u'%-14s = %s' % (toml_key(key), toml_string(fork[1][key])))
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write(u'\n'.join(lines) + u'\n')
    return len(text)


# ---------------------------------------------------------------------------
# The languages and their sources
# ---------------------------------------------------------------------------

class Language(object):
    def __init__(self, code, name, font, mode, default, source,
                 bitmap=None, texture=None, cells=None, columns=None, rows=None,
                 cell=None, font_weight=None, note=None):
        self.code = code
        self.name = name
        self.font = font
        # The weight of the face the language is drawn with: None means the
        # regular cut, "bold" asks for the bold one where a face has it.
        self.font_weight = font_weight
        self.mode = mode
        self.default = default
        self.source = source
        # Where the wording comes from and what its licence is, for a table that
        # was not converted from the retail text folder.
        self.note = note
        # The bitmap font the language is drawn with, and the table that maps
        # its characters to that atlas. A language with no bitmap is drawn by
        # the text font alone.
        self.bitmap = bitmap
        self.texture = texture
        self.cells = cells
        self.columns = columns
        self.rows = rows
        self.cell = cell


LANGUAGES = [
    Language('en-us', u'English', 'standard', 'latin', 'AMERICAN.GXT', 'text/american.gxt'),
    Language('fr-fr', u'Fran\u00e7ais', 'standard', 'latin', 'FRENCH.GXT', 'text/french.gxt'),
    Language('de-de', u'Deutsch', 'standard', 'latin-de', 'GERMAN.GXT', 'text/german.gxt'),
    Language('it-it', u'Italiano', 'standard', 'latin', 'ITALIAN.GXT', 'text/italian.gxt'),
    Language('es-es', u'Espa\u00f1ol', 'standard', 'latin', 'SPANISH.GXT', 'text/spanish.gxt'),
    Language('ru-ru', u'\u0420\u0443\u0441\u0441\u043a\u0438\u0439', 'standard', 'russian',
             'RUSSIAN.GXT', 'text/russian.gxt',
             bitmap='models/fonts_r.txd', texture='font2',
             cells='lang/ru-ru.cells.toml', columns=16, rows=16, cell=32),
    Language('ja-jp', u'\u65e5\u672c\u8a9e', 'japanese', 'japanese', 'JAPANESE.GXT',
             'TEXT/Japanese.gxt, glyph cells named by sources/ja-jp.charset.txt',
             bitmap='models/fonts.txd', texture='fontJAP',
             cells='lang/ja-jp.cells.toml', columns=56, rows=28, cell=18,
             font_weight='bold'),
    Language('zh-cn', u'\u7b80\u4f53\u4e2d\u6587', 'chinese-simplified', 'utf16', 'zh-cn.gxt',
             'sources/zh-cn.gxt, MIT, from WMHHZ/VC.SA.Plugin',
             font_weight='bold'),
    # The two the PC release has no text folder entry for. Their wording is
    # somebody else's file, so it sits in sources/ and [meta] note says where it
    # came from; [meta] bitmap stays unset because neither has a font to draw it
    # with here, so the menu greys the bitmap option out.
    Language('pl-pl', u'Polski', 'standard', 'latin-pl', 'polish.gxt',
             'sources/polish.gxt, the Polish text of the retail PC release',
             note=u'official Polish localisation of the retail PC release '
                  u'(Cenega Poland), extracted from the publisher\'s patch; '
                  u'all rights stay with Rockstar Games and Cenega'),
    Language('pt-br', u'Portugu\u00eas (Brasil)', 'standard', 'latin', 'pt-br.gxt',
             'sources/pt-br.gxt, a Brazilian Portuguese community translation',
             note=u'community translation by Afr\u00e2nio Bezerra and the '
                  u'#GTAViceCity channel (v1.5); no licence of its own'),
]

# What a language calls the others, for the language page of the menu. A code a
# language has no word for shows that language's own name, which is why the
# four Latin ones that only translate into English need only that one table:
# each of them shows its own name in its own words.
NAMES = {
    'en-us': {
        u'en-us': u'English', u'en-gb': u'British English', u'fr-fr': u'French',
        u'de-de': u'German', u'it-it': u'Italian', u'es-es': u'Spanish',
        u'ru-ru': u'Russian', u'ja-jp': u'Japanese', u'zh-cn': u'Simplified Chinese',
        u'zh-tw': u'Traditional Chinese', u'zh-hk': u'Chinese (Hong Kong)',
        u'zh-sg': u'Chinese (Singapore)',
    },
    'ja-jp': {
        u'en-us': u'\u82f1\u8a9e', u'en-gb': u'\u82f1\u8a9e \u82f1\u56fd',
        u'fr-fr': u'\u30d5\u30e9\u30f3\u30b9\u8a9e',
        u'de-de': u'\u30c9\u30a4\u30c4\u8a9e',
        u'it-it': u'\u30a4\u30bf\u30ea\u30a2\u8a9e',
        u'es-es': u'\u30b9\u30da\u30a4\u30f3\u8a9e',
        u'ru-ru': u'\u30ed\u30b7\u30a2\u8a9e',
        u'ja-jp': u'\u65e5\u672c\u8a9e',
        # The Japanese atlas has no \u7c21 or \u7e41 or the full width brackets, so
        # the Chinese languages are named the way the Japanese menu can draw
        # them: the country or the kind of Chinese in katakana.
        u'zh-cn': u'\u4e2d\u56fd\u8a9e \u30b7\u30f3\u30d7\u30eb',
        u'zh-tw': u'\u4e2d\u56fd\u8a9e \u30bf\u30a4\u30ef\u30f3',
        u'zh-hk': u'\u4e2d\u56fd\u8a9e \u30db\u30f3\u30b3\u30f3',
        u'zh-sg': u'\u4e2d\u56fd\u8a9e \u30b7\u30f3\u30ac\u30dd\u30fc\u30eb',
    },
    'zh-cn': {
        u'en-us': u'\u82f1\u8bed', u'en-gb': u'\u82f1\u5f0f\u82f1\u8bed',
        u'fr-fr': u'\u6cd5\u8bed', u'de-de': u'\u5fb7\u8bed',
        u'it-it': u'\u610f\u5927\u5229\u8bed', u'es-es': u'\u897f\u73ed\u7259\u8bed',
        u'ru-ru': u'\u4fc4\u8bed', u'ja-jp': u'\u65e5\u8bed',
        u'zh-cn': u'\u7b80\u4f53\u4e2d\u6587', u'zh-tw': u'\u7e41\u4f53\u4e2d\u6587',
        u'zh-hk': u'\u4e2d\u6587\uff08\u9999\u6e2f\uff09',
        u'zh-sg': u'\u4e2d\u6587\uff08\u65b0\u52a0\u5761\uff09',
    },
    'zh-tw': {
        u'en-us': u'\u82f1\u8a9e', u'en-gb': u'\u82f1\u5f0f\u82f1\u8a9e',
        u'fr-fr': u'\u6cd5\u8a9e', u'de-de': u'\u5fb7\u8a9e',
        u'it-it': u'\u7fa9\u5927\u5229\u8a9e', u'es-es': u'\u897f\u73ed\u7259\u8a9e',
        u'ru-ru': u'\u4fc4\u8a9e', u'ja-jp': u'\u65e5\u8a9e',
        u'zh-cn': u'\u7c21\u9ad4\u4e2d\u6587', u'zh-tw': u'\u7e41\u9ad4\u4e2d\u6587',
        u'zh-hk': u'\u4e2d\u6587\uff08\u9999\u6e2f\uff09',
        u'zh-sg': u'\u4e2d\u6587\uff08\u65b0\u52a0\u5761\uff09',
    },
}
NAMES['zh-hk'] = NAMES['zh-tw']
NAMES['zh-sg'] = NAMES['zh-cn']
NAMES['en-gb'] = NAMES['en-us']

BY_CODE = dict((lang.code, lang) for lang in LANGUAGES)

# The strings of this fork. The retail table never had them: the menu entry of
# the mod loader, the LOD and interpolation rows, the list pages of the story and
# slot menus, and the words those pages put in front of a number. They are
# written into en-us and en-gb, which are the languages that define them; every
# other language falls back to en-us for a key it does not have, which is exactly
# what the loader does.
FORK_TEXT = [
    (u'FED_LOD', u'LOD'),
    (u'FED_LDM', u'LOD Mode'),
    (u'FED_LDG', u'Generated'),
    (u'FED_LDO', u'Original'),
    (u'FED_FCS', u'Far Clip Scale'),
    (u'FED_LDL', u'LOD Detail Distance'),
    (u'FED_LDF', u'LOD Far Distance'),
    (u'FED_LDC', u'LOD Coarse Distance'),
    (u'FED_IPB', u'Bone Interpolation'),
    (u'FED_IPC', u'Interpolation Cull'),
    (u'FET_MOD', u'Mods'),
    (u'FEO_MOD', u'Mods'),
    (u'MEN_MPF', u'Profile'),
    (u'MEN_MPG', u'Page'),
    (u'MEN_MPR', u'Reload Mods'),
    (u'FET_STO', u'New Game'),
    (u'FET_LST', u'Load Game'),
    (u'MEN_SST', u'Start Game'),
    (u'MEN_SPG', u'Page'),
    (u'MEN_PRV', u'Previous Page'),
    (u'MEN_NXT', u'Next Page'),
    (u'MEN_NON', u''),
    (u'MEN_SLT', u'Slot'),
    (u'MEN_NSS', u'(No Story Scripts)'),
    (u'MEN_CUR', u'(Current)'),
    (u'MEN_NFD', u'Not found'),
    (u'KF_3', u'Kill Frenzy passed'),
    # the text font: where its file comes from, and the renderer that draws it
    (u'FED_FSR', u'Font Source'),
    (u'FED_FNT', u'Font'),
    (u'FED_NBF', u'This language has no bitmap font.'),
    (u'FEM_BUN', u'Bundled'),
    (u'FEM_SYS', u'System'),
    (u'FEM_TTF', u'TrueType'),
    (u'FEM_BMP', u'Bitmap'),
]

# Keys the console release of the game had and the PC table never did. The
# engine still asks for them - the controller messages of the PS2 build, the
# message a failed video mode change shows - so they are written here with the
# wording the code's own comments give them.
CONSOLE_TEXT = [
    (u'NOCONT',
     u'Please reconnect an analog controller (DUALSHOCK) or analog controller '
     u'(DUALSHOCK 2) to controller port 1 to continue.'),
    (u'WRCONT',
     u'The controller connected to controller port 1 is unsupported. An analog '
     u'controller (DUALSHOCK) or (DUALSHOCK 2) is required.'),
    (u'WIN_RSZ', u'Failed to select the new screen resolution.'),
]

FORK_CODES = ('en-us', 'en-gb')

VARIANTS = ['zh-tw', 'zh-hk', 'zh-sg', 'en-gb']

VARIANT_INFO = {
    'zh-tw': (u'\u7e41\u9ad4\u4e2d\u6587', 'sources/zh-cn.gxt via OpenCC s2twp'),
    'zh-hk': (u'\u7e41\u9ad4\u4e2d\u6587\uff08\u9999\u6e2f\uff09',
              'sources/zh-cn.gxt via OpenCC s2hk'),
    'zh-sg': (u'\u7b80\u4f53\u4e2d\u6587\uff08\u65b0\u52a0\u5761\uff09',
              'sources/zh-cn.gxt with the Singapore wording table'),
    'en-gb': (u'British English', 'text/american.gxt with the British spelling table'),
}

VARIANT_NOTE = u'machine converted, needs review'

# The Japanese table must reproduce these values (they were read off the game's
# own text); the conversion stops when it does not.
JP_ANCHORS = {
    'FEL_FRE': u'\u30d5\u30e9\u30f3\u30b9\u8a9e',        # French
    'FEM_YES': u'\u306f\u3044',                            # Yes
    'FEM_NO': u'\u3044\u3044\u3048',                       # No
}
JP_ANCHOR_MM = [u'\u30e1\u30a4\u30f3\u30e1\u30cb\u30e5\u30fc',                      # メインメニュー
                u'\u30cb\u30e5\u30fc\u30b3\u30fc\u30b9\u30ef\u30fc\u30c9']          # ニューコースワード

# British spellings, applied as whole words.  Kept as pairs so nothing can be
# rewritten by accident; the case of the source word is mirrored.
BRITISH = [
    ('color', 'colour'), ('colors', 'colours'), ('colored', 'coloured'),
    ('armor', 'armour'), ('armored', 'armoured'), ('armory', 'armoury'),
    ('favor', 'favour'), ('favorite', 'favourite'), ('honor', 'honour'),
    ('humor', 'humour'), ('labor', 'labour'), ('neighbor', 'neighbour'),
    ('neighbors', 'neighbours'), ('behavior', 'behaviour'), ('flavor', 'flavour'),
    ('rumor', 'rumour'), ('savior', 'saviour'), ('vapor', 'vapour'),
    ('vigor', 'vigour'), ('harbor', 'harbour'), ('odor', 'odour'),
    ('parlor', 'parlour'), ('tumor', 'tumour'), ('valor', 'valour'),
    ('endeavor', 'endeavour'), ('glamor', 'glamour'),
    ('center', 'centre'), ('centers', 'centres'), ('centered', 'centred'),
    ('meter', 'metre'), ('meters', 'metres'), ('liter', 'litre'),
    ('liters', 'litres'), ('theater', 'theatre'), ('fiber', 'fibre'),
    ('somber', 'sombre'), ('specter', 'spectre'),
    ('defense', 'defence'), ('offense', 'offence'), ('license', 'licence'),
    ('pretense', 'pretence'),
    ('analyze', 'analyse'), ('paralyze', 'paralyse'), ('catalyze', 'catalyse'),
    ('criticize', 'criticise'), ('realize', 'realise'), ('organize', 'organise'),
    ('recognize', 'recognise'), ('apologize', 'apologise'),
    ('memorize', 'memorise'), ('specialize', 'specialise'),
    ('initialize', 'initialise'), ('minimize', 'minimise'),
    ('maximize', 'maximise'), ('optimize', 'optimise'),
    ('finalize', 'finalise'), ('stabilize', 'stabilise'),
    ('synchronize', 'synchronise'), ('visualize', 'visualise'),
    ('authorize', 'authorise'), ('customize', 'customise'),
    ('emphasize', 'emphasise'), ('summarize', 'summarise'),
    ('utilize', 'utilise'), ('modernize', 'modernise'),
    ('hospitalize', 'hospitalise'), ('prioritize', 'prioritise'),
    ('standardize', 'standardise'), ('normalize', 'normalise'),
    ('traveled', 'travelled'), ('traveling', 'travelling'),
    ('traveler', 'traveller'), ('canceled', 'cancelled'),
    ('canceling', 'cancelling'), ('labeled', 'labelled'),
    ('labeling', 'labelling'), ('leveling', 'levelling'),
    ('modeled', 'modelled'), ('fueled', 'fuelled'), ('dialed', 'dialled'),
    ('signaled', 'signalled'), ('totaled', 'totalled'),
    ('jewelry', 'jewellery'), ('pajamas', 'pyjamas'), ('gray', 'grey'),
    ('plow', 'plough'), ('mold', 'mould'), ('mustache', 'moustache'),
    ('dialog', 'dialogue'), ('catalog', 'catalogue'), ('analog', 'analogue'),
    ('skeptic', 'sceptic'), ('maneuver', 'manoeuvre'),
    ('aluminum', 'aluminium'), ('airplane', 'aeroplane'),
    ('tire', 'tyre'), ('tires', 'tyres'), ('curb', 'kerb'),
]
BRITISH_MAP = dict(BRITISH)

# Singapore wordings that differ from mainland Chinese.  Only pairs that are
# stable enough to apply blindly are here; anything else is left as zh-cn and
# listed in the file's note instead of being invented.
SINGAPORE = [
    (u'\u51fa\u79df\u8f66', u'\u5fb7\u58eb'),      # 出租车 -> 德士 (taxi)
    (u'\u8ba1\u7a0b\u8f66', u'\u5fb7\u58eb'),      # 计程车 -> 德士
    (u'\u5e02\u573a', u'\u5df4\u5239'),            # 市场 -> 巴刹 (market)
    (u'\u516c\u5bd3', u'\u7ec4\u5c4b'),            # 公寓 -> 组屋 (flats)
    (u'\u8001\u5e74\u4eba', u'\u4e50\u9f84\u4eba'),  # 老年人 -> 乐龄人
]


def _match_case(source, target):
    if source.isupper():
        return target.upper()
    if source[:1].isupper():
        return target[:1].upper() + target[1:]
    return target


def british_spelling(text):
    out = []
    word = []
    for ch in text:
        if ch.isalpha():
            word.append(ch)
            continue
        if word:
            out.append(_british_word(u''.join(word)))
            word = []
        out.append(ch)
    if word:
        out.append(_british_word(u''.join(word)))
    return u''.join(out)


def _british_word(word):
    lower = word.lower()
    if lower in BRITISH_MAP:
        return _match_case(word, BRITISH_MAP[lower])
    return word


def singapore_wording(text):
    for source, target in SINGAPORE:
        text = text.replace(source, target)
    return text


def tilde_tokens(value):
    """The ~format~ codes of a value, in order.

    "~h~~k~~PED_SPRINT~ go" splits into ['', 'h', '', 'k', '', 'PED_SPRINT',
    ' go']; every odd position is a code and has to survive a conversion
    unchanged, while the text between the codes is allowed to change.
    """
    parts = value.split(u'~')
    return (len(parts), parts[1::2])


def load_opencc(config):
    try:
        import opencc                                     # noqa: F401
    except ImportError:
        return None
    try:
        return opencc.OpenCC(config)
    except Exception:
        return None


# ---------------------------------------------------------------------------
# Checks
# ---------------------------------------------------------------------------

class Report(object):
    def __init__(self):
        self.problems = []
        self.notes = []

    def problem(self, text):
        self.problems.append(text)

    def note(self, text):
        self.notes.append(text)

    def ok(self):
        return not self.problems


def check_tilde_tokens(report, code, before, after):
    """Conversion must not touch a ~format~ token."""
    for key in sorted(before):
        if key in after and tilde_tokens(before[key]) != tilde_tokens(after[key]):
            report.problem('%s: the ~ tokens of %s changed' % (code, key))


def check_key_set(report, code, keys, reference):
    missing = sorted(set(reference) - set(keys))
    extra = sorted(set(keys) - set(reference))
    if missing:
        report.note('%s: %d keys only in en-us: %s' % (code, len(missing), ' '.join(missing)))
    if extra:
        report.note('%s: %d keys only in %s: %s' % (code, len(extra), code, ' '.join(extra)))
    return missing, extra


def check_japanese(report, gxt, text, charset, atlas_path, cells_out, unresolved_out):
    decoded = dict(text)

    for key, want in sorted(JP_ANCHORS.items()):
        got = decoded.get(key)
        if got is None:
            report.problem('ja-jp: the table has no %s, so the cell map cannot be checked' % key)
        elif got != want:
            report.problem('ja-jp: %s is %r, expected %r - the cell map is wrong'
                           % (key, got, want))
    got_mm = decoded.get('FEM_MM')
    if got_mm is None:
        report.problem('ja-jp: the table has no FEM_MM')
    elif got_mm not in JP_ANCHOR_MM:
        report.problem('ja-jp: FEM_MM is %r, expected one of %r'
                       % (got_mm, JP_ANCHOR_MM))
    elif got_mm != JP_ANCHOR_MM[0]:
        report.note('ja-jp: FEM_MM is %r; the brief said %r, the table says %r'
                    % (got_mm, JP_ANCHOR_MM[1], JP_ANCHOR_MM[0]))

    # cell -> character -> cell has to be the identity for every code used
    used = set()
    for key, codes in gxt.keys:
        used.update((code & 0x7fff) - JP_SPACE_CELL for code in codes)
    bad = []
    for cell in sorted(used):
        ch = charset.char_of(cell)
        if ch is None:
            bad.append((cell, u'(no cell)'))
            continue
        back = charset.cell_of(ch)
        if back != cell:
            bad.append((cell, u'%s -> %s' % (ch, back)))
    if bad:
        for cell, what in bad[:10]:
            report.problem('ja-jp: cell %d does not round trip: %s' % (cell, what))
        report.problem('ja-jp: %d cells do not round trip' % len(bad))

    # every cell the atlas draws has to be named, and every named cell has to
    # be drawn (the run is the atlas, so both directions are checkable)
    if atlas_path:
        texture = read_txd_texture(atlas_path, 'fontJAP')
        if texture is None:
            report.problem('ja-jp: %s has no fontJAP texture' % atlas_path)
        else:
            width, height, pixels = texture
            if (width, height) != (1024, 512):
                report.note('ja-jp: fontJAP is %dx%d, the cell grid assumes 1024x512'
                            % (width, height))
            if pixels is None:
                report.note('ja-jp: fontJAP is not an 8 bit texture, the cell check is skipped')
            else:
                cell = 18
                columns, rows = 56, 28
                blanks = []
                inked = []
                for index in range(columns * rows):
                    row, column = divmod(index, columns)
                    ink = 0
                    for y in range(row * cell, min(row * cell + cell, height)):
                        base = y * width + column * cell
                        ink += sum(pixels[base:base + cell])
                    (blanks if ink == 0 else inked).append(index)
                beyond = [i for i in inked if i > charset.last_cell]
                if beyond:
                    report.problem('ja-jp: the atlas draws cells %s but the charset '
                                   'stops at %d' % (beyond[:8], charset.last_cell))
                named_but_blank = [i for i in blanks if i >= JP_FIRST_CELL
                                   and charset.char_of(i) not in (None, u'\u3000')]
                if named_but_blank:
                    report.note('ja-jp: %d named cells are blank in the atlas: %s'
                                % (len(named_but_blank), named_but_blank[:8]))

    # what is left over
    unresolved = []
    for cell in range(JP_FIRST_CELL, charset.last_cell + 1):
        ch = charset.char_of(cell)
        if ch is None or ch == u'\ufffd':
            unresolved.append(cell)
    for cell in sorted(used):
        if cell > charset.last_cell or charset.char_of(cell) in (None, u'\ufffd'):
            if cell not in unresolved:
                unresolved.append(cell)
    row_column = ['%d\tr%dc%d' % (cell, cell // 56, cell % 56) for cell in sorted(unresolved)]
    with open(unresolved_out, 'w', encoding='utf-8', newline='\n') as f:
        f.write(u'# Cells the Japanese derivation could not name.\n')
        f.write(u'# One per line: cell, row and column of the 56x28 grid of 18x18\n')
        f.write(u'# cells at the top left of fontJAP in models/fonts.txd.\n')
        f.write(u'# Fill a cell in by editing sources/ja-jp.charset.txt.\n')
        for line in row_column:
            f.write(line + u'\n')

    with open(cells_out, 'w', encoding='utf-8', newline='\n') as f:
        f.write(u'# atlas cell of every character of ja-jp.toml, generated by\n')
        f.write(u'# utils/lang/gxt2toml.py.  Cell 0 is the space of the ASCII block at\n')
        f.write(u'# the top left of fontJAP; the atlas is 56 columns of 18 pixel cells.\n')
        f.write(u'\n[meta]\n')
        f.write(u'atlas    = "models/fonts.txd"\n')
        f.write(u'texture  = "fontJAP"\n')
        f.write(u'columns  = 56\n')
        f.write(u'rows     = 28\n')
        f.write(u'cell     = 18\n')
        f.write(u'\n[cells]\n')
        seen = {}
        for cell in sorted(used):
            ch = charset.char_of(cell)
            if ch is None or ch == u'\ufffd':
                continue
            seen.setdefault(ch, cell)
        for ch in sorted(seen):
            f.write(u'%-4s = %d\n' % (toml_string(ch), seen[ch]))
    return unresolved


# ---------------------------------------------------------------------------
# Driving it
# ---------------------------------------------------------------------------

# The tables that are not part of a normal install live in sources/ and are
# found there, so --all converts them from a checkout that has no retail files.
SOURCE_TABLES = ('zh-cn.gxt', 'polish.gxt', 'pt-br.gxt')


def install_path(args, language):
    """The .gxt for one language: --gxt for a single --lang, else the folder."""
    if args.gxt and args.lang == language.code:
        return args.gxt
    if language.default in SOURCE_TABLES:
        return os.path.join(SOURCES, language.default)
    folders = []
    if args.gxt_dir:
        folders = [args.gxt_dir, os.path.join(args.gxt_dir, 'TEXT')]
    for folder in folders:
        candidate = os.path.join(folder, language.default)
        if os.path.exists(candidate):
            return candidate
    # the Japanese release spells its table Japanese.gxt, so fall back to a
    # case insensitive match before giving up
    for folder in folders:
        if not os.path.isdir(folder):
            continue
        for entry in os.listdir(folder):
            if entry.lower() == language.default.lower():
                return os.path.join(folder, entry)
    return os.path.join(args.gxt_dir or 'TEXT', language.default)


def japanese_atlas(args):
    if args.atlas:
        return args.atlas
    if args.game_dir:
        for folder in (os.path.join(args.game_dir, 'models'),
                       os.path.join(args.game_dir, 'MODELS')):
            for name in ('fonts.txd', 'FONTS.TXD'):
                candidate = os.path.join(folder, name)
                if os.path.exists(candidate):
                    return candidate
    return None


def convert_retail(args, language, report):
    path = install_path(args, language)
    if not path or not os.path.exists(path):
        print('skipped %-6s %s is not here' % (language.code, path))
        return None, None

    charset = None
    atlas_path = None
    if language.mode == 'japanese':
        charset = Charset(charset_path())
        atlas_path = japanese_atlas(args)
        if not atlas_path or not os.path.exists(atlas_path):
            report.note('ja-jp: no atlas given, the cell check is skipped')

    gxt = Gxt(path)
    text = []
    for key, codes in gxt.keys:
        if language.mode == 'latin':
            value = decode_latin(codes)
        elif language.mode == 'latin-de':
            value = decode_latin(codes, german=True)
        elif language.mode == 'latin-pl':
            value = decode_latin(codes, polish=True)
        elif language.mode == 'russian':
            value = decode_russian(codes)
        elif language.mode == 'japanese':
            value = charset.decode(codes)
        elif language.mode == 'utf16':
            value = decode_utf16(codes)
        else:
            raise GxtError('unknown mode %r' % language.mode)
        text.append((key, value))

    text = dedupe(text)
    print('%-6s %4d keys from %s' % (language.code, len(text), short(path)))
    return text, (gxt, charset, atlas_path)


def dedupe(pairs):
    """First entry of a duplicated key wins, as the engine's search does."""
    seen = {}
    out = []
    for key, value in pairs:
        if key in seen:
            continue
        seen[key] = value
        out.append((key, value))
    return out


def short(path):
    try:
        rel = os.path.relpath(path, REPO)
    except ValueError:
        return path
    return rel if not rel.startswith('..') else path


def write_language(args, language, text, report):
    meta = {
        'code': language.code,
        'name': language.name,
        'font': language.font,
        'source': language.source,
    }
    for key in ('font_weight', 'bitmap', 'texture', 'cells', 'columns', 'rows',
                'note'):
        value = getattr(language, key)
        if value is not None:
            meta[key] = value
    header = ('Generated by utils/lang/gxt2toml.py from %s.\n'
              'Do not edit by hand: fix the source and run the tool again.\n'
              'The [text] keys are sorted; values are UTF-8 and keep the game\'s\n'
              '~ formatting codes.' % (meta['source'] or '-'))
    target = os.path.join(args.out_dir, '%s.toml' % language.code)
    fork = (dict(FORK_TEXT), dict(CONSOLE_TEXT)) if language.code in FORK_CODES else None
    count = write_toml(target, meta, dict(text), header, NAMES.get(language.code),
                       fork)
    print('wrote   %s (%d keys)' % (short(target), count))
    return target


def write_russian_cells(path, text):
    """The Cyrillic cells of models/fonts_r.txd: the letters the EFIGS atlas has
    no glyph for sit in cells 96..143 and the ones that look like a Latin letter
    use that letter's own cell."""
    cells = {}
    for code, ch in RUSSIAN.items():
        cells[ch] = code - 32
    for latin, cyrillic in RUSSIAN_LOOKALIKE.items():
        cells[cyrillic] = ord(latin) - 32

    # nothing is invented: every character of the table has to have a cell
    missing = sorted(set(ch for ch in u''.join(text.values())
                         if ch.isalpha() and ord(ch) > 127 and ch not in cells))
    if missing:
        print('ru-ru: no cell for %s' % u''.join(missing))

    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write(u'# atlas cell of every character of ru-ru.toml, generated by\n')
        f.write(u'# utils/lang/gxt2toml.py.  The Russian font is a patched font2:\n')
        f.write(u'# the Latin-looking letters keep their Latin cells and the rest\n')
        f.write(u'# sit in cells 96..143, in alphabet order.\n')
        f.write(u'\n[meta]\n')
        f.write(u'atlas    = "models/fonts_r.txd"\n')
        f.write(u'texture  = "font2"\n')
        f.write(u'columns  = 16\n')
        f.write(u'rows     = 16\n')
        f.write(u'cell     = 32\n')
        f.write(u'\n[cells]\n')
        for ch in sorted(cells):
            f.write(u'%-4s = %d\n' % (toml_string(ch), cells[ch]))
    return len(cells)


def convert_variant(args, code, base_text, report):
    name, source = VARIANT_INFO[code]
    text = dict(base_text)
    if code == 'en-gb':
        for key in list(text):
            text[key] = british_spelling(text[key])
    elif code in ('zh-tw', 'zh-hk'):
        config = 's2twp' if code == 'zh-tw' else 's2hk'
        converter = load_opencc(config)
        if converter is None:
            report.note('%s: OpenCC (%s) is not installed, the file is left out' % (code, config))
            print('skipped %-6s OpenCC is not installed' % code)
            return None
        for key in list(text):
            text[key] = converter.convert(text[key])
    elif code == 'zh-sg':
        for key in list(text):
            text[key] = singapore_wording(text[key])
    else:
        raise GxtError('unknown variant %r' % code)

    check_tilde_tokens(report, code, dict(base_text), text)

    meta = {
        'code': code,
        'name': name,
        # the face the language is written in: the two Chinese collections have
        # their own, and a variant of one is in the same script
        'font': {'zh-tw': 'chinese-traditional',
                 'zh-hk': 'chinese-traditional',
                 'zh-sg': 'chinese-simplified'}.get(code, 'standard'),
        'source': source,
        'note': VARIANT_NOTE,
    }
    if meta['font'].startswith('chinese'):
        meta['font_weight'] = 'bold'
    if code == 'zh-sg':
        meta['note'] = u'%s; Singapore wording applied for %s; review the rest by hand' % (
            VARIANT_NOTE, u', '.join(u'%s->%s' % pair for pair in SINGAPORE))
    header = ('Generated by utils/lang/gxt2toml.py: %s.\n'
              'This file is complete: it holds every key, not a diff.\n'
              'The [text] keys are sorted; values are UTF-8 and keep the game\'s\n'
              '~ formatting codes.' % source)
    target = os.path.join(args.out_dir, '%s.toml' % code)
    fork = (dict(FORK_TEXT), dict(CONSOLE_TEXT)) if code in FORK_CODES else None
    count = write_toml(target, meta, text, header, NAMES.get(code), fork)
    print('wrote   %s (%d keys)' % (short(target), count))
    return target


def main(argv=None):
    parser = argparse.ArgumentParser(
        description='Convert Vice City .gxt text tables into gamefiles/lang/<code>.toml.')
    parser.add_argument('--lang', help='language code, e.g. en-us or ja-jp')
    parser.add_argument('--all', action='store_true',
                        help='convert every language that can be found')
    parser.add_argument('--gxt', help='the .gxt file for --lang')
    parser.add_argument('--gxt-dir', help="the install's text folder")
    parser.add_argument('--game-dir', help='the install folder (for models/fonts.txd)')
    parser.add_argument('--atlas', help='models/fonts.txd, for the Japanese check')
    parser.add_argument('--out-dir', default=LANG_DIR, help='where the .toml files go')
    parser.add_argument('--charset', default=charset_path(),
                        help='the atlas character order (default: %(default)s)')
    parser.add_argument('--variants', action='store_true',
                        help='also write zh-tw, zh-hk, zh-sg and en-gb')
    parser.add_argument('--strict', action='store_true',
                        help='exit non zero when a check fails')
    args = parser.parse_args(argv)

    if not args.lang and not args.all:
        parser.error('give --lang <code> or --all')
    if not os.path.isdir(args.out_dir):
        os.makedirs(args.out_dir)

    report = Report()
    converted = {}
    wanted = [args.lang] if args.lang else [lang.code for lang in LANGUAGES]

    for code in wanted:
        if code in VARIANTS:
            continue
        language = BY_CODE.get(code)
        if language is None:
            print('unknown language %r, known: %s'
                  % (code, ' '.join(lang.code for lang in LANGUAGES)))
            if args.strict:
                return 2
            continue
        text, extra = convert_retail(args, language, report)
        if text is None:
            continue
        converted[code] = text
        if language.mode == 'japanese':
            gxt, charset, atlas = extra
            cells_out = os.path.join(args.out_dir, 'ja-jp.cells.toml')
            unresolved_out = os.path.join(args.out_dir, 'ja-jp.unresolved.txt')
            unresolved = check_japanese(report, gxt, text, charset, atlas,
                                        cells_out, unresolved_out)
            print('wrote   %s' % short(cells_out))
            print('wrote   %s (%d unnamed cells)' % (short(unresolved_out), len(unresolved)))
        if language.mode == 'russian':
            cells_out = os.path.join(args.out_dir, 'ru-ru.cells.toml')
            count = write_russian_cells(cells_out, dict(text))
            print('wrote   %s (%d cells)' % (short(cells_out), count))
        write_language(args, language, text, report)

    reference = converted.get('en-us')
    for code in sorted(converted):
        if code == 'en-us' or reference is None:
            continue
        check_key_set(report, code, dict(converted[code]), [key for key, _ in reference])

    if args.variants:
        if 'zh-cn' not in converted:
            print('skipped zh-tw/zh-hk/zh-sg/config: zh-cn was not converted')
        else:
            for code in ('zh-tw', 'zh-hk', 'zh-sg'):
                convert_variant(args, code, converted['zh-cn'], report)
        if 'en-us' not in converted:
            print('skipped en-gb: en-us was not converted')
        else:
            convert_variant(args, 'en-gb', converted['en-us'], report)

    if report.notes:
        print('\nnotes:')
        for note in report.notes:
            print('  ' + note)
    if report.problems:
        print('\nproblems:', file=sys.stderr)
        for problem in report.problems:
            print('  ' + problem, file=sys.stderr)
        return 1
    if not report.ok():
        return 1
    print('\nall checks passed')
    return 0


if __name__ == '__main__':
    sys.exit(main())
