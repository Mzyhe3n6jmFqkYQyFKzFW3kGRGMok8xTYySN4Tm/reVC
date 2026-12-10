# Language text tables

`gxt2toml.py` turns Vice City `.gxt` text tables into
`gamefiles/lang/<code>.toml`. It is a standalone Python 3 script: it reads the
GXT (and, for Japanese, the glyph atlas) and writes TOML. Nothing in `src/`,
the build or the game is involved, and the `.gxt` files themselves are not
loaded by the game: the tables beside this script are conversion sources only,
and editing a table means editing the `.toml`.

```
python utils/lang/gxt2toml.py --lang en-us --gxt-dir utils/lang/sources
python utils/lang/gxt2toml.py --lang ja-jp --gxt <install>/TEXT/Japanese.gxt \
    --atlas <install>/MODELS/FONTS.TXD
python utils/lang/gxt2toml.py --all --gxt-dir utils/lang/sources --variants
```

`--gxt-dir` is the folder that holds `american.gxt`, `french.gxt`, ... (the
retail tables, kept in `utils/lang/sources/`; `--game-dir` is the install root,
used to find `models/fonts.txd` for the Japanese check). `--out-dir` defaults to
`gamefiles/lang/`. `--all` converts every language whose source it can find and
says which ones it skipped, so a clean checkout still runs. `--strict` makes a
failed check exit non zero. `--variants` also writes the machine-derived files
below.

## The files

A language file is self-contained: it holds every key it has, there is no
inheritance and no `base` field. A variant is a full table of its own, and its
`[meta] note` says it is machine converted and needs review.

The shipped tables are **edited in place**: `gamefiles/lang/*.toml` is the
game data, and a correction, a terminology fix or a retranslated line goes
straight into the `.toml`. The converter is for a fresh table from a source
that has not been converted yet; running it again over a shipped language
throws the edits away, so the two are not mixed.

| file | source | how |
| --- | --- | --- |
| `en-us.toml` | `sources/american.gxt` | converted, Latin |
| `fr-fr.toml` | `sources/french.gxt` | converted, Latin |
| `de-de.toml` | `sources/german.gxt` | converted, Latin, German umlaut cells |
| `it-it.toml` | `sources/italian.gxt` | converted, Latin |
| `es-es.toml` | `sources/spanish.gxt` | converted, Latin |
| `ru-ru.toml` | `sources/russian.gxt` | converted, patched Cyrillic font |
| `ja-jp.toml` | the Japanese release's `TEXT/Japanese.gxt` | converted, atlas cells |
| `zh-cn.toml` | `sources/zh-cn.gxt` (MIT, WMHHZ/VC.SA.Plugin) | converted, plain UTF-16 |
| `pl-pl.toml` | `sources/polish.gxt` (the Cenega Polish patch) | converted, Latin, Polish letter cells |
| `pt-br.toml` | `sources/pt-br.gxt` (community translation) | converted, Latin |
| `zh-tw.toml` | `zh-cn.toml` | OpenCC `s2twp`, machine converted |
| `zh-hk.toml` | `zh-cn.toml` | OpenCC `s2hk`, machine converted |
| `zh-sg.toml` | `zh-cn.toml` | the Singapore wording table, machine converted |
| `en-gb.toml` | `en-us.toml` | the British spelling table, machine converted |
| `ja-jp.cells.toml` | `ja-jp.toml` + the atlas | character to atlas cell |
| `ja-jp.unresolved.txt` | the atlas | cells the derivation could not name |

`zh-tw`, `zh-hk` and `zh-sg` need OpenCC, and `zh-tw`/`zh-hk` are left out when
it is not installed (`pip install opencc-python-reimplemented`) rather than
guessed at. `pl-pl` and `pt-br` are not part of a retail install: their `.gxt`
sits in `sources/` and the tool finds it there, so `--all` converts them from a
checkout with no game files. Their `[meta] note` says where the wording comes
from, because it is somebody else's file and not the retail text folder's. The
other language codes the game's own files might use later (`fr-ca`, `es-419`,
`de-at`, ...) are not generated: the format needs no changes for them, they are
waiting for someone to supply the wording.

## The file format

```toml
[meta]
code    = "en-us"
name    = "English"
font    = "standard"        # "standard" or "japanese"
bitmap  = "models/fonts.txd" # optional: the bitmap font this language draws with
texture = "font2"           # the texture in it
cells   = "lang/en-us.cells.toml" # optional: character -> atlas cell
columns = 16                # the atlas grid the cells belong to
rows    = 16
source  = "text/american.gxt"
note    = "..."             # only on machine-converted files

[names]                     # optional: what this language calls the others
ja-jp   = "Japanese"

[text]
ST_TIME = "Playing Time"
```

