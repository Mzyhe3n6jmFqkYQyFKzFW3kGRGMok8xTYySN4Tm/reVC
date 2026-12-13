#include "common.h"
#include "crossplatform.h"

#include "FileMgr.h"
#include "Language.h"
#include "TrueTypeFont.h"

#include <map>
#include <string>
#include <vector>

#include <stdio.h>
#include <string.h>

// One copy of the rasteriser, only in this file.
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

// The em of every style, in design units: the unit the layout works in, where
// a bitmap cell is 32 wide and 40 tall. Sixteen puts a capital at the eleven
// and a half pixels a capital of the bitmap font fills.
#define TEXT_EM 16.0f

// One atlas page: 512 texels square, white with the coverage in the alpha. A
// glyph at the sizes this text is drawn at takes about a thousand texels, so a
// page holds several hundred of them and a screen of text needs one or two.
#define PAGE_SIZE 512
// Pages a face may hold. When the last one is full the page that was drawn from
// longest ago is emptied, and its glyphs are rasterised again if they come back.
#define MAX_PAGES 4
// One texel of white between glyphs, so that linear sampling of one glyph
// cannot reach its neighbour.
#define GLYPH_PADDING 1
// Faces one font file may hold. The sizes come from the scale the game draws
// at, so a normal session uses one or two; the cap is only there so a caller
// that animates the scale cannot fill the memory.
#define MAX_FACES_PER_FILE 8

// The style names as the language files spell them, the file each one is
// shipped as, the bold cut of a face that has one, and whether the script
// breaks lines between characters.
struct StyleFont {
  const char *name;
  const char *file;
  const char *boldFile; // nil: the face has one weight
  bool cjk;
};

static const StyleFont styleFonts[TTF_STYLES] = {
    {"standard", "lang/fonts/inter-regular.ttf", nil, false},
    {"heading", "lang/fonts/anton-regular.ttf", nil, false},
    {"zone", "lang/fonts/dancing-script.ttf", nil, false},
    {"japanese", "lang/fonts/noto-sans-jp-regular.ttf",
     "lang/fonts/noto-sans-jp-bold.ttf", true},
    {"chinese-simplified", "lang/fonts/noto-sans-sc-regular.ttf",
     "lang/fonts/noto-sans-sc-bold.ttf", true},
    {"chinese-traditional", "lang/fonts/noto-sans-tc-regular.ttf",
     "lang/fonts/noto-sans-tc-bold.ttf", true},
};

// The cursive face of the zone name of the HUD, chosen by [Display] ZoneFont.
static const char *zoneFontFiles[CTrueTypeFonts::ZONE_FONTS] = {
    "lang/fonts/dancing-script.ttf",
    "lang/fonts/sacramento.ttf",
};

// The system fonts a language is drawn with under [Display] FontSource = system,
// by the name of the face and the file it usually sits in. The first one that
// is there wins.
struct SystemFont {
  const char *name;
  const char *file;
};

static const SystemFont systemFontsJapanese[] = {
    {"Yu Gothic UI", "YuGothR.ttc"},
    {"Meiryo", "meiryo.ttc"},
    {"MS Gothic", "msgothic.ttc"},
};

static const SystemFont systemFontsSimplifiedChinese[] = {
    {"Microsoft YaHei UI", "msyh.ttc"},
    {"SimHei", "simhei.ttf"},
};

static const SystemFont systemFontsTraditionalChinese[] = {
    {"Microsoft JhengHei", "msjh.ttc"},
    {"MingLiU", "mingliu.ttc"},
};

static const SystemFont systemFontsOther[] = {
    {"Segoe UI", "segoeui.ttf"},
    {"Arial", "arial.ttf"},
};

int CTrueTypeFonts::source = CTrueTypeFonts::SOURCE_BUNDLED;
int CTrueTypeFonts::renderer = CTrueTypeFonts::RENDER_TRUETYPE;
int CTrueTypeFonts::zoneFont = CTrueTypeFonts::ZONE_DANCING_SCRIPT;
bool CTrueTypeFonts::enabled = false;
bool CTrueTypeFonts::languageCJK = false;
int CTrueTypeFonts::languageStyle = TTF_STYLE_STANDARD;

namespace {

// ---------------------------------------------------------------------------
// The glyph atlas
// ---------------------------------------------------------------------------

// One page of a face. The pixels are the master copy: the texture is a copy of
// them, uploaded when a glyph was added.
struct AtlasPage {
  std::vector<unsigned char> pixels;
  RwImage *image;
  RwRaster *raster;
  RwTexture *texture;
  int x, y, rowHeight; // the shelf being filled
  bool dirty;
  unsigned generation; // bumped when the page is emptied
  unsigned lastUse;

