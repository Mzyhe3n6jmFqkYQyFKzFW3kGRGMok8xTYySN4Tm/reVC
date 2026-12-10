#include "common.h"
#include "crossplatform.h"

#include "FileMgr.h"
#include <algorithm>
#include <ctype.h>
#include <string>
#ifdef MORE_LANGUAGES
#include "Game.h"
#endif
#include "Frontend.h"
#include "Messages.h"
#include "ModLoader.h"
#include "Text.h"
#include "Timer.h"

wchar WideErrorString[25];

CText TheText;

CText::CText(void) {
  encoding = 'e';
  bHasMissionTextOffsets = false;
  bIsMissionTextLoaded = false;
  memset(szMissionTableName, 0, sizeof(szMissionTableName));
  memset(WideErrorString, 0, sizeof(WideErrorString));
  numCustomKeys = 0;
}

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

void CText::Load(void) {
  char filename[32];
  size_t offset;
  int file;
  bool tkey_loaded = false, tdat_loaded = false;
  ChunkHeader m_ChunkHeader;

  bIsMissionTextLoaded = false;
  bHasMissionTextOffsets = false;

  Unload();

  CFileMgr::SetDir("TEXT");
  switch (FrontEndMenuManager.m_PrefsLanguage) {
  case CMenuManager::LANGUAGE_AMERICAN:
    sprintf(filename, "AMERICAN.GXT");
    break;
  case CMenuManager::LANGUAGE_FRENCH:
    sprintf(filename, "FRENCH.GXT");
    break;
  case CMenuManager::LANGUAGE_GERMAN:
    sprintf(filename, "GERMAN.GXT");
    break;
  case CMenuManager::LANGUAGE_ITALIAN:
    sprintf(filename, "ITALIAN.GXT");
    break;
  case CMenuManager::LANGUAGE_SPANISH:
    sprintf(filename, "SPANISH.GXT");
    break;
#ifdef MORE_LANGUAGES
  case CMenuManager::LANGUAGE_POLISH:
    sprintf(filename, "POLISH.GXT");
    break;
  case CMenuManager::LANGUAGE_RUSSIAN:
    sprintf(filename, "RUSSIAN.GXT");
    break;
  case CMenuManager::LANGUAGE_JAPANESE:
    sprintf(filename, "JAPANESE.GXT");
    break;
  case CMenuManager::LANGUAGE_PORTUGUESE:
    sprintf(filename, "PORTUGUESE.GXT");
    break;
#endif
  }

  file = CFileMgr::OpenFile(filename, "rb");
#ifdef MORE_LANGUAGES
  // A Japanese install has no Latin table: the converter deletes
  // american.gxt and the rest, so the Japanese table is the only one there.
  // A settings file from another install would ask for a table that is not
  // here, and the game would come up with no text at all; it starts in
  // Japanese instead, and the front end reloads the fonts for it.
  if (file == 0 && strcmp(filename, "JAPANESE.GXT") != 0) {
    bool japaneseTable = false;
    int probe = CFileMgr::OpenFile("JAPANESE.GXT", "rb");
    if (probe) {
      CFileMgr::CloseFile(probe);
      japaneseTable = true;
    }
    if (japaneseTable) {
      WARN("text: %s is missing, this install has the Japanese table",
           filename);
      FrontEndMenuManager.m_PrefsLanguage = CMenuManager::LANGUAGE_JAPANESE;
      FrontEndMenuManager.m_bFrontEnd_ReloadObrTxtGxt = true;
      strcpy(filename, "JAPANESE.GXT");
      file = CFileMgr::OpenFile(filename, "rb");
    }
  }
#endif
  if (file == 0) {
    WARN("text: %s could not be opened, no text is loaded", filename);
    CFileMgr::SetDir("");
    return;
  }

  offset = 0;
  while (!tkey_loaded || !tdat_loaded) {
    ReadChunkHeader(&m_ChunkHeader, file, &offset);
    if (m_ChunkHeader.size != 0) {
      if (strncmp(m_ChunkHeader.magic, "TABL", 4) == 0) {
        MissionTextOffsets.Load(m_ChunkHeader.size, file, &offset, 0x58000);
        bHasMissionTextOffsets = true;
      } else if (strncmp(m_ChunkHeader.magic, "TKEY", 4) == 0) {
        this->keyArray.Load(m_ChunkHeader.size, file, &offset);
        tkey_loaded = true;
      } else if (strncmp(m_ChunkHeader.magic, "TDAT", 4) == 0) {
        this->data.Load(m_ChunkHeader.size, file, &offset);
        tdat_loaded = true;
      } else {
        CFileMgr::Seek(file, m_ChunkHeader.size, SEEK_CUR);
        offset += m_ChunkHeader.size;
      }
    }
  }

  keyArray.Update(data.chars);
  CFileMgr::CloseFile(file);
  CFileMgr::SetDir("");
#ifdef MORE_LANGUAGES
  if (FrontEndMenuManager.m_PrefsLanguage == CMenuManager::LANGUAGE_JAPANESE)
    INFO("text: TEXT/%s loaded, %d keys", filename, keyArray.numEntries);
#endif

  // after the table, so a mod's fake text is on top of it
  LoadExtraText();
}

