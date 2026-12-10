# Translation sources

`gxt2toml.py` converts a Vice City `text/*.gxt` into
`gamefiles/lang/<code>.toml`. The files here are the conversion inputs, never
game data: the engine loads the `.toml` tables and nothing else, and a `.gxt`
here is kept only so a table can be rebuilt or re-checked.

## The retail tables

`american.gxt`, `french.gxt`, `german.gxt`, `italian.gxt`, `spanish.gxt` and
`russian.gxt` are the retail PC tables the six converted languages are made
from. They used to sit in the game data next to the frontend TXDs, where it
looked as if the game still read them; it does not, so they live here with the
other sources and `--gxt-dir utils/lang/sources` converts from them.

## zh-cn.gxt

The Simplified Chinese text, converted from the translation in **WMHHZ/VC.SA.Plugin**
(<https://github.com/WMHHZ/VC.SA.Plugin>), MIT licensed. The licence text is next
to this file in `LICENSE-WMHHZ.txt`; the generated `gamefiles/lang/zh-cn.toml` keeps the
attribution in its `[meta] source`.

The archive it came from also carries a 33 MB font atlas and an ASI plugin for
the retail engine. Neither is used here: the Chinese GXT holds plain UTF-16
text, so the text layer and the TrueType font render it without an atlas.

## ja-jp.gxt and ja-jp.charset.txt

`ja-jp.gxt` is not stored here. The Japanese GXT ships with the Japanese
release and its strings are glyph-cell numbers rather than characters, so it is
converted from the retail files with `gxt2toml.py --lang ja-jp --gxt ...
--atlas ...`.

`ja-jp.charset.txt` is what that conversion needs: the character fontJAP holds
in cells 96..1316 of its 56x28 grid, one character per line, in the atlas's own
order (which is code point order). A line that is `?` is a cell the derivation
could not name; those cells are also listed in `gamefiles/lang/ja-jp.unresolved.txt`, and
editing the line here is how one gets filled in later. `utils/lang/README.md`
describes the atlas and how the order was established.

## polish.gxt

The official Polish localisation of the retail PC release. Polish Vice City was
published by **Cenega Poland**, whose localisation is not a `polish.gxt` in the
text folder: the patch replaces `text/american.gxt` with the Polish table and
`models/fonts.txd` with the Polish font. The file here is that
`text/american.gxt`.

It was taken from the publisher's own "patch polonizujący" disc, imaged as
`GTA_VC_PATCH_PL.iso` (**Pomarańczowa Kolekcja Klasyki** re-release, 2009) and
mirrored at <https://archive.org/details/gta-vc-patch-pl_202607>. The ISO opens
with `7z x` (it reports a UDF headers error; every file comes out intact and
verifies). The disc holds an Inno Setup package, which `7z` cannot open, so it
was unpacked with `innounp -x`; the table is `{app}\Text\American.gxt` inside it,
390226 bytes.

The disc also carries the Polish `models/fonts.txd`, the five other retail text
tables, `data/main.scm` and the translated intro and loading textures. None of
them are used here: only the text table is, and the letters are decoded through
the Polish cell table in `gxt2toml.py`.

There is no licence. This is commercial text by Rockstar Games, localised by
Cenega Poland, and it stays theirs; it is kept here only as the input the
conversion is reproducible from. The community `polish.gxt` that floats around
(`polish.gxt` next to `fonts_p.txd`, the one reVC's own history had) is the GTA
III Polish table, not this game's - its strings are Salvatore, Asuka and Kenji,
and 1656 of Vice City's keys are missing from it.

## pt-br.gxt

A Brazilian Portuguese community translation, the one signed inside the table as
"GTA Vice City em Português V. 1.5 by #GTAViceCity", based on the translation by
**Afrânio Bezerra** and revised by the **#GTAViceCity** channel (the same line
MJay later continued; see below).

It came from GTAinside, file page
<https://www.gtainside.com/vicecity/mods/16495-translation-pt-brazil/> (uploaded
as "Translation PT brazil" by *ferrarishh*), package
`https://files.gtainside.com/200805/1210408554_Traducao.rar`. The archive is
121 KB and holds exactly `american.gxt` (450166 bytes) and `fonts.txd`; there is
no installer to unpack. The font is the unchanged EFIGS one - Portuguese needs no
glyphs of its own - so only the text table is kept here.

There is no licence either. A fan translation of a commercial game has no
licence of its own, and nobody asked Rockstar; the wording belongs to the people
who wrote it and the rest to Rockstar Games. The generated `gamefiles/lang/pt-br.toml`
keeps the credit in its `[meta] note`, and the table itself still carries it in
the `FEL_ENG` slot, because the translation was made to overwrite
`american.gxt` and turned the English language name into its own signature.

A newer revision exists - v1.5+ by MJay, distributed from
<https://www.mixmods.com.br/2020/08/vc-traducao-pt-br-para-gta-vice-city-pc-android-revc2021/>
as `VC_-_Traducao_PT-BR_reVC.7z`. That page and its ShareMods mirror only serve
a browser session that runs a Cloudflare challenge, so the file could not be
fetched from here; the older revision above is what `gamefiles/lang/pt-br.toml` was made
from. Someone with a browser can drop the newer `.gxt` in as `pt-br.gxt` and run
the tool again.