  AtlasPage()
      : image(nil), raster(nil), texture(nil), x(0), y(0), rowHeight(0),
        dirty(false), generation(1), lastUse(0) {}

  // White with no coverage: the colour never changes, so a bilinear sample of
  // the edge of a glyph blends its coverage and not its colour.
  void Reset(void) {
    if (pixels.empty())
      pixels.resize(PAGE_SIZE * PAGE_SIZE * 4);
    unsigned char *pixel = &pixels[0];
    for (int i = 0; i < PAGE_SIZE * PAGE_SIZE; i++, pixel += 4) {
      pixel[0] = 255;
      pixel[1] = 255;
      pixel[2] = 255;
      pixel[3] = 0;
    }
    x = y = rowHeight = 0;
    dirty = true;
    generation++;
  }

  // The next free box of the page, one shelf at a time.
  bool Place(int width, int height, int &outX, int &outY) {
    if (width > PAGE_SIZE || height > PAGE_SIZE)
      return false;
    if (x + width > PAGE_SIZE) {
      x = 0;
      y += rowHeight;
      rowHeight = 0;
    }
    if (y + height > PAGE_SIZE)
      return false;
    outX = x;
    outY = y;
    x += width;
    if (height > rowHeight)
      rowHeight = height;
    return true;
  }

  // The texture, made from the pixels. Called after glyphs were written.
  bool Upload(void) {
    if (!dirty && texture != nil)
      return true;
    if (image == nil) {
      image = RwImageCreate(PAGE_SIZE, PAGE_SIZE, 32);
      if (image == nil)
        return false;
      RwImageAllocatePixels(image);
    }
    RwUInt8 *target = RwImageGetPixels(image);
    int stride = RwImageGetStride(image);
    for (int row = 0; row < PAGE_SIZE; row++)
      memcpy(target + row * stride, &pixels[row * PAGE_SIZE * 4],
             PAGE_SIZE * 4);

    if (raster == nil)
      raster = RwRasterCreate(PAGE_SIZE, PAGE_SIZE, 32,
                              rwRASTERTYPETEXTURE | rwRASTERFORMAT8888);
    if (raster == nil)
      return false;
    if (RwRasterSetFromImage(raster, image) == nil)
      return false;
    if (texture == nil) {
      texture = RwTextureCreate(raster);
      if (texture == nil)
        return false;
      RwTextureSetFilterMode(texture, rwFILTERLINEAR);
      RwTextureSetAddressing(texture, rwTEXTUREADDRESSCLAMP);
    }
    dirty = false;
    return true;
  }

  void Destroy(void) {
    if (texture != nil) {
      // a texture destroys its raster with it
      RwTextureDestroy(texture);
      texture = nil;
      raster = nil;
    } else if (raster != nil) {
      RwRasterDestroy(raster);
      raster = nil;
    }
    if (image != nil) {
      RwImageDestroy(image);
      image = nil;
    }
  }
};

// Where a glyph is in the atlas, and the box it fills.
struct RasterGlyph {
  int page;
  unsigned generation;
  float u0, v0, u1, v1;
  float left, top, right, bottom;
};

// A font file, read once. Every face of the file shares it.
struct FontFile {
  std::string path; // the path the game asked for, for the log
  std::vector<unsigned char> data;
  int face; // the face inside a collection file
  stbtt_fontinfo info;
  std::string resolved; // what was really opened, for the log

  FontFile() : face(0) {}
};

// A font file at one pixel size: the glyphs it has rasterised, and the pages
// they went into.
struct Face {
  FontFile *file;
  int pixels;
  float scale;  // font units to pixels, for this em
  float ascent; // font ascent, in pixels
  std::map<unsigned, RasterGlyph> glyphs;
  std::vector<AtlasPage> pages;
  unsigned lastUse;
  // How much wider the bitmap font of the game is than this face, by style, one
  // number for the ASCII run and one for the run of the language's script.
  float factor[TTF_STYLES];
  float wideFactor[TTF_STYLES];