void CText::Unload(void) {
  CMessages::ClearAllMessagesDisplayedByGame();
  keyArray.Unload();
  data.Unload();
  mission_keyArray.Unload();
  mission_data.Unload();
  UnloadExtraText();
  bIsMissionTextLoaded = false;
  memset(szMissionTableName, 0, sizeof(szMissionTableName));
}

void CText::UnloadExtraText(void) {
  for (size_t i = 0; i < extraText.size(); i++)
    delete[] extraText[i].text;
  extraText.clear();
}

// Keys are at most seven characters in the game's lookups; comparing that far
// and then stopping at the terminator gives a total order that sorting and the
// binary search in Get can share.
int CText::CompareKey(const char *a, const char *b) {
  for (int i = 0; i < CUSTOM_KEY_LEN - 1; i++) {
    int ca = toupper((unsigned char)a[i]);
    int cb = toupper((unsigned char)b[i]);
    if (ca != cb)
      return ca - cb;
    if (ca == '\0')
      return 0;
  }
  return 0;
}

void CText::AddExtraText(const char *key, const char *value) {
  if (key == nil || *key == '\0')
    return;

  size_t len = strlen(value);
  wchar *wide = new wchar[len + 1];
  for (size_t i = 0; i < len; i++)
    wide[i] = (unsigned char)value[i];
  wide[len] = '\0';

  ExtraText entry;
  strncpy(entry.key, key, CUSTOM_KEY_LEN - 1);
  entry.key[CUSTOM_KEY_LEN - 1] = '\0';
  entry.text = wide;

  if (strlen(key) > CUSTOM_KEY_LEN - 1)
    debug("text: key %s is longer than %d characters, as %s\n", key,
          CUSTOM_KEY_LEN - 1, entry.key);

  extraText.push_back(entry);
}

// A very small JSON reader, only enough for a flat object of strings:
// { "KEY": "value", ... }. Anything else is rejected instead of guessed at.
static void SkipJsonSpace(const char *&p, const char *end) {
  while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n'))
    p++;
}

static bool ReadJsonString(const char *&p, const char *end, std::string &out) {
  if (p >= end || *p != '"')
    return false;
  p++;
  out.clear();

  while (p < end) {
    unsigned char c = (unsigned char)*p++;
    if (c == '"')
      return true;

    if (c == '\\') {
      if (p >= end)
        return false;
      char escape = *p++;
      switch (escape) {
      case '"':
        out += '"';
        break;
      case '\\':
        out += '\\';
        break;
      case '/':
        out += '/';
        break;
      case 'b':
        out += '\b';
        break;
      case 'f':
        out += '\f';
        break;
      case 'n':
        out += '\n';
        break;
      case 'r':
        out += '\r';
        break;
      case 't':
        out += '\t';
        break;
      case 'u': {
        if (end - p < 4)
          return false;
        unsigned code = 0;
        for (int i = 0; i < 4; i++) {
          char digit = *p++;
          code <<= 4;
          if (digit >= '0' && digit <= '9')
            code |= digit - '0';
          else if (digit >= 'a' && digit <= 'f')
            code |= digit - 'a' + 10;
          else if (digit >= 'A' && digit <= 'F')
            code |= digit - 'A' + 10;
          else
            return false;
        }
        if (code > 0xFF) {
          debug("text: json code point %04X does not fit the font\n", code);
          out += '?';
        } else
          out += (char)code;
        break;
      }
      default:
        return false;
      }
    } else if (c < 0x20) {
      return false;
    } else
      out += (char)c;
  }
  return false;
}

