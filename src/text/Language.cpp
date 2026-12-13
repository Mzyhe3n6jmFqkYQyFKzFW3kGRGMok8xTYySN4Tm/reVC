#include "common.h"

#include "crossplatform.h"
#include "FileMgr.h"
#include "Language.h"

#include <algorithm>
#include <stdio.h>
#include <string.h>
#include "toml.hpp"

CLanguages TheLanguages;

void LanguageFilePath(const char *code, char *out, int size) {
  snprintf(out, size, "lang/%s.toml", code);
}

void Utf8ToWide(const char *text, LanguageText &out) {
  out.clear();
  const unsigned char *s = (const unsigned char *)text;

  while (*s != '\0') {
    unsigned code;
    int extra;

    if (*s < 0x80) {
      code = *s;
      extra = 0;
    } else if ((*s & 0xE0) == 0xC0) {
      code = *s & 0x1F;
      extra = 1;
    } else if ((*s & 0xF0) == 0xE0) {
      code = *s & 0x0F;
      extra = 2;
    } else if ((*s & 0xF8) == 0xF0) {
      code = *s & 0x07;
      extra = 3;
    } else {
      out += u'?';
      s++;
      continue;
    }

    s++;
    bool valid = true;
    for (int i = 0; i < extra; i++) {
      if ((s[i] & 0xC0) != 0x80) {
        valid = false;
        break;
      }
      code = (code << 6) | (s[i] & 0x3F);
    }
    if (!valid) {
      out += u'?';
      continue;
    }
    s += extra;

    out += (char16_t)(code > 0xFFFF ? u'?' : code);
  }
}

// One string of a TOML table, or an empty one when the key is not there or is
// not a string.
static std::string TableString(const toml::table *table, const char *key) {
  if (table == nil)
    return "";
  const toml::node *node = table->get(key);
  if (node == nil)
    return "";
  if (auto value = node->value<std::string>())
    return *value;
  return "";
}

static int TableInt(const toml::table *table, const char *key, int fallback) {
  if (table == nil)
    return fallback;
  const toml::node *node = table->get(key);
  if (node == nil)
    return fallback;
  if (auto value = node->value<int64_t>())
    return (int)*value;
  return fallback;
}

// The name without its directory and its extension: the code a language file
// uses when it does not name one itself.
static std::string FileStem(const char *path) {
  const char *name = strrchr(path, '/');
  const char *back = strrchr(path, '\\');
  if (back != nil && (name == nil || back > name))
    name = back;
  name = name == nil ? path : name + 1;

  std::string stem = name;
  size_t dot = stem.find_last_of('.');
  if (dot != std::string::npos)
    stem = stem.substr(0, dot);
  return stem;
}

static bool ParseFile(const char *path, toml::table &file) {
  char host[FILEMGR_PATH_SIZE];
  char corrected[FILEMGR_PATH_SIZE];
  CPHostPath(path, host, sizeof(host));
  const char *readPath = CPReadPath(host, corrected, sizeof(corrected));

  try {
    file = toml::parse_file(readPath);
    return true;
  } catch (const toml::parse_error &error) {
    INFO("lang: %s skipped, it does not parse: %s\n", path,
         error.description().data());
    return false;
  }
}

bool ReadLanguageTextFile(const char *path,
                          std::map<std::string, std::string> &text) {
  toml::table file;
  if (!ParseFile(path, file))
    return false;

  const toml::table *values = file.get_as<toml::table>("text");
  if (values == nil) {
    debug("lang: %s has no [text] table\n", path);
    return false;
  }

  for (const auto &entry : *values) {
    auto value = entry.second.value<std::string>();
    if (!value)
      continue;
    text[std::string(entry.first.str())] = *value;
  }
  return true;
}

bool CLanguages::ReadFile(const char *path, LanguageInfo &out) {
  toml::table file;
  if (!ParseFile(path, file))
    return false;

  // A language file is one with text in it. The cells table of a language and
  // any other toml that lives next to the languages have none, and are not
  // languages.
  if (file.get_as<toml::table>("text") == nil) {
    debug("lang: %s skipped, it has no [text] table\n", path);
    return false;
  }

  const toml::table *meta = file.get_as<toml::table>("meta");

  out = LanguageInfo();
  out.code = TableString(meta, "code");
  if (out.code.empty())
    out.code = FileStem(path);
  out.name = TableString(meta, "name");
  if (out.name.empty())
    out.name = out.code;
  out.font = TableString(meta, "font");
  out.font_file = TableString(meta, "font_file");
  out.font_weight = TableString(meta, "font_weight");
  out.bitmap = TableString(meta, "bitmap");
  out.texture = TableString(meta, "texture");
  out.cells = TableString(meta, "cells");
  out.note = TableString(meta, "note");
  out.columns = TableInt(meta, "columns", 0);
  out.rows = TableInt(meta, "rows", 0);
  out.file = path;

  if (const toml::table *names = file.get_as<toml::table>("names"))
    for (const auto &entry : *names)
      if (auto value = entry.second.value<std::string>())
        out.names[std::string(entry.first.str())] = *value;

  // The grid the cells belong to is as much a property of the atlas as of the
  // language, and the cells file says it too; a language file only has to name
  // it when the two disagree.
  if (!out.cells.empty() && (out.columns == 0 || out.rows == 0)) {
    toml::table cellsFile;
    if (ParseFile(out.cells.c_str(), cellsFile)) {
      const toml::table *cellsMeta = cellsFile.get_as<toml::table>("meta");
      if (out.columns == 0)
        out.columns = TableInt(cellsMeta, "columns", 0);
      if (out.rows == 0)
        out.rows = TableInt(cellsMeta, "rows", 0);
    }
  }

  return true;
}