  Face() : file(nil), pixels(0), scale(1.0f), ascent(0.0f), lastUse(0) {}
};

// ---------------------------------------------------------------------------
// State
// ---------------------------------------------------------------------------

std::map<std::string, FontFile *> fontFiles;
std::vector<Face *> faces;
std::map<std::string, bool> logged; // one line per missing file
RwTexture *boundTexture = nil;      // the page the sprite buffer holds
unsigned useTicker = 0;
std::string languageInUse;

// The bitmap font's width of a character, installed by CFont.
float (*bitmapAdvance)(wchar c, int style) = nil;

// The file each style resolved to, for the language and source in use.
FontFile *resolvedFiles[TTF_STYLES];

void LogOnce(const std::string &key, const std::string &message) {
  if (logged.find(key) != logged.end())
    return;
  logged[key] = true;
  WARN("%s", message.c_str());
}

std::string Format(const char *format, const char *path) {
  char text[FILEMGR_PATH_SIZE + 128];
  snprintf(text, sizeof(text), format, path);
  return text;
}

// ---------------------------------------------------------------------------
// Reading a font file
// ---------------------------------------------------------------------------

// A name out of a font's name table, compared with the ASCII name the system
// list gives: case, spaces and hyphens do not count. Every name the list uses
// is ASCII, and the name table stores it as UTF-16, so every other byte is the
// character.
bool NamesMatch(const char *name, int length, const char *wanted) {
  const int units = length / 2;
  int a = 0, b = 0;
  for (;;) {
    while (a < units && (name[a * 2] == ' ' || name[a * 2] == '-'))
      a++;
    while (wanted[b] == ' ' || wanted[b] == '-')
      b++;
    if (a >= units || wanted[b] == '\0')
      break;
    char left = name[a * 2];
    char right = wanted[b];
    if (left >= 'A' && left <= 'Z')
      left += 'a' - 'A';
    if (right >= 'A' && right <= 'Z')
      right += 'a' - 'A';
    if (left != right)
      return false;
    a++;
    b++;
  }
  return a >= units && wanted[b] == '\0';
}

// The face of a file that is called what the list says. A .ttc holds several
// and the one carrying that name is the one meant; index 0 is the answer when
// none of them is named that.
int FaceIndexByName(const unsigned char *data, const char *wanted) {
  for (int i = 0; i < 16; i++) {
    int offset = stbtt_GetFontOffsetForIndex(data, i);
    if (offset < 0)
      break;
    stbtt_fontinfo info;
    if (!stbtt_InitFont(&info, data, offset))
      break;
    int length = 0;
    const char *name = stbtt_GetFontNameString(&info, &length, 3, 1, 0x409, 1);
    if (name != nil && length > 0 && NamesMatch(name, length, wanted))
      return i;
  }
  return 0;
}

FontFile *LoadFontFile(const std::string &path, const char *faceName) {
  std::map<std::string, FontFile *>::iterator found = fontFiles.find(path);
  if (found != fontFiles.end())
    return found->second;

  char host[FILEMGR_PATH_SIZE];
  CPHostPath(path.c_str(), host, sizeof(host));

  FILE *handle = fcaseopen(host, "rb");
  if (handle == nil) {
    LogOnce("open:" + path, Format("fonts: %s is not there", path.c_str()));
    return nil;
  }
  fseek(handle, 0, SEEK_END);
  long size = ftell(handle);
  fseek(handle, 0, SEEK_SET);
  if (size <= 0) {
    fclose(handle);
    LogOnce("size:" + path, Format("fonts: %s is empty", path.c_str()));
    return nil;
  }

  FontFile *file = new FontFile();
  file->path = path;
  file->resolved = path;
  file->data.resize((size_t)size);
  if (fread(&file->data[0], 1, (size_t)size, handle) != (size_t)size) {
    fclose(handle);
    delete file;
    LogOnce("read:" + path, Format("fonts: %s does not read", path.c_str()));
    return nil;
  }
  fclose(handle);

  int index = 0;
  if (faceName != nil)
    index = FaceIndexByName(&file->data[0], faceName);
  int offset = stbtt_GetFontOffsetForIndex(&file->data[0], index);
  if (offset < 0 || !stbtt_InitFont(&file->info, &file->data[0], offset)) {
    delete file;
    LogOnce("parse:" + path,
            Format("fonts: %s does not open as a TrueType font", path.c_str()));
    return nil;
  }
  file->face = index;
  fontFiles[path] = file;
  return file;
}

// ---------------------------------------------------------------------------
// Resolving the file of a style
// ---------------------------------------------------------------------------

#ifdef _WIN32
std::string FontsDirectory(void) {
  const char *windir = getenv("WINDIR");
  if (windir == nil || windir[0] == '\0')
    windir = "C:\\Windows";
  std::string directory = windir;
  directory += "\\Fonts\\";
  return directory;
}
#endif

const SystemFont *SystemFontsFor(int style, int *count) {
  if (style == TTF_STYLE_JAPANESE) {
    *count = (int)(sizeof(systemFontsJapanese) / sizeof(SystemFont));
    return systemFontsJapanese;
  }
  if (style == TTF_STYLE_SIMPLIFIED_CHINESE) {
    *count = (int)(sizeof(systemFontsSimplifiedChinese) / sizeof(SystemFont));
    return systemFontsSimplifiedChinese;
  }
  if (style == TTF_STYLE_TRADITIONAL_CHINESE) {
    *count = (int)(sizeof(systemFontsTraditionalChinese) / sizeof(SystemFont));
    return systemFontsTraditionalChinese;
  }
  *count = (int)(sizeof(systemFontsOther) / sizeof(SystemFont));
  return systemFontsOther;
}

// The first system font of the list that this machine has.
FontFile *SystemFontFor(int style) {
#ifdef _WIN32
  int count = 0;
  const SystemFont *fonts = SystemFontsFor(style, &count);
  const std::string directory = FontsDirectory();
  for (int i = 0; i < count; i++) {
    const std::string path = directory + fonts[i].file;
    FILE *handle = fopen(path.c_str(), "rb");
    if (handle == nil)
      continue;
    fclose(handle);
    FontFile *file = LoadFontFile(path, fonts[i].name);
    if (file != nil)
      return file;
  }
#else
  (void)style;
#endif
  return nil;
}

// The file a style is drawn with. Every source falls back to the next one, so a
// missing file never leaves the text blank; what was missing is said once.
FontFile *ResolveFile(int style) {
  if (style < 0 || style >= TTF_STYLES)
    style = TTF_STYLE_STANDARD;
  if (resolvedFiles[style] != nil)
    return resolvedFiles[style];

  const LanguageInfo &language = TheLanguages.Current();

  // The file of the style as this language is written: the weight it asks for
  // in its own file, and for the zone label the cursive face [Display] ZoneFont
  // names. Both are read from files, so a language or the label changes without
  // a rebuild.
  const char *shipped = styleFonts[style].file;
  if (style == TTF_STYLE_ZONE) {
    const int zone = CTrueTypeFonts::ZoneFont();
    if (zone >= 0 && zone < CTrueTypeFonts::ZONE_FONTS)
      shipped = zoneFontFiles[zone];
  } else if (style == CTrueTypeFonts::LanguageStyle() &&
             styleFonts[style].boldFile != nil &&
             cpstricmp(language.font_weight.c_str(), "bold") == 0) {
    shipped = styleFonts[style].boldFile;
  }

  // The language's own hook: a file of its own is used instead of the shipped
  // one, which is how a user's Pricedown or any other TTF gets in.
  if (style == CTrueTypeFonts::LanguageStyle() && !language.font_file.empty()) {
    FontFile *file = LoadFontFile(language.font_file, nil);
    if (file != nil) {
      resolvedFiles[style] = file;
      return file;
    }
  }

  if (CTrueTypeFonts::Source() != CTrueTypeFonts::SOURCE_BUNDLED &&
      style != TTF_STYLE_ZONE) {
    FontFile *file = SystemFontFor(style);
    if (file != nil) {
      resolvedFiles[style] = file;
      return file;
    }
    if (CTrueTypeFonts::Source() == CTrueTypeFonts::SOURCE_SYSTEM)
      LogOnce(std::string("system:") + styleFonts[style].name,
              Format("fonts: no system font for %s, the shipped one is used",
                     styleFonts[style].name));
  }

  FontFile *file = LoadFontFile(shipped, nil);
  if (file != nil) {
    resolvedFiles[style] = file;
    return file;
  }

  // Nothing of its own and no system font: the body face stands in, and the
  // text is drawn with what there is rather than not at all.
  if (style != TTF_STYLE_STANDARD) {
    LogOnce(std::string("fallback:") + styleFonts[style].name,
            Format("fonts: %s is missing, the standard face stands in",
                   styleFonts[style].name));
    file = LoadFontFile(styleFonts[TTF_STYLE_STANDARD].file, nil);
    if (file != nil) {
      resolvedFiles[style] = file;
      return file;
    }
  }
  return nil;
}

// ---------------------------------------------------------------------------
// Faces
// ---------------------------------------------------------------------------

void DestroyFace(Face *face) {
  for (size_t i = 0; i < face->pages.size(); i++)
    face->pages[i].Destroy();
  delete face;
}

// Measures how wide the face has to be drawn for a line of it to be as wide as
// the same line in the bitmap font of the game. Defined below, where the width
// of a glyph is.
void MeasureFactors(Face *face);

Face *FaceForStyle(int style, int pixels) {
  FontFile *file = ResolveFile(style);
  if (file == nil)
    return nil;

  for (size_t i = 0; i < faces.size(); i++)
    if (faces[i]->file == file && faces[i]->pixels == pixels) {
      faces[i]->lastUse = ++useTicker;
      return faces[i];
    }

  // The cap: the face of this file that was drawn from longest ago goes.
  int ofFile = 0;
  Face *oldest = nil;
  for (size_t i = 0; i < faces.size(); i++)
    if (faces[i]->file == file) {
      ofFile++;
      if (oldest == nil || faces[i]->lastUse < oldest->lastUse)
        oldest = faces[i];
    }
  if (ofFile >= MAX_FACES_PER_FILE && oldest != nil) {
    for (size_t p = 0; p < oldest->pages.size(); p++)
      if (oldest->pages[p].texture == boundTexture)
        boundTexture = nil;
    for (size_t i = 0; i < faces.size(); i++)
      if (faces[i] == oldest) {
        faces.erase(faces.begin() + i);
        break;
      }
    DestroyFace(oldest);
  }

  Face *face = new Face();
  face->file = file;
  face->pixels = pixels;
  face->pages.reserve(MAX_PAGES);
  face->scale = stbtt_ScaleForMappingEmToPixels(&file->info, (float)pixels);
  int ascent, descent, lineGap;
  stbtt_GetFontVMetrics(&file->info, &ascent, &descent, &lineGap);
  face->ascent = ascent * face->scale;
  face->lastUse = ++useTicker;
  faces.push_back(face);
  MeasureFactors(face);
  return face;
}

// The faces a character of a style is drawn with: the language's own face
// first, then the face of the style, so a line of Japanese keeps its Latin runs
// in the Latin font and a language whose file lacks a character still draws it.
// The cursive face of the zone label is the other way round: it is the face,
// and the body face of the language is what a character it has not got falls
// back to.
Face *PrimaryFace(int style, int pixels) {
  if (style == TTF_STYLE_ZONE)
    return FaceForStyle(TTF_STYLE_ZONE, pixels);
  if (CTrueTypeFonts::CJKLanguage())
    return FaceForStyle(CTrueTypeFonts::LanguageStyle(), pixels);
  return FaceForStyle(style, pixels);
}

Face *FallbackFace(int style, int pixels) {
  if (style == TTF_STYLE_ZONE)
    return FaceForStyle(CTrueTypeFonts::LanguageStyle(), pixels);
  if (CTrueTypeFonts::CJKLanguage())
    return FaceForStyle(style, pixels);
  return FaceForStyle(CTrueTypeFonts::LanguageStyle(), pixels);
}

int PixelSize(float scaleY) {
  // An even number of pixels: a scale that moves by a fraction of a percent
  // does not make a new atlas, and the size is within a pixel of the ask.
  int pixels = (int)(TEXT_EM * scaleY * 0.5f + 0.5f) * 2;
  if (pixels < 8)
    pixels = 8;
  if (pixels > 160)
    pixels = 160;
  return pixels;
}

bool HasGlyph(Face *face, wchar c) {
  return face != nil && stbtt_FindGlyphIndex(&face->file->info, (int)c) != 0;
}

float AdvanceOf(Face *face, wchar c) {
  int glyph = stbtt_FindGlyphIndex(&face->file->info, (int)c);
  if (glyph == 0)
    glyph = stbtt_FindGlyphIndex(&face->file->info, '?');
  if (glyph == 0)
    return TEXT_EM * 0.5f;
  int advance, leftSideBearing;
  stbtt_GetGlyphHMetrics(&face->file->info, glyph, &advance, &leftSideBearing);
  // pixels at this em, and design units on the way out
  return advance * face->scale * TEXT_EM / (float)face->pixels;
}

// The characters the run of a script other than ASCII is measured on. Any
// character of a CJK script is one em wide in the text font and one cell wide
// in the atlas, so a few of them are the whole story.
const unsigned short kScriptSample[] = {
    0x3002, // 。
    0x3042, // あ
    0x30AB, // カ
    0x4E00, // 一
    0x65E5, // 日
    0x672C, // 本
    0x8A9E, // 語
    0x4E2D, // 中
    0x6587, // 文
    0x9AD4, // 體
};

void MeasureFactors(Face *face) {
  for (int style = 0; style < TTF_STYLES; style++) {
    face->factor[style] = 1.0f;
    face->wideFactor[style] = 1.0f;
    // The cursive face of the zone label keeps its own metrics: it is a script
    // face with connected letters, and pulling it out to the width of the
    // bitmap's chunky bank font would not be the same label any more. The label
    // is right justified, so it grows towards the middle of the screen and stays
    // in its corner.
    if (style == TTF_STYLE_ZONE || bitmapAdvance == nil)
      continue;

    // The ASCII run: the characters every language draws the same way. The sum
    // is what a line of text is made of, so the sum is what is matched; a
    // single character can be a little off either way.
    float bitmap = 0.0f, own = 0.0f;
    for (int c = ' '; c <= '~'; c++) {
      const float width = bitmapAdvance((wchar)c, style);
      if (width < 0.0f || !HasGlyph(face, (wchar)c))
        continue;
      bitmap += width;
      own += AdvanceOf(face, (wchar)c);
    }
    if (bitmap > 0.0f && own > 0.0f)
      face->factor[style] = bitmap / own;

    // The run of the language's own script, when the bitmap font has one.
    bitmap = own = 0.0f;
    for (int i = 0; i < (int)(sizeof(kScriptSample) / sizeof(kScriptSample[0]));
         i++) {
      const wchar c = (wchar)kScriptSample[i];
      const float width = bitmapAdvance(c, style);
      if (width < 0.0f || !HasGlyph(face, c))
        continue;
      bitmap += width;
      own += AdvanceOf(face, c);
    }
    if (bitmap > 0.0f && own > 0.0f)
      face->wideFactor[style] = bitmap / own;
  }
}

// The factor a character of a style is drawn with: the run of the language's
// own script is measured apart from the ASCII run, because the two are laid out
// apart in the bitmap font as well.
float FactorFor(Face *face, int style, wchar c) {
  if (style < 0 || style >= TTF_STYLES)
    style = TTF_STYLE_STANDARD;
  if (styleFonts[style].cjk && c > '~')
    return face->wideFactor[style];
  return face->factor[style];
}

// The atlas page a glyph was put in, rasterising it when it is new. The pages
// of a face fill in turn; when the last one is full the one drawn from longest
// ago is emptied, and the glyphs that were in it go with it.
const RasterGlyph *RasteriseGlyph(Face *face, wchar c) {
  std::map<unsigned, RasterGlyph>::iterator found =
      face->glyphs.find((unsigned)c);
  if (found != face->glyphs.end()) {
    if (found->second.page >= 0 &&
        found->second.generation !=
            face->pages[found->second.page].generation)
      face->glyphs.erase(found); // its page was emptied under it
    else
      return &found->second;
  }

  const stbtt_fontinfo &info = face->file->info;
  int glyph = stbtt_FindGlyphIndex(&info, (int)c);
  if (glyph == 0)
    return nil;

  int x0, y0, x1, y1;
  stbtt_GetGlyphBitmapBox(&info, glyph, face->scale, face->scale, &x0, &y0, &x1,
                          &y1);
  int width = x1 - x0;
  int height = y1 - y0;

  RasterGlyph record;
  record.page = -1;
  record.generation = 1;
  record.u0 = record.v0 = record.u1 = record.v1 = 0.0f;
  record.left = record.top = record.right = record.bottom = 0.0f;

  unsigned char *bitmap = nil;
  if (width > 0 && height > 0) {
    int boxX = x0, boxY = y0;
    bitmap = stbtt_GetGlyphBitmap(&info, face->scale, face->scale, glyph, &width,
                                  &height, &boxX, &boxY);
    if (bitmap == nil)
      width = height = 0;
    else {
      const int cellWidth = width + 2 * GLYPH_PADDING;
      const int cellHeight = height + 2 * GLYPH_PADDING;

      int pageIndex = -1;
      int cellX = 0, cellY = 0;
      for (size_t i = 0; i < face->pages.size(); i++)
        if (face->pages[i].Place(cellWidth, cellHeight, cellX, cellY)) {
          pageIndex = (int)i;
          break;
        }
      if (pageIndex < 0 && (int)face->pages.size() < MAX_PAGES) {
        AtlasPage page;
        page.Reset();
        face->pages.push_back(page);
        pageIndex = (int)face->pages.size() - 1;
        face->pages[pageIndex].Place(cellWidth, cellHeight, cellX, cellY);
      }
      if (pageIndex < 0) {
        // every page is full: the one drawn from longest ago is rebuilt empty
        unsigned oldestUse = face->pages[0].lastUse;
        pageIndex = 0;
        for (size_t i = 1; i < face->pages.size(); i++)
          if (face->pages[i].lastUse < oldestUse) {
            oldestUse = face->pages[i].lastUse;
            pageIndex = (int)i;
          }
        face->pages[pageIndex].Reset();
        face->pages[pageIndex].Place(cellWidth, cellHeight, cellX, cellY);
      }

      AtlasPage &page = face->pages[pageIndex];
      page.lastUse = ++useTicker;

      for (int row = 0; row < height; row++) {
        unsigned char *target =
            &page.pixels[((cellY + GLYPH_PADDING + row) * PAGE_SIZE + cellX +
                          GLYPH_PADDING) * 4];
        const unsigned char *source = bitmap + row * width;
        for (int column = 0; column < width; column++)
          target[column * 4 + 3] = source[column];
      }
      page.dirty = true;

      const float em = TEXT_EM / (float)face->pixels;
      record.page = pageIndex;
      record.generation = page.generation;
      record.u0 = (cellX + GLYPH_PADDING) / (float)PAGE_SIZE;
      record.v0 = (cellY + GLYPH_PADDING) / (float)PAGE_SIZE;
      record.u1 = (cellX + GLYPH_PADDING + width) / (float)PAGE_SIZE;
      record.v1 = (cellY + GLYPH_PADDING + height) / (float)PAGE_SIZE;
      // the box of the ink, from the top of the line: the baseline sits the
      // font's ascent below it
      record.left = boxX * em;
      record.top = (face->ascent + boxY) * em;
      record.right = (boxX + width) * em;
      record.bottom = (face->ascent + boxY + height) * em;
    }
    if (bitmap != nil)
      stbtt_FreeBitmap(bitmap, nil);
  }

  std::pair<std::map<unsigned, RasterGlyph>::iterator, bool> inserted =
      face->glyphs.insert(std::make_pair((unsigned)c, record));
  return &inserted.first->second;
}

} // namespace