// Returns the number of keys read, or -1 when the file is not that shape.
int CText::ParseJsonText(CText &self, const char *data, size_t len) {
  const char *p = data, *end = data + len;
  int keys = 0;

  SkipJsonSpace(p, end);
  if (p >= end || *p != '{')
    return -1;
  p++;

  SkipJsonSpace(p, end);
  if (p < end && *p == '}') {
    p++;
  } else {
    for (;;) {
      std::string key, value;

      SkipJsonSpace(p, end);
      if (!ReadJsonString(p, end, key))
        return -1;

      SkipJsonSpace(p, end);
      if (p >= end || *p != ':')
        return -1;
      p++;

      SkipJsonSpace(p, end);
      if (!ReadJsonString(p, end, value))
        return -1;

      self.AddExtraText(key.c_str(), value.c_str());
      keys++;

      SkipJsonSpace(p, end);
      if (p < end && *p == ',') {
        p++;
        continue;
      }
      if (p < end && *p == '}') {
        p++;
        break;
      }
      return -1;
    }
  }

  SkipJsonSpace(p, end);
  if (p != end)
    return -1;

  return keys;
}

// A mod's .fxt/.json path keeps the backslashes the game's data files use, and
// the C library wants this system's own separator.
static std::string HostPath(const char *path) {
  char host[FILEMGR_PATH_SIZE];
  CPHostPath(path, host, sizeof(host));
  return host;
}

