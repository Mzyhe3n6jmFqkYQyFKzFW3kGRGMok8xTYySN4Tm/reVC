#include "common.h"

#include "FileMgr.h"
#include "Font.h"
#include "Frontend.h"
#include "Language.h"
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

#ifdef MORE_LANGUAGES
// A character of a Japanese string in the ASCII range is drawn with the Latin
// font and advanced by the Latin cell, so money, the clock, ammo and the zone
// names read exactly as they do in English while Japanese characters stay
// Japanese. Both predicates below answer about the *cell* the character is
// drawn with, which is the number the printing code carries.
static bool JapaneseDrawsLatin(wchar c) { return c >= ' ' && c <= '~'; }

// The ASCII cells are 0..94 of the atlas and of the Latin font alike.
static bool JapaneseCellIsLatin(wchar cell) { return cell <= '~' - ' '; }
#endif

// The code the printing code addresses a font with: the atlas cell plus a
// space, which the render buffer takes off again, and which is what the game's
// own tables always held. The language tables hold Unicode instead, and the
// fonts are addressed by cell, so this is the one place the two meet. 0xFFFF
// means the font has no glyph for the character.
static wchar StoredCode(wchar c) {
  if (c < 128)
    return c;

#ifdef MORE_LANGUAGES
  // A language with its own atlas has a cells table for every character it
  // draws from it; the ASCII range above is the same in all of them.
  if (TheLanguages.HasCells()) {
    wchar cell = TheLanguages.CellOf(c);
    return cell == CLanguages::NO_CELL ? 0xFFFF : (wchar)(cell + ' ');
  }
#endif

  // The Latin fonts: a Latin-1 character takes the cell of its own code, which
  // is the table the controller settings name their keys with too.
  if (c < 256) {
    wchar code = CFont::character_code((uint8)c);
    return code == 0 ? 0xFFFF : code;
  }

  return 0xFFFF;
}

// The same as the cell index the render buffer and the width tables use, with
// the question mark for a character the font has not got.
static wchar CellOfCharacter(wchar c) {
  wchar code = StoredCode(c);
  if (code == 0xFFFF)
    return '?' - ' ';
  return code - ' ';
}


// A drop shadow is the same string drawn once more, moved by the drop shadow
// position and drawn in the drop colour, with that position cleared so the copy
// does not get a shadow of its own. Both layouts take their shadow through
// here, so a Japanese line and a Latin line with the same position are offset
// by the same amount: the position is in screen units and is scaled the one way
// for both, independently of the size of the glyphs.
//
// The shadow is appended to the render buffer before the text, which is what
// puts it behind it.
template <class Pass> static void DropShadowPass(float &x, float &y, Pass pass) {
  int16 position = CFont::Details.dropShadowPosition;
  if (position == 0)
    return;
#ifdef MORE_LANGUAGES
  if (CFont::Details.style != FONT_BANK &&
      CFont::Details.style != FONT_STANDARD &&
      CFont::Details.style != FONT_JAPANESE)
    return;
#else
  if (CFont::Details.style != FONT_BANK &&
      CFont::Details.style != FONT_STANDARD)
    return;
#endif

  float dx = SCREEN_SCALE_X((float)position);
  float dy = SCREEN_SCALE_Y((float)position);
  CRGBA color = CFont::Details.color;
  float slantRefX = CFont::Details.slantRefX;
  float slantRefY = CFont::Details.slantRefY;

  CFont::Details.color = CFont::Details.dropColor;
  CFont::Details.dropShadowPosition = 0;
  CFont::Details.bIsShadow = true;
  if (CFont::Details.slant != 0.0f) {
    CFont::Details.slantRefX += dx;
    CFont::Details.slantRefY += dy;
  }

  pass(x + dx, y + dy);

  CFont::Details.slantRefX = slantRefX;
  CFont::Details.slantRefY = slantRefY;
  CFont::Details.color = color;
  CFont::Details.dropShadowPosition = position;
  CFont::Details.bIsShadow = false;
}