// ---------------------------------------------------------------------------
// The class
// ---------------------------------------------------------------------------

const char *CTrueTypeFonts::SourceName(int value) {
  switch (value) {
  case SOURCE_SYSTEM:
    return "system";
  case SOURCE_AUTO:
    return "auto";
  case SOURCE_BUNDLED:
  default:
    return "bundled";
  }
}

const char *CTrueTypeFonts::RendererName(int value) {
  return value == RENDER_BITMAP ? "bitmap" : "truetype";
}

const char *CTrueTypeFonts::ZoneFontName(int value) {
  return value == ZONE_SACRAMENTO ? "sacramento" : "dancing-script";
}

int CTrueTypeFonts::ZoneFontFromName(const char *name) {
  if (name != nil && cpstricmp(name, "sacramento") == 0)
    return ZONE_SACRAMENTO;
  return ZONE_DANCING_SCRIPT;
}

int CTrueTypeFonts::SourceFromName(const char *name) {
  if (name == nil)
    return SOURCE_BUNDLED;
  if (cpstricmp(name, "system") == 0)
    return SOURCE_SYSTEM;
  if (cpstricmp(name, "auto") == 0)
    return SOURCE_AUTO;
  return SOURCE_BUNDLED;
}

int CTrueTypeFonts::RendererFromName(const char *name) {
  if (name != nil && cpstricmp(name, "bitmap") == 0)
    return RENDER_BITMAP;
  return RENDER_TRUETYPE;
}