// Reads the text files. A .fxt is one "KEY value" per line with '#' starting a
// comment; a .json is one flat object of key/value strings (no comments, as
// JSON has none). Both end up in the same table, checked before the GXT.
void CText::LoadExtraText(void) {
  UnloadExtraText();

  int files = CModLoader::GetTextFileCount();
  int used = 0;
  for (int f = 0; f < files; f++) {
    const char *path = CModLoader::GetTextFile(f);
    if (path == nil)
      continue;

    const char *dot = strrchr(path, '.');
    bool json = dot != nil && cpstricmp(dot, ".json") == 0;

    FILE *file = fopen(HostPath(path).c_str(), "rb");
    if (file == nil) {
      debug("text: cannot open %s\n", path);
      continue;
    }

    if (json) {
      fseek(file, 0, SEEK_END);
      long size = ftell(file);
      fseek(file, 0, SEEK_SET);

      std::string data;
      if (size > 0) {
        data.resize((size_t)size);
        if (fread(&data[0], 1, (size_t)size, file) != (size_t)size)
          data.clear();
      }
      fclose(file);

      // a file written by a Windows editor may open with a BOM
      size_t start = 0;
      if (data.size() >= 3 && (unsigned char)data[0] == 0xEF &&
          (unsigned char)data[1] == 0xBB && (unsigned char)data[2] == 0xBF)
        start = 3;

      int keys =
          ParseJsonText(*this, data.c_str() + start, data.size() - start);
      if (keys < 0)
        debug("text: %s is not a flat object of key/value strings\n", path);
      else {
        debug("text: %s, %d keys\n", path, keys);
        used++;
      }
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

  // later files win, so a stable sort keeps the last of equal keys last
  std::stable_sort(extraText.begin(), extraText.end(),
                   [](const ExtraText &a, const ExtraText &b) {
                     return CompareKey(a.key, b.key) < 0;
                   });

  size_t out = 0;
  for (size_t i = 0; i < extraText.size(); i++) {
    if (out > 0 && CompareKey(extraText[out - 1].key, extraText[i].key) == 0)
      delete[] extraText[out - 1].text;
    else
      extraText[out++] = extraText[i];
  }
  extraText.resize(out);

  debug("text: %d fake text entries from %d files\n", (int)extraText.size(),
        used);
}

wchar *CText::Get(const char *key) {
  for (int i = 0; i < numCustomKeys; i++)
    if (strncmp(customKeys[i].key, key, CUSTOM_KEY_LEN - 1) == 0)
      return customKeys[i].text;

  if (!extraText.empty()) {
    int lo = 0, hi = (int)extraText.size() - 1;
    while (lo <= hi) {
      int mid = (lo + hi) / 2;
      int cmp = CompareKey(extraText[mid].key, key);
      if (cmp == 0)
        return extraText[mid].text;
      if (cmp < 0)
        lo = mid + 1;
      else
        hi = mid - 1;
    }
  }

  uint8 result = false;
#if defined(FIX_BUGS) || defined(FIX_BUGS_64)
  wchar *outstr = keyArray.Search(key, data.chars, &result);
#else
  wchar *outstr = keyArray.Search(key, &result);
#endif

  if (!result && bHasMissionTextOffsets && bIsMissionTextLoaded)
#if defined(FIX_BUGS) || defined(FIX_BUGS_64)
    outstr = mission_keyArray.Search(key, mission_data.chars, &result);
#else
    outstr = mission_keyArray.Search(key, &result);
#endif
  return outstr;
}

wchar UpperCaseTable[128] = {
    128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142,
    143, 144, 145, 146, 147, 148, 149, 150, 128, 129, 130, 131, 132, 133, 134,
    135, 136, 137, 138, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148, 149,
    173, 173, 175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186, 187,
    188, 189, 190, 191, 192, 193, 194, 195, 196, 197, 198, 199, 200, 201, 202,
    203, 204, 205, 206, 207, 208, 209, 210, 211, 212, 213, 214, 215, 216, 217,
    218, 219, 220, 221, 222, 223, 224, 225, 226, 227, 228, 229, 230, 231, 232,
    233, 234, 235, 236, 237, 238, 239, 240, 241, 242, 243, 244, 245, 246, 247,
    248, 249, 250, 251, 252, 253, 254, 255};

wchar FrenchUpperCaseTable[128] = {
    128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142,
    143, 144, 145, 146, 147, 148, 149, 150, 65,  65,  65,  65,  132, 133, 69,
    69,  69,  69,  73,  73,  73,  73,  79,  79,  79,  79,  85,  85,  85,  85,
    173, 173, 175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186, 187,
    188, 189, 190, 191, 192, 193, 194, 195, 196, 197, 198, 199, 200, 201, 202,
    203, 204, 205, 206, 207, 208, 209, 210, 211, 212, 213, 214, 215, 216, 217,
    218, 219, 220, 221, 222, 223, 224, 225, 226, 227, 228, 229, 230, 231, 232,
    233, 234, 235, 236, 237, 238, 239, 240, 241, 242, 243, 244, 245, 246, 247,
    248, 249, 250, 251, 252, 253, 254, 255};

wchar CText::GetUpperCase(wchar c) {
  switch (encoding) {
  case 'e':
    if (c >= 'a' && c <= 'z')
      return c - 32;
    break;
  case 'f':
    if (c >= 'a' && c <= 'z')
      return c - 32;

    if (c >= 128 && c <= 255)
      return FrenchUpperCaseTable[c - 128];
    break;
  case 'g':
  case 'i':
  case 's':
    if (c >= 'a' && c <= 'z')
      return c - 32;

    if (c >= 128 && c <= 255)
      return UpperCaseTable[c - 128];
    break;
  default:
    break;
  }
  return c;
}

void CText::UpperCase(wchar *s) {
  while (*s) {
    *s = GetUpperCase(*s);
    s++;
  }
}

void CText::GetNameOfLoadedMissionText(char *outName) {
  strcpy(outName, szMissionTableName);
}

void CText::ReadChunkHeader(ChunkHeader *buf, int32 file, size_t *offset) {
  // original code loops 8 times to read 1 byte with CFileMgr::Read, that's
  // retarded
  CFileMgr::Read(file, (char *)buf, sizeof(ChunkHeader));
  *offset += sizeof(ChunkHeader);
}

void CText::LoadMissionText(const char *MissionTableName) {
  char filename[32];
  CMessages::ClearAllMessagesDisplayedByGame();

  mission_keyArray.Unload();
  mission_data.Unload();

  bool search_result = false;
  int missionTableId = 0;

  for (missionTableId = 0; missionTableId < MissionTextOffsets.size;
       missionTableId++) {
    if (strncmp(
            MissionTextOffsets.data[missionTableId].szMissionName,
            MissionTableName,
            strlen(MissionTextOffsets.data[missionTableId].szMissionName)) ==
        0) {
      search_result = true;
      break;
    }
  }

  if (!search_result) {
    printf("CText::LoadMissionText - couldn't find %s", MissionTableName);
    return;
  }

  CFileMgr::SetDir("TEXT");
  switch (FrontEndMenuManager.m_PrefsLanguage) {
  case CMenuManager::LANGUAGE_AMERICAN:
    sprintf(filename, "AMERICAN.GXT");
    break;
  case CMenuManager::LANGUAGE_FRENCH:
    sprintf(filename, "FRENCH.GXT");
    break;
  case CMenuManager::LANGUAGE_GERMAN:
    sprintf(filename, "GERMAN.GXT");
    break;
  case CMenuManager::LANGUAGE_ITALIAN:
    sprintf(filename, "ITALIAN.GXT");
    break;
  case CMenuManager::LANGUAGE_SPANISH:
    sprintf(filename, "SPANISH.GXT");
    break;
#ifdef MORE_LANGUAGES
  case CMenuManager::LANGUAGE_POLISH:
    sprintf(filename, "POLISH.GXT");
    break;
  case CMenuManager::LANGUAGE_RUSSIAN:
    sprintf(filename, "RUSSIAN.GXT");
    break;
  case CMenuManager::LANGUAGE_JAPANESE:
    sprintf(filename, "JAPANESE.GXT");
    break;
  case CMenuManager::LANGUAGE_PORTUGUESE:
    sprintf(filename, "PORTUGUESE.GXT");
    break;
#endif
  }
  CTimer::Suspend();
  int file = CFileMgr::OpenFile(filename, "rb");
  CFileMgr::Seek(file, MissionTextOffsets.data[missionTableId].offset,
                 SEEK_SET);

  char TableCheck[8];
  CFileMgr::Read(file, TableCheck, 8);
  if (strncmp(TableCheck, MissionTableName, 8) != 0)
    printf("CText::LoadMissionText - expected to find %s in the text file",
           MissionTableName);

  bool tkey_loaded = false, tdat_loaded = false;
  ChunkHeader m_ChunkHeader;
  while (!tkey_loaded || !tdat_loaded) {
    size_t bytes_read = 0;
    ReadChunkHeader(&m_ChunkHeader, file, &bytes_read);
    if (m_ChunkHeader.size != 0) {
      if (strncmp(m_ChunkHeader.magic, "TKEY", 4) == 0) {
        size_t bytes_read = 0;
        mission_keyArray.Load(m_ChunkHeader.size, file, &bytes_read);
        tkey_loaded = true;
      } else if (strncmp(m_ChunkHeader.magic, "TDAT", 4) == 0) {
        size_t bytes_read = 0;
        mission_data.Load(m_ChunkHeader.size, file, &bytes_read);
        tdat_loaded = true;
      } else
        CFileMgr::Seek(file, m_ChunkHeader.size, SEEK_CUR);
    }
  }

  mission_keyArray.Update(mission_data.chars);
  CFileMgr::CloseFile(file);
  CTimer::Resume();
  CFileMgr::SetDir("");
  strcpy(szMissionTableName, MissionTableName);
  bIsMissionTextLoaded = true;
}

void CKeyArray::Load(size_t length, int file, size_t *offset) {
  char *rawbytes;

  // You can make numEntries size_t if you want to exceed 32-bit boundaries,
  // everything else should be ready.
  numEntries = (int)(length / sizeof(CKeyEntry));
  entries = new CKeyEntry[numEntries];
  rawbytes = (char *)entries;

  CFileMgr::Read(file, rawbytes, length);
  *offset += length;
}

void CKeyArray::Unload(void) {
  delete[] entries;
  entries = nil;
  numEntries = 0;
}

void CKeyArray::Update(wchar *chars) {
#if !defined(FIX_BUGS) && !defined(FIX_BUGS_64)
  int i;
  for (i = 0; i < numEntries; i++)
    entries[i].value = (wchar *)((uint8 *)chars + (uintptr)entries[i].value);
#endif
}

CKeyEntry *CKeyArray::BinarySearch(const char *key, CKeyEntry *entries,
                                   int16 low, int16 high) {
  int mid;
  int diff;

  if (low > high)
    return nil;

  mid = (low + high) / 2;
  diff = strcmp(key, entries[mid].key);
  if (diff == 0)
    return &entries[mid];
  if (diff < 0)
    return BinarySearch(key, entries, low, mid - 1);
  if (diff > 0)
    return BinarySearch(key, entries, mid + 1, high);
  return nil;
}

wchar *
#if defined(FIX_BUGS) || defined(FIX_BUGS_64)
CKeyArray::Search(const char *key, wchar *data, uint8 *result)
#else
CKeyArray::Search(const char *key, uint8 *result)
#endif
{
  CKeyEntry *found;
  char errstr[25];
  int i;

#if defined(FIX_BUGS) || defined(FIX_BUGS_64)
  found = BinarySearch(key, entries, 0, numEntries - 1);
  if (found) {
    *result = true;
    return (wchar *)((uint8 *)data + found->valueOffset);
  }
#else
  found = BinarySearch(key, entries, 0, numEntries - 1);
  if (found) {
    *result = true;
    return found->value;
  }
#endif
  *result = false;
#ifdef MASTER
  sprintf(errstr, "");
#else
  sprintf(errstr, "%s missing", key);
#endif // MASTER
  for (i = 0; i < 25; i++)
    WideErrorString[i] = errstr[i];
  return WideErrorString;
}

void CData::Load(size_t length, int file, size_t *offset) {
  char *rawbytes;

  // You can make numChars size_t if you want to exceed 32-bit boundaries,
  // everything else should be ready.
  numChars = (int)(length / sizeof(wchar));
  chars = new wchar[numChars];
  rawbytes = (char *)chars;

  CFileMgr::Read(file, rawbytes, length);
  *offset += length;
#ifdef MORE_LANGUAGES
  // The Japanese table marks its '~' tokens with the top bit of the character
  // (its glyph codes stop far below 0x8000), and the rest of the engine reads a
  // token from a plain '~': the flag is taken off once, here, for the table and
  // for the mission tables that go through the same loader.
  if (FrontEndMenuManager.m_PrefsLanguage == CMenuManager::LANGUAGE_JAPANESE)
    for (int i = 0; i < numChars; i++)
      chars[i] &= 0x7FFF;
#endif
}

void CData::Unload(void) {
  delete[] chars;
  chars = nil;
  numChars = 0;
}

void CMissionTextOffsets::Load(size_t table_size, int file, size_t *offset,
                               int) {
  // not exact VC code but smaller and better :P

  // You can make this size_t if you want to exceed 32-bit boundaries,
  // everything else should be ready.
  size = (uint16)(table_size / sizeof(CMissionTextOffsets::Entry));
  CFileMgr::Read(file, (char *)data, sizeof(CMissionTextOffsets::Entry) * size);
  *offset += sizeof(CMissionTextOffsets::Entry) * size;
}

const char *UnicodeToAscii(wchar *src) {
  static char aStr[256];
  int len;
  for (len = 0; *src != '\0' && len < 256 - 1; len++, src++)
#ifdef MORE_LANGUAGES
    if (*src < 128 ||
        ((CGame::russianGame || CGame::japaneseGame) && *src < 256))
#else
    if (*src < 128)
#endif
      aStr[len] = *src;
    // convert to CP1252
    else if (*src <= 131)
      aStr[len] = *src + 64;
    else if (*src <= 141)
      aStr[len] = *src + 66;
    else if (*src <= 145)
      aStr[len] = *src + 68;
    else if (*src <= 149)
      aStr[len] = *src + 71;
    else if (*src <= 154)
      aStr[len] = *src + 73;
    else if (*src <= 164)
      aStr[len] = *src + 75;
    else if (*src <= 168)
      aStr[len] = *src + 77;
    else if (*src <= 204)
      aStr[len] = *src + 80;
    else
      switch (*src) {
      case 205:
        aStr[len] = 209;
        break;
      case 206:
        aStr[len] = 241;
        break;
      case 207:
        aStr[len] = 191;
        break;
      default:
        aStr[len] = '#';
        break;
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