// The Japanese atlas is 56 columns by 28 rows of square cells that are 18
// pixels on a side in its 1024x512 texture: the grid covers 1008x504 pixels and
// the rest is padding, so a cell is 18/1024 of the width and 18/512 of the
// height, not a 56th and a 28th of them. The atlas says so itself: the first
// glyph of a row starts at x = 18 and the last at x = 990, and nothing is drawn
// past x = 1008 or y = 504.
#define JP_FONT_CELL_PX 18.0f
#define JP_FONT_CELL_U (JP_FONT_CELL_PX / 1024.0f)
#define JP_FONT_CELL_V (JP_FONT_CELL_PX / 512.0f)

// The cell is drawn larger than it is in the atlas, so that a Japanese glyph
// comes out the size a Latin one has at the same SetScale: a Latin capital is
// about 23 pixels of its 40 pixel cell and a Japanese glyph about 16 of its 18,
// which is the ratio between the two. The advance is the same number, so a line
// of Japanese is as wide as the characters in it and the layout, the centring
// and the right justification all agree with what is drawn.
#define JP_FONT_SCALE (23.0f / 16.0f)
#define JP_FONT_ADVANCE (JP_FONT_CELL_PX * JP_FONT_SCALE)
#define JP_FONT_LINE (JP_FONT_CELL_PX * JP_FONT_SCALE * 0.5f)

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
    // The bank font is what the Latin characters of a Japanese line are drawn
    // with (money, the clock, the zone names) and the Japanese install has no
    // font2, so the standard font stands in for it.
    CFont::Sprite[FONT_BANK].SetTexture("font1", "font1m");
    CFont::Sprite[FONT_STANDARD].SetTexture("font1", "font1m");
    CFont::Sprite[FONT_JAPANESE].SetTexture("fontJAP", "fontJAPm");
  } else {
    CFont::Sprite[FONT_BANK].SetTexture("font2", "font2m");
    CFont::Sprite[FONT_STANDARD].SetTexture("font1", "font1m");
  }
}

