#include "common.h"

#include "FileMgr.h"
#include "Font.h"
#include "Frontend.h"
#include "Sprite2d.h"
#include "TxdStore.h"
#include "Timer.h"

void AsciiToUnicode(const char *src, wchar *dst) {
  while ((*dst++ = (unsigned char)*src++) != '\0')
    ;
}

void UnicodeStrcat(wchar *dst, wchar *append) {
  UnicodeStrcpy(&dst[UnicodeStrlen(dst)], append);
}

void UnicodeStrcpy(wchar *dst, const wchar *src) {
  while ((*dst++ = *src++) != '\0')
    ;
}

int UnicodeStrlen(const wchar *str) {
  int len;
  for (len = 0; *str != '\0'; len++, str++)
    ;
  return len;
}

void UnicodeMakeUpperCase(wchar *dst,
                          const wchar *src) // idk what to do with it, seems to
                                            // be incorrect implementation by R*
{
  while (*src != '\0') {
    if (*src < 'a' || *src > 'z')
      *dst = *src;
    else
      *dst = *src - 32;
    dst++;
    src++;
  }
  *dst = '\0';
}

CFontDetails CFont::Details;
bool16 CFont::NewLine;
CSprite2d CFont::Sprite[MAX_FONT_SPRITES];
CFontRenderState CFont::RenderState;

#ifdef MORE_LANGUAGES
uint8 CFont::LanguageSet = FONT_LANGSET_EFIGS;
int32 CFont::Slot = -1;
bool CFont::JapaneseFontLoaded = false;
#define JAP_TERMINATION (0x8000 | '~')

// The cell size of the Japanese font in the pixels of the reference texture
// (models/fonts_j.txd, 1024x512). Only the shape of a cell matters: the
// corners are turned into texture coordinates by the grid size.
#define JP_FONT_CELL_W (1024.0f / JP_FONT_CELLS_X)
#define JP_FONT_CELL_H (512.0f / JP_FONT_CELLS_Y)