void CTrueTypeFonts::SetSource(int value) {
  if (value < 0 || value >= SOURCES)
    value = SOURCE_BUNDLED;
  if (value == source)
    return;
  source = value;
  Clear();
  languageInUse.clear();
  Refresh();
}

void CTrueTypeFonts::SetRenderer(int value) {
  if (value < 0 || value >= RENDERERS)
    value = RENDER_TRUETYPE;
  renderer = value;
  Refresh();
}

void CTrueTypeFonts::SetZoneFont(int value) {
  if (value < 0 || value >= ZONE_FONTS)
    value = ZONE_DANCING_SCRIPT;
  if (value == zoneFont)
    return;
  zoneFont = value;
  Clear();
  languageInUse.clear();
  Refresh();
}

void CTrueTypeFonts::Clear(void) {
  for (size_t i = 0; i < faces.size(); i++)
    DestroyFace(faces[i]);
  faces.clear();
  for (std::map<std::string, FontFile *>::iterator i = fontFiles.begin();
       i != fontFiles.end(); ++i)
    delete i->second;
  fontFiles.clear();
  for (int i = 0; i < TTF_STYLES; i++)
    resolvedFiles[i] = nil;
  boundTexture = nil;
  useTicker = 0;
}

void CTrueTypeFonts::Shutdown(void) { Clear(); }

