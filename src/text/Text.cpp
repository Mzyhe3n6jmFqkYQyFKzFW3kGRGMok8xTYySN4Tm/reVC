#include "common.h"
#include "crossplatform.h"

#include "FileMgr.h"
#include <algorithm>
#include <ctype.h>
#include <string>
#include "Frontend.h"
#include "Language.h"
#include "Messages.h"
#include "ModLoader.h"
#include "Text.h"

CText TheText;

CText::CText(void) { numCustomKeys = 0; }

void CText::CopyCustomText(wchar *dst, const wchar *src) {
  int i = 0;
  for (; i < CUSTOM_TEXT_LEN - 1 && src[i] != '\0'; i++)
    dst[i] = src[i];
  dst[i] = '\0';
}

void CText::AddCustomKey(const char *key, const wchar *text) {
  if (key == nil || text == nil)
    return;

  for (int i = 0; i < numCustomKeys; i++) {
    if (strncmp(customKeys[i].key, key, CUSTOM_KEY_LEN - 1) == 0) {
      CopyCustomText(customKeys[i].text, text);
      return;
    }
  }

  if (numCustomKeys >= MAX_CUSTOM_KEYS) {
    debug("text: no room for key %s\n", key);
    return;
  }

  strncpy(customKeys[numCustomKeys].key, key, CUSTOM_KEY_LEN - 1);
  customKeys[numCustomKeys].key[CUSTOM_KEY_LEN - 1] = '\0';
  CopyCustomText(customKeys[numCustomKeys].text, text);
  numCustomKeys++;
}

// Keys are at most seven characters in the game's own lookups, and the files
// are written in upper case; comparing that far and ignoring the case is what
// the .fxt files always did, and it lets a language file spell a key the way a
// mod's file does.
std::string CText::LookupKey(const char *key) {
  std::string lookup;
  if (key == nil)
    return lookup;
  for (int i = 0; i < CUSTOM_KEY_LEN - 1 && key[i] != '\0'; i++)
    lookup += (char)toupper((unsigned char)key[i]);
  return lookup;
}

uint32 CText::Append(const LanguageText &text) {
  uint32 offset = (uint32)data.size();
  for (size_t i = 0; i < text.size(); i++)
    data.push_back((wchar)text[i]);
  data.push_back(0);
  return offset;
}

uint32 CText::Append(const std::string &utf8) {
  LanguageText text;
  Utf8ToWide(utf8.c_str(), text);
  return Append(text);
}

uint32 CText::Append(const wchar *text) {
  uint32 offset = (uint32)data.size();
  for (; *text != '\0'; text++)
    data.push_back(*text);
  data.push_back(0);
  return offset;
}

// Reads one language file on top of another: the base file of the language, the
// mods' copy of it, and their all.toml, in that order. The values come out in
// UTF-8, as the files have them.
static void ReadTextLayer(const char *path,
                          std::map<std::string, std::string> &into,
                          bool *read = nil) {
  std::map<std::string, std::string> layer;
  if (!ReadLanguageTextFile(path, layer)) {
    if (read != nil)
      *read = false;
    return;
  }
  if (read != nil)
    *read = true;
  for (std::map<std::string, std::string>::iterator it = layer.begin();
       it != layer.end(); ++it)
    into[it->first] = it->second;
}

