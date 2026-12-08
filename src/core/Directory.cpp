#include "common.h"

#include "Directory.h"
#include "FileMgr.h"
#include "General.h"

CDirectory::CDirectory(int32 maxEntries)
    : numEntries(0), maxEntries(maxEntries) {
  entries = new DirectoryInfo[maxEntries];
}

CDirectory::~CDirectory(void) { delete[] entries; }

void CDirectory::ReadDirFile(const char *filename) {
  int fd;
  DirectoryInfo dirinfo;

  fd = CFileMgr::OpenFile(filename, "rb");
  while (CFileMgr::Read(fd, (char *)&dirinfo, sizeof(dirinfo)))
    AddItem(dirinfo);
  CFileMgr::CloseFile(fd);
}

bool CDirectory::WriteDirFile(const char *filename) {
  int fd;
  size_t n;
  fd = CFileMgr::OpenFileForWriting(filename);
  n = CFileMgr::Write(fd, (char *)entries, numEntries * sizeof(DirectoryInfo));
  CFileMgr::CloseFile(fd);
  return n == numEntries * sizeof(DirectoryInfo);
}

void CDirectory::AddItem(const DirectoryInfo &dirinfo) {
#ifdef FIX_BUGS
  // don't add if already exists
  uint32 offset, size;
  if (FindItem(dirinfo.name, offset, size))
    return;
#endif
  // a mod can ship more loose models than the game ever had in one file
  if (numEntries >= maxEntries)
    Grow();
  entries[numEntries++] = dirinfo;
}

void CDirectory::Grow(void) {
  maxEntries = maxEntries > 0 ? maxEntries * 2 : 64;
  DirectoryInfo *grown = new DirectoryInfo[maxEntries];
  if (numEntries > 0)
    memcpy(grown, entries, numEntries * sizeof(DirectoryInfo));
  delete[] entries;
  entries = grown;
}

void CDirectory::AddItem(const DirectoryInfo &dirinfo, int32 imgId) {
  DirectoryInfo di = dirinfo;
  di.offset |= imgId << 24;
  AddItem(di);
}

bool CDirectory::FindItem(const char *name, uint32 &offset, uint32 &size) {
  int i;

  for (i = 0; i < numEntries; i++)
    if (!CGeneral::faststricmp(entries[i].name, name)) {
      offset = entries[i].offset;
      size = entries[i].size;
      return true;
    }
  return false;
}