`[text]` is sorted by key, the file is UTF-8 with LF line endings, and values
are escaped where TOML needs it. The game's own formatting codes (`~h~`,
`~w~`, `~n~`, `~g~`, `~1~`, `~k~~PED_SPRINT~`) are kept as they are; the
converter checks that every code of a converted value is unchanged.

`[names]` is what the language page of the menu shows: the name of each
language in this language's words. A code that is not there falls back to that
language's own `[meta] name`, so a language nobody translated still reads
correctly in its own menu.

`bitmap`, `texture`, `cells`, `columns` and `rows` say how the language is
drawn before a text font is loaded for it. A language with no `bitmap` has no
bitmap font of its own. `cells` is a table of character to atlas cell, used both
to draw the language's own text and to know which glyphs the atlases have.

The engine's own strings that never existed in the retail table - the mods
page, the LOD and interpolation rows, the paging labels of the list pages - are
at the end of `en-us.toml` and `en-gb.toml` under a comment saying so. Every
other language leaves them out: a key a language does not have is answered with
the en-us value, which is what puts them on screen in English in a Japanese or
Chinese menu.

## What a GXT looks like

The engine's reader is `src/text/Text.cpp`. A retail table is a run of chunks,
each a four byte magic, a little endian int32 size and that many bytes:

* `TABL` - one 12 byte entry per mission table: `char szMissionName[8]` and a
  `uint32` offset into the file. The first entry is `MAIN` and points at the
  main `TKEY` itself, so the main table has no mission name.
* `TKEY` - the keys, 12 bytes each: **the offset comes first, the key second**
  (`uint32 valueOffset; char key[8]`, which is how `CKeyEntry` is declared and
  how `CKeyArray::Load` reads it). `numEntries = size / 12`.
* `TDAT` - the wide characters every key's offset points into, NUL terminated.

After the main `TDAT` come the mission tables, each an eight byte name, a
`TKEY` and a `TDAT`, on a four byte boundary. The tool converts the main table;
`Gxt.mission` parses the mission tables too, but they are not part of
`gamefiles/lang/<code>.toml`, whose key set is the main table's.

## The Latin tables

The stored value is a cell number of the font2 atlas, not a Unicode character:
`CFont::PrintChar` picks the glyph with `xoff = c % 16, yoff = c / 16`, and the
ASCII block starts at code 32. Codes 0..127 are therefore ASCII, and the
accented block was read off the retail `MODELS/FONTS.TXD` at cells 96..143:

```
128..149  À Á Â Ã Æ Ç È É Ê Ë Ì Í Î Ï Ò Ó Ô Õ Ù Ú Û Ü
150       ß
151..172  à á â ã æ ç è é ê ë ì í î ï ò ó ô õ ù ú û ü
173..176  ñ Ñ ¿ ¡
```

That reproduces the French, Italian and Spanish tables exactly (é is code 158,
ñ is 173, ¿ is 175, ...). The German table has four cells replaced by real
umlauts - 131 Ä, 145 Ö, 154 ä, 168 ö - and is otherwise an ASCII transliteration.

The Polish table keeps the same block but replaces nine cells of each case run
with the Polish letters, in this order, which the table's own words confirm:

```
128..131, 133..137   Ś Ź Ł Ą Ć Ę Ń Ó Ż
151..154, 156..160   ś ź ł ą ć ę ń ó ż
```

Code 132 and code 155 are not used by any Polish string. The letters are
lowercase and uppercase as the run says, so `GŁÓWNE MENU` is codes 130 and 136
and `Całkowity czas grania` is codes 153 and 152.

## The Russian table

The Russian font (`MODELS/FONTS_R.TXD`) is a patched font2: there are no Latin
glyphs left. Letters that look like a Latin one use that cell (`p` is р, `c` is
с, `y` is т, `x` is х, `B` is В, `H` is Н, `Y` is У, ...), and the rest sit in
cells 96..143 (codes 128..175):

```
128..150  Б В Г Д Ж З И Й Л М Н П У Ф Ц Ч Ш Щ Ы Ь Э Ю Я
151..168  б в г д ж з и й л м н п у ф ц ч ш щ
169..175  ы ь э ю Я я ъ
```