void CLanguages::ReadCells(const LanguageInfo &language) {
  cells.clear();
  if (language.cells.empty())
    return;

  toml::table file;
  if (!ParseFile(language.cells.c_str(), file)) {
    WARN("lang: %s is used without its atlas cells\n", language.code.c_str());
    return;
  }

  const toml::table *table = file.get_as<toml::table>("cells");
  if (table == nil) {
    WARN("lang: %s has no [cells] table\n", language.cells.c_str());
    return;
  }

  for (const auto &entry : *table) {
    // a cell is one character of the language; anything else is not a cell
    LanguageText character;
    Utf8ToWide(std::string(entry.first.str()).c_str(), character);
    if (character.size() != 1)
      continue;
    auto cell = entry.second.value<int64_t>();
    if (!cell || *cell < 0 || *cell > 0xFFFF)
      continue;
    cells[character[0]] = (wchar)*cell;
  }

  INFO("lang: %s, %d cells\n", language.cells.c_str(), (int)cells.size());
}

void CLanguages::Clear(void) {
  languages.clear();
  cells.clear();
  current = 0;
}

bool CLanguages::Load(void) {
  Clear();

  // The directory listing is sorted by file name so two runs read the files in
  // the same order; the list itself is then put in name order below.
  std::vector<std::string> files;
  for (CPDirectoryIterator it("lang", "*.toml"); it.Next();) {
    const CPFileInfo &entry = it.Entry();
    if (entry.directory)
      continue;
    files.push_back(std::string("lang/") + entry.name);
  }
  std::sort(files.begin(), files.end());

  for (size_t i = 0; i < files.size(); i++) {
    LanguageInfo language;
    if (!ReadFile(files[i].c_str(), language))
      continue;

    // Two files with the same language: the later one wins, and both are named
    // in the log so a forgotten copy is visible.
    int existing = IndexOf(language.code.c_str());
    if (existing >= 0) {
      INFO("lang: %s has code \"%s\" like %s, %s wins\n", files[i].c_str(),
           language.code.c_str(), languages[existing].file.c_str(),
           files[i].c_str());
      languages[existing] = language;
    } else {
      languages.push_back(language);
    }
  }

  // Name order, and the code breaks a tie so the order does not depend on the
  // directory listing.
  std::stable_sort(languages.begin(), languages.end(),
                   [](const LanguageInfo &a, const LanguageInfo &b) {
                     if (a.name != b.name)
                       return a.name < b.name;
                     return a.code < b.code;
                   });

  current = 0;
  int english = IndexOf("en-us");
  if (english >= 0)
    current = english;
  if (!languages.empty())
    ReadCells(languages[current]);

  INFO("lang: %d languages in lang/, %s is selected\n", (int)languages.size(),
       CurrentCode());
  return !languages.empty();
}

int CLanguages::Count(void) const { return (int)languages.size(); }

const LanguageInfo &CLanguages::At(int index) const {
  static LanguageInfo none;
  if (index < 0 || index >= (int)languages.size())
    return none;
  return languages[index];
}

int CLanguages::IndexOf(const char *code) const {
  if (code == nil)
    return -1;
  for (size_t i = 0; i < languages.size(); i++)
    if (cpstricmp(languages[i].code.c_str(), code) == 0)
      return (int)i;
  return -1;
}

const char *CLanguages::CurrentCode(void) const {
  static const char none[] = "en-us";
  if (current < 0 || current >= (int)languages.size())
    return none;
  return languages[current].code.c_str();
}

bool CLanguages::Select(const char *code) {
  int index = IndexOf(code);
  if (index < 0) {
    WARN("lang: there is no language \"%s\", %s stays\n",
         code == nil ? "" : code, CurrentCode());
    return false;
  }
  return SelectIndex(index);
}

bool CLanguages::SelectIndex(int index) {
  if (index < 0 || index >= (int)languages.size())
    return false;
  current = index;
  ReadCells(languages[current]);
  return true;
}

const char *CLanguages::DisplayName(int index) const {
  const LanguageInfo &language = At(index);
  if (index < 0 || index >= (int)languages.size())
    return "";

  const LanguageInfo &spoken = Current();
  std::map<std::string, std::string>::const_iterator it =
      spoken.names.find(language.code);
  if (it != spoken.names.end() && !it->second.empty())
    return it->second.c_str();

  // Nobody translated this one: it shows its own name, which is what its own
  // menu shows too.
  return language.name.c_str();
}

wchar CLanguages::CellOf(wchar c) const {
  std::map<wchar, wchar>::const_iterator it = cells.find(c);
  if (it != cells.end())
    return it->second;
  return NO_CELL;
}