void CText::LoadTable(const char *code) {
  std::map<std::string, std::string> values;
  std::map<std::string, std::string> english;
  char path[64];

  bool isEnglish = cpstricmp(code, "en-us") == 0;

  // The fallback is en-us with the mods' copies of it on top. A mod's all.toml
  // is not part of it: that one belongs to the language that is loaded.
  if (!isEnglish) {
    LanguageFilePath("en-us", path, sizeof(path));
    ReadTextLayer(path, english);
    int count = CModLoader::GetProvidedFileCount(path);
    for (int i = 0; i < count; i++)
      if (const char *mod = CModLoader::GetProvidedFile(path, i))
        ReadTextLayer(mod, english);
  }

  // The language itself: its base file, then the mods' own copy of it, then
  // their all.toml, each one overriding the key it names.
  LanguageFilePath(code, path, sizeof(path));
  bool baseRead = false;
  ReadTextLayer(path, values, &baseRead);
  if (!baseRead)
    WARN("text: %s could not be read, the en-us values are used where it has "
         "none\n",
         path);

  int count = CModLoader::GetProvidedFileCount(path);
  for (int i = 0; i < count; i++)
    if (const char *mod = CModLoader::GetProvidedFile(path, i))
      ReadTextLayer(mod, values);

  char languageFile[64];
  strncpy(languageFile, path, sizeof(languageFile) - 1);
  languageFile[sizeof(languageFile) - 1] = '\0';

  LanguageFilePath("all", path, sizeof(path));
  count = CModLoader::GetProvidedFileCount(path);
  for (int i = 0; i < count; i++)
    if (const char *mod = CModLoader::GetProvidedFile(path, i))
      ReadTextLayer(mod, values);

  // en-us first, so a key this language does not have still answers with the
  // English one; the language's own value is written after it and wins, and a
  // key only English has is remembered so the first use of it can say so.
  int fallbackKeys = 0;
  for (std::map<std::string, std::string>::iterator it = english.begin();
       it != english.end(); ++it) {
    if (values.find(it->first) != values.end())
      continue;
    std::string key = LookupKey(it->first.c_str());
    if (offsets.find(key) != offsets.end())
      continue;
    offsets[key] = Append(it->second);
    fromFallback.insert(key);
    fallbackKeys++;
  }

  for (std::map<std::string, std::string>::iterator it = values.begin();
       it != values.end(); ++it)
    offsets[LookupKey(it->first.c_str())] = Append(it->second);

  INFO("text: %s, %d keys, %d from en-us\n", languageFile,
       (int)offsets.size(), fallbackKeys);
  if (!isEnglish && english.empty())
    WARN("text: lang/en-us.toml is missing, a key %s has no value at all\n",
         code);
}

void CText::Load(void) {
  Unload();

  LoadTable(TheLanguages.CurrentCode());

  // after the table, so a mod's fake text is on top of it
  LoadExtraText();
}

void CText::Unload(void) {
  CMessages::ClearAllMessagesDisplayedByGame();
  data.clear();
  offsets.clear();
  fromFallback.clear();
  UnloadExtraText();
}

void CText::UnloadExtraText(void) { fakeText.clear(); }

void CText::AddExtraText(const char *key, const char *value) {
  if (key == nil || *key == '\0')
    return;

  // the .fxt files are bytes, one per character
  LanguageText wide;
  for (const char *c = value; *c != '\0'; c++)
    wide += (char16_t)(unsigned char)*c;

  std::string lookup = LookupKey(key);
  if (strlen(key) > CUSTOM_KEY_LEN - 1)
    debug("text: key %s is longer than %d characters, as %s\n", key,
          CUSTOM_KEY_LEN - 1, lookup.c_str());
  fakeText[lookup] = Append(wide);
}

// A mod's .fxt is one "KEY value" per line with '#' starting a comment. It adds
// entries on top of the table, whatever language is loaded; it is not a
// translation format of its own.
void CText::LoadExtraText(void) {
  UnloadExtraText();

  int files = CModLoader::GetTextFileCount();
  int used = 0;
  for (int f = 0; f < files; f++) {
    const char *path = CModLoader::GetTextFile(f);
    if (path == nil)
      continue;

    const char *dot = strrchr(path, '.');
    if (dot == nil || cpstricmp(dot, ".fxt") != 0) {
      debug("text: %s is not a .fxt file, skipped\n", path);
      continue;
    }

    char host[FILEMGR_PATH_SIZE];
    CPHostPath(path, host, sizeof(host));

    FILE *file = fcaseopen(host, "rb");
    if (file == nil) {
      debug("text: cannot open %s\n", path);
      continue;
    }

    char line[1024];
    int lines = 0;
    while (fgets(line, sizeof(line), file)) {
      char *comment = strchr(line, '#');
      if (comment != nil)
        *comment = '\0';

      char *key = line;
      while (*key == ' ' || *key == '\t')
        key++;
      char *value = key;
      while (*value != '\0' && *value != ' ' && *value != '\t')
        value++;
      if (value == key)
        continue;
      if (*value != '\0')
        *value++ = '\0';
      while (*value == ' ' || *value == '\t')
        value++;

      size_t len = strlen(value);
      while (len > 0 && (value[len - 1] == '\r' || value[len - 1] == '\n' ||
                         value[len - 1] == ' ' || value[len - 1] == '\t'))
        value[--len] = '\0';

      AddExtraText(key, value);
      lines++;
    }

    fclose(file);
    debug("text: %s, %d lines\n", path, lines);
    used++;
  }

  debug("text: %d fake text entries from %d files\n", (int)fakeText.size(),
        used);
}

