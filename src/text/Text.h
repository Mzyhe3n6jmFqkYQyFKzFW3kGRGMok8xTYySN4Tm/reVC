#ifndef __GTA_TEXT_H__
#define __GTA_TEXT_H__

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "Language.h"

const char *UnicodeToAscii(wchar *src);
// the caller only reads this; it returns the module's static buffer
const char *UnicodeToAsciiForSaveLoad(wchar *src);
void TextCopy(wchar *dst, const wchar *src);

// The text table of the language that is selected: lang/<code>.toml of the
// game, the mods' copies of it and their lang/all.toml on top, and the .fxt
// files last. A key this language does not have is answered with the en-us
// value, and a key no language has with the key itself, so a lookup never
// fails.
class CText {
public:
  CText(void);
  void Load(void);
  void Unload(void);
  wchar *Get(const char *key);
  // Whether this key has a value at all, without asking Get for one: a caller
  // that prints the key of a missing entry as text asks this first.
  bool Has(const char *key);
  void AddCustomKey(const char *key, const wchar *text);

private:
  // Every value of the table, NUL terminated, one after the other: Get hands
  // out a pointer into this and the printing code may write to the string it
  // was given, which is what the table always allowed.
  std::vector<wchar> data;
  std::unordered_map<std::string, uint32> offsets;

  // Keys whose value came from en-us because this language has none. A key
  // leaves the set when it is first used, so the log says it once.
  std::unordered_set<std::string> fromFallback;

  // Keys the engine itself needs, for menus and messages that have no entry in
  // the game's own text table. They are looked up before the table, so a key
  // defined here wins, and they survive a language change because loading a
  // language only rebuilds the table.
  enum { MAX_CUSTOM_KEYS = 128, CUSTOM_KEY_LEN = 8, CUSTOM_TEXT_LEN = 128 };
  struct {
    char key[CUSTOM_KEY_LEN];
    wchar text[CUSTOM_TEXT_LEN];
  } customKeys[MAX_CUSTOM_KEYS];
  int numCustomKeys;
  static void CopyCustomText(wchar *dst, const wchar *src);

  // Fake text: KEY value lines from .fxt files, checked after the engine keys
  // and before the table. It is not a translation format: it is extra entries
  // on top of whatever language is loaded.
  std::unordered_map<std::string, uint32> fakeText;
  void AddExtraText(const char *key, const char *value);
  void LoadExtraText(void);
  void UnloadExtraText(void);

  void LoadTable(const char *code);
  // Copies a string into the value buffer and answers where it starts.
  uint32 Append(const LanguageText &text);
  uint32 Append(const std::string &utf8);
  uint32 Append(const wchar *text);
  // The key a lookup uses: at most seven characters, upper case, so a .fxt and
  // a language file spell the same key the same way.
  static std::string LookupKey(const char *key);
};

extern CText TheText;

#endif // __GTA_TEXT_H__
