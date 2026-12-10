#ifndef __GTA_FONT_H__
#define __GTA_FONT_H__

#include "Sprite2d.h"

void AsciiToUnicode(const char *src, wchar *dst);
void UnicodeStrcpy(wchar *dst, const wchar *src);
void UnicodeStrcat(wchar *dst, wchar *append);
int UnicodeStrlen(const wchar *str);
void UnicodeMakeUpperCase(wchar *dst, const wchar *src);

struct CFontDetails {
  CRGBA color;
  float scaleX;
  float scaleY;
  float slant;
  float slantRefX;
  float slantRefY;
  bool8 justify;
  bool8 centre;
  bool8 rightJustify;
  bool8 background;
  bool8 backgroundOnlyText;
  bool8 proportional;
  bool8 bIsShadow;
  bool8 bFlash;
  bool8 bBold;
  float alphaFade;
  CRGBA backgroundColor;
  float wrapX;
  float centreSize;
  float rightJustifyWrap;
  int16 style;
  bool8 bFontHalfTexture;
  uint32 bank;
  int16 dropShadowPosition;
  CRGBA dropColor;
  bool8 bFlashState;
  int nFlashTimer;
  bool8 anonymous_23;
  uint32 anonymous_25;
  // The text font is not used for this draw: the HUD numbers and the wanted
  // stars are the bitmap font of the game whatever draws the rest.
  bool8 bitmapTextOnly;
  // This draw is the zone label of the HUD, which is set in the cursive face of
  // the `zone` style rather than in the body or the display face.
  bool8 zoneText;
#ifdef MORE_LANGUAGES
  // The Latin font a Japanese string falls back to for its ASCII characters,
  // which is the style the caller asked for before it became the Japanese one.
  int16 latinStyle;
  bool8 latinHalfTexture;
#endif
};

struct CFontRenderState {
  uint32 anonymous_0;
  float fTextPosX;
  float fTextPosY;
  float scaleX;
  float scaleY;
  CRGBA color;
  float fExtraSpace;
  float slant;
  float slantRefX;
  float slantRefY;
  bool8 bIsShadow;
  bool8 bFontHalfTexture;
  bool8 proportional;
  bool8 anonymous_14;
  int16 style;
  bool8 bitmapTextOnly;
  bool8 zoneText;
#ifdef MORE_LANGUAGES
  int16 latinStyle;
  bool8 latinHalfTexture;
#endif
};

class CSprite2d;

enum {
  FONT_BANK,
  FONT_STANDARD,
  FONT_HEADING,
#ifdef MORE_LANGUAGES
  FONT_JAPANESE,
#endif
  MAX_FONTS = FONT_HEADING
};

// One CSprite2d per style, and the Japanese style is above MAX_FONTS because
// it shares the engine's way of addressing the fonts (a style number) without
// being one of the Latin fonts.
#ifdef MORE_LANGUAGES
enum { MAX_FONT_SPRITES = FONT_JAPANESE + 1 };
#else
enum { MAX_FONT_SPRITES = MAX_FONTS };
#endif

enum {
  ALIGN_LEFT,
  ALIGN_CENTER,
  ALIGN_RIGHT,
};

#ifdef MORE_LANGUAGES
enum {
  FONT_LANGSET_EFIGS,
  FONT_LANGSET_RUSSIAN,
  FONT_LANGSET_POLISH,
  FONT_LANGSET_JAPANESE,
  LANGSET_MAX
};

// The Japanese font texture is a grid: 56 columns by 28 rows of one glyph each,
// eighteen and two sevenths pixels on a side in the 1024x512 texture the
// Japanese install ships. A character in the Japanese table is the cell number
// plus 0x20, so the ASCII range covers the first 95 cells and the Japanese
// characters follow it, and a cell is where the printing code reads a glyph.
#define JP_FONT_CELLS_X 56
#define JP_FONT_CELLS_Y 28

// The caller asks for the style it wants and SetFontStyle turns that into the
// Japanese font when the language is Japanese, keeping the requested style for
// the ASCII characters of the line, so this is the style itself.
#define FONT_LOCALE(style) (style)
#else
#define FONT_LOCALE(style) (style)
#endif

#ifdef BUTTON_ICONS
enum {
  BUTTON_NONE = -1,
  BUTTON_UP,
  BUTTON_DOWN,
  BUTTON_LEFT,
  BUTTON_RIGHT,
  BUTTON_CROSS,
  BUTTON_CIRCLE,
  BUTTON_SQUARE,
  BUTTON_TRIANGLE,
  BUTTON_L1,
  BUTTON_L2,
  BUTTON_L3,
  BUTTON_R1,
  BUTTON_R2,
  BUTTON_R3,
  BUTTON_RSTICK_UP,
  BUTTON_RSTICK_DOWN,
  BUTTON_RSTICK_LEFT,
  BUTTON_RSTICK_RIGHT,
  MAX_BUTTON_ICONS
};
#endif // BUTTON_ICONS

class CFont {
#ifdef MORE_LANGUAGES
  static int16 Size[LANGSET_MAX][MAX_FONTS][210];
  static uint8 LanguageSet;
  static int32 Slot;
  // The Japanese font is only usable when the install has models/fonts_j.txd.
  // Without it the Latin font is loaded and Japanese text is not printed as
  // blank, one warning says why.
  static bool JapaneseFontLoaded;
#else
  static int16 Size[MAX_FONTS][210];
#endif
  // Whether the bitmap font of the current language came up: its texture is in
  // the file the language names. A language with no bitmap font of its own, or
  // one whose file is not there, cannot be drawn with it.
  static bool BitmapFontLoaded;
  // Whether the current language is the Japanese one, whatever font draws it.
  static bool JapaneseLanguage;
  static bool16 NewLine;

public:
  static CSprite2d Sprite[MAX_FONT_SPRITES];
  // The Latin font1 of models/fonts.txd, loaded once for every language: the
  // HUD's numbers and icons are drawn with it whatever atlas the language is
  // drawn with, because they are the same numbers and arrows in every language.
  static CSprite2d HudSprite;
  static int32 HudSlot;
  static CFontDetails Details;
  static CFontRenderState RenderState;

#ifdef BUTTON_ICONS
  static int32 ButtonsSlot;
  static CSprite2d ButtonSprite[MAX_BUTTON_ICONS];
  static int PS2Symbol;

