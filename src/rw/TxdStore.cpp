#include "common.h"

#include "General.h"
#include "RwHelper.h"
#include "Streaming.h"
#include "TxdStore.h"
#include "templates.h"

bool ReadSettingFromFile(const char *file, const char *cat, const char *key,
                         uint32 *out);

CPool<TxdDef, TxdDef> *CTxdStore::ms_pTxdPool;
RwTexDictionary *CTxdStore::ms_pStoredTxd;

void CTxdStore::Initialise(void) {
  if (ms_pTxdPool == nil) {
    ms_pTxdPool = new CPool<TxdDef, TxdDef>(TXDSTORESIZE, "TexDictionary",
                                            CStreaming::GetMaxTxdSlots(), 16);
  }
}

void CTxdStore::Shutdown(void) {
  if (ms_pTxdPool)
    delete ms_pTxdPool;
}

void CTxdStore::GameShutdown(void) {
  int i;

  for (i = 0; i < GetNumSlots(); i++) {
    TxdDef *def = GetSlot(i);
    if (def && GetNumRefs(i) == 0)
      RemoveTxdSlot(i);
  }
}

int CTxdStore::AddTxdSlot(const char *name) {
  TxdDef *def = ms_pTxdPool->New();
  if (def == nil) {
    debug("txdstore: no slot left for %s\n", name);
    return -1;
  }
  def->texDict = nil;
  def->refCount = 0;
  // the slot name is 20 bytes; a longer loose file name would run into what
  // follows it
  strncpy(def->name, name, sizeof(def->name) - 1);
  def->name[sizeof(def->name) - 1] = '\0';

  const int slot = ms_pTxdPool->GetJustIndex(def);
  // commit the streaming entry for the new id; before this the id could be
  // requested but its entry did not exist
  CStreaming::InitTxdInfo(slot);
  return slot;
}

void CTxdStore::RemoveTxdSlot(int slot) {
  // The game's own slot can already be gone by the time shutdown removes it,
  // and the pool can be released when there is nothing to remove from.
  if (ms_pTxdPool == nil || slot < 0 || slot >= GetNumSlots())
    return;
  TxdDef *def = GetSlot(slot);
  if (def == nil)
    return;
  if (def->texDict)
    RwTexDictionaryDestroy(def->texDict);
  ms_pTxdPool->Delete(def);
}

int CTxdStore::FindTxdSlot(const char *name) {
  int size = ms_pTxdPool->GetSize();
  for (int i = 0; i < size; i++) {
    TxdDef *def = GetSlot(i);
    if (def && !CGeneral::faststricmp(def->name, name))
      return i;
  }
  return -1;
}

const char *CTxdStore::GetTxdName(int slot) { return GetSlot(slot)->name; }

void CTxdStore::PushCurrentTxd(void) {
  ms_pStoredTxd = RwTexDictionaryGetCurrent();
}

void CTxdStore::PopCurrentTxd(void) {
  RwTexDictionarySetCurrent(ms_pStoredTxd);
  ms_pStoredTxd = nil;
}

void CTxdStore::SetCurrentTxd(int slot) {
  RwTexDictionarySetCurrent(GetSlot(slot)->texDict);
}

void CTxdStore::Create(int slot) {
  GetSlot(slot)->texDict = RwTexDictionaryCreate();
}

int CTxdStore::GetNumRefs(int slot) { return GetSlot(slot)->refCount; }

void CTxdStore::AddRef(int slot) { GetSlot(slot)->refCount++; }

void CTxdStore::RemoveRef(int slot) {
  if (--GetSlot(slot)->refCount <= 0)
    CStreaming::RemoveTxd(slot);
}

void CTxdStore::RemoveRefWithoutDelete(int slot) { GetSlot(slot)->refCount--; }

bool CTxdStore::LoadTxd(int slot, RwStream *stream) {
  TxdDef *def = GetSlot(slot);

  if (RwStreamFindChunk(stream, rwID_TEXDICTIONARY, nil, nil)) {
    def->texDict = RwTexDictionaryGtaStreamRead(stream);
    return def->texDict != nil;
  }
  printf("Failed to load TXD\n");
  return false;
}

bool CTxdStore::LoadTxd(int slot, const char *filename) {
  RwStream *stream;
  bool ret;

  ret = false;
#ifdef GTA_PC
  _rwD3D8TexDictionaryEnableRasterFormatConversion(true);
#endif
  do
    stream = RwStreamOpen(rwSTREAMFILENAME, rwSTREAMREAD, filename);
  while (stream == nil);
  ret = LoadTxd(slot, stream);
  RwStreamClose(stream, nil);
  return ret;
}

bool CTxdStore::StartLoadTxd(int slot, RwStream *stream) {
  TxdDef *def = GetSlot(slot);
  if (RwStreamFindChunk(stream, rwID_TEXDICTIONARY, nil, nil)) {
    def->texDict = RwTexDictionaryGtaStreamRead1(stream);
    return def->texDict != nil;
  } else {
    printf("Failed to load TXD\n");
    return false;
  }
}

bool CTxdStore::FinishLoadTxd(int slot, RwStream *stream) {
  TxdDef *def = GetSlot(slot);
  def->texDict = RwTexDictionaryGtaStreamRead2(stream, def->texDict);
  return def->texDict != nil;
}

void CTxdStore::RemoveTxd(int slot) {
  TxdDef *def = GetSlot(slot);
  if (def->texDict)
    RwTexDictionaryDestroy(def->texDict);
  def->texDict = nil;
}