int16 CFont::Size[LANGSET_MAX][MAX_FONTS][210] = {
    {
#else
int16 CFont::Size[MAX_FONTS][210] = {
#endif
        {// FONT2 EFIGS
         // SPC,!,         $,  %,  &,  ',  [,  ],      +,  ,   -,  .,
         12, 9, 22, 17, 19, 19, 25, 4, 33, 33, 25, 35, 11, 10, 6, 33,
         // 0, 1,  2,  3,  4,  5,  6,  7,  8,  9,  :,                 ??,
         18, 10, 17, 17, 17, 17, 17, 15, 12, 16, 5, 30, 30, 30, 30, 30,
         //   A,  B,  C,  D,  E,  F,  G,  H,  I,  J,  K,  L,  M,  N,  O,
         12, 16, 19, 16, 19, 18, 18, 17, 22, 11, 17, 18, 18, 30, 22, 19,
// P, Q,  R,  S,  T,  U,  V,  W,  X,  Y,  Z, ??, ??, ??,  �,  \,
#ifdef FIX_BUGS
         22, 19, 19, 20, 18, 19, 19, 29, 19, 18, 19, 19, 33, 33, 10, 19,
#else
     22, 19, 19, 20, 18, 19, 19, 29, 19, 18, 19, 19, 33, 33, 19, 19,
#endif
         //??,a,  b,  c,  d,  e,  f,  g,  h,  i,  j,  k,  l,  m,  n,  o,
         12, 14, 11, 11, 16, 11, 12, 14, 14, 10, 13, 12, 10, 19, 18, 12,
         // p, q,  r,  s,  t,  u,  v,  w,  x,  y,  z, ??, ??, ??, ??, ??,
         16, 13, 13, 11, 12, 15, 12, 15, 13, 12, 12, 37, 33, 37, 35, 37,
         // �, �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,
         16, 16, 16, 16, 33, 17, 18, 18, 18, 18, 11, 11, 11, 11, 19, 19,
         // �, �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,
         19, 19, 19, 19, 19, 19, 15, 14, 14, 14, 14, 20, 14, 11, 11, 11,
// �, �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,
#ifdef FIX_BUGS
         11, 10, 10, 10, 10, 12, 12, 12, 12, 15, 15, 15, 15, 22, 18, 21,
#else
     11, 10, 10, 10, 10, 12, 12, 12, 12, 15, 15, 15, 15, 24, 18, 21,
#endif
         // i,BLANKS
         10, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19,
         19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19,
         19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19,
         19, 19, 19, 19, 19, 19, 19, 19, 19, 19,
         // space, unprop
         19, 16},
        {// FONT1 EFIGS
         // Characters with a '2' refer to the Pricedown font.
         // Characters that are referred as '*I' are characters that contain
         // icons for PS2/XBOX, but contain regular characters on PC in order to
         // display them properly in the Keyboard controls menu.
         //! 2,!, *I,(R),  $,  %,  &,  ',  [,  ], *I,  +,  ,   -,  ., *I,
         15, 7, 31, 25, 20, 23, 21, 7, 11, 10, 26, 14, 6, 12, 6, 26,
         // 0, 1,  2,  3,  4,  5,  6,  7,  8,  9,  :, *I, *I, *I, *I,  ?,
         20, 7, 20, 20, 21, 20, 20, 19, 21, 20, 8, 30, 24, 30, 24, 19,
         // TM,A,  B,  C,  D,  E,  F,  G,  H,  I,  J,  K,  L,  M,  N,  O,
         20, 22, 22, 21, 22, 18, 18, 22, 22, 9, 14, 21, 18, 27, 21, 24,
// P, Q,  R,  S,  T,  U,  V,  W,  X,  Y,  Z, *I,  \, *I,  �,  �,
#ifdef FIX_BUGS
         22, 22, 23, 20, 19, 23, 22, 31, 23, 23, 21, 25, 13, 30, 7, 19,
#else
     22, 22, 23, 20, 19, 23, 22, 31, 23, 23, 21, 25, 13, 30, 10, 19,
#endif
         //(C),a, b,  c,  d,  e,  f,  g,  h,  i,  j,  k,  l,  m,  n,  o,
         10, 17, 17, 16, 17, 17, 11, 17, 17, 7, 7, 18, 7, 25, 17, 17,
         // p, q,  r,  s,  t,  u,  v,  w,  x,  y,  z, *I, *I, $2, (2, )2,
         17, 17, 11, 17, 11, 17, 18, 25, 19, 18, 17, 28, 26, 20, 15, 15,
         // �, �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,
         20, 20, 20, 20, 29, 22, 19, 19, 19, 19, 9, 9, 9, 9, 23, 23,
         // �, �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,
         23, 23, 24, 24, 24, 24, 20, 19, 17, 17, 17, 30, 16, 17, 17, 17,
// �, �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,
#ifdef FIX_BUGS
         17, 11, 11, 15, 12, 17, 17, 17, 17, 17, 17, 17, 17, 21, 17, 19,
#else
     17, 11, 11, 15, 12, 17, 17, 17, 17, 17, 17, 17, 17, 19, 20, 20,
#endif
         // 02,12,22, 32, 42, 52, 62, 72, 82, 92, :2, A2, B2, C2, D2, E2,
         20, 18, 19, 19, 21, 19, 19, 19, 19, 19, 16, 19, 19, 19, 20, 19,
         // F2,G2,H2, I2, J2, K2, L2, M2, N2, O2, P2, Q2, R2, S2, T2, U2,
         16, 19, 19, 9, 19, 20, 14, 29, 19, 19, 19, 19, 19, 19, 21, 19,
         // V2,W2,X2, Y2, Z2, �2, �2, �2, �2, �2, �2, �2, �2, �2, �2, �2,
         20, 32, 20, 19, 19, 19, 19, 19, 19, 29, 19, 19, 19, 19, 19, 9,
// �2,�2,�2, �2, �2, �2, �2, �2, �2, �2, �2, �2, �2, �2, '2, .2,
#ifdef FIX_BUGS
         9, 9, 9, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 10, 9,
#else
     9, 9, 9, 19, 19, 19, 19, 19, 19, 19, 19, 19, 21, 21, 10, 9,
#endif
         // space, unprop
         10, 20}

#ifdef MORE_LANGUAGES
    },
    {
        {5,  9,  9,  0,  17, 17, 23, 3,  21, 18, 0,  8,  3,  8,  3,  0,  16, 9,
         16, 16, 15, 19, 15, 14, 17, 17, 4,  4,  0,  0,  0,  17, 19, 17, 19, 15,
         21, 18, 19, 16, 21, 13, 15, 21, 20, 28, 21, 18, 22, 17, 21, 20, 18, 18,
         20, 26, 22, 18, 18, 0,  8,  0,  9,  8,  0,  14, 11, 12, 16, 11, 13, 13,
         15, 10, 14, 15, 11, 21, 17, 10, 20, 15, 12, 12, 16, 17, 13, 16, 13, 21,
         11, 0,  0,  0,  0,  0,  20, 19, 19, 22, 27, 15, 18, 18, 20, 26, 21, 23,
         17, 22, 21, 17, 26, 25, 26, 17, 20, 26, 17, 16, 11, 12, 13, 21, 11, 17,
         17, 12, 21, 17, 17, 15, 24, 16, 10, 20, 23, 16, 7,  9,  16, 23, 12, 11,
         0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
         0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
         0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,
         0,  0,  0,  0,  0,  0,  0,  0,  0,  19, 19, 16},
        {11, 5,  10, 15, 19, 22, 20, 5,  9,  8,  11, 12, 5,  12, 6,  12, 19, 5,
         18, 19, 20, 18, 19, 18, 20, 19, 5,  6,  26, 12, 30, 19, 23, 21, 20, 20,
         20, 16, 16, 21, 19, 5,  13, 19, 16, 24, 20, 21, 20, 21, 20, 19, 17, 20,
         21, 30, 22, 21, 20, 25, 13, 30, 5,  9,  10, 15, 15, 14, 15, 16, 10, 15,
         15, 5,  5,  15, 5,  23, 15, 16, 15, 15, 9,  16, 10, 15, 17, 24, 18, 15,
         15, 27, 5,  19, 2,  2,  20, 20, 16, 23, 30, 19, 20, 20, 21, 24, 19, 19,
         20, 23, 22, 19, 27, 29, 25, 20, 20, 28, 24, 16, 16, 14, 19, 25, 16, 16,
         16, 17, 19, 16, 16, 17, 25, 19, 15, 23, 26, 21, 16, 14, 22, 20, 16, 19,
         15, 14, 15, 16, 17, 15, 15, 15, 15, 15, 7,  15, 15, 15, 15, 15, 13, 15,
         15, 7,  15, 16, 13, 23, 15, 15, 15, 15, 15, 15, 17, 15, 16, 24, 17, 17,
         17, 15, 15, 13, 20, 23, 15, 17, 17, 16, 24, 15, 15, 15, 23, 18, 15, 23,
         26, 23, 16, 15, 23, 15, 15, 19, 2,  2,  10, 20},
    },
    {{// FONT2 EFIGS
      // SPC,!,         $,  %,  &,  ',  [,  ],      +,  ,   -,  .,
      12, 9, 22, 17, 19, 19, 25, 4, 33, 33, 25, 35, 11, 10, 6, 33,
      // 0, 1,  2,  3,  4,  5,  6,  7,  8,  9,  :,                 ??,
      18, 10, 17, 17, 17, 17, 17, 15, 12, 16, 5, 30, 30, 30, 30, 30,
      //   A,  B,  C,  D,  E,  F,  G,  H,  I,  J,  K,  L,  M,  N,  O,
      12, 16, 19, 16, 19, 18, 18, 17, 22, 11, 17, 18, 18, 30, 22, 19,
      // P, Q,  R,  S,  T,  U,  V,  W,  X,  Y,  Z, ??, ??, ??,  �,  \,
      22, 19, 19, 20, 18, 19, 19, 29, 19, 18, 19, 19, 33, 33, 10, 19,
      //??,a,  b,  c,  d,  e,  f,  g,  h,  i,  j,  k,  l,  m,  n,  o,
      12, 14, 11, 11, 16, 11, 12, 14, 14, 10, 13, 12, 10, 19, 18, 12,
      // p, q,  r,  s,  t,  u,  v,  w,  x,  y,  z, ??, ??, ??, ??, ??,
      16, 13, 13, 11, 12, 15, 12, 15, 13, 12, 12, 37, 33, 37, 35, 37,
      // �, �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,
      16, 16, 16, 16, 33, 17, 18, 18, 18, 18, 11, 11, 11, 11, 19, 19,
      // �, �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,
      19, 19, 19, 19, 19, 19, 15, 14, 14, 14, 14, 20, 14, 11, 11, 11,
      // �, �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,
      11, 10, 10, 10, 10, 12, 12, 12, 12, 15, 15, 15, 15, 22, 18, 21,
      // i,BLANKS
      10, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19,
      19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19,
      19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19,
      19, 19, 19, 19, 19, 19, 19, 19, 19, 19,
      // space, unprop
      19, 16},
     {// FONT1 EFIGS
      // Characters with a '2' refer to the Pricedown font.
      // Characters that are referred as '*I' are characters that contain icons
      // for PS2/XBOX, but contain regular characters on PC in order to display
      // them properly in the Keyboard controls menu.
      //! 2,!, *I,(R),  $,  %,  &,  ',  [,  ], *I,  +,  ,   -,  ., *I,
      15, 7, 31, 25, 20, 23, 21, 7, 11, 10, 26, 14, 6, 12, 6, 26,
      // 0, 1,  2,  3,  4,  5,  6,  7,  8,  9,  :, *I, *I, *I, *I,  ?,
      20, 7, 20, 20, 21, 20, 20, 19, 21, 20, 8, 30, 24, 30, 24, 19,
      // TM,A,  B,  C,  D,  E,  F,  G,  H,  I,  J,  K,  L,  M,  N,  O,
      20, 22, 22, 21, 22, 18, 18, 22, 22, 9, 14, 21, 18, 27, 21, 24,
      // P, Q,  R,  S,  T,  U,  V,  W,  X,  Y,  Z, *I,  \, *I,  �,  �,
      22, 22, 23, 20, 19, 23, 22, 31, 23, 23, 21, 25, 13, 30, 7, 19,
      //(C),a, b,  c,  d,  e,  f,  g,  h,  i,  j,  k,  l,  m,  n,  o,
      10, 17, 17, 16, 17, 17, 11, 17, 17, 7, 7, 18, 7, 25, 17, 17,
      // p, q,  r,  s,  t,  u,  v,  w,  x,  y,  z, *I, *I, $2, (2, )2,
      17, 17, 11, 17, 11, 17, 18, 25, 19, 18, 17, 28, 26, 20, 15, 15,
      // �, �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,
      20, 20, 20, 20, 29, 22, 19, 19, 19, 19, 9, 9, 9, 9, 23, 23,
      // �, �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,
      23, 23, 24, 24, 24, 24, 20, 19, 17, 17, 17, 30, 16, 17, 17, 17,
      // �, �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,  �,
      17, 11, 11, 15, 12, 17, 17, 17, 17, 17, 17, 17, 17, 21, 17, 19,
      // 02,12,22, 32, 42, 52, 62, 72, 82, 92, :2, A2, B2, C2, D2, E2,
      20, 18, 19, 19, 21, 19, 19, 19, 19, 19, 16, 19, 19, 19, 20, 19,
      // F2,G2,H2, I2, J2, K2, L2, M2, N2, O2, P2, Q2, R2, S2, T2, U2,
      16, 19, 19, 9, 19, 20, 14, 29, 19, 19, 19, 19, 19, 19, 21, 19,
      // V2,W2,X2, Y2, Z2, �2, �2, �2, �2, �2, �2, �2, �2, �2, �2, �2,
      20, 32, 20, 19, 19, 19, 19, 19, 19, 29, 19, 19, 19, 19, 19, 9,
      // �2,�2,�2, �2, �2, �2, �2, �2, �2, �2, �2, �2, �2, �2, '2, .2,
      9, 9, 9, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 19, 10, 9,
      // space, unprop
      10, 20}}
#endif
};

#ifdef MORE_LANGUAGES
// The font texture of a language set and the file it comes from. The Russian
// and Polish sets are extra files next to the Latin one; the Japanese set is
// the atlas the Japanese install ships, which holds the Latin range and the
// Japanese glyphs in one image and has no font2 at all.
struct FontLanguage {
  const char *file;
};

static FontLanguage FontLanguageFor(uint8 set) {
  switch (set) {
  case FONT_LANGSET_RUSSIAN:
    return {"MODELS/FONTS_R.TXD"};
  case FONT_LANGSET_POLISH:
    return {"MODELS/FONTS_P.TXD"};
  case FONT_LANGSET_EFIGS:
  default:
    return {"MODELS/FONTS.TXD"};
  }
}

// LoadTxd waits for a file forever when it cannot open it, and a set whose
// texture this install does not have must not hang the game, so every path is
// asked for first.
static bool FontFileExists(const char *path) {
  int file = CFileMgr::OpenFile(path, "rb");
  if (file == 0)
    return false;
  CFileMgr::CloseFile(file);
  return true;
}

// The sprite a style prints through. The Japanese install has no font2: its
// atlas is both the text font and the bank font, and the standard font it ships
// is the one the Latin game uses.
static void SetFontSprites(bool japanese) {
  if (japanese) {
    CFont::Sprite[FONT_BANK].SetTexture("fontJAP", "fontJAPm");
    CFont::Sprite[FONT_STANDARD].SetTexture("font1", "font1m");
    CFont::Sprite[FONT_JAPANESE].SetTexture("fontJAP", "fontJAPm");
  } else {
    CFont::Sprite[FONT_BANK].SetTexture("font2", "font2m");
    CFont::Sprite[FONT_STANDARD].SetTexture("font1", "font1m");
  }
}

// The Japanese atlas, out of the extra models/fonts_j.txd when an install has
// one and out of the models/fonts.txd the converter patches otherwise. Returns
// false when neither has a fontJAP texture in it.
static bool LoadJapaneseAtlas(int slot) {
  const char *path = FontFileExists("MODELS/FONTS_J.TXD") ? "MODELS/FONTS_J.TXD"
                                                          : "MODELS/FONTS.TXD";
  if (!FontFileExists(path))
    return false;

  CTxdStore::LoadTxd(slot, path);
  CTxdStore::SetCurrentTxd(slot);
  CFont::Sprite[FONT_JAPANESE].SetTexture("fontJAP", "fontJAPm");
  if (CFont::Sprite[FONT_JAPANESE].m_pTexture != nil) {
    SetFontSprites(true);
    return true;
  }

  CFont::Sprite[FONT_JAPANESE].Delete();
  CTxdStore::RemoveTxd(slot);
  WARN("fonts: %s has no fontJAP, the Latin fonts are used instead", path);
  return false;
}

// Loads a language set into the slot and reports the set that is really there,
// which is the Latin one whenever the requested textures are not.
static uint8 LoadFonts(int slot, uint8 set, bool &japanese) {
  japanese = false;
  if (set == FONT_LANGSET_JAPANESE) {
    if (LoadJapaneseAtlas(slot)) {
      japanese = true;
      return set;
    }
    set = FONT_LANGSET_EFIGS;
  }

  FontLanguage font = FontLanguageFor(set);
  if (!FontFileExists(font.file)) {
    if (set != FONT_LANGSET_EFIGS)
      WARN("fonts: %s is missing, the Latin fonts are used instead", font.file);
    set = FONT_LANGSET_EFIGS;
    font = FontLanguageFor(set);
  }
  if (!FontFileExists(font.file))
    return set;

  CTxdStore::LoadTxd(slot, font.file);
  CTxdStore::SetCurrentTxd(slot);
  SetFontSprites(false);
  return set;
}
#endif

wchar foreign_table[128] = {
    0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
    0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
    0,   0,   0,   176, 0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
    0,   0,   0,   0,   0,   0,   0,   177, 0,   0,   0,   0,   0,   95,  0,
    0,   0,   0,   175, 128, 129, 130, 0,   131, 0,   132, 133, 134, 135, 136,
    137, 138, 139, 140, 141, 0,   173, 142, 143, 144, 0,   145, 0,   0,   146,
    147, 148, 149, 0,   0,   150, 151, 152, 153, 0,   154, 0,   155, 156, 157,
    158, 159, 160, 161, 162, 163, 164, 0,   174, 165, 166, 167, 0,   168, 0,
    0,   169, 170, 171, 172, 0,   0,   0,
};

union tFontRenderStatePointer {
  CFontRenderState *pRenderState;
  wchar *pStr;

  void Align() {
    if ((uintptr)pStr % 4)
      pStr++;
  }
};

tFontRenderStatePointer FontRenderStatePointer;
uint8 FontRenderStateBuf[1024];

#ifdef BUTTON_ICONS
CSprite2d CFont::ButtonSprite[MAX_BUTTON_ICONS];
int CFont::PS2Symbol = BUTTON_NONE;
int CFont::ButtonsSlot = -1;
#endif // BUTTON_ICONS

void CFont::Initialise(void) {
  int slot;

  slot = CTxdStore::AddTxdSlot("fonts");
#ifdef MORE_LANGUAGES
  Slot = slot;
  LanguageSet = LanguageSetForLanguage(FrontEndMenuManager.m_PrefsLanguage);
  CTxdStore::AddRef(slot);
  CTxdStore::PushCurrentTxd();
  LanguageSet = LoadFonts(slot, LanguageSet, JapaneseFontLoaded);
  if (JapaneseFontLoaded)
    INFO("fonts: the Japanese atlas is loaded, %d by %d glyph cells",
         JP_FONT_CELLS_X, JP_FONT_CELLS_Y);
#else
  CTxdStore::LoadTxd(slot, "MODELS/FONTS.TXD");
  CTxdStore::AddRef(slot);
  CTxdStore::PushCurrentTxd();
  CTxdStore::SetCurrentTxd(slot);
  Sprite[0].SetTexture("font2", "font2m");
  Sprite[1].SetTexture("font1", "font1m");
#endif
  SetScale(1.0f, 1.0f);
  SetSlantRefPoint(SCREEN_WIDTH, 0.0f);
  SetSlant(0.0f);
  SetColor(CRGBA(255, 255, 255, 0));
  SetJustifyOff();
  SetCentreOff();
  SetWrapx(SCREEN_WIDTH);
  SetCentreSize(SCREEN_WIDTH);
  SetBackgroundOff();
  SetBackgroundColor(CRGBA(128, 128, 128, 128));
  SetBackGroundOnlyTextOff();
  SetPropOn();
  SetFontStyle(FONT_BANK);
  SetRightJustifyWrap(0.0f);
  SetAlphaFade(255.0f);
  SetDropShadowPosition(0);
  CTxdStore::PopCurrentTxd();

#if !defined(GAMEPAD_MENU) && defined(BUTTON_ICONS)
  // loaded in CMenuManager with GAMEPAD_MENU defined
  LoadButtons("MODELS/X360BTNS.TXD");
#endif
}

#ifdef BUTTON_ICONS
void CFont::LoadButtons(const char *txdPath) {
  if (int file = CFileMgr::OpenFile(txdPath)) {
    CFileMgr::CloseFile(file);
    if (ButtonsSlot == -1)
      ButtonsSlot = CTxdStore::AddTxdSlot("buttons");
    else {
      for (int i = 0; i < MAX_BUTTON_ICONS; i++)
        ButtonSprite[i].Delete();
      CTxdStore::RemoveTxd(ButtonsSlot);
    }
    CTxdStore::LoadTxd(ButtonsSlot, txdPath);
    CTxdStore::AddRef(ButtonsSlot);
    CTxdStore::PushCurrentTxd();
    CTxdStore::SetCurrentTxd(ButtonsSlot);
    ButtonSprite[BUTTON_UP].SetTexture("thumblyu");
    ButtonSprite[BUTTON_DOWN].SetTexture("thumblyd");
    ButtonSprite[BUTTON_LEFT].SetTexture("thumblxl");
    ButtonSprite[BUTTON_RIGHT].SetTexture("thumblxr");
    ButtonSprite[BUTTON_CROSS].SetTexture("cross");
    ButtonSprite[BUTTON_CIRCLE].SetTexture("circle");
    ButtonSprite[BUTTON_SQUARE].SetTexture("square");
    ButtonSprite[BUTTON_TRIANGLE].SetTexture("triangle");
    ButtonSprite[BUTTON_L1].SetTexture("l1");
    ButtonSprite[BUTTON_L2].SetTexture("l2");
    ButtonSprite[BUTTON_L3].SetTexture("l3");
    ButtonSprite[BUTTON_R1].SetTexture("r1");
    ButtonSprite[BUTTON_R2].SetTexture("r2");
    ButtonSprite[BUTTON_R3].SetTexture("r3");
    ButtonSprite[BUTTON_RSTICK_UP].SetTexture("thumbryu");
    ButtonSprite[BUTTON_RSTICK_DOWN].SetTexture("thumbryd");
    ButtonSprite[BUTTON_RSTICK_LEFT].SetTexture("thumbrxl");
    ButtonSprite[BUTTON_RSTICK_RIGHT].SetTexture("thumbrxr");
    CTxdStore::PopCurrentTxd();
  } else {
    if (ButtonsSlot != -1) {
      for (int i = 0; i < MAX_BUTTON_ICONS; i++)
        ButtonSprite[i].Delete();
      CTxdStore::RemoveTxdSlot(ButtonsSlot);
      ButtonsSlot = -1;
    }
  }
}
#endif // BUTTON_ICONS

#ifdef MORE_LANGUAGES
uint8 CFont::LanguageSetForLanguage(int8 language) {
  switch (language) {
  case CMenuManager::LANGUAGE_RUSSIAN:
    return FONT_LANGSET_RUSSIAN;
  case CMenuManager::LANGUAGE_POLISH:
    return FONT_LANGSET_POLISH;
  case CMenuManager::LANGUAGE_JAPANESE:
    return FONT_LANGSET_JAPANESE;
  default:
    return FONT_LANGSET_EFIGS;
  }
}

void CFont::ReloadFonts(uint8 set) {
  if (Slot == -1) {
    LanguageSet = FONT_LANGSET_EFIGS;
    return;
  }

  for (int i = 0; i < MAX_FONT_SPRITES; i++)
    Sprite[i].Delete();
  CTxdStore::PushCurrentTxd();
  CTxdStore::RemoveTxd(Slot);
  LanguageSet = LoadFonts(Slot, set, JapaneseFontLoaded);
  CTxdStore::PopCurrentTxd();

  if (JapaneseFontLoaded)
    INFO("fonts: the Japanese atlas is loaded, %d by %d glyph cells",
         JP_FONT_CELLS_X, JP_FONT_CELLS_Y);
}
#endif

void CFont::Shutdown(void) {
#ifdef BUTTON_ICONS
  if (ButtonsSlot != -1) {
    for (int i = 0; i < MAX_BUTTON_ICONS; i++)
      ButtonSprite[i].Delete();
    CTxdStore::RemoveTxdSlot(ButtonsSlot);
    ButtonsSlot = -1;
  }
#endif
  for (int i = 0; i < MAX_FONT_SPRITES; i++)
    Sprite[i].Delete();
#ifdef MORE_LANGUAGES
  CTxdStore::RemoveTxdSlot(Slot);
  Slot = -1;
#else
  CTxdStore::RemoveTxdSlot(CTxdStore::FindTxdSlot("fonts"));
#endif
}

void CFont::InitPerFrame(void) {
  RenderState.style = -1;
  Details.anonymous_25 = 0;
  FontRenderStatePointer.pRenderState = (CFontRenderState *)FontRenderStateBuf;
  SetDropShadowPosition(0);
  NewLine = false;
#ifdef BUTTON_ICONS
  PS2Symbol = BUTTON_NONE;
#endif
}

#ifdef BUTTON_ICONS
void CFont::DrawButton(float x, float y) {
  if (x <= 0.0f || x > SCREEN_WIDTH || y <= 0.0f || y > SCREEN_HEIGHT)
    return;

  if (PS2Symbol != BUTTON_NONE) {
    CRect rect;
    rect.left = x;
    rect.top = RenderState.scaleY + RenderState.scaleY + y;
    rect.right = RenderState.scaleY * 17.0f + x;
    rect.bottom = RenderState.scaleY * 19.0f + y;

    int vertexAlphaState;
    void *raster;
    RwRenderStateGet(rwRENDERSTATEVERTEXALPHAENABLE, &vertexAlphaState);
    RwRenderStateGet(rwRENDERSTATETEXTURERASTER, &raster);
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
    if (RenderState.bIsShadow)
      ButtonSprite[PS2Symbol].Draw(rect, RenderState.color);
    else
      ButtonSprite[PS2Symbol].Draw(rect,
                                   CRGBA(255, 255, 255, RenderState.color.a));
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, raster);
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)vertexAlphaState);
  }
}
#endif