wchar *CText::Get(const char *key) {
  for (int i = 0; i < numCustomKeys; i++)
    if (strncmp(customKeys[i].key, key, CUSTOM_KEY_LEN - 1) == 0)
      return customKeys[i].text;

  std::string lookup = LookupKey(key);

  std::unordered_map<std::string, uint32>::iterator it = fakeText.find(lookup);
  if (it != fakeText.end())
    return &data[it->second];

  it = offsets.find(lookup);
  if (it != offsets.end()) {
    // the first use of a key this language has none of is worth a line; the set
    // shrinks, so it is one line per key and not one per frame
    if (!fromFallback.empty() && fromFallback.erase(lookup) != 0)
      debug("text: %s has no %s, the en-us value is used\n",
            TheLanguages.CurrentCode(), key);
    return &data[it->second];
  }

  // No language has it. The key is the answer: a menu shows the name of the
  // entry that is missing, which is what makes it findable.
  static wchar missing[CUSTOM_TEXT_LEN];
  int i = 0;
  for (; i < CUSTOM_TEXT_LEN - 1 && key[i] != '\0'; i++)
    missing[i] = (wchar)(unsigned char)key[i];
  missing[i] = '\0';
  return missing;
}

bool CText::Has(const char *key) {
  for (int i = 0; i < numCustomKeys; i++)
    if (strncmp(customKeys[i].key, key, CUSTOM_KEY_LEN - 1) == 0)
      return true;

  std::string lookup = LookupKey(key);
  return fakeText.find(lookup) != fakeText.end() ||
         offsets.find(lookup) != offsets.end();
}

// The table is Unicode, so the old cell to CP1252 mapping is gone: a Latin-1
// character is its own byte, a handful of the marks the tables use have a
// plain ASCII stand-in, and anything else is a '#'. Only text written to a
// file goes through this, never what is drawn.
const char *UnicodeToAscii(wchar *src) {
  static char aStr[256];
  int len;
  for (len = 0; *src != '\0' && len < 256 - 1; len++, src++) {
    wchar c = *src;
    if (c < 0x80)
      aStr[len] = (char)c;
    else if (c <= 0xFF)
      aStr[len] = (char)c;
    else
      switch (c) {
      case 0x2018:
      case 0x2019:
        aStr[len] = '\'';
        break;
      case 0x201C:
      case 0x201D:
        aStr[len] = '"';
        break;
      case 0x2013:
      case 0x2014:
        aStr[len] = '-';
        break;
      case 0x2026:
        aStr[len] = '.';
        break;
      default:
        aStr[len] = '#';
        break;
      }
  }
  aStr[len] = '\0';
  return aStr;
}

const char *UnicodeToAsciiForSaveLoad(wchar *src) {
  static char aStr[256];
  int len;
  for (len = 0; *src != '\0' && len < 256; len++, src++)
    if (*src < 256)
      aStr[len] = *src;
    else
      aStr[len] = '#';
  aStr[len] = '\0';
  return aStr;
}

void TextCopy(wchar *dst, const wchar *src) {
  while ((*dst++ = *src++) != '\0')
    ;
}