The order and the tail were checked against the texture and against the
table's own words (`Время в игре`, `ВЫКЛ`, `МЕНЮ`, `ЗАНОВО`, `Русский`). A
Latin letter inside a Cyrillic word is turned back into Cyrillic; a whole
Latin word (a name, `DirectX`, a key name) is left alone.

## The Japanese table

The Japanese table stores **atlas cells, not characters**: the wchar is the
cell plus a space (`CFont::JapaneseDrawsLatin` subtracts it again). `fontJAP` in
the Japanese `models/fonts.txd` is 1024x512, 8 bit palettised, and holds a grid
of 56 by 28 cells of 18x18 pixels:

* cells 0..95 - the ASCII characters, cell = code - 32;
* cells 96..114 - the nineteen symbols font2 keeps next to its letters:
  `° — “ ” … ← ↑ → ↓ １ ２ ３ ４ ５ ６ ７ ８ ９ ０`;
* cells 115..1296 - the Japanese characters, **sorted by code point**, so the
  run is a formula once the character set is known: it starts with the
  ideographic space, `、。々「」` and the kana (Unicode order, `ぁ あ い う ぇ え
  お か が ...`, the small kana that the text never uses are simply absent),
  then the katakana, then the kanji;
* cells 1297..1316 - a last block of twenty full-width forms
  `Ａ Ｂ Ｄ Ｅ Ｆ Ｇ Ｈ Ｋ Ｌ Ｍ Ｎ Ｏ Ｐ Ｓ Ｔ Ｘ ？ ！ ／ ～`.

`sources/ja-jp.charset.txt` is that run, one character per line, 1221 lines for
cells 96..1316; the tool maps cell = 96 + line. The order is not a guess: the
run is strictly increasing in code point, which the tool re-checks, and the
conversion stops if it does not reproduce the values the game itself has for
`FEL_FRE` (フランス語), `FEM_YES` (はい), `FEM_NO` (いいえ) and `FEM_MM`
(メインメニュー, which is "MAIN MENU" in the English table).

A cell the derivation could not name is written as `?` in the charset. Those
cells are listed in `ja-jp.unresolved.txt` with their row and column, and no
character is invented for them. The eight that are open today are cells the
text never uses; the kanji they hold were read at 18 pixels and were not
certain enough to name.

## The bitmap fonts

The three bitmap sets sit in `gamefiles/models/` and are named the way the
font loader asks for them (`src/renderer/Font.cpp`, `FontLanguageFor`):

| file | what it is | used by |
| --- | --- | --- |
| `fonts.txd` | the retail `font1`/`font2` atlas of the PC release | the EFIGS install, and the HUD block in every language |
| `fonts_r.txd` | the patched Cyrillic `font2` of the Russian release | `ru-ru` |
| `fonts_j.txd` | the Japanese `fontJAP` page, 56 by 28 cells of 18x18 | `ja-jp` |
| `fonts_c.txd` | the Chinese atlas of the WMHHZ translation (`wm_vcchs.txd`) | not read yet, see below |

`fonts_c.txd` is not a retail atlas: it holds two 4096x4096 8-bit pages named
`slant` and `normal`, so a glyph is coverage, not colour, and which cell means
which character is in the plugin's own 128 KB `wm_vcchs.dat` rather than in the
texture. The engine's bitmap path expects a coloured atlas with a fixed grid
plus a `cells` table, so the file is here as data only; the Chinese languages
draw with the TrueType faces. Wiring it means a Chinese language set in
`Font.cpp` (the two pages, tinted) and a `cells` table generated from that
`.dat`, and then `zh-cn`/`zh-sg`/`zh-tw`/`zh-hk` can declare `bitmap`/`texture`
like `ru-ru` does.

`ja-jp.cells.toml` is the other direction - every character of `ja-jp.toml`
with its cell - for a loader that has Unicode text and needs to draw it with
the retail atlas. Cell 0 is the space of the ASCII block.

## Checks

Every run ends with a summary, and a failed check exits non zero with
`--strict`:

* the Japanese anchors above, and cell -> character -> cell for every cell the
  table uses;
* the atlas itself when `--atlas` is given: every cell the charset names is
  drawn, nothing is drawn past the end of the run, and no named cell is blank;
* `~format~` codes are identical before and after a conversion;
* the key set of every language against `en-us` - the retail tables do differ
  (the PC settings keys such as `FEC_*` are not in the console tables, and the
  Japanese one has a few dialogue keys the English one does not), so the
  difference is reported rather than treated as an error.