  static void LoadButtons(const char *txdPath);
  static void DrawButton(float x, float y);
#endif // BUTTON_ICONS

  static void Initialise(void);
  static void Shutdown(void);
  static void InitPerFrame(void);
  // latinGlyph: the character is an ASCII one of a Japanese line, which is
  // drawn from the Latin font of the string rather than from the atlas.
  static void PrintChar(float x, float y, wchar c, bool latinGlyph = false);
  static void PrintString(float x, float y, wchar *s);
#ifdef XBOX_SUBTITLES
  static void PrintStringFromBottom(float x, float y, wchar *str);
  static void PrintOutlinedString(float x, float y, wchar *str,
                                  float outlineStrength, bool fromBottom,
                                  CRGBA outlineColor);
#endif
  static int GetNumberLines(float xstart, float ystart, wchar *s);
  static void GetTextRect(CRect *rect, float xstart, float ystart, wchar *s);
  // #ifdef MORE_LANGUAGES
  //	static bool PrintString(float x, float y, wchar *start, wchar* &end,
  //float spwidth, float japX); #else
  static void PrintString(float x, float y, uint32, wchar *start, wchar *end,
                          float spwidth);
  // #endif
  static void PrintStringFromBottom(float x, float y, wchar *str);
  static float GetCharacterWidth(wchar c);
  static float GetCharacterSize(wchar c);
  static float GetStringWidth(wchar *s, bool spaces = false);
#ifdef MORE_LANGUAGES
  static float GetStringWidth_Jap(wchar *s);
#endif
  static uint16 *GetNextSpace(wchar *s);
  // #ifdef MORE_LANGUAGES
  //	static uint16 *ParseToken(wchar *s, bool japShit = false);
  // #else
  static uint16 *ParseToken(wchar *s);
  static uint16 *ParseToken(wchar *s, CRGBA &color, bool &flash, bool &bold);
  // #endif
  static void DrawFonts(void);
  static void RenderFontBuffer(void);
  static uint16 character_code(uint8 c);

  static void SetScale(float x, float y);
  static void SetSlantRefPoint(float x, float y);
  static void SetSlant(float s);
  static void SetJustifyOn(void);
  static void SetJustifyOff(void);
  static void SetRightJustifyOn(void);
  static void SetRightJustifyOff(void);
  static void SetCentreOn(void);
  static void SetCentreOff(void);
  static void SetWrapx(float x);
  static void SetCentreSize(float s);
  static void SetBackgroundOn(void);
  static void SetBackgroundOff(void);
  static void SetBackGroundOnlyTextOn(void);
  static void SetBackGroundOnlyTextOff(void);
  static void SetPropOn(void);
  static void SetPropOff(void);
  static void SetFontStyle(int16 style);
  // Draws the strings printed while this is on with the bitmap font of the
  // game, whatever [Display] FontStyle says. The HUD sets it around the block
  // of numbers and icons of the top right of the screen: the money, the health
  // and armour, the ammo, the clock and the wanted stars, whose star is the
  // bitmap glyph of '>' and whose characters no language translates.
  static void SetBitmapTextOnly(bool on);
  // The zone label of the HUD is set in the cursive face of the text font, the
  // `zone` style, whatever the body text is set in.
  static void SetZoneText(bool on);
  static void SetRightJustifyWrap(float wrap);
  static void SetAlphaFade(float fade);
  static void SetDropShadowPosition(int16 pos);
  static void SetBackgroundColor(CRGBA col);
  static void SetColor(CRGBA col);
  static void SetDropColor(CRGBA col);
  static wchar FindNewCharacter(wchar c);
  static void FilterOutTokensFromString(wchar *);
#ifdef MORE_LANGUAGES
  static void ReloadFonts(uint8 set);
  // The font a language wants, which is the Latin set unless the language has
  // its own textures.
  static uint8 LanguageSetForLanguage(int8 language);
  static bool JapaneseFontAvailable(void);

  // japanese stuff
  static void PrintStringJapanese(float x, float y, wchar *s);
  static float JapaneseLineWidth(wchar *s, wchar *end);
  static bool IsJapaneseNoLineStart(wchar c);
  static bool IsJapaneseNoLineEnd(wchar c);
  // The language, not the font that draws it: a Japanese game formats its
  // numbers and its stats the Japanese way whether it is drawn with its atlas
  // or with the text font.
  static bool IsJapanese() { return JapaneseLanguage; }
  // Whether a line of this text breaks between characters instead of between
  // words: the CJK scripts have no spaces to break at.
  static bool UsesCJKLayout(void);
#endif
  // Whether the bitmap font of the current language can be drawn at all: the
  // language names one, and its texture is in the file it names. This is what
  // greys out the bitmap choice of the menu.
  static bool BitmapFontUsable(void);
  // The advance the bitmap font gives a character, in design units, or -1 when
  // it has no glyph for it. `ttfStyle` is one of the TTF_STYLE_* of the text
  // font, which says which table of the bitmap font it stands in for.
  static float BitmapCharAdvance(wchar c, int ttfStyle);
};

#endif // __GTA_FONT_H__