// Whether this install can show Japanese at all: the extra models/fonts_j.txd,
// or the models/fonts.txd the converter patches in place, which is recognised by
// the fontJAP texture in it. A Japanese install has no font2 and the Latin text
// tables are deleted by the converter, so the language is only worth offering
// when this answers yes.
bool CFont::JapaneseFontAvailable(void) {
  const char *paths[] = {"MODELS/FONTS_J.TXD", "MODELS/FONTS.TXD"};
  char buffer[8192];
  const char name[] = "fontJAP";
  const size_t nameLen = sizeof(name) - 1;

  for (int i = 0; i < (int)ARRAY_SIZE(paths); i++) {
    int file = CFileMgr::OpenFile(paths[i], "rb");
    if (file == 0)
      continue;

    bool found = false;
    size_t carried = 0;
    for (;;) {
      // A texture name can straddle two reads, so the tail of every read is
      // kept in front of the next one. The comparison is a byte one: the name
      // is a texture name in a binary file, not a C string to look up.
      size_t got = CFileMgr::Read(file, buffer + carried,
                                  (ssize_t)(sizeof(buffer) - carried));
      if (got == 0)
        break;
      size_t length = carried + got;
      for (size_t k = 0; k + nameLen <= length; k++) {
        if (memcmp(buffer + k, name, nameLen) == 0) {
          found = true;
          break;
        }
      }
      if (found)
        break;
      carried = nameLen - 1;
      if (length < carried)
        carried = length;
      memmove(buffer, buffer + length - carried, carried);
    }

    CFileMgr::CloseFile(file);
    if (found)
      return true;
  }
  return false;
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

void CFont::PrintChar(float x, float y, wchar c, bool latinGlyph) {
  bool bDontPrint = false;
  if (x <= 0.0f || x > SCREEN_WIDTH || y <= 0.0f ||
      y > SCREEN_HEIGHT) // BUG: game uses SCREENW again
    return;

  bDontPrint = c == '\0';
#ifdef MORE_LANGUAGES
  // The style of the string being rendered, not of the one that was laid out
  // last: the render buffer is drawn after the layout is done. A character the
  // buffer marked as a Latin one takes the Latin path below.
  if (RenderState.style == FONT_JAPANESE && !latinGlyph) {
    // A Japanese character is a cell of the atlas, so the whole glyph is the
    // rectangle below and its corners are the cell's own borders: nothing here
    // comes from the Latin 16x12.8 grid.
    if (bDontPrint || c >= JP_FONT_CELLS_X * JP_FONT_CELLS_Y)
      return;
    int col = c % JP_FONT_CELLS_X;
    int row = c / JP_FONT_CELLS_X;
    float u0 = (float)col * JP_FONT_CELL_U;
    float u1 = u0 + JP_FONT_CELL_U;
    float v0 = (float)row * JP_FONT_CELL_V;
    float v1 = v0 + JP_FONT_CELL_V;
    CSprite2d::AddToBuffer(
        CRect(x, y, x + JP_FONT_ADVANCE * RenderState.scaleX,
              y + JP_FONT_LINE * RenderState.scaleY),
        RenderState.color, u0, v0, u1, v0, u0, v1, u1, v1);
    return;
  }
#endif

  // The Latin font this character is drawn with: in Japanese that is the one
  // the caller asked for before the style became the Japanese font, otherwise
  // it is the style itself.
  int16 latinStyle = RenderState.style;
  bool8 latinHalfTexture = RenderState.bFontHalfTexture;
#ifdef MORE_LANGUAGES
  if (RenderState.style == FONT_JAPANESE) {
    latinStyle = RenderState.latinStyle;
    latinHalfTexture = RenderState.latinHalfTexture;
  }
#endif

#ifdef MORE_LANGUAGES
  // The wanted level prints '>' six times and the cell for it is the star in the
  // PC font. The Japanese install's font keeps the PS2 icons in those cells -
  // its '>' cell is a triangle - and has the star at 61, which is the cell the
  // remap below advances by ("wanted star"). Drawing that cell gives the
  // Japanese wanted level the same star the English one has.
  if (IsJapanese() && !latinHalfTexture && c == 30)
    c = 61;
#endif

  float w = GetCharacterWidth(c) / 32.0f;
  if (latinHalfTexture && c == 208)
    c = '\0';
  float xoff = c % 16;
  float yoff = c / 16;

  if (latinStyle == FONT_BANK || latinStyle == FONT_STANDARD) {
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
  case 0x3001: // 、
  case 0x3002: // 。
  case 0x300D: // 」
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
  case 0x300C: // 「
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
#ifdef MORE_LANGUAGES
  // A Japanese string mixes the atlas with a Latin font for its ASCII runs, so
  // the texture is rebound when the font of a character changes.
  int16 drawnSprite = RenderState.style;
#endif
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
    wchar ch = *pRenderStateBufPointer.pStr;
    wchar code = StoredCode(ch);
    if (code == 0xFFFF)
      code = '?';
    code -= ' ';
    wchar c = code;
    // Which font this character comes from, and whether it takes the Latin half
    // texture mapping. Only the ASCII characters of a Japanese line do: money,
    // the clock and the zone names are Latin text in the Japanese game too.
    bool8 latinMapping = RenderState.bFontHalfTexture;
    bool japaneseGlyph = false;
    bool latinGlyph = false;
#ifdef MORE_LANGUAGES
    if (RenderState.style == FONT_JAPANESE) {
      latinGlyph = JapaneseDrawsLatin(ch);
      japaneseGlyph = !latinGlyph;
      latinMapping = latinGlyph && RenderState.latinHalfTexture;
      int16 sprite = latinGlyph ? RenderState.latinStyle : RenderState.style;
      if (sprite != drawnSprite) {
        // The runs of a mixed line are drawn one font at a time: the buffer
        // goes out before the texture of the other font is bound.
        CSprite2d::RenderVertexBuffer();
        Sprite[sprite].SetRenderState();
        drawnSprite = sprite;
      }
    }
#endif
    if (latinMapping)
      c = FindNewCharacter(c);
    else if (!japaneseGlyph && c > 155)
#ifdef MORE_LANGUAGES
      // A Japanese table drawn with the Latin font has no glyph for these
      // codes; a question mark says so instead of printing nothing at all.
      c = IsJapanese() ? (wchar)('?' - ' ') : '\0';
#else
      c = '\0';
#endif

    if (RenderState.slant != 0.0f)
      textPosY = (RenderState.slantRefX - textPosX) * RenderState.slant +
                 RenderState.slantRefY;
    PrintChar(textPosX, textPosY, c, latinGlyph);
    if (bBold) {
      PrintChar(textPosX + 1.0f, textPosY, c, latinGlyph);
      PrintChar(textPosX + 2.0f, textPosY, c, latinGlyph);
      textPosX += 2.0f;
    }
#ifdef FIX_BUGS
    // PS2 uses different chars for some symbols
    if (!RenderState.bFontHalfTexture && c == 30)
      c = 61; // wanted star
#endif
#ifdef MORE_LANGUAGES
    // A Japanese line advances by the character it started from, so that an
    // ASCII run is measured with the Latin cell it is drawn in; every other
    // line advances by the cell it is about to draw.
    wchar advanceCode = RenderState.style == FONT_JAPANESE ? code : c;
#else
    wchar advanceCode = c;
#endif
    textPosX += RenderState.scaleX * GetCharacterWidth(advanceCode);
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

  DropShadowPass(x, y, [&](float shadowX, float shadowY) {
    PrintString(shadowX, shadowY, Details.anonymous_25, start, end, spwidth);
  });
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
#ifdef MORE_LANGUAGES
  pRenderState->latinStyle = Details.latinStyle;
  pRenderState->latinHalfTexture = Details.latinHalfTexture;
#endif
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
      x += GetStringWidth(s) + GetCharacterSize(CellOfCharacter(*t));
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
    float advance = CFont::GetCharacterSize(CellOfCharacter(*e));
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

// The width of the Japanese glyphs between two pointers, in the screen pixels
// GetCharacterSize reports, with the tokens skipped.
float CFont::JapaneseLineWidth(wchar *s, wchar *end) {
  float width = 0.0f;
  for (wchar *c = s; c < end; c++) {
    if (*c == '~') {
      while (c < end && *c != '~')
        c++;
      continue;
    }
    width += GetCharacterSize(CellOfCharacter(*c));
  }
  return width;
}

// Lays a Japanese string out by character: a line holds as many characters as
// fit between the start and the wrap point, and every line is printed with the
// centring or right justification the details ask for.
void CFont::PrintStringJapanese(float xstart, float ystart, wchar *s) {
  float y = ystart;

  // The shadow of a Japanese line is drawn the same way the Latin one is: the
  // whole string once at the offset, in the drop colour, and then the text with
  // the position cleared so the lines below do not each add their own.
  int16 dropShadowPosition = Details.dropShadowPosition;
  if (dropShadowPosition != 0) {
    DropShadowPass(xstart, ystart, [&](float shadowX, float shadowY) {
      PrintStringJapanese(shadowX, shadowY, s);
    });
    Details.dropShadowPosition = 0;
    PrintStringJapanese(xstart, ystart, s);
    Details.dropShadowPosition = dropShadowPosition;
    return;
  }

  // How much room a line has, as a width: the centre size and the corner a
  // right justified line starts from are both a width, the left aligned case is
  // the distance from the start of the line to the wrap point.
  float budget = Details.centre         ? Details.centreSize
                 : Details.rightJustify ? xstart - Details.rightJustifyWrap
                                        : Details.wrapX - xstart;

  for (;;) {
    wchar *lineEnd = JapaneseLineEnd(s, budget);
    // The line has to be measured before it can be centred or right justified:
    // its own width is what decides where it starts.
    float width = JapaneseLineWidth(s, lineEnd);
    float xleft = Details.centre         ? xstart - width / 2
                  : Details.rightJustify ? xstart - width
                                         : xstart;

    PrintString(xleft, y, Details.anonymous_25, s, lineEnd, 0.0f);
    if (*lineEnd == '\0')
      return;

    y += JP_FONT_LINE * Details.scaleY + 2.0f * Details.scaleY;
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
        x += GetCharacterSize(CellOfCharacter(*t));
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
      IsJapaneseFont() ? JP_FONT_LINE * Details.scaleY + 2.0f * Details.scaleY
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
      float width = JapaneseLineWidth(s, lineEnd);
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
          x += GetCharacterSize(CellOfCharacter(*t));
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
  // A line of Japanese is a run of atlas cells and, for its ASCII characters, a
  // run of Latin ones: each is measured with the font it is drawn with, which is
  // what keeps a mixed line from drifting. This measures the string being
  // rendered, so it is asked of the render state.
  if (RenderState.style == FONT_JAPANESE) {
    if (!JapaneseCellIsLatin(c))
      return c < JP_FONT_CELLS_X * JP_FONT_CELLS_Y ? JP_FONT_ADVANCE : 0.0f;
    if (RenderState.latinHalfTexture)
      c = FindNewCharacter(c);
    if (RenderState.proportional)
      return Size[FONT_LANGSET_EFIGS][RenderState.latinStyle][c];
    else
      return Size[FONT_LANGSET_EFIGS][RenderState.latinStyle][209];
  }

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
  // The style this character is drawn with: in Japanese the ASCII characters
  // use the Latin font the caller asked for, everything else the atlas.
  int16 style = Details.style;
  bool8 halfTexture = Details.bFontHalfTexture;
#ifdef MORE_LANGUAGES
  if (IsJapaneseFont()) {
    if (!JapaneseCellIsLatin(c))
      return (c < JP_FONT_CELLS_X * JP_FONT_CELLS_Y ? JP_FONT_ADVANCE : 0.0f) *
             Details.scaleX;
    style = Details.latinStyle;
    halfTexture = Details.latinHalfTexture;
  }
#endif

#ifdef FIX_BUGS
  // PS2 doesn't call FindNewCharacter in here at all, and also uses different
  // chars for some symbols
  if (!halfTexture && c == 30)
    c = 61; // wanted star
#endif
  if (halfTexture)
    c = FindNewCharacter(c);
#ifdef MORE_LANGUAGES
  int16 set = IsJapaneseFont() ? FONT_LANGSET_EFIGS : LanguageSet;
  if (Details.proportional)
    return Size[set][style][c] * Details.scaleX;
  else
    return Size[set][style][209] * Details.scaleX;
#else
  if (Details.proportional)
    return Size[style][c] * Details.scaleX;
  else
    return Size[style][209] * Details.scaleX;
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
        w += GetCharacterSize(CellOfCharacter(*s));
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
        w += GetCharacterSize(CellOfCharacter(c));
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
  // A heading is the standard font's second half, and the bank font is its own
  // texture. A Japanese install ships no font2, so a style that asks for the
  // bank font takes the standard one there instead of printing nothing.
  if (style == FONT_BANK && Sprite[FONT_BANK].m_pTexture == nil)
    style = FONT_STANDARD;
#endif

  // What the caller asked for, kept for the ASCII characters of a Japanese
  // string: those are drawn with this font rather than with the atlas. A
  // heading is asked for as FONT_HEADING and drawn as the second half of the
  // standard font, and the Japanese style itself is not a Latin one.
  int16 latinStyle = style == FONT_HEADING ? FONT_STANDARD : style;
  bool8 latinHalfTexture = style == FONT_HEADING;
  if (latinStyle != FONT_BANK && latinStyle != FONT_STANDARD) {
    latinStyle = FONT_STANDARD;
    latinHalfTexture = false;
  }

#ifdef MORE_LANGUAGES
  // The Japanese install ships one font and the table names every glyph in it,
  // so a style the caller asks for is that font in this language. This is what
  // makes the call sites that do not go through FONT_LOCALE work too.
  if (IsJapanese() && style != FONT_JAPANESE)
    style = FONT_JAPANESE;
#endif

  Details.latinStyle = latinStyle;
  Details.latinHalfTexture = latinHalfTexture;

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
