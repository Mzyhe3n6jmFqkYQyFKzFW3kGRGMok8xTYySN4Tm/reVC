#ifndef __GTA_TRUETYPE_FONT_H__
#define __GTA_TRUETYPE_FONT_H__

// The text font: TrueType glyphs rasterised on first use into atlases, drawn
// with the same sprite buffer the bitmap fonts use.
//
// A face is one font file at one pixel size. Every glyph of a face lives in an
// atlas page of that face; a page is 512x512 texels of white with the coverage
// in the alpha channel, so a glyph is drawn in the colour of the vertex that
// carries it, exactly like a bitmap font glyph.
//
// Nothing is pre-baked: a character is rasterised the first time it is drawn,
// which is what keeps a font of thirty thousand glyphs at the cost of the few
// hundred a screen actually uses.

// The styles a language may ask for with its [meta] font. The first three are
// the faces of the Latin text - the body, the display face and the cursive one
// of the zone label; the last three are the CJK faces, one per script, which
// may come in a regular and a bold cut.
enum {
  TTF_STYLE_STANDARD,
  TTF_STYLE_HEADING,
  TTF_STYLE_ZONE,
  TTF_STYLE_JAPANESE,
  TTF_STYLE_SIMPLIFIED_CHINESE,
  TTF_STYLE_TRADITIONAL_CHINESE,
  TTF_STYLES
};

// A glyph as the printer draws it. The box is in design units: the em of the
// style is sixteen of them, x runs to the right of the pen and y down the line.
struct TrueTypeGlyph {
  RwTexture *texture; // the atlas page it was put in
  float u0, v0, u1, v1;
  float left, top, right, bottom;
  float advance;
};

class CTrueTypeFonts {
public:
  // [Display] FontSource: where the file comes from.
  enum { SOURCE_BUNDLED, SOURCE_SYSTEM, SOURCE_AUTO, SOURCES };
  // [Display] FontStyle: which renderer draws the text at all.
  enum { RENDER_TRUETYPE, RENDER_BITMAP, RENDERERS };
  // [Display] ZoneFont: the cursive face of the zone name of the HUD.
  enum { ZONE_DANCING_SCRIPT, ZONE_SACRAMENTO, ZONE_FONTS };

  // The names the settings file and the menu use, and back.
  static const char *SourceName(int source);
  static const char *RendererName(int renderer);
  static const char *ZoneFontName(int zone);
  static int SourceFromName(const char *name);
  static int RendererFromName(const char *name);
  static int ZoneFontFromName(const char *name);

  static int Source(void) { return source; }
  static int Renderer(void) { return renderer; }
  static int ZoneFont(void) { return zoneFont; }
  static void SetSource(int value);
  static void SetRenderer(int value);
  static void SetZoneFont(int value);

  // The width of the bitmap font of the game, in design units, or a negative
  // number when it has no glyph for the character. CFont installs this: the
  // text font cannot know the cell tables of the atlases, and a line of text
  // has to be as wide as the one the game was laid out for. A face is stretched
  // horizontally by the ratio of the two, so the width of a line and the place
  // of every character in it stay what they were.
  typedef float (*BitmapAdvanceFunc)(wchar c, int style);
  static void SetBitmapMetrics(BitmapAdvanceFunc advance);

  // The language, its font file or the source changed: resolve again, and drop
  // the atlases of the language that was in use.
  static void Refresh(void);
  // Forget every atlas and every font file (settings reload, shutdown).
  static void Clear(void);
  static void Shutdown(void);

  // Whether the text is drawn with this font. A language whose file cannot be
  // found anywhere is drawn with the bitmap font instead, and this says so.
  static bool Enabled(void) { return enabled; }
  // Whether the current language is written without spaces between words, so
  // a line breaks between characters.
  static bool CJKLanguage(void) { return languageCJK; }
  // The style the language itself is written in ([meta] font).
  static int LanguageStyle(void) { return languageStyle; }
  // The file the language's own style resolves to, for the log and the menu.
  static const char *LanguageFile(void);

  // The step from one line to the next, in design units: the em.
  static float LineHeight(void);

  // The horizontal factor a face is drawn with: how much wider the bitmap font
  // of the game is than this face at the same height. A line of text is then as
  // wide as the one the game's own boxes and menus were sized for. `sample` is
  // the character the factor is asked for: the ASCII run and the run of the
  // language's own script are measured apart.
  static float WidthFactor(int style, float scaleY, wchar sample = 'A');

  // How far the pen moves for one character, in design units. A character no
  // face has advances by the question mark, which is what is drawn for it.
  static float Advance(wchar c, int style, float scaleY);
  // The glyph of a character, rasterised the first time it is asked for.
  // Returns false when no face of the language has it.
  static bool Glyph(wchar c, int style, float scaleY, TrueTypeGlyph &out);

private:
  static int source;
  static int renderer;
  static int zoneFont;
  static bool enabled;
  static bool languageCJK;
  static int languageStyle;
};
#endif // __GTA_TRUETYPE_FONT_H__
