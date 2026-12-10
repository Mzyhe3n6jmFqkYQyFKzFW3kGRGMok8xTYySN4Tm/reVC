# Translation sources

`gxt2toml.py` converts a Vice City `text/*.gxt` into `lang/<code>.toml`. The
files here are the inputs that are not part of a normal install.

## zh-cn.gxt

The Simplified Chinese text, converted from the translation in **WMHHZ/VC.SA.Plugin**
(<https://github.com/WMHHZ/VC.SA.Plugin>), MIT licensed. The licence text is next
to this file in `LICENSE-WMHHZ.txt`; the generated `lang/zh-cn.toml` keeps the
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
could not name; those cells are also listed in `lang/ja-jp.unresolved.txt`, and
editing the line here is how one gets filled in later. `utils/lang/README.md`
describes the atlas and how the order was established.