void CTrueTypeFonts::Refresh(void) {
  const LanguageInfo &language = TheLanguages.Current();

  languageStyle = TTF_STYLE_STANDARD;
  for (int i = 0; i < TTF_STYLES; i++)
    if (cpstricmp(language.font.c_str(), styleFonts[i].name) == 0)
      languageStyle = i;
  languageCJK = styleFonts[languageStyle].cjk;

  // The atlases of the language that was in use are of no use to the new one,
  // and a file it needs may be the one the old one brought: they all go.
  if (languageInUse != language.code) {
    Clear();
    languageInUse = language.code;
  }

  enabled = false;
  if (renderer == RENDER_TRUETYPE) {
    FontFile *file = ResolveFile(languageStyle);
    enabled = file != nil;
    if (enabled)
      INFO("fonts: %s is drawn with %s\n", language.code.c_str(),
           file->resolved.c_str());
    else
      LogOnce("nofont:" + language.code,
              Format("fonts: %s has no text font that can be found, the bitmap "
                     "font is used",
                     language.code.c_str()));
  }
}

const char *CTrueTypeFonts::LanguageFile(void) {
  FontFile *file = ResolveFile(languageStyle);
  return file != nil ? file->resolved.c_str() : "";
}

float CTrueTypeFonts::LineHeight(void) { return TEXT_EM; }

