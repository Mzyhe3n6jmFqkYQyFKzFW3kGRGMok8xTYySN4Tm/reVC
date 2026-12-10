#ifndef __GTA_LANGUAGE_H__
#define __GTA_LANGUAGE_H__

#include <map>
#include <string>
#include <vector>

// Wide text as the language files hold it: UTF-16, one unit per character. The
// engine's own wchar is the same 16 bits, but a different type, so the loader
// keeps the two apart and copies across where the table is built.
typedef std::u16string LanguageText;

// One of the files in the game's lang directory. The file is complete on its
// own: it holds every key of the language and says what it wants to be drawn
// with, so nothing here is inherited from another language.
struct LanguageInfo {
  std::string code;    // [meta] code, or the file name without the extension
  std::string name;    // [meta] name, the language's own name
  std::string font;    // [meta] font, the text font style the language prefers
  // [meta] font_file, the file its style is drawn with instead of the one the
  // game ships: the hook for a font of the player's own.
  std::string font_file;
  // [meta] font_weight, "regular" or "bold": which cut of the language's face
  // it is drawn with. A face that has no bold cut is drawn regular either way.
  std::string font_weight;
  std::string bitmap;  // [meta] bitmap, its bitmap font if it has one
  std::string texture; // the font texture inside that file
  std::string cells;   // [meta] cells, the character to atlas cell table
  int columns;         // the atlas grid the cells belong to
  int rows;
  std::string note; // [meta] note, shown in the menu when it is set

  // [names] what this language calls the other ones, by code
  std::map<std::string, std::string> names;

  std::string file; // the path it was read from
};

// The languages are the lang/*.toml files of the game, in the order of their
// own names. One of them is selected at a time; the setting that remembers the
// choice is the language's code, not a number, so a file that comes or goes
// does not change which language the game is in.
class CLanguages {
public:
  // Reads the directory. A file that does not parse is skipped with one log
  // line; two files with the same code are both kept and the later one wins,
  // which is said in the log too.
  bool Load(void);
  void Clear(void);

  int Count(void) const;
  const LanguageInfo &At(int index) const;
  int IndexOf(const char *code) const;

  int CurrentIndex(void) const { return current; }
  const LanguageInfo &Current(void) const { return At(current); }
  const char *CurrentCode(void) const;

  // Selects a language by code. Returns false, and keeps the current one, when
  // there is no such language.
  bool Select(const char *code);
  bool SelectIndex(int index);

  // The name the menu shows for a language: what the current language calls it,
  // and its own name when the current language has no word for it.
  const char *DisplayName(int index) const;

  // The atlas cell of a character of the current language, or NO_CELL when its
  // bitmap font has no glyph for it. A language with no cells table has no
  // cells at all, and the caller keeps its own mapping.
  bool HasCells(void) const { return !cells.empty(); }
  enum { NO_CELL = 0xFFFF };
  wchar CellOf(wchar c) const;

private:
  std::vector<LanguageInfo> languages;
  int current;
  // character -> atlas cell, from the [cells] table of the current language
  std::map<wchar, wchar> cells;

  bool ReadFile(const char *path, LanguageInfo &out);
  void ReadCells(const LanguageInfo &language);
};

extern CLanguages TheLanguages;

// UTF-8 to UTF-16. A byte that does not start a valid sequence, and a code
// point beyond the last one a character holds, become a question mark rather
// than something that is not text at all.
void Utf8ToWide(const char *text, LanguageText &out);

// The game's own file for a language code, "lang/<code>.toml". The mods' copies
// of it are found by the mod loader, which answers with the path of each one.
void LanguageFilePath(const char *code, char *out, int size);

// The [text] table of a language file, key to UTF-8 value. A mod merges its own
// [text] over the table with this, so it may hold one key or all of them.
bool ReadLanguageTextFile(const char *path,
                          std::map<std::string, std::string> &text);

#endif // __GTA_LANGUAGE_H__
