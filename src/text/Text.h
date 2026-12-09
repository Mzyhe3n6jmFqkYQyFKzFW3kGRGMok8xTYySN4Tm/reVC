#ifndef __GTA_TEXT_H__
#define __GTA_TEXT_H__

#include <vector>

const char *UnicodeToAscii(wchar *src);
// the caller only reads this; it returns the module's static buffer
const char *UnicodeToAsciiForSaveLoad(wchar *src);
void TextCopy(wchar *dst, const wchar *src);

struct CKeyEntry {
#if defined(FIX_BUGS) || defined(FIX_BUGS_64)
  uint32 valueOffset;
#else
  wchar *value;
#endif
  char key[8];
};

// If this fails, CKeyArray::Load will have to be fixed
VALIDATE_SIZE(CKeyEntry, 12);

class CKeyArray {
public:
  CKeyEntry *entries;
  int numEntries; // You can make this size_t if you want to exceed 32-bit
                  // boundaries, everything else should be ready.

  CKeyArray(void) : entries(nil), numEntries(0) {}
  ~CKeyArray(void) { Unload(); }
  void Load(size_t length, int file, size_t *offset);
  void Unload(void);
  void Update(wchar *chars);
  CKeyEntry *BinarySearch(const char *key, CKeyEntry *entries, int16 low,
                          int16 high);
#if defined(FIX_BUGS) || defined(FIX_BUGS_64)
  wchar *Search(const char *key, wchar *data, uint8 *result);
#else
  wchar *Search(const char *key, uint8 *result);
#endif
};

class CData {
public:
  wchar *chars;
  int numChars; // You can make this size_t if you want to exceed 32-bit
                // boundaries, everything else should be ready.

  CData(void) : chars(nil), numChars(0) {}
  ~CData(void) { Unload(); }
  void Load(size_t length, int file, size_t *offset);
  void Unload(void);
};

class CMissionTextOffsets {
public:
  struct Entry {
    char szMissionName[8];
    uint32 offset;
  };

  enum { MAX_MISSION_TEXTS = 90 }; // beware that LCS has more

  Entry data[MAX_MISSION_TEXTS];
  uint16 size; // You can make this size_t if you want to exceed 32-bit
               // boundaries, everything else should be ready.

  CMissionTextOffsets(void) : size(0) {}
  void Load(size_t table_size, int file, size_t *bytes_read, int);
};

struct ChunkHeader {
  char magic[4];
  int size;
};

class CText {
  CKeyArray keyArray;
  CData data;
  CKeyArray mission_keyArray;
  CData mission_data;
  char encoding;
  bool bHasMissionTextOffsets;
  bool bIsMissionTextLoaded;
  char szMissionTableName[8];
  CMissionTextOffsets MissionTextOffsets;

  // Keys the engine itself needs, for menus and messages that have no entry in
  // the game's own text table. They are looked up before the loaded GXT, so a
  // key defined here wins, and they survive a language change because loading
  // a GXT only rebuilds the key arrays and data.
  enum { MAX_CUSTOM_KEYS = 64, CUSTOM_KEY_LEN = 8, CUSTOM_TEXT_LEN = 128 };
  struct {
    char key[CUSTOM_KEY_LEN];
    wchar text[CUSTOM_TEXT_LEN];
  } customKeys[MAX_CUSTOM_KEYS];
  int numCustomKeys;
  static void CopyCustomText(wchar *dst, const wchar *src);

  // Fake text: KEY value lines from .fxt files, checked after the engine keys
  // and before the GXT. Kept sorted by key so a lookup costs the same binary
  // search the GXT uses, however many lines the files have.
  struct ExtraText {
    char key[CUSTOM_KEY_LEN];
    wchar *text;
  };
  std::vector<ExtraText> extraText;
  void AddExtraText(const char *key, const char *value);
  void LoadExtraText(void);
  void UnloadExtraText(void);
  static int CompareKey(const char *a, const char *b);
  static int ParseJsonText(CText &self, const char *data, size_t len);

public:
  CText(void);
  void Load(void);
  void Unload(void);
  wchar *Get(const char *key);
  void AddCustomKey(const char *key, const wchar *text);
  wchar GetUpperCase(wchar c);
  void UpperCase(wchar *s);
  void GetNameOfLoadedMissionText(char *outName);
  void ReadChunkHeader(ChunkHeader *buf, int32 file, size_t *bytes_read);
  void LoadMissionText(const char *MissionTableName);
};

extern CText TheText;

#endif // __GTA_TEXT_H__