void CTrueTypeFonts::SetBitmapMetrics(BitmapAdvanceFunc advance) {
  bitmapAdvance = advance;
  // A face measures itself against the bitmap font when it is made, so the ones
  // already made are made again with the new measure.
  for (size_t i = 0; i < faces.size(); i++)
    MeasureFactors(faces[i]);
}

float CTrueTypeFonts::WidthFactor(int style, float scaleY, wchar sample) {
  if (!enabled)
    return 1.0f;
  Face *face = PrimaryFace(style, PixelSize(scaleY));
  if (face == nil)
    return 1.0f;
  return FactorFor(face, style, sample);
}

float CTrueTypeFonts::Advance(wchar c, int style, float scaleY) {
  if (!enabled)
    return 0.0f;
  const int pixels = PixelSize(scaleY);
  Face *face = PrimaryFace(style, pixels);
  if (face == nil)
    return 0.0f;
  if (!HasGlyph(face, c)) {
    Face *fallback = FallbackFace(style, pixels);
    if (fallback != face && HasGlyph(fallback, c))
      return AdvanceOf(fallback, c) * FactorFor(fallback, style, c);
  }
  return AdvanceOf(face, c) * FactorFor(face, style, c);
}

bool CTrueTypeFonts::Glyph(wchar c, int style, float scaleY,
                           TrueTypeGlyph &out) {
  if (!enabled)
    return false;
  const int pixels = PixelSize(scaleY);
  Face *primary = PrimaryFace(style, pixels);
  if (primary == nil)
    return false;

  Face *face = primary;
  if (!HasGlyph(face, c)) {
    Face *fallback = FallbackFace(style, pixels);
    if (fallback != face && HasGlyph(fallback, c))
      face = fallback;
  }
  if (!HasGlyph(face, c))
    return false;

  const RasterGlyph *glyph = RasteriseGlyph(face, c);
  if (glyph == nil)
    return false;

  // The width of the original: the glyph is drawn as wide as the bitmap font
  // drew the same character, at the same height.
  const float width = FactorFor(face, style, c);
  out.advance = AdvanceOf(face, c) * width;
  out.left = glyph->left * width;
  out.top = glyph->top;
  out.right = glyph->right * width;
  out.bottom = glyph->bottom;
  out.u0 = glyph->u0;
  out.v0 = glyph->v0;
  out.u1 = glyph->u1;
  out.v1 = glyph->v1;
  out.texture = nil;

  if (glyph->page >= 0) {
    AtlasPage &page = face->pages[glyph->page];
    if (!page.Upload())
      return false;
    out.texture = page.texture;
  }
  return true;
}