void CFont::PrintChar(float x, float y, wchar c) {
  bool bDontPrint = false;
  if (x <= 0.0f || x > SCREEN_WIDTH || y <= 0.0f ||
      y > SCREEN_HEIGHT) // BUG: game uses SCREENW again
    return;

  bDontPrint = c == '\0';
#ifdef MORE_LANGUAGES
  if (IsJapaneseFont()) {
    // A Japanese character is a cell of the atlas, so the whole glyph is the
    // rectangle below and its corners are the cell's own borders: nothing here
    // comes from the Latin 16x12.8 grid.
    if (bDontPrint || c >= JP_FONT_CELLS_X * JP_FONT_CELLS_Y)
      return;
    int col = c % JP_FONT_CELLS_X;
    int row = c / JP_FONT_CELLS_X;
    float u0 = (float)col / JP_FONT_CELLS_X;
    float u1 = (float)(col + 1) / JP_FONT_CELLS_X;
    float v0 = (float)row / JP_FONT_CELLS_Y;
    float v1 = (float)(row + 1) / JP_FONT_CELLS_Y;
    CSprite2d::AddToBuffer(
        CRect(x, y, x + JP_FONT_CELL_W * RenderState.scaleX,
              y + JP_FONT_CELL_H * RenderState.scaleY * 0.5f),
        RenderState.color, u0, v0, u1, v0, u0, v1, u1, v1);
    return;
  }
#endif

  float w = GetCharacterWidth(c) / 32.0f;
  if (Details.bFontHalfTexture && c == 208)
    c = '\0';
  float xoff = c % 16;
  float yoff = c / 16;

  if (RenderState.style == FONT_BANK || RenderState.style == FONT_STANDARD) {
    if (bDontPrint)
      return;
    if (RenderState.slant == 0.0f) {
#ifdef FIX_BUGS
      if (c < 192) {
#else
      if (c < 193) {
#endif
        CSprite2d::AddToBuffer(
            CRect(x, y, x + 32.0f * RenderState.scaleX * 1.0f,
                  y + 40.0f * RenderState.scaleY * 0.5f),
            RenderState.color, xoff / 16.0f, yoff / 12.8f + 0.0021f,
            (xoff + 1.0f) / 16.0f - 0.001f, yoff / 12.8f + 0.0021f,
            xoff / 16.0f, (yoff + 1.0f) / 12.8f - 0.0021f,
            (xoff + 1.0f) / 16.0f - 0.001f, (yoff + 1.0f) / 12.8f - 0.0021f);
      } else {
        CSprite2d::AddToBuffer(
            CRect(x, y, x + 32.0f * RenderState.scaleX * 1.0f,
                  y + 33.0f * RenderState.scaleY * 0.5f),
            RenderState.color, xoff / 16.0f, yoff / 12.8f + 0.0021f,
            (xoff + 1.0f) / 16.0f - 0.001f, yoff / 12.8f + 0.0021f,
            xoff / 16.0f, (yoff + 1.0f) / 12.8f - 0.017f,
            (xoff + 1.0f) / 16.0f - 0.001f, (yoff + 1.0f) / 12.8f - 0.017f);
      }
    } else
      CSprite2d::AddToBuffer(
          CRect(x, y, x + 32.0f * RenderState.scaleX * 1.0f,
                y + 40.0f * RenderState.scaleY * 0.5f),
          RenderState.color, xoff / 16.0f, yoff / 12.8f + 0.00055f,
          (xoff + 1.0f) / 16.0f - 0.001f, yoff / 12.8f + 0.0021f + 0.01f,
          xoff / 16.0f, (yoff + 1.0f) / 12.8f - 0.009f,
          (xoff + 1.0f) / 16.0f - 0.001f,
          (yoff + 1.0f) / 12.8f - 0.0021f + 0.01f);
#ifdef MORE_LANGUAGES
    /*}else if (IsJapaneseFont()) {
            if (Details.dropShadowPosition != 0) {
                    CSprite2d::AddSpriteToBank(Details.bank + Details.style,
       // BUG: game doesn't add bank CRect(x +
       SCREEN_SCALE_X(Details.dropShadowPosition), y +
       SCREEN_SCALE_Y(Details.dropShadowPosition), x +
       SCREEN_SCALE_X(Details.dropShadowPosition) + 32.0f * Details.scaleX
       * 1.0f, y + SCREEN_SCALE_Y(Details.dropShadowPosition) + 40.0f *
       Details.scaleY / 2.75f), Details.dropColor, xoff * w / 1024.0f, yoff
       / 25.6f, xoff * w / 1024.0f + (1.0f / 48.0f) - 0.001f, yoff / 25.6f, xoff
       * w / 1024.0f, (yoff + 1.0f) / 25.6f, xoff * w / 1024.0f + (1.0f / 48.0f)
       - 0.001f, (yoff + 1.0f) / 25.6f - 0.0001f);
            }
            CSprite2d::AddSpriteToBank(Details.bank + Details.style,	// BUG:
       game doesn't add bank CRect(x, y, x + 32.0f * Details.scaleX * 1.0f, y
       + 40.0f * Details.scaleY / 2.75f), Details.color, xoff * w / 1024.0f,
       yoff / 25.6f, xoff * w / 1024.0f + (1.0f / 48.0f) - 0.001f, yoff / 25.6f,
                    xoff * w / 1024.0f, (yoff + 1.0f) / 25.6f - 0.002f,
                    xoff * w / 1024.0f + (1.0f / 48.0f) - 0.001f, (yoff + 1.0f)
       / 25.6f - 0.0001f);*/
#endif
  } else {
    if (bDontPrint)
      return;
    CSprite2d::AddToBuffer(CRect(x, y, x + 32.0f * RenderState.scaleX * w,
                                 y + 32.0f * RenderState.scaleY * 0.5f),
                           RenderState.color, xoff / 16.0f, yoff / 16.0f,
                           (xoff + w) / 16.0f, yoff / 16.0f, xoff / 16.0f,
                           (yoff + 1.0f) / 16.0f, (xoff + w) / 16.0f - 0.0001f,
                           (yoff + 1.0f) / 16.0f - 0.0001f);
  }
}

#ifdef MORE_LANGUAGES
// A line may not start with these: the punctuation marks of the Japanese
// table (the glyphs the game's own table puts at 0x94 and 0x95), the closing
// marks, and the ASCII ones the table reuses for the Latin range. The set is
// what the table can name, not a full kinsoku table.
bool CFont::IsJapaneseNoLineStart(wchar c) {
  switch (c) {
  case 0x94: // 、
  case 0x95: // 。
  case 0x98: // 」
  case ',':
  case '.':
  case ':':
  case ';':
  case '!':
  case '?':
  case ')':
    return true;
  default:
    return false;
  }
}

// A line may not end with these: the opening marks and the small kana, which
// belong with the character after them.
bool CFont::IsJapaneseNoLineEnd(wchar c) {
  switch (c) {
  case 0x97: // 「
  case '(':
    return true;
  default:
    return false;
  }
}
#endif

void CFont::RenderFontBuffer() {
  if (FontRenderStatePointer.pRenderState ==
      (CFontRenderState *)FontRenderStateBuf)
    return;

  float textPosX;
  float textPosY;
  CRGBA color;
  bool bBold = false;
  bool bFlash = false;

  Sprite[RenderState.style].SetRenderState();
  RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
  RenderState = *(CFontRenderState *)&FontRenderStateBuf[0];
  textPosX = RenderState.fTextPosX;
  textPosY = RenderState.fTextPosY;
  color = RenderState.color;
  tFontRenderStatePointer pRenderStateBufPointer;
  pRenderStateBufPointer.pRenderState =
      (CFontRenderState *)&FontRenderStateBuf[0];
  for (++pRenderStateBufPointer.pRenderState;
       pRenderStateBufPointer.pStr < FontRenderStatePointer.pStr;
       pRenderStateBufPointer.pStr++) {
    if (*pRenderStateBufPointer.pStr == '\0') {
      tFontRenderStatePointer tmpPointer = pRenderStateBufPointer;
      tmpPointer.pStr++;
      tmpPointer.Align();
      if (tmpPointer.pStr >= FontRenderStatePointer.pStr)
        break;

      RenderState = *(tmpPointer.pRenderState++);

      pRenderStateBufPointer = tmpPointer;

      textPosX = RenderState.fTextPosX;
      textPosY = RenderState.fTextPosY;
      color = RenderState.color;
    }
    if (*pRenderStateBufPointer.pStr == '~') {
#ifdef BUTTON_ICONS
      PS2Symbol = BUTTON_NONE;
#endif
      pRenderStateBufPointer.pStr =
          ParseToken(pRenderStateBufPointer.pStr, color, bFlash, bBold);
#ifdef BUTTON_ICONS
      if (PS2Symbol != BUTTON_NONE) {
        DrawButton(textPosX, textPosY);
        textPosX += RenderState.scaleY * 17.0f;
        PS2Symbol = BUTTON_NONE;
      }
#endif
      if (bFlash) {
        if (CTimer::GetTimeInMilliseconds() - Details.nFlashTimer > 300) {
          Details.bFlashState = !Details.bFlashState;
          Details.nFlashTimer = CTimer::GetTimeInMilliseconds();
        }
        Details.color.alpha = Details.bFlashState ? 0 : 255;
      }
      if (!RenderState.bIsShadow)
        RenderState.color = color;
    }
    wchar c = *pRenderStateBufPointer.pStr;
    c -= ' ';
#ifdef MORE_LANGUAGES
    // The Japanese atlas holds every character the table can name, the ASCII
    // ones included, so a code is not clamped to the Latin glyph count.
    if (!IsJapaneseFont()) {
#endif
      if (RenderState.bFontHalfTexture)
        c = FindNewCharacter(c);
      else if (c > 155)
        // A Japanese table drawn with the Latin font has no glyph for these
        // codes; a question mark says so instead of printing nothing at all.
        c = IsJapanese() ? (wchar)('?' - ' ') : '\0';
#ifdef MORE_LANGUAGES
    }
#endif

    if (RenderState.slant != 0.0f)
      textPosY = (RenderState.slantRefX - textPosX) * RenderState.slant +
                 RenderState.slantRefY;
    PrintChar(textPosX, textPosY, c);
    if (bBold) {
      PrintChar(textPosX + 1.0f, textPosY, c);
      PrintChar(textPosX + 2.0f, textPosY, c);
      textPosX += 2.0f;
    }
#ifdef FIX_BUGS
    // PS2 uses different chars for some symbols
    if (!RenderState.bFontHalfTexture && c == 30)
      c = 61; // wanted star
#endif
    textPosX += RenderState.scaleX * GetCharacterWidth(c);
    if (c == '\0')
      textPosX += RenderState.fExtraSpace;
  }
  CSprite2d::RenderVertexBuffer();
  FontRenderStatePointer.pRenderState = (CFontRenderState *)FontRenderStateBuf;
}

void CFont::PrintString(float x, float y, uint32, wchar *start, wchar *end,
                        float spwidth) {
  wchar *s;

  if (RenderState.style != Details.style) {
    RenderFontBuffer();
    RenderState.style = Details.style;
  }

  float dropShadowPosition = Details.dropShadowPosition;
  if (dropShadowPosition != 0.0f &&
      (Details.style == FONT_BANK || Details.style == FONT_STANDARD)) {
    CRGBA color = Details.color;
    Details.color = Details.dropColor;
    Details.dropShadowPosition = 0;
    Details.bIsShadow = true;
    if (Details.slant != 0.0f) {
      Details.slantRefX += SCREEN_SCALE_X(dropShadowPosition);
      Details.slantRefY += SCREEN_SCALE_Y(dropShadowPosition);
      PrintString(SCREEN_SCALE_X(dropShadowPosition) + x,
                  SCREEN_SCALE_Y(dropShadowPosition) + y, Details.anonymous_25,
                  start, end, spwidth);
      Details.slantRefX -= SCREEN_SCALE_X(dropShadowPosition);
      Details.slantRefY -= SCREEN_SCALE_Y(dropShadowPosition);
    } else {
      PrintString(SCREEN_SCALE_X(dropShadowPosition) + x,
                  SCREEN_SCALE_Y(dropShadowPosition) + y, Details.anonymous_25,
                  start, end, spwidth);
    }
    Details.color = color;
    Details.dropShadowPosition = dropShadowPosition;
    Details.bIsShadow = false;
  }
  if (FontRenderStatePointer.pStr >=
      (wchar *)&FontRenderStateBuf[ARRAY_SIZE(FontRenderStateBuf)] -
          (end - start + 26)) // why 26?
    RenderFontBuffer();
  CFontRenderState *pRenderState = FontRenderStatePointer.pRenderState;
  pRenderState->fTextPosX = x;
  pRenderState->fTextPosY = y;
  pRenderState->scaleX = Details.scaleX;
  pRenderState->scaleY = Details.scaleY;
  pRenderState->color = Details.color;
  pRenderState->fExtraSpace = spwidth;
  pRenderState->slant = Details.slant;
  pRenderState->slantRefX = Details.slantRefX;
  pRenderState->slantRefY = Details.slantRefY;
  pRenderState->bFontHalfTexture = Details.bFontHalfTexture;
  pRenderState->proportional = Details.proportional;
  pRenderState->style = Details.style;
  pRenderState->bIsShadow = Details.bIsShadow;
  FontRenderStatePointer.pRenderState++;

  for (s = start; s < end;) {
    if (*s == '~') {
      for (wchar *i = ParseToken(s); s != i; FontRenderStatePointer.pStr++) {
        *FontRenderStatePointer.pStr = *(s++);
      }
      if (Details.bFlash) {
        if (CTimer::GetTimeInMilliseconds() - Details.nFlashTimer > 300) {
          Details.bFlashState = !Details.bFlashState;
          Details.nFlashTimer = CTimer::GetTimeInMilliseconds();
        }
        Details.color.a = Details.bFlashState ? 0 : 255;
      }
    } else
      *(FontRenderStatePointer.pStr++) = *(s++);
  }
  *(FontRenderStatePointer.pStr++) = '\0';
  FontRenderStatePointer.Align();
}

void CFont::PrintStringFromBottom(float x, float y, wchar *str) {
  y -= (32.0f * Details.scaleY / 2.0f + 2.0f * Details.scaleY) *
       GetNumberLines(x, y, str);
  if (Details.slant != 0.0f)
    y -= ((Details.slantRefX - x) * Details.slant + Details.slantRefY);
  PrintString(x, y, str);
}

void CFont::PrintString(float xstart, float ystart, wchar *s) {
  CRect rect;
  int numSpaces;
  float lineLength;
  float x, y;
  bool first;
  wchar *start, *t;

  Details.bFlash = false;

  if (*s == '*')
    return;

  Details.anonymous_25++;
  if (Details.background) {
    RenderState.color = Details.color;
    GetNumberLines(xstart, ystart, s); // BUG: result not used
    GetTextRect(&rect, xstart, ystart, s);
    CSprite2d::DrawRect(rect, Details.backgroundColor);
  }

#ifdef MORE_LANGUAGES
  // A Japanese line breaks between characters, not between words, so the loop
  // below - which walks to the next space and then measures again - is not the
  // one this text wants.
  if (IsJapaneseFont()) {
    PrintStringJapanese(xstart, ystart, s);
    return;
  }
#endif

  lineLength = 0.0f;
  numSpaces = 0;
  first = true;
  if (Details.centre || Details.rightJustify)
    x = 0.0f;
  else
    x = xstart;
  y = ystart;
  start = s;

  // This is super ugly, I blame R*
  for (;;) {
    for (;;) {
      for (;;) {
        if (*s == '\0')
          return;
        float xend = Details.centre         ? Details.centreSize
                     : Details.rightJustify ? xstart - Details.rightJustifyWrap
                                            : Details.wrapX;
        if (x + GetStringWidth(s) > xend && !first) {
          // flush line
          float spaceWidth = !Details.justify || Details.centre
                                 ? 0.0f
                                 : (Details.wrapX - lineLength) / numSpaces;
          float xleft = Details.centre         ? xstart - x / 2
                        : Details.rightJustify ? xstart - x
                                               : xstart;
          PrintString(xleft, y, Details.anonymous_25, start, s, spaceWidth);
          // reset things
          lineLength = 0.0f;
          numSpaces = 0;
          first = true;
          if (Details.centre || Details.rightJustify)
            x = 0.0f;
          else
            x = xstart;
          y += 32.0f * Details.scaleY * 0.5f + 2.0f * Details.scaleY;
          start = s;
        } else
          break;
      }
      // advance by one word
      t = GetNextSpace(s);
      if (t[0] == '\0' || t[0] == ' ' && t[1] == '\0')
        break;
      if (!first)
        numSpaces++;
      first = false;
      x += GetStringWidth(s) + GetCharacterSize(*t - ' ');
      lineLength = x;
      s = t + 1;
    }
    // print rest
    if (t[0] == ' ' && t[1] == '\0')
      t[0] = '\0';
    x += GetStringWidth(s);
    s = t;
    float xleft = Details.centre         ? xstart - x / 2
                  : Details.rightJustify ? xstart - x
                                         : xstart;
    PrintString(xleft, y, Details.anonymous_25, start, s, 0.0f);
  }
}

#ifdef MORE_LANGUAGES
// Where a Japanese line that starts at s ends, given the width it may use. The
// characters are one cell wide each, so this is a plain count until the cell
// no longer fits, minus the marks that may not open or close a line.
static wchar *JapaneseLineEnd(wchar *s, float budget) {
  float width = 0.0f;
  wchar *e = s;

  while (*e != '\0') {
    if (*e == '~') {
      // A token takes no room; it is printed by the render buffer.
      wchar *tokenEnd = e + 1;
      while (*tokenEnd != '\0' && *tokenEnd != '~')
        tokenEnd++;
      if (*tokenEnd == '~')
        tokenEnd++;
      e = tokenEnd;
      continue;
    }
    float advance = CFont::GetCharacterSize(*e - ' ');
    if (width + advance > budget && e != s) {
      wchar *cut = e;
      while (cut > s + 1 && CFont::IsJapaneseNoLineStart(*cut) &&
             *(cut - 1) != '~')
        cut--;
      while (cut > s + 1 && CFont::IsJapaneseNoLineEnd(*(cut - 1)))
        cut--;
      return cut;
    }
    width += advance;
    e++;
  }
  return e;
}

// Lays a Japanese string out by character: a line holds as many characters as
// fit between the start and the wrap point, and every line is printed with the
// centring or right justification the details ask for.
void CFont::PrintStringJapanese(float xstart, float ystart, wchar *s) {
  float x, y;

  if (Details.centre || Details.rightJustify)
    x = 0.0f;
  else
    x = xstart;
  y = ystart;

  for (;;) {
    float xend = Details.centre         ? Details.centreSize
                 : Details.rightJustify ? xstart - Details.rightJustifyWrap
                                        : Details.wrapX;
    float xleft = Details.centre         ? xstart - x / 2
                  : Details.rightJustify ? xstart - x
                                         : xstart;
    wchar *lineEnd = JapaneseLineEnd(s, xend - x);

    PrintString(xleft, y, Details.anonymous_25, s, lineEnd, 0.0f);
    if (*lineEnd == '\0')
      return;

    if (Details.centre || Details.rightJustify)
      x = 0.0f;
    else
      x = xstart;
    y += JP_FONT_CELL_H * Details.scaleY * 0.5f + 2.0f * Details.scaleY;
    s = lineEnd;
  }
}
#endif

int CFont::GetNumberLines(float xstart, float ystart, wchar *s) {
  int n;
  float x, y;
  wchar *t;
  n = 0;

#ifdef MORE_LANGUAGES
  // The lines of a Japanese string are the ones the layout above would print:
  // characters, not words, and the same width on every line.
  if (IsJapaneseFont()) {
    float budget =
        (Details.centre         ? Details.centreSize
         : Details.rightJustify ? xstart - Details.rightJustifyWrap
                                : Details.wrapX) -
        (Details.centre || Details.rightJustify ? 0.0f : xstart);
    while (*s != '\0') {
      wchar *lineEnd = JapaneseLineEnd(s, budget);
      n++;
      if (lineEnd == s)
        break;
      s = lineEnd;
    }
    return n;
  }
#endif

  if (Details.centre || Details.rightJustify)
    x = 0.0f;
  else
    x = xstart;
  y = ystart;

  while (*s) {
#ifdef FIX_BUGS
    float f = Details.centre         ? Details.centreSize
              : Details.rightJustify ? xstart - Details.rightJustifyWrap
                                     : Details.wrapX;
#else
    float f = (Details.centre ? Details.centreSize : Details.wrapX);
#endif

    if (x + GetStringWidth(s) > f) {
      // reached end of line
      if (Details.centre || Details.rightJustify)
        x = 0.0f;
      else
        x = xstart;
      n++;
      // Why even?
      y += 32.0f * Details.scaleY * 0.5f + 2.0f * Details.scaleY;
    } else {
      // still space in current line
      t = GetNextSpace(s);
      if (*t == '\0') {
        // end of string
        x += GetStringWidth(s);
        n++;
        s = t;
      } else {
        x += GetStringWidth(s);
        s = t + 1;
        x += GetCharacterSize(*t - ' ');
      }
    }
  }

  return n;
}

void CFont::GetTextRect(CRect *rect, float xstart, float ystart, wchar *s) {
  int numLines;
  float x, y;
  int16 maxlength;
  wchar *t;

  maxlength = 0;
  numLines = 0;

  // The height of a line of the font in use: the Japanese cell is the glyph,
  // the Latin glyphs sit in half of a taller cell.
  float lineHeight =
#ifdef MORE_LANGUAGES
      IsJapaneseFont()
          ? JP_FONT_CELL_H * Details.scaleY * 0.5f + 2.0f * Details.scaleY
          :
#endif
                         32.0f * Details.scaleY * 0.5f + 2.0f * Details.scaleY;

#ifdef MORE_LANGUAGES
  if (IsJapaneseFont()) {
    float budget =
        (Details.centre         ? Details.centreSize
         : Details.rightJustify ? xstart - Details.rightJustifyWrap
                                : Details.wrapX) -
        (Details.centre || Details.rightJustify ? 0.0f : xstart);
    while (*s != '\0') {
      wchar *lineEnd = JapaneseLineEnd(s, budget);
      float width = 0.0f;
      for (wchar *c = s; c < lineEnd; c++) {
        if (*c == '~') {
          while (c < lineEnd && *c != '~')
            c++;
          continue;
        }
        width += GetCharacterSize(*c - ' ');
      }
      if (width > maxlength)
        maxlength = (int16)width;
      numLines++;
      if (lineEnd == s)
        break;
      s = lineEnd;
    }
  } else {
#endif
    if (Details.centre || Details.rightJustify)
      x = 0.0f;
    else
      x = xstart;
    y = ystart;

#ifdef FIX_BUGS
    float xEnd = Details.centre         ? Details.centreSize
                 : Details.rightJustify ? xstart - Details.rightJustifyWrap
                                        : Details.wrapX;
#else
  float xEnd = (Details.centre ? Details.centreSize : Details.wrapX);
#endif
    while (*s) {
      if (x + GetStringWidth(s) > xEnd) {
        // reached end of line
        if (x > maxlength)
          maxlength = x;
        if (Details.centre || Details.rightJustify)
          x = 0.0f;
        else
          x = xstart;
        numLines++;
        y += 32.0f * Details.scaleY * 0.5f + 2.0f * Details.scaleY;
      } else {
        // still space in current line
        t = GetNextSpace(s);
        if (*t == '\0') {
          // end of string
          x += GetStringWidth(s);
          if (x > maxlength)
            maxlength = x;
          numLines++;
          s = t;
        } else {
          x += GetStringWidth(s);
          x += GetCharacterSize(*t - ' ');
          s = t + 1;
        }
      }
    }
#ifdef MORE_LANGUAGES
  }
#endif

  if (Details.centre) {
    if (Details.backgroundOnlyText) {
      rect->left = xstart - maxlength / 2 - 4.0f;
      rect->right = xstart + maxlength / 2 + 4.0f;
      rect->bottom = lineHeight * numLines + ystart + 2.0f;
      rect->top = ystart - 2.0f;
    } else {
      rect->left = xstart - Details.centreSize * 0.5f - 4.0f;
      rect->right = xstart + Details.centreSize * 0.5f + 4.0f;
      rect->bottom = lineHeight * numLines + ystart + 2.0f;
      rect->top = ystart - 2.0f;
    }
  } else {
    rect->left = xstart - 4.0f;
    rect->right = Details.wrapX;
    // WTF?
    rect->bottom = ystart - 4.0f + 4.0f;
    rect->top = lineHeight * numLines + ystart + 2.0f + 2.0f;
  }
}

float CFont::GetCharacterWidth(wchar c) {
#ifdef MORE_LANGUAGES
  // One cell of the Japanese atlas is the whole character, so the width of a
  // glyph and the room it takes are the same number.
  if (IsJapaneseFont())
    return c < JP_FONT_CELLS_X * JP_FONT_CELLS_Y ? JP_FONT_CELL_W : 0.0f;

  if (RenderState.proportional)
    return Size[LanguageSet][RenderState.style][c];
  else
    return Size[LanguageSet][RenderState.style][209];
#else
  if (RenderState.proportional)
    return Size[RenderState.style][c];
  else
    return Size[RenderState.style][209];
#endif
}

float CFont::GetCharacterSize(wchar c) {
#ifdef MORE_LANGUAGES
  if (IsJapaneseFont())
    return (c < JP_FONT_CELLS_X * JP_FONT_CELLS_Y ? JP_FONT_CELL_W : 0.0f) *
           Details.scaleX;
#endif

#ifdef FIX_BUGS
  // PS2 doesn't call FindNewCharacter in here at all, and also uses different
  // chars for some symbols
  if (!Details.bFontHalfTexture && c == 30)
    c = 61; // wanted star
#endif
  if (Details.bFontHalfTexture)
    c = FindNewCharacter(c);
#ifdef MORE_LANGUAGES
  if (Details.proportional)
    return Size[LanguageSet][Details.style][c] * Details.scaleX;
  else
    return Size[LanguageSet][Details.style][209] * Details.scaleX;
#else
  if (Details.proportional)
    return Size[Details.style][c] * Details.scaleX;
  else
    return Size[Details.style][209] * Details.scaleX;
#endif
}

float CFont::GetStringWidth(wchar *s, bool spaces) {
  float w;

  w = 0.0f;
#ifdef MORE_LANGUAGES
  // A Japanese string has no words to measure up to: every character is one
  // cell, whatever the caller wants to know.
  if (IsJapaneseFont()) {
    for (; *s != '\0';) {
      if (*s == '~') {
        s++;
        while (*s != '\0' && *s != '~')
          s++;
        if (*s == '~')
          s++;
      } else {
        w += GetCharacterSize(*s - ' ');
        s++;
      }
    }
    return w;
  }
#endif
  {
    for (wchar c = *s; (c != ' ' || spaces) && c != '\0'; c = *(++s)) {
      if (c == '~') {
        s++;
#ifdef BUTTON_ICONS
        switch (*s) {
        case 'U':
        case 'D':
        case '<':
        case '>':
        case 'X':
        case 'O':
        case 'Q':
        case 'T':
        case 'K':
        case 'M':
        case 'A':
        case 'J':
        case 'V':
        case 'C':
        case '(':
        case ')':
          w += 17.0f * Details.scaleY;
          break;
        default:
          break;
        }
#endif
        while (*s != '~') {
          s++;
        }
      } else {
        w += GetCharacterSize(c - ' ');
      }
    }
  }
  return w;
}

#ifdef MORE_LANGUAGES
float CFont::GetStringWidth_Jap(wchar *s) { return GetStringWidth(s, true); }
#endif

wchar *CFont::GetNextSpace(wchar *s) {
#ifdef MORE_LANGUAGES
  // Japanese lines break between any two characters, so there is no "next
  // word" to find: the end of the string is the only stop.
  if (IsJapaneseFont())
    return s + UnicodeStrlen(s);
#endif
  {
    for (; *s != ' ' && *s != '\0'; s++)
      if (*s == '~') {
        s++;
        while (*s != '~')
          s++;
      }
  }
  return s;
}

wchar *CFont::ParseToken(wchar *str, CRGBA &color, bool &flash, bool &bold) {
  Details.anonymous_23 = false;
  wchar *s = str + 1;
  if (Details.color.r || Details.color.g || Details.color.b) {
    switch (*s) {
    case 'B':
      bold = !bold;
      break;
    case 'b':
      color.r = 27;
      color.g = 89;
      color.b = 130;
      break;
    case 'f':
      flash = !flash;
      break;
    case 'g':
      color.r = 255;
      color.g = 150;
      color.b = 225;
      break;
    case 'h':
      color.r = 225;
      color.g = 225;
      color.b = 225;
      break;
    case 'l':
      color.r = 0;
      color.g = 0;
      color.b = 0;
      break;
    case 'o':
      color.r = 229;
      color.g = 125;
      color.b = 126;
      break;
    case 'p':
      color.r = 168;
      color.g = 110;
      color.b = 252;
      break;
    case 'q':
      color.r = 199;
      color.g = 144;
      color.b = 203;
      break;
    case 'r':
      color.r = 255;
      color.g = 150;
      color.b = 225;
      break;
    case 't':
      color.r = 86;
      color.g = 212;
      color.b = 146;
      break;
    case 'w':
      color.r = 175;
      color.g = 175;
      color.b = 175;
      break;
#ifdef FIX_BUGS
    case 'x':
      color.r = 0;
      color.g = 255;
      color.b = 255;
      break;
#else
    case 'x':
      color.r = 132;
      color.g = 146;
      color.b = 197;
      break;
#endif
    case 'y':
      color.r = 255;
      color.g = 227;
      color.b = 79;
      break;
#ifdef BUTTON_ICONS
    case 'U':
      PS2Symbol = BUTTON_UP;
      break;
    case 'D':
      PS2Symbol = BUTTON_DOWN;
      break;
    case '<':
      PS2Symbol = BUTTON_LEFT;
      break;
    case '>':
      PS2Symbol = BUTTON_RIGHT;
      break;
    case 'X':
      PS2Symbol = BUTTON_CROSS;
      break;
    case 'O':
      PS2Symbol = BUTTON_CIRCLE;
      break;
    case 'Q':
      PS2Symbol = BUTTON_SQUARE;
      break;
    case 'T':
      PS2Symbol = BUTTON_TRIANGLE;
      break;
    case 'K':
      PS2Symbol = BUTTON_L1;
      break;
    case 'M':
      PS2Symbol = BUTTON_L2;
      break;
    case 'A':
      PS2Symbol = BUTTON_L3;
      break;
    case 'J':
      PS2Symbol = BUTTON_R1;
      break;
    case 'V':
      PS2Symbol = BUTTON_R2;
      break;
    case 'C':
      PS2Symbol = BUTTON_R3;
      break;
    case 'H':
      PS2Symbol = BUTTON_RSTICK_UP;
      break;
    case 'L':
      PS2Symbol = BUTTON_RSTICK_DOWN;
      break;
    case '(':
      PS2Symbol = BUTTON_RSTICK_LEFT;
      break;
    case ')':
      PS2Symbol = BUTTON_RSTICK_RIGHT;
      break;
#endif
    default:
      break;
    }
  }
  while (*s != '~')
    ++s;
  if (*(++s) == '~')
    s = ParseToken(s, color, flash, bold);
  return s;
}

wchar *CFont::ParseToken(wchar *s) {
  Details.anonymous_23 = false;
  s++;
  if (Details.color.r || Details.color.g || Details.color.b)
    switch (*s) {
    case 'B':
      Details.bBold = !Details.bBold;
      break;
    case 'N':
    case 'n':
      NewLine = true;
      break;
    case 'b':
      Details.color.r = 27;
      Details.color.g = 89;
      Details.color.b = 130;
      Details.anonymous_23 = true;
      break;
    case 'f':
      Details.bFlash = !Details.bFlash;
      if (!Details.bFlash)
        Details.color.a = 255;
      break;
    case 'g':
      Details.color.r = 255;
      Details.color.g = 150;
      Details.color.b = 225;
      Details.anonymous_23 = true;
      break;
    case 'h':
      Details.color.r = 225;
      Details.color.g = 225;
      Details.color.b = 225;
      Details.anonymous_23 = true;
      break;
    case 'l':
      Details.color.r = 0;
      Details.color.g = 0;
      Details.color.b = 0;
      Details.anonymous_23 = true;
      break;
    case 'o':
      Details.color.r = 229;
      Details.color.g = 125;
      Details.color.b = 126;
      Details.anonymous_23 = true;
      break;
    case 'p':
      Details.color.r = 168;
      Details.color.g = 110;
      Details.color.b = 252;
      Details.anonymous_23 = true;
      break;
    case 'q':
      Details.color.r = 199;
      Details.color.g = 144;
      Details.color.b = 203;
      Details.anonymous_23 = true;
      break;
    case 'r':
      Details.color.r = 255;
      Details.color.g = 150;
      Details.color.b = 225;
      Details.anonymous_23 = true;
      break;
    case 't':
      Details.color.r = 86;
      Details.color.g = 212;
      Details.color.b = 146;
      Details.anonymous_23 = true;
      break;
    case 'w':
      Details.color.r = 175;
      Details.color.g = 175;
      Details.color.b = 175;
      Details.anonymous_23 = true;
      break;
    case 'x':
#ifdef FIX_BUGS
      Details.color.r = 0;
      Details.color.g = 255;
      Details.color.b = 255;
#else
      Details.color.r = 132;
      Details.color.g = 146;
      Details.color.b = 197;
#endif
      Details.anonymous_23 = true;
      break;
    case 'y':
      Details.color.r = 255;
      Details.color.g = 227;
      Details.color.b = 79;
      Details.anonymous_23 = true;
      break;
#ifdef BUTTON_ICONS
    case 'U':
      PS2Symbol = BUTTON_UP;
      break;
    case 'D':
      PS2Symbol = BUTTON_DOWN;
      break;
    case '<':
      PS2Symbol = BUTTON_LEFT;
      break;
    case '>':
      PS2Symbol = BUTTON_RIGHT;
      break;
    case 'X':
      PS2Symbol = BUTTON_CROSS;
      break;
    case 'O':
      PS2Symbol = BUTTON_CIRCLE;
      break;
    case 'Q':
      PS2Symbol = BUTTON_SQUARE;
      break;
    case 'T':
      PS2Symbol = BUTTON_TRIANGLE;
      break;
    case 'K':
      PS2Symbol = BUTTON_L1;
      break;
    case 'M':
      PS2Symbol = BUTTON_L2;
      break;
    case 'A':
      PS2Symbol = BUTTON_L3;
      break;
    case 'J':
      PS2Symbol = BUTTON_R1;
      break;
    case 'V':
      PS2Symbol = BUTTON_R2;
      break;
    case 'C':
      PS2Symbol = BUTTON_R3;
      break;
    case 'H':
      PS2Symbol = BUTTON_RSTICK_UP;
      break;
    case 'L':
      PS2Symbol = BUTTON_RSTICK_DOWN;
      break;
    case '(':
      PS2Symbol = BUTTON_RSTICK_LEFT;
      break;
    case ')':
      PS2Symbol = BUTTON_RSTICK_RIGHT;
      break;
#endif
    }
  while (*s != '~')
    s++;
  if (*(++s) == '~')
    s = ParseToken(s);
  return s;
}

void CFont::FilterOutTokensFromString(wchar *str) {
  int newIdx = 0;
  wchar copy[256], *c;
  UnicodeStrcpy(copy, str);

  for (c = copy; *c != '\0'; c++) {
    if (*c == '~') {
      c++;
      while (*c != '~')
        c++;
    } else {
      str[newIdx++] = *c;
    }
  }
  str[newIdx] = '\0';
}

void CFont::DrawFonts(void) { RenderFontBuffer(); }

void CFont::SetScale(float x, float y) {
#ifdef MORE_LANGUAGES
  /*if (IsJapanese()) {
          x *= 1.35f;
          y *= 1.25f;
  }*/
#endif
  Details.scaleX = x;
  Details.scaleY = y;
}

void CFont::SetSlantRefPoint(float x, float y) {
  Details.slantRefX = x;
  Details.slantRefY = y;
}

void CFont::SetSlant(float s) { Details.slant = s; }

void CFont::SetColor(CRGBA col) {
  Details.color = col;
  if (Details.alphaFade < 255.0f)
    Details.color.a *= Details.alphaFade / 255.0f;
}

void CFont::SetJustifyOn(void) {
  Details.justify = true;
  Details.centre = false;
  Details.rightJustify = false;
}

void CFont::SetJustifyOff(void) {
  Details.justify = false;
  Details.rightJustify = false;
}

void CFont::SetCentreOn(void) {
  Details.centre = true;
  Details.justify = false;
  Details.rightJustify = false;
}

void CFont::SetCentreOff(void) { Details.centre = false; }

void CFont::SetWrapx(float x) { Details.wrapX = x; }

void CFont::SetCentreSize(float s) { Details.centreSize = s; }

void CFont::SetBackgroundOn(void) { Details.background = true; }

void CFont::SetBackgroundOff(void) { Details.background = false; }

void CFont::SetBackgroundColor(CRGBA col) { Details.backgroundColor = col; }

void CFont::SetBackGroundOnlyTextOn(void) { Details.backgroundOnlyText = true; }

void CFont::SetBackGroundOnlyTextOff(void) {
  Details.backgroundOnlyText = false;
}

void CFont::SetRightJustifyOn(void) {
  Details.rightJustify = true;
  Details.justify = false;
  Details.centre = false;
}

void CFont::SetRightJustifyOff(void) {
  Details.rightJustify = false;
  Details.justify = false;
  Details.centre = false;
}

void CFont::SetPropOff(void) { Details.proportional = false; }

void CFont::SetPropOn(void) { Details.proportional = true; }

void CFont::SetFontStyle(int16 style) {
#ifdef MORE_LANGUAGES
  // The Japanese install ships one font and the table names every glyph in it,
  // so a style the caller asks for is that font in this language. This is what
  // makes the call sites that do not go through FONT_LOCALE work too.
  if (IsJapanese() && style != FONT_JAPANESE)
    style = FONT_JAPANESE;
#endif
  if (style == FONT_HEADING) {
    Details.style = FONT_STANDARD;
    Details.bFontHalfTexture = true;
  } else {
    Details.style = style;
    Details.bFontHalfTexture = false;
  }
}

void CFont::SetRightJustifyWrap(float wrap) { Details.rightJustifyWrap = wrap; }

void CFont::SetAlphaFade(float fade) { Details.alphaFade = fade; }

void CFont::SetDropColor(CRGBA col) {
  Details.dropColor = col;
  if (Details.alphaFade < 255.0f)
    Details.dropColor.a *= Details.alphaFade / 255.0f;
}

void CFont::SetDropShadowPosition(int16 pos) {
  Details.dropShadowPosition = pos;
}

wchar CFont::FindNewCharacter(wchar c) {
  if (c >= 16 && c <= 26)
    return c + 128;
  if (c >= 8 && c <= 9)
    return c + 86;
  if (c == 4)
    return c + 89;
  if (c == 7)
    return 206;
  if (c == 14)
    return 207;
  if (c >= 33 && c <= 58)
    return c + 122;
  if (c >= 65 && c <= 90)
    return c + 90;
  if (c >= 96 && c <= 118)
    return c + 85;
  if (c >= 119 && c <= 140)
    return c + 62;
  if (c >= 141 && c <= 142)
    return 204;
  if (c == 143)
    return 205;
  if (c == 1)
    return 208;
  return c;
}

wchar CFont::character_code(uint8 c) {
  if (c < 128)
    return c;
  return foreign_table[c - 128];
}
