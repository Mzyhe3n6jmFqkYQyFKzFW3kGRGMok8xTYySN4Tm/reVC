#ifdef _WIN32
#include <windows.h>
#endif

#include "common.h"
#include "ModelRegistry.h"
#include <ctype.h>
#include <stdlib.h>
#include "main.h"

#include "General.h"
#include "Quaternion.h"
#include "ModelInfo.h"
#include "ModelIndices.h"
#include "TempColModels.h"
#include "VisibilityPlugins.h"
#include "FileMgr.h"
#include "HandlingMgr.h"
#include "CarCtrl.h"
#include "PedType.h"
#include "AnimManager.h"
#include "Game.h"
#include "RwHelper.h"
#include "NodeName.h"
#include "TxdStore.h"
#include "PathFind.h"
#include "ObjectData.h"
#include "DummyObject.h"
#include "Pools.h"
#include "World.h"
#include "Zones.h"
#include "ZoneCull.h"
#include "CdStream.h"
#include "FileLoader.h"
#include "LodGen.h"
#include "MemoryHeap.h"
#include "Streaming.h"
#include "ColStore.h"
#include "Occlusion.h"
#include "ModLoader.h"
#include <map>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>

char CFileLoader::ms_line[256];

// IDE and collision files that have been read already, so a reload only loads
// the ones a mod has added since the world was built
static std::unordered_set<std::string> s_runtimeIdes;
static std::unordered_set<std::string> s_runtimeCols;

// How the inst lines of the map placed their stand-ins by the lod column, for
// the report at the end of a level load. Reset when the main level starts.
static int32 s_lodDeclared;
static int32 s_lodPaired;
static int32 s_lodDifferent;
static int32 s_lodRejected;
// Instances the level's IPLs put into the world, for the same report.
static int32 s_placedInstances;

static std::string SceneKey(const char *path);

// Lowercases a level line and reports whether it is new. Used to merge the
// gta_vc.dat of a mod without loading the lines the game already has.
static bool NormalizeLevelLine(const char *line,
                               std::unordered_set<std::string> &seen) {
  std::string key;
  bool space = false;

  while (*line) {
    char c = *line++;
    if (c == '\t' || c == ' ') {
      space = true;
      continue;
    }
    if (c == '\r' || c == '\n')
      break;
    if (space && !key.empty())
      key += ' ';
    space = false;
    key += (char)tolower((unsigned char)c);
  }

  if (key.empty())
    return false;

  return seen.insert(key).second;
}

const char *GetFilename(const char *filename) {
  char *s = strrchr((char *)filename, '\\');
  return s ? s + 1 : filename;
}

void LoadingScreenLoadingFile(const char *filename) {
  sprintf(gString, "Loading %s", GetFilename(filename));
  LoadingScreen("Loading the Game", gString, nil);
}

// A readme line that the level loader understands: one of the sections it
// parses, followed by a space and a path. The Mod Loader plugin reads these out
// of a mod's readme; the rest of the text is left alone.
static bool IsLevelReadmeLine(const char *line) {
  static const char *sections[] = {
      "IMAGEPATH", "TEXDICTION", "COLFILE", "MODELFILE", "HIERFILE",
      "IDE",       "IPL",        "SPLASH",  "CDIMAGE",   "DIR"};
  for (size_t i = 0; i < sizeof(sections) / sizeof(sections[0]); i++) {
    size_t len = strlen(sections[i]);
    if (strncmp(line, sections[i], len) == 0 && line[len] == ' ')
      return true;
  }
  return false;
}

void CFileLoader::LoadLevel(const char *filename) {
  int fd;
  RwTexDictionary *savedTxd;
  bool objectsLoaded;
  const char *line;
  char txdname[64];

  savedTxd = RwTexDictionaryGetCurrent();
  objectsLoaded = false;
  if (savedTxd == nil) {
    savedTxd = RwTexDictionaryCreate();
    RwTexDictionarySetCurrent(savedTxd);
  }
  // Only the main level file gets the mod data. LoadLevel also runs for
  // DEFAULT.DAT, and merging there would load every map IDE a second time.
  bool isMainLevel =
      CGeneral::faststricmp(GetFilename(filename), "GTA_VC.DAT") == 0;
  if (isMainLevel) {
    s_lodDeclared = s_lodPaired = s_lodDifferent = s_lodRejected = 0;
    s_placedInstances = 0;
  }

  // A mod can replace the whole level file in its override.toml; its file is
  // then the base and the game's own gta_vc.dat is not read at all.
  const char *replacedLevel =
      isMainLevel ? CModLoader::GetOverrideFile("data\\gta_vc.dat") : nil;
  fd = CFileMgr::OpenFile(replacedLevel ? replacedLevel : filename, "r");
  assert(fd > 0);

  // The whole file is read first: the passes below need it, because the
  // loose models of a mod are registered between the IDE and IPL lines.
  std::vector<std::string> levelLines;
  std::unordered_set<std::string> seenLines;

  for (line = LoadLine(fd); line; line = LoadLine(fd)) {
    if (strncmp(line, "EXIT", 4) == 0)
      break;
    levelLines.push_back(line);
  }
  CFileMgr::CloseFile(fd);

  if (isMainLevel) {
    for (int32 i = 0; i < CModLoader::GetLevelFileCount(); i++) {
      const char *modFile = CModLoader::GetLevelFile(i);
      int32 mfd = CFileMgr::OpenFile(modFile, "r");
      if (mfd <= 0)
        continue;
      debug("modloader: merging %s\n", modFile);
      for (line = LoadLine(mfd); line; line = LoadLine(mfd)) {
        if (strncmp(line, "EXIT", 4) == 0)
          break;
        levelLines.push_back(line);
      }
      CFileMgr::CloseFile(mfd);
    }

    // level lines written in a mod's readme instead of a gta_vc.dat
    std::vector<std::string> readme = CModLoader::GetReadmeLines();
    int taken = 0;
    for (size_t i = 0; i < readme.size(); i++) {
      if (IsLevelReadmeLine(readme[i].c_str())) {
        levelLines.push_back(readme[i]);
        taken++;
      }
    }
    if (taken)
      debug("modloader: %d level lines from readmes\n", taken);
  }

  auto processLine = [&](const char *line) {
    if (*line == '#')
      return;

    if (strncmp(line, "EXIT", 4) == 0)
      return;

    if (strncmp(line, "IMAGEPATH", 9) == 0) {
      RwImageSetPath(line + 10);
    } else if (strncmp(line, "TEXDICTION", 10) == 0) {
      PUSH_MEMID(MEMID_TEXTURES);
      strcpy(txdname, line + 11);
      LoadingScreenLoadingFile(txdname);
      RwTexDictionary *txd = LoadTexDictionary(txdname);
      AddTexDictionaries(savedTxd, txd);
      RwTexDictionaryDestroy(txd);
      POP_MEMID();
    } else if (strncmp(line, "COLFILE", 7) == 0) {
      LoadingScreenLoadingFile(line + 10);
      LoadCollisionFile(line + 10, 0);
    } else if (strncmp(line, "MODELFILE", 9) == 0) {
      LoadingScreenLoadingFile(line + 10);
      LoadModelFile(line + 10);
    } else if (strncmp(line, "HIERFILE", 8) == 0) {
      LoadingScreenLoadingFile(line + 9);
      LoadClumpFile(line + 9);
    } else if (strncmp(line, "IDE", 3) == 0) {
      LoadingScreenLoadingFile(line + 4);
      LoadObjectTypes(line + 4);
    } else if (strncmp(line, "IPL", 3) == 0) {
      if (!objectsLoaded) {
        LoadingScreenLoadingFile("Collision");
        PUSH_MEMID(MEMID_WORLD);
        CObjectData::Initialise("DATA\\OBJECT.DAT");
        CStreaming::Init();
        POP_MEMID();
        PUSH_MEMID(MEMID_COLLISION);
        CColStore::LoadAllCollision();
        POP_MEMID();
        // Every .col file is in memory right now, and nothing else in the game
        // is ever going to see it like this: the first tick of play calls
        // CColStore::LoadCollision, which frees every slot outside the player's
        // sector. The chain takes the collision it builds its far stand-ins from
        // here, or it has nothing left to build them from.
        LodGen::CaptureBootSilhouettes();
        for (int i = 0; i < MODELINFOSIZE; i++)
          if (CModelInfo::GetModelInfo(i))
            CModelInfo::GetModelInfo(i)->ConvertAnimFileIndex();
        // Init2() cleared the position and size of every model, which is
        // what a loose file lives in. The mods have to be put back now
        // that the IDE entries they point at exist.
        CModLoader::RegisterLooseFiles();
        CModelRegistry::ResolveVanilla();
        CModelRegistry::VerifyVanilla();
        objectsLoaded = true;
      }
      PUSH_MEMID(MEMID_WORLD);
      LoadingScreenLoadingFile(line + 4);
      LoadScene(line + 4);
      POP_MEMID();
    } else if (strncmp(line, "SPLASH", 6) == 0) {
#ifndef DISABLE_LOADING_SCREEN
      LoadSplash(GetRandomSplashScreen());
#endif
    } else if (strncmp(line, "CDIMAGE", 7) == 0) {
      CdStreamAddImage(line + 8);
    } else if (strncmp(line, "DIR", 3) == 0) {
      // load dff/txd/col/ifp straight from a directory instead of an IMG
      CStreaming::LoadLooseDirectory(line + 4);
    }
  };

  // IDE, COLFILE, TEXDICTION and DIR first. The IPLs wait until the loose
  // models are registered, because a mod's map refers to models that only
  // exist as files.
  std::vector<std::string> deferredIpls;

  for (size_t n = 0; n < levelLines.size(); n++) {
    char *text = (char *)levelLines[n].c_str();

    if (!NormalizeLevelLine(text, seenLines))
      continue;

    if (strncmp(text, "IPL", 3) == 0) {
      deferredIpls.push_back(levelLines[n]);
      continue;
    }

    processLine(text);
  }

  // Every IDE of the level is read now, the game's own and the ones a mod
  // brought, and none of the IPLs below has asked for a model yet. The anim
  // file names in them become block indexes here, so the request of a model
  // also asks for its animation block. A model whose IDE came after the first
  // pass above used to keep a name pointer, which the animation manager then
  // used as a block index.
  for (int32 i = 0; i < MODELINFOSIZE; i++)
    if (CBaseModelInfo *mi = CModelInfo::GetModelInfo(i))
      mi->ConvertAnimFileIndex();

  // the main level: models come from loose mod files once the IDEs defined
  // them (the IPL pass below registers them again, because CStreaming::Init
  // clears every model's position and size)
  if (isMainLevel)
    CModLoader::RegisterLooseFiles();

  for (size_t n = 0; n < deferredIpls.size(); n++)
    processLine((char *)deferredIpls[n].c_str());

  // The proof that the lod column is read at all: how many instances the map
  // paired from the data, and how many of those the name pairing would have
  // got differently.
  if (isMainLevel)
    debug("lod: the map's inst lines name %d stand-ins, %d paired by field, %d "
          "rejected, %d the name pairing had different; %d instances placed\n",
          s_lodDeclared, s_lodPaired, s_lodRejected, s_lodDifferent,
          s_placedInstances);

  RwTexDictionarySetCurrent(savedTxd);

  int i;
  for (i = 1; i < CColStore::GetNumSlots(); i++)
    if (CColStore::GetSlot(i))
      CColStore::GetBoundingBox(i).Grow(120.0f);
  CWorld::RepositionCertainDynamicObjects();
  CColStore::RemoveAllCollision();
}

const char *CFileLoader::LoadLine(int fd) {
  int i;
  const char *line;

  if (CFileMgr::ReadLine(fd, ms_line, 256) == false)
    return nil;
  for (i = 0; ms_line[i] != '\0'; i++)
    if (ms_line[i] < ' ' || ms_line[i] == ',')
      ms_line[i] = ' ';
  for (line = ms_line; *line <= ' ' && *line != '\0'; line++)
    ;
  return line;
}

RwTexDictionary *CFileLoader::LoadTexDictionary(const char *filename) {
  RwTexDictionary *txd;
  RwStream *stream;

  txd = nil;
  stream = RwStreamOpen(rwSTREAMFILENAME, rwSTREAMREAD, filename);
  debug("Loading texture dictionary file %s\n", filename);
  if (stream) {
    if (RwStreamFindChunk(stream, rwID_TEXDICTIONARY, nil, nil))
      txd = RwTexDictionaryGtaStreamRead(stream);
    RwStreamClose(stream, nil);
  }
  if (txd == nil)
    txd = RwTexDictionaryCreate();
  return txd;
}

struct ColHeader {
  uint32 ident;
  uint32 size;
};

void CFileLoader::LoadCollisionFile(const char *filename, uint8 colSlot) {
  int fd;
  char modelname[24];
  CBaseModelInfo *mi;
  ColHeader header;

  PUSH_MEMID(MEMID_COLLISION);

  s_runtimeCols.insert(SceneKey(filename));
  debug("Loading collision file %s\n", filename);
  fd = CFileMgr::OpenFile(filename, "rb");
  assert(fd > 0);

  while (CFileMgr::Read(fd, (char *)&header, sizeof(header))) {
    assert(header.ident == 'LLOC');
    CFileMgr::Read(fd, (char *)work_buff, header.size);
    memcpy(modelname, work_buff, 24);

    mi = CModelInfo::GetModelInfo(modelname, nil);
    if (mi) {
      uint32 colSize = header.size > 24 ? header.size - 24 : 0;
      if (mi->GetColModel() && mi->DoesOwnColModel()) {
        LoadCollisionModel(work_buff + 24, colSize, *mi->GetColModel(),
                           modelname);
      } else {
        CColModel *model = new CColModel;
        model->level = colSlot;
        LoadCollisionModel(work_buff + 24, colSize, *model, modelname);
        mi->SetColModel(model, true);
      }
    } else {
      debug("colmodel %s can't find a modelinfo\n", modelname);
    }
  }

  CFileMgr::CloseFile(fd);

  POP_MEMID();
}

bool CFileLoader::LoadCollisionFileFirstTime(uint8 *buffer, uint32 size,
                                             uint8 colSlot) {
  uint32 modelsize;
  char modelname[24];
  CBaseModelInfo *mi;
  ColHeader *header;
  int modelIndex;

  while (size > 8) {
    header = (ColHeader *)buffer;
    modelsize = header->size;
    // The file is sector aligned, so the bytes after the last block are
    // padding and can hold whatever the previous read left in the buffer.
    // A stale header there made the walk subtract more than was left and
    // reject a COL that was fine (nbeachw.col, on every level load). A
    // leftover that is not a whole block is the end of the file, not a
    // block to walk into.
    if (header->ident != 'LLOC' || modelsize < 24 || modelsize + 8 > size)
      return size <= CDSTREAM_SECTOR_SIZE;
    memcpy(modelname, buffer + 8, 24);
    memcpy(work_buff, buffer + 32, modelsize - 24);
    size -= 32 + (modelsize - 24);
    buffer += 32 + (modelsize - 24);
    if (modelsize > 15 * 1024)
      debug("colmodel %s is huge, size %d\n", modelname, modelsize);

    mi = CModelInfo::GetModelInfo(modelname, &modelIndex);
    if (mi) {
      CColStore::IncludeModelIndex(colSlot, modelIndex);
      CColModel *model = new CColModel;
      model->level = colSlot;
      LoadCollisionModel(work_buff, modelsize > 24 ? modelsize - 24 : 0, *model,
                         modelname);
      mi->SetColModel(model, true);
    } else {
      debug("colmodel %s can't find a modelinfo\n", modelname);
    }
  }
  return true;
}

bool CFileLoader::LoadCollisionFile(uint8 *buffer, uint32 size, uint8 colSlot) {
  uint32 modelsize;
  char modelname[24];
  CBaseModelInfo *mi;
  ColHeader *header;

  while (size > 8) {
    header = (ColHeader *)buffer;
    modelsize = header->size;
    // The file is sector aligned, so the bytes after the last block are
    // padding and can hold whatever the previous read left in the buffer.
    // A stale header there made the walk subtract more than was left and
    // reject a COL that was fine (nbeachw.col, on every level load). A
    // leftover that is not a whole block is the end of the file, not a
    // block to walk into.
    if (header->ident != 'LLOC' || modelsize < 24 || modelsize + 8 > size)
      return size <= CDSTREAM_SECTOR_SIZE;
    memcpy(modelname, buffer + 8, 24);
    memcpy(work_buff, buffer + 32, modelsize - 24);
    size -= 32 + (modelsize - 24);
    buffer += 32 + (modelsize - 24);
    if (modelsize > 15 * 1024)
      debug("colmodel %s is huge, size %d\n", modelname, modelsize);

    mi = CModelInfo::GetModelInfo(modelname,
                                  CColStore::GetSlot(colSlot)->minIndex,
                                  CColStore::GetSlot(colSlot)->maxIndex);
    if (mi) {
      if (mi->GetColModel()) {
        LoadCollisionModel(work_buff, modelsize > 24 ? modelsize - 24 : 0,
                           *mi->GetColModel(), modelname);
      } else {
        CColModel *model = new CColModel;
        model->level = colSlot;
        LoadCollisionModel(work_buff, modelsize > 24 ? modelsize - 24 : 0,
                           *model, modelname);
        mi->SetColModel(model, true);
      }
    } else {
      debug("colmodel %s can't find a modelinfo\n", modelname);
    }
  }
  return true;
}

// True when the counts inside a COL block describe data that fits in the bytes
// the block actually has. The layout is the one LoadCollisionModel walks below.
static bool CollisionBlockFits(uint8 *buf, uint32 size) {
  uint32 pos = 44; // 40 header + the sphere count
  if (size < 44)
    return false;
  pos += (uint32)Max(*(int16 *)(buf + 40), (int16)0) * 20; // spheres
  if (pos + 4 > size)
    return false;
  pos += 4 + (uint32)Max(*(int16 *)(buf + pos), (int16)0) * 24; // lines
  if (pos + 4 > size)
    return false;
  pos += 4 + (uint32)Max(*(int16 *)(buf + pos), (int16)0) * 28; // boxes
  if (pos + 4 > size)
    return false;
  pos += 4 + (uint32)Max(*(int16 *)(buf + pos), (int16)0) * 12; // vertices
  if (pos + 4 > size)
    return false;
  pos += 4 + (uint32)Max(*(int16 *)(buf + pos), (int16)0) * 16; // triangles
  return pos <= size;
}

void CFileLoader::LoadCollisionModel(uint8 *buf, uint32 size, CColModel &model,
                                     const char *modelname) {
  int i;

  // Every count in a COL block sizes an allocation that is then walked. A
  // block from another game, or one that was cut short, can hold a number
  // that has nothing to do with the bytes behind it, and the walk then reads
  // whatever follows in memory (a converted map produced a garbage triangle
  // pointer that reached CalculateTrianglePlanes). Only a block whose data is
  // actually there is trusted.
  if (!CollisionBlockFits(buf, size)) {
    model.numSpheres = 0;
    model.numBoxes = 0;
    model.numTriangles = 0;
    model.spheres = nil;
    model.boxes = nil;
    model.vertices = nil;
    model.triangles = nil;
    debug("colmodel %s: %u bytes do not hold what the counts say, kept empty\n",
          modelname, size);
    return;
  }

  model.boundingSphere.radius = *(float *)(buf);
  model.boundingSphere.center.x = *(float *)(buf + 4);
  model.boundingSphere.center.y = *(float *)(buf + 8);
  model.boundingSphere.center.z = *(float *)(buf + 12);
  model.boundingBox.min.x = *(float *)(buf + 16);
  model.boundingBox.min.y = *(float *)(buf + 20);
  model.boundingBox.min.z = *(float *)(buf + 24);
  model.boundingBox.max.x = *(float *)(buf + 28);
  model.boundingBox.max.y = *(float *)(buf + 32);
  model.boundingBox.max.z = *(float *)(buf + 36);
  model.numSpheres = *(int16 *)(buf + 40);
  buf += 44;
  if (model.numSpheres > 0) {
    model.spheres =
        (CColSphere *)RwMalloc(model.numSpheres * sizeof(CColSphere));
    REGISTER_MEMPTR(&model.spheres);
    for (i = 0; i < model.numSpheres; i++) {
      model.spheres[i].Set(*(float *)buf, *(CVector *)(buf + 4), buf[16],
                           buf[17]);
      buf += 20;
    }
  } else
    model.spheres = nil;

  model.numLines = *(int16 *)buf;
  buf += 4;
  if (model.numLines > 0) {
    // model.lines = (CColLine*)RwMalloc(model.numLines*sizeof(CColLine));
    REGISTER_MEMPTR(&model.lines);
    for (i = 0; i < model.numLines; i++) {
      // model.lines[i].Set(*(CVector*)buf, *(CVector*)(buf+12));
      buf += 24;
    }
  } else
    model.lines = nil;
  model.numLines = 0;
  model.lines = nil;

  model.numBoxes = *(int16 *)buf;
  buf += 4;
  if (model.numBoxes > 0) {
    model.boxes = (CColBox *)RwMalloc(model.numBoxes * sizeof(CColBox));
    REGISTER_MEMPTR(&model.boxes);
    for (i = 0; i < model.numBoxes; i++) {
      model.boxes[i].Set(*(CVector *)buf, *(CVector *)(buf + 12), buf[24],
                         buf[25]);
      buf += 28;
    }
  } else
    model.boxes = nil;

  int32 numVertices = *(int16 *)buf;
  buf += 4;
  if (numVertices > 0) {
    model.vertices =
        (CompressedVector *)RwMalloc(numVertices * sizeof(CompressedVector));
    REGISTER_MEMPTR(&model.vertices);
    for (i = 0; i < numVertices; i++) {
      model.vertices[i].Set(*(float *)buf, *(float *)(buf + 4),
                            *(float *)(buf + 8));
#if 0
			if(Abs(*(float*)buf) >= 256.0f ||
			   Abs(*(float*)(buf+4)) >= 256.0f ||
			   Abs(*(float*)(buf+8)) >= 256.0f)
				printf("%s:Collision volume too big\n", modelname);
#endif
      buf += 12;
    }
  } else
    model.vertices = nil;

  model.numTriangles = *(int16 *)buf;
  buf += 4;
  if (model.numTriangles > 0) {
    model.triangles =
        (CColTriangle *)RwMalloc(model.numTriangles * sizeof(CColTriangle));
    REGISTER_MEMPTR(&model.triangles);
    // A triangle names three vertices. A file written with another index
    // width, or one that was patched, can name vertices that are not in the
    // array the counts above describe, and CalculateTrianglePlanes would
    // then read past it (crash_20261205_213346: index 81741 into a smaller
    // array). Keep the triangles that are inside the array; a model with
    // none keeps its boxes and spheres.
    int kept = 0;
    for (i = 0; i < model.numTriangles; i++) {
      int32 a = *(int32 *)buf, b = *(int32 *)(buf + 4), c = *(int32 *)(buf + 8);
      if (a >= 0 && a < numVertices && b >= 0 && b < numVertices && c >= 0 &&
          c < numVertices)
        model.triangles[kept++].Set(a, b, c, buf[12]);
      buf += 16;
    }
    if (kept != model.numTriangles)
      debug("colmodel %s: %d of %d triangles name vertices outside the array\n",
            modelname, model.numTriangles - kept, model.numTriangles);
    model.numTriangles = kept;
  } else
    model.triangles = nil;
}

static void GetNameAndLOD(const char *nodename, char *name, int *n) {
  const char *underscore = nil;
  for (const char *s = nodename; *s != '\0'; s++) {
    if (s[0] == '_' && (s[1] == 'l' || s[1] == 'L') && isdigit(s[2]))
      underscore = s;
  }
  if (underscore) {
    strncpy(name, nodename, underscore - nodename);
    name[underscore - nodename] = '\0';
    *n = atoi(underscore + 2);
  } else {
    strncpy(name, nodename, 24);
    *n = 0;
  }
}

RpAtomic *CFileLoader::FindRelatedModelInfoCB(RpAtomic *atomic, void *data) {
  CSimpleModelInfo *mi;
  const char *nodename;
  char name[24];
  int n;
  RpClump *clump = (RpClump *)data;

  nodename = GetFrameNodeName(RpAtomicGetFrame(atomic));
  GetNameAndLOD(nodename, name, &n);
  mi = (CSimpleModelInfo *)CModelInfo::GetModelInfo(name, nil);
  if (mi) {
    assert(mi->IsSimple());
    CVisibilityPlugins::SetAtomicRenderCallback(atomic, nil);
    mi->SetAtomic(n, atomic);
    RpClumpRemoveAtomic(clump, atomic);
    RpAtomicSetFrame(atomic, RwFrameCreate());
    CVisibilityPlugins::SetAtomicModelInfo(atomic, mi);
  } else {
    debug("Can't find Atomic %s\n", name);
  }

  return atomic;
}

#ifdef LIBRW
void InitClump(RpClump *clump) {
  RpClumpForAllAtomics(clump, ConvertPlatformAtomic, nil);
}
#else
#define InitClump(clump)
#endif

void CFileLoader::LoadModelFile(const char *filename) {
  RwStream *stream;
  RpClump *clump;

  debug("Loading model file %s\n", filename);
  stream = RwStreamOpen(rwSTREAMFILENAME, rwSTREAMREAD, filename);
  if (RwStreamFindChunk(stream, rwID_CLUMP, nil, nil)) {
    clump = RpClumpStreamRead(stream);
    if (clump) {
      InitClump(clump);
      RpClumpForAllAtomics(clump, FindRelatedModelInfoCB, clump);
      RpClumpDestroy(clump);
    }
  }
  RwStreamClose(stream, nil);
}

void CFileLoader::LoadClumpFile(const char *filename) {
  RwStream *stream;
  RpClump *clump;
  const char *nodename;
  char name[24];
  int n;
  CClumpModelInfo *mi;

  debug("Loading model file %s\n", filename);
  stream = RwStreamOpen(rwSTREAMFILENAME, rwSTREAMREAD, filename);
  while (RwStreamFindChunk(stream, rwID_CLUMP, nil, nil)) {
    clump = RpClumpStreamRead(stream);
    if (clump) {
      nodename = GetFrameNodeName(RpClumpGetFrame(clump));
      GetNameAndLOD(nodename, name, &n);
      mi = (CClumpModelInfo *)CModelInfo::GetModelInfo(name, nil);
      if (mi) {
        InitClump(clump);
        assert(mi->IsClump());
        mi->SetClump(clump);
      } else
        RpClumpDestroy(clump);
    }
  }
  RwStreamClose(stream, nil);
}

bool CFileLoader::LoadClumpFile(RwStream *stream, uint32 id) {
  RpClump *clump;
  CClumpModelInfo *mi;

  if (!RwStreamFindChunk(stream, rwID_CLUMP, nil, nil))
    return false;
  clump = RpClumpStreamRead(stream);
  if (clump == nil)
    return false;
  InitClump(clump);
  mi = (CClumpModelInfo *)CModelInfo::GetModelInfo(id);
  mi->SetClump(clump);
  return true;
}

bool CFileLoader::StartLoadClumpFile(RwStream *stream, uint32 id) {
  if (RwStreamFindChunk(stream, rwID_CLUMP, nil, nil)) {
    printf("Start loading %s\n", CModelInfo::GetModelInfo(id)->GetModelName());
    return RpClumpGtaStreamRead1(stream);
  } else {
    printf("FAILED\n");
    return false;
  }
}

bool CFileLoader::FinishLoadClumpFile(RwStream *stream, uint32 id) {
  RpClump *clump;
  CClumpModelInfo *mi;

  printf("Finish loading %s\n", CModelInfo::GetModelInfo(id)->GetModelName());
  clump = RpClumpGtaStreamRead2(stream);

  if (clump) {
    InitClump(clump);
    mi = (CClumpModelInfo *)CModelInfo::GetModelInfo(id);
    mi->SetClump(clump);
    return true;
  } else {
    printf("FAILED\n");
    return false;
  }
}

CSimpleModelInfo *gpRelatedModelInfo;

bool CFileLoader::LoadAtomicFile(RwStream *stream, uint32 id) {
  RpClump *clump;

  if (RwStreamFindChunk(stream, rwID_CLUMP, nil, nil)) {
    clump = RpClumpStreamRead(stream);
    if (clump == nil)
      return false;
    InitClump(clump);
    gpRelatedModelInfo = (CSimpleModelInfo *)CModelInfo::GetModelInfo(id);
    RpClumpForAllAtomics(clump, SetRelatedModelInfoCB, clump);
    RpClumpDestroy(clump);
  }
  return true;
}

RpAtomic *CFileLoader::SetRelatedModelInfoCB(RpAtomic *atomic, void *data) {
  const char *nodename;
  char name[24];
  int n;
  RpClump *clump = (RpClump *)data;

  nodename = GetFrameNodeName(RpAtomicGetFrame(atomic));
  GetNameAndLOD(nodename, name, &n);
  CVisibilityPlugins::SetAtomicRenderCallback(atomic, nil);
  gpRelatedModelInfo->SetAtomic(n, atomic);
  RpClumpRemoveAtomic(clump, atomic);
  RpAtomicSetFrame(atomic, RwFrameCreate());
  CVisibilityPlugins::SetAtomicModelInfo(atomic, gpRelatedModelInfo);
  return atomic;
}

RpClump *CFileLoader::LoadAtomicFile2Return(const char *filename) {
  RwStream *stream;
  RpClump *clump;

  clump = nil;
  debug("Loading model file %s\n", filename);
  stream = RwStreamOpen(rwSTREAMFILENAME, rwSTREAMREAD, filename);
  if (RwStreamFindChunk(stream, rwID_CLUMP, nil, nil))
    clump = RpClumpStreamRead(stream);
  if (clump)
    InitClump(clump);
  RwStreamClose(stream, nil);
  return clump;
}

static RwTexture *MoveTexturesCB(RwTexture *texture, void *pData) {
  RwTexDictionaryAddTexture((RwTexDictionary *)pData, texture);
  return texture;
}

void CFileLoader::AddTexDictionaries(RwTexDictionary *dst,
                                     RwTexDictionary *src) {
  RwTexDictionaryForAllTextures(src, MoveTexturesCB, dst);
}

#define isLine3(l, a, b, c) ((l[0] == a) && (l[1] == b) && (l[2] == c))
#define isLine4(l, a, b, c, d)                                                 \
  ((l[0] == a) && (l[1] == b) && (l[2] == c) && (l[3] == d))

enum {
  OT_NONE,
  OT_OBJS,
  OT_MLO, // unused but the parser still has it
  OT_TOBJ,
  OT_WEAP,
  OT_HIER,
  OT_CARS,
  OT_PEDS,
  OT_PATH,
  OT_TWODFX
};

// State of an IDE parse. It lives outside the file loop so the game's file and
// the copies from mods continue in the same section and big building range.
struct ObjectTypesState {
  int section;
  int pathIndex;
  int id;
  int pathType;
  std::vector<int32> slots; // what this file defined, for the LOD pairing
};

static void LoadObjectTypesFile(int fd, ObjectTypesState &st) {
  const char *line;

  for (line = CFileLoader::LoadLine(fd); line;
       line = CFileLoader::LoadLine(fd)) {
    if (*line == '\0' || *line == '#')
      continue;

    if (st.section == OT_NONE) {
      if (isLine4(line, 'o', 'b', 'j', 's'))
        st.section = OT_OBJS;
      else if (isLine4(line, 't', 'o', 'b', 'j'))
        st.section = OT_TOBJ;
      else if (isLine4(line, 'w', 'e', 'a', 'p'))
        st.section = OT_WEAP;
      else if (isLine4(line, 'h', 'i', 'e', 'r'))
        st.section = OT_HIER;
      else if (isLine4(line, 'c', 'a', 'r', 's'))
        st.section = OT_CARS;
      else if (isLine4(line, 'p', 'e', 'd', 's'))
        st.section = OT_PEDS;
      else if (isLine4(line, 'p', 'a', 't', 'h'))
        st.section = OT_PATH;
      else if (isLine4(line, '2', 'd', 'f', 'x'))
        st.section = OT_TWODFX;
    } else if (isLine3(line, 'e', 'n', 'd')) {
      st.section = OT_NONE;
    } else
      switch (st.section) {
      case OT_OBJS:
        st.id = CFileLoader::LoadObject(line);
        if (st.id >= 0)
          st.slots.push_back(st.id);
        break;
      case OT_TOBJ:
        st.id = CFileLoader::LoadTimeObject(line);
        if (st.id >= 0)
          st.slots.push_back(st.id);
        break;
      case OT_WEAP:
        CFileLoader::LoadWeaponObject(line);
        break;
      case OT_HIER:
        CFileLoader::LoadClumpObject(line);
        break;
      case OT_CARS:
        CFileLoader::LoadVehicleObject(line);
        break;
      case OT_PEDS:
        CFileLoader::LoadPedObject(line);
        break;
      case OT_PATH:
        if (st.pathIndex == -1) {
          st.id = CFileLoader::LoadPathHeader(line, st.pathType);
          st.pathIndex = 0;
        } else {
          if (st.pathType == 0)
            CFileLoader::LoadPedPathNode(line, st.id, st.pathIndex);
          else if (st.pathType == 1)
            CFileLoader::LoadCarPathNode(line, st.id, st.pathIndex, false);
          else if (st.pathType == 2)
            CFileLoader::LoadCarPathNode(line, st.id, st.pathIndex, true);
          st.pathIndex++;
          if (st.pathIndex == 12)
            st.pathIndex = -1;
        }
        break;
      case OT_TWODFX:
        CFileLoader::Load2dEffect(line);
        break;
      }
  }
}

void CFileLoader::LoadObjectTypes(const char *filename) {
  s_runtimeIdes.insert(SceneKey(filename));

  ObjectTypesState st;
  st.section = OT_NONE;
  st.pathIndex = -1;
  st.id = -1;
  st.pathType = 0;

  debug("Loading object types from %s...\n", filename);

  // The game's own file first, by absolute path: opening it by name would go
  // through the modloader and hand us a mod's copy as if it were the original.
  // A mod that lists this IDE in its override.toml replaces the file instead.
  std::string base = std::string(CFileMgr::GetRootDirName()) + filename;
  std::string key = filename;
  for (size_t i = 0; i < key.size(); i++) {
    if (key[i] == '/')
      key[i] = '\\';
    key[i] = tolower(key[i]);
  }
  const char *replaced = CModLoader::GetOverrideFile(key.c_str());
  if (replaced != nil)
    base = replaced;
  int fd = CFileMgr::OpenFile(base.c_str(), "rb");
  if (fd > 0) {
    CModelRegistry::SetSource(base.c_str());
    LoadObjectTypesFile(fd, st);
    CFileMgr::CloseFile(fd);
  } else
    debug("object types: cannot open %s\n", base.c_str());

  // then every mod's copy of the same path, in apply order. Entries are keyed
  // by model id and defining one again replaces it, which is the merge.
  std::string relative = filename;
  for (size_t i = 0; i < relative.size(); i++) {
    if (relative[i] == '/')
      relative[i] = '\\';
    relative[i] = tolower(relative[i]);
  }

  int modFiles = CModLoader::GetProvidedFileCount(relative.c_str());
  for (int i = 0; i < modFiles; i++) {
    const char *path = CModLoader::GetProvidedFile(relative.c_str(), i);
    if (path == nil)
      continue;
    fd = CFileMgr::OpenFile(path, "rb");
    if (fd <= 0) {
      debug("object types: cannot open %s\n", path);
      continue;
    }
    debug("object types: %s\n", path);
    CModelRegistry::SetSource(path);
    LoadObjectTypesFile(fd, st);
    CFileMgr::CloseFile(fd);
  }

  // Big buildings are paired with their LOD by name, over the models this file
  // defined. It used to be done over an id range, which stopped working when a
  // model could end up in a slot that is not inside the range of its own file.
  for (size_t i = 0; i < st.slots.size(); i++) {
    CSimpleModelInfo *mi =
        (CSimpleModelInfo *)CModelInfo::GetModelInfo(st.slots[i]);
    if (mi && mi->IsBuilding())
      mi->SetupBigBuilding(st.slots.empty() ? nil : &st.slots[0],
                           (int32)st.slots.size());
  }
}

void SetModelInfoFlags(CSimpleModelInfo *mi, uint32 flags) {
  mi->m_wetRoadReflection = !!(flags & 1);
  mi->m_noFade = !!(flags & 2);
  mi->m_drawLast = !!(flags & (4 | 8));
  mi->m_additive = !!(flags & 8);
  mi->m_isSubway = !!(flags & 0x10);
  mi->m_ignoreLight = !!(flags & 0x20);
  mi->m_noZwrite = !!(flags & 0x40);
  mi->m_noShadows = !!(flags & 0x80);
  mi->m_ignoreDrawDist = !!(flags & 0x100);
  mi->m_isCodeGlass = !!(flags & 0x200);
  mi->m_isArtistGlass = !!(flags & 0x400);
}

int CFileLoader::LoadObject(const char *line) {
  int id, numObjs;
  char model[24], txd[24];
  float dist[3];
  uint32 flags;
  int damaged;
  CSimpleModelInfo *mi;

  if (sscanf(line, "%d %s %s %d", &id, model, txd, &numObjs) != 4)
    return 0; // game returns return value

  switch (numObjs) {
  case 1:
    sscanf(line, "%d %s %s %d %f %d", &id, model, txd, &numObjs, &dist[0],
           &flags);
    damaged = 0;
    break;
  case 2:
    sscanf(line, "%d %s %s %d %f %f %d", &id, model, txd, &numObjs, &dist[0],
           &dist[1], &flags);
    damaged = dist[0] < dist[1] ? // Are distances increasing?
                  0
                                : // Yes, no damage model
                  1;              // No, 1 is damaged
    break;
  case 3:
    sscanf(line, "%d %s %s %d %f %f %f %d", &id, model, txd, &numObjs, &dist[0],
           &dist[1], &dist[2], &flags);
    damaged = dist[0] < dist[1] ? // Are distances increasing?
                  (dist[1] < dist[2] ? 0 : 2)
                                : // Yes, only 2 can still be a damage model
                  1;              // No, 1 and 2 are damaged
    break;
  }

  id = CModelRegistry::Reserve(model, id, MITYPE_SIMPLE);
  if (id < 0)
    return 0;
  mi = CModelInfo::AddSimpleModel(id);
  mi->SetModelName(model);
  mi->SetNumAtomics(numObjs);
  mi->SetLodDistances(dist);
  SetModelInfoFlags(mi, flags);
  mi->m_firstDamaged = damaged;
  mi->SetTexDictionary(txd);
  MatchModelString(model, id);

  return id;
}

int CFileLoader::LoadTimeObject(const char *line) {
  int id, numObjs;
  char model[24], txd[24];
  float dist[3];
  uint32 flags;
  int timeOn, timeOff;
  int damaged;
  CTimeModelInfo *mi, *other;

  if (sscanf(line, "%d %s %s %d", &id, model, txd, &numObjs) != 4)
    return 0; // game returns return value

  switch (numObjs) {
  case 1:
    sscanf(line, "%d %s %s %d %f %d %d %d", &id, model, txd, &numObjs, &dist[0],
           &flags, &timeOn, &timeOff);
    damaged = 0;
    break;
  case 2:
    sscanf(line, "%d %s %s %d %f %f %d %d %d", &id, model, txd, &numObjs,
           &dist[0], &dist[1], &flags, &timeOn, &timeOff);
    damaged = dist[0] < dist[1] ? // Are distances increasing?
                  0
                                : // Yes, no damage model
                  1;              // No, 1 is damaged
    break;
  case 3:
    sscanf(line, "%d %s %s %d %f %f %f %d %d %d", &id, model, txd, &numObjs,
           &dist[0], &dist[1], &dist[2], &flags, &timeOn, &timeOff);
    damaged = dist[0] < dist[1] ? // Are distances increasing?
                  (dist[1] < dist[2] ? 0 : 2)
                                : // Yes, only 2 can still be a damage model
                  1;              // No, 1 and 2 are damaged
    break;
  }

  id = CModelRegistry::Reserve(model, id, MITYPE_TIME);
  if (id < 0)
    return 0;
  mi = CModelInfo::AddTimeModel(id);
  mi->SetModelName(model);
  mi->SetNumAtomics(numObjs);
  mi->SetLodDistances(dist);
  SetModelInfoFlags(mi, flags);
  mi->m_firstDamaged = damaged;
  mi->SetTimes(timeOn, timeOff);
  mi->SetTexDictionary(txd);
  other = mi->FindOtherTimeModel();
  if (other)
    other->SetOtherTimeModel(id);
  MatchModelString(model, id);

  return id;
}

int CFileLoader::LoadWeaponObject(const char *line) {
  int id, numObjs;
  char model[24], txd[24], animFile[16];
  float dist;
  CWeaponModelInfo *mi;

  sscanf(line, "%d %s %s %s %d %f", &id, model, txd, animFile, &numObjs, &dist);

  id = CModelRegistry::Reserve(model, id, MITYPE_WEAPON);
  if (id < 0)
    return 0;
  mi = CModelInfo::AddWeaponModel(id);
  mi->SetModelName(model);
  mi->SetNumAtomics(1);
  mi->m_lodDistances[0] = dist;
  mi->SetTexDictionary(txd);
  mi->SetAnimFile(animFile);
  mi->SetColModel(&CTempColModels::ms_colModelWeapon);
  MatchModelString(model, id);
  return id;
}

void CFileLoader::LoadClumpObject(const char *line) {
  int id;
  char model[24], txd[24];
  CClumpModelInfo *mi;

  if (sscanf(line, "%d %s %s", &id, model, txd) == 3) {
    id = CModelRegistry::Reserve(model, id, MITYPE_CLUMP);
    if (id < 0)
      return;
    mi = CModelInfo::AddClumpModel(id);
    mi->SetModelName(model);
    mi->SetTexDictionary(txd);
    mi->SetColModel(&CTempColModels::ms_colModelBBox);
  }
}

void CFileLoader::LoadVehicleObject(const char *line) {
  int id;
  char model[24], txd[24];
  char type[8], handlingId[16], gamename[32], animFile[16], vehclass[12];
  uint32 frequency, comprules;
  int32 level, misc;
  float wheelScale;
  CVehicleModelInfo *mi;
  char *p;

  sscanf(line, "%d %s %s %s %s %s %s %s %d %d %x %d %f", &id, model, txd, type,
         handlingId, gamename, animFile, vehclass, &frequency, &level,
         &comprules, &misc, &wheelScale);

  id = CModelRegistry::Reserve(model, id, MITYPE_VEHICLE);
  if (id < 0)
    return;
  mi = CModelInfo::AddVehicleModel(id);
  mi->SetModelName(model);
  mi->SetTexDictionary(txd);
  mi->SetAnimFile(animFile);
  for (p = gamename; *p; p++)
    if (*p == '_')
      *p = ' ';
  strcpy(mi->m_gameName, gamename);
  mi->m_level = level;
  mi->m_compRules = comprules;

  if (strcmp(type, "car") == 0) {
    mi->m_wheelId = misc;
    mi->m_wheelScale = wheelScale;
    mi->m_vehicleType = VEHICLE_TYPE_CAR;
  } else if (strcmp(type, "boat") == 0) {
    mi->m_vehicleType = VEHICLE_TYPE_BOAT;
  } else if (strcmp(type, "train") == 0) {
    mi->m_vehicleType = VEHICLE_TYPE_TRAIN;
  } else if (strcmp(type, "heli") == 0) {
    mi->m_vehicleType = VEHICLE_TYPE_HELI;
  } else if (strcmp(type, "plane") == 0) {
    mi->m_planeLodId = misc;
    mi->m_wheelScale = 1.0f;
    mi->m_vehicleType = VEHICLE_TYPE_PLANE;
  } else if (strcmp(type, "bike") == 0) {
    mi->m_bikeSteerAngle = misc;
    mi->m_wheelScale = wheelScale;
    mi->m_vehicleType = VEHICLE_TYPE_BIKE;
  } else
    assert(0);

  mi->m_handlingId = mod_HandlingManager.GetHandlingId(handlingId);

  if (strcmp(vehclass, "normal") == 0)
    mi->m_vehicleClass = CCarCtrl::NORMAL;
  else if (strcmp(vehclass, "poorfamily") == 0)
    mi->m_vehicleClass = CCarCtrl::POOR;
  else if (strcmp(vehclass, "richfamily") == 0)
    mi->m_vehicleClass = CCarCtrl::RICH;
  else if (strcmp(vehclass, "executive") == 0)
    mi->m_vehicleClass = CCarCtrl::EXEC;
  else if (strcmp(vehclass, "worker") == 0)
    mi->m_vehicleClass = CCarCtrl::WORKER;
  else if (strcmp(vehclass, "big") == 0)
    mi->m_vehicleClass = CCarCtrl::BIG;
  else if (strcmp(vehclass, "taxi") == 0)
    mi->m_vehicleClass = CCarCtrl::TAXI;
  else if (strcmp(vehclass, "moped") == 0)
    mi->m_vehicleClass = CCarCtrl::MOPED;
  else if (strcmp(vehclass, "motorbike") == 0)
    mi->m_vehicleClass = CCarCtrl::MOTORBIKE;
  else if (strcmp(vehclass, "leisureboat") == 0)
    mi->m_vehicleClass = CCarCtrl::LEISUREBOAT;
  else if (strcmp(vehclass, "workerboat") == 0)
    mi->m_vehicleClass = CCarCtrl::WORKERBOAT;
  else if (strcmp(vehclass, "ignore") == 0) {
    mi->m_vehicleClass = -1;
    return;
  }
  CCarCtrl::AddToCarArray(id, mi->m_vehicleClass);
  mi->m_frequency = frequency;
}

void CFileLoader::LoadPedObject(const char *line) {
  int id;
  char model[24], txd[24];
  char pedType[24], pedStats[24], animGroup[24], animFile[16];
  int carsCanDrive;
  CPedModelInfo *mi;
  int animGroupId;
  int radio1, radio2;

  sscanf(line, "%d %s %s %s %s %s %x %s %d %d", &id, model, txd, pedType,
         pedStats, animGroup, &carsCanDrive, animFile, &radio1, &radio2);

  id = CModelRegistry::Reserve(model, id, MITYPE_PED);
  if (id < 0)
    return;
  mi = CModelInfo::AddPedModel(id);
  mi->SetModelName(model);
  mi->SetTexDictionary(txd);
  mi->SetAnimFile(animFile);
  mi->SetColModel(&CTempColModels::ms_colModelPed1);
  mi->m_pedType = CPedType::FindPedType(pedType);
  mi->m_pedStatType = CPedStats::GetPedStatType(pedStats);
  for (animGroupId = 0; animGroupId < NUM_ANIM_ASSOC_GROUPS; animGroupId++)
    if (strcmp(animGroup,
               CAnimManager::GetAnimGroupName((AssocGroupId)animGroupId)) == 0)
      break;
  assert(animGroupId < NUM_ANIM_ASSOC_GROUPS);
  mi->m_animGroup = animGroupId;
  mi->m_carsCanDrive = carsCanDrive;
  mi->radio1 = radio1;
  mi->radio2 = radio2;
}

int CFileLoader::LoadPathHeader(const char *line, int &type) {
  int id;
  char modelname[32];

  sscanf(line, "%d %d %s", &type, &id, modelname);
  return id;
}

void CFileLoader::LoadPedPathNode(const char *line, int id, int node) {
  int type, next, cross, numLeft, numRight, speed, flags;
  float x, y, z, width, spawnRate;

  if (sscanf(line, "%d %d %d %f %f %f %f %d %d %d %d %f", &type, &next, &cross,
             &x, &y, &z, &width, &numLeft, &numRight, &speed, &flags,
             &spawnRate) != 12)
    spawnRate = 1.0f;

  if (id == -1)
    ThePaths.StoreDetachedNodeInfoPed(node, type, next, x, y, z, width, !!cross,
                                      !!(flags & 1), !!(flags & 4),
                                      spawnRate * 15.0f);
  else
    ThePaths.StoreNodeInfoPed(id, node, type, next, x, y, z, width, !!cross,
                              spawnRate * 15.0f);
}

void CFileLoader::LoadCarPathNode(const char *line, int id, int node,
                                  bool waterPath) {
  int type, next, cross, numLeft, numRight, speed, flags;
  float x, y, z, width, spawnRate;

  if (sscanf(line, "%d %d %d %f %f %f %f %d %d %d %d %f", &type, &next, &cross,
             &x, &y, &z, &width, &numLeft, &numRight, &speed, &flags,
             &spawnRate) != 12)
    spawnRate = 1.0f;

  if (id == -1)
    ThePaths.StoreDetachedNodeInfoCar(
        node, type, next, x, y, z, width, numLeft, numRight, !!(flags & 1),
        !!(flags & 4), speed, !!(flags & 2), waterPath, spawnRate * 15, false);
  else
    ThePaths.StoreNodeInfoCar(id, node, type, next, x, y, z, 0, numLeft,
                              numRight, !!(flags & 1), !!(flags & 4), speed,
                              !!(flags & 2), waterPath, spawnRate * 15);
}

void CFileLoader::Load2dEffect(const char *line) {
  int id, r, g, b, a, type, ptype;
  float x, y, z;
  char corona[32], shadow[32];
  int shadowIntens, lightType, roadReflection, flare, flags, probability;
  CBaseModelInfo *mi;
  C2dEffect *effect;
  char *p;

  sscanf(line, "%d %f %f %f %d %d %d %d %d", &id, &x, &y, &z, &r, &g, &b, &a,
         &type);

  CTxdStore::PushCurrentTxd();
  CTxdStore::SetCurrentTxd(CTxdStore::FindTxdSlot("particle"));

  // the 2dfx section names its model by the number it was defined with, which
  // is not where it lives when the registry had to move it
  int32 mapped = CModelRegistry::SlotFor(id);
  if (mapped >= 0)
    id = mapped;
  mi = CModelInfo::GetModelInfo(id);
  if (mi == nil) {
    // an effect for a model this install does not define: dropping it is
    // better than reading through nil
    return;
  }
  effect = CModelInfo::Get2dEffectStore().Alloc();
  mi->Add2dEffect(effect);
  effect->pos = CVector(x, y, z);
  effect->col = CRGBA(r, g, b, a);
  effect->type = type;

  switch (effect->type) {
  case EFFECT_LIGHT:
    while (*line++ != '"')
      ;
    p = corona;
    while (*line != '"')
      *p++ = *line++;
    *p = '\0';
    line++;

    while (*line++ != '"')
      ;
    p = shadow;
    while (*line != '"')
      *p++ = *line++;
    *p = '\0';
    line++;

    sscanf(line, "%f %f %f %f %d %d %d %d %d", &effect->light.dist,
           &effect->light.range, &effect->light.size, &effect->light.shadowSize,
           &shadowIntens, &lightType, &roadReflection, &flare, &flags);
    effect->light.corona = RwTextureRead(corona, nil);
    effect->light.shadow = RwTextureRead(shadow, nil);
    effect->light.shadowIntensity = shadowIntens;
    effect->light.lightType = lightType;
    effect->light.roadReflection = roadReflection;
    effect->light.flareType = flare;

    if (flags & LIGHTFLAG_FOG_ALWAYS)
      flags &= ~LIGHTFLAG_FOG_NORMAL;
    effect->light.flags = flags;
    break;

  case EFFECT_PARTICLE:
    sscanf(line, "%d %f %f %f %d %d %d %d %d %d %f %f %f %f", &id, &x, &y, &z,
           &r, &g, &b, &a, &type, &effect->particle.particleType,
           &effect->particle.dir.x, &effect->particle.dir.y,
           &effect->particle.dir.z, &effect->particle.scale);
    break;

  case EFFECT_ATTRACTOR:
    sscanf(line, "%d %f %f %f %d %d %d %d %d %d %f %f %f %d", &id, &x, &y, &z,
           &r, &g, &b, &a, &type, &flags, &effect->attractor.dir.x,
           &effect->attractor.dir.y, &effect->attractor.dir.z, &probability);
    effect->attractor.type = flags;
#ifdef FIX_BUGS
    effect->attractor.probability = Clamp(probability, 0, 255);
#else
    effect->attractor.probability = probability;
#endif
    break;
  case EFFECT_PED_ATTRACTOR:
    sscanf(line, "%d %f %f %f %d %d %d %d %d %d %f %f %f %f %f %f", &id, &x, &y,
           &z, &r, &g, &b, &a, &type, &ptype, &effect->pedattr.queueDir.x,
           &effect->pedattr.queueDir.y, &effect->pedattr.queueDir.z,
           &effect->pedattr.useDir.x, &effect->pedattr.useDir.y,
           &effect->pedattr.useDir.z);
    effect->pedattr.type = ptype;
    break;
  }

  CTxdStore::PopCurrentTxd();
}

// A scene is one IPL file. The entities it created are kept here so a mod's
// placements can be taken out and built again without touching the rest of the
// map. The key is the path the level file spells, lowercased, so opening it
// again goes through the modloader and picks up the current version.
struct SceneRecord {
  std::vector<CEntity *> entities;
  std::string
      source; // the mod file the entities came from, empty for the game's own
  uint64 stamp;
  bool reloadable;
  bool loaded; // the objects are in the world right now
};

static std::map<std::string, SceneRecord> s_scenes;
static SceneRecord *s_recording;
// entity -> where it sits in a scene, so the game deleting one object costs a
// hash lookup instead of a walk over every scene
static std::unordered_map<CEntity *, std::pair<SceneRecord *, size_t>>
    s_sceneEntityIndex;
// set while a mod scene is rebuilt: only the objects come back, the zone, cull,
// path and pickup lists have no undo and keep what the level load put there
static bool s_instancesOnly;

// One inst line of the section being read. CFileLoader::LoadLine has already
// turned the commas into spaces, so a line is a run of whitespace separated
// fields, and a line that carries no model name simply has no field that does
// not read as a number.
struct InstFields {
  enum { MAX_FIELDS = 16, FIELD_SIZE = 32 };
  char text[MAX_FIELDS][FIELD_SIZE];
  int count;

  const char *operator[](int i) const { return text[i]; }
  void Split(const char *line);
};

void InstFields::Split(const char *line) {
  count = 0;
  while (*line != '\0' && count < MAX_FIELDS) {
    while (*line == ' ' || *line == '\t')
      line++;
    if (*line == '\0')
      break;
    char *field = text[count];
    int n = 0;
    while (*line != '\0' && *line != ' ' && *line != '\t') {
      if (n < FIELD_SIZE - 1)
        field[n++] = *line;
      line++;
    }
    field[n] = '\0';
    count++;
  }
}

// The fields of an inst line that are not a model name are numbers. A name is
// what has to be told apart from the first coordinate of a line that has none.
static bool IsNumberField(const char *field) {
  if (*field == '\0')
    return false;
  char *end;
  strtod(field, &end);
  return *end == '\0';
}

// An inst line of the current section: what it places, where, and the instance
// its lod column names. The lines are collected first and placed afterwards,
// because a stand-in may be named before or after the model it stands in for,
// and a stand-in model has to know it is one before its entity is created.
struct PendingInstance {
  int32 model; // the slot the line's model lives in, -1 when it placed none
  int32 lod;   // the instance this line names as its stand-in, -1 for none
  int32 line;  // the line of the file, for the log
  RwV3d trans, scale, axis;
  float angle;
  float area;

  PendingInstance(int32 l)
      : model(-1), lod(-1), line(l), angle(0.0f), area(0.0f) {}
};

static std::vector<PendingInstance> s_pending;
// the file the section comes from, for the log
static std::string s_sceneFile;
// the line of that file LoadObjectInstance is reading
static int32 s_sceneLine;
// pairs the section by its lod column and creates the entities of its lines
static void PlacePendingInstances(void);

// A dummy can be turned into a real object while the game runs, which frees
// its slot; the record is told about that, and this catches anything else.
static bool SceneEntityPresent(CEntity *entity) {
  if (entity == nil)
    return false;

  if (entity->IsDummy()) {
    CDummy *dummy = (CDummy *)entity;
    CDummyPool *pool = CPools::GetDummyPool();
    int32 index = pool->GetJustIndex_NoFreeAssert(dummy);
    if (index < 0 || index >= pool->GetSize())
      return false;
    return pool->GetSlot(index) == dummy;
  }

  if (entity->IsObject()) {
    CObject *object = (CObject *)entity;
    CObjectPool *pool = CPools::GetObjectPool();
    int32 index = pool->GetJustIndex_NoFreeAssert(object);
    if (index < 0 || index >= pool->GetSize())
      return false;
    return pool->GetSlot(index) == object;
  }

  if (entity->IsBuilding()) {
    // a deleted building is the one that matters here: its node can be left
    // behind in a sector, and everything that walks the sectors afterwards
    // reads it
    CBuildingPool *pool = CPools::GetBuildingPool();
    int32 index = pool->GetJustIndex_NoFreeAssert((CBuilding *)entity);
    if (index < 0 || index >= pool->GetSize())
      return false;
    return pool->GetSlot(index) == (CBuilding *)entity;
  }

  return true;
}

static std::string SceneKey(const char *path) {
  std::string key = path;
  for (size_t i = 0; i < key.size(); i++) {
    if (key[i] == '/')
      key[i] = '\\';
    key[i] = tolower((unsigned char)key[i]);
  }
  return key;
}

// Size and write time, enough to notice an edit without reading the file.
static uint64 SceneStamp(const char *path) {
#ifdef _WIN32
  WIN32_FILE_ATTRIBUTE_DATA file;
  if (!GetFileAttributesExA(path, GetFileExInfoStandard, &file))
    return 0;
  return ((uint64)file.nFileSizeHigh << 32 | file.nFileSizeLow) ^
         ((uint64)file.ftLastWriteTime.dwHighDateTime << 32 |
          file.ftLastWriteTime.dwLowDateTime);
#else
  (void)path;
  return 0;
#endif
}

void CFileLoader::ForgetSceneEntity(CEntity *entity) {
  std::unordered_map<CEntity *, std::pair<SceneRecord *, size_t>>::iterator it =
      s_sceneEntityIndex.find(entity);
  if (it == s_sceneEntityIndex.end())
    return;
  it->second.first->entities[it->second.second] = nil;
  s_sceneEntityIndex.erase(it);
}

void CFileLoader::ReplaceSceneEntity(CEntity *from, CEntity *to) {
  std::unordered_map<CEntity *, std::pair<SceneRecord *, size_t>>::iterator it =
      s_sceneEntityIndex.find(from);
  if (it == s_sceneEntityIndex.end())
    return;

  std::pair<SceneRecord *, size_t> where = it->second;
  where.first->entities[where.second] = to;
  s_sceneEntityIndex.erase(it);
  s_sceneEntityIndex[to] = where;
}

void CFileLoader::ClearScenes(void) {
  s_sceneEntityIndex.clear();
  s_scenes.clear();
  s_recording = nil;
}

// Sector lists are found again from the bound box on the way out, and a
// reloaded collision changes that box. Anything a scene left behind in a sector
// it no longer computes is removed here.
static void RemoveDeadSectorNodes(void) {
  for (int32 i = 0; i < CWorld::GetSectorCount(); i++) {
    CSector *sector = CWorld::GetSectorByIndex(i);
    for (int32 l = 0; l < NUMSECTORENTITYLISTS; l++) {
      CPtrList *list = &sector->m_lists[l];
      CPtrNode *node = list->first;
      while (node) {
        CPtrNode *next = node->next;
        if (!SceneEntityPresent((CEntity *)node->item))
          list->DeleteNode(node);
        node = next;
      }
    }
  }
}

// Takes the objects of one scene out of the world. A mod that was switched off
// can be undone now; objects the game replaced at runtime belong to it and are
// left alone.
static void RemoveSceneEntities(SceneRecord &scene) {
  int kept = 0;

  for (size_t i = 0; i < scene.entities.size(); i++) {
    CEntity *entity = scene.entities[i];
    if (!SceneEntityPresent(entity)) {
      kept++;
      continue;
    }
    CWorld::Remove(entity);
    s_sceneEntityIndex.erase(entity);
    delete entity;
  }

  if (kept > 0)
    debug("mods: %d objects were replaced at runtime and are left\n", kept);

  scene.entities.clear();
}

void CFileLoader::ReloadModScenes(bool reloadDefinitions) {
  debug("mods: scenes reload, definitions=%d, %d IDE paths known\n",
        (int)reloadDefinitions, (int)s_runtimeIdes.size());
  // The proxies were made from the models the definitions describe, and those
  // are about to change; the cache files are keyed by geometry, so the ones
  // that are still valid come back without being made again.
  LodGen::Invalidate();
  int unloaded = 0;
  int rebuilt = 0;
  int added = 0;
  int models = 0;
  int collisions = 0;
  int buildingsBefore = CPools::GetBuildingPool()->GetNoOfUsedSpaces();
  int dummiesBefore = CPools::GetDummyPool()->GetNoOfUsedSpaces();
  char resolved[260];

  // a mod that was switched off takes its map with it, instead of leaving
  // objects nothing can remove any more
  for (std::map<std::string, SceneRecord>::iterator it = s_scenes.begin();
       it != s_scenes.end(); ++it) {
    SceneRecord &scene = it->second;
    if (!scene.reloadable || scene.source.empty() || !scene.loaded)
      continue;

    if (CModLoader::Resolve(it->first.c_str(), resolved, sizeof(resolved)) &&
        scene.source == resolved)
      continue;

    RemoveSceneEntities(scene);
    scene.source.clear();
    scene.stamp = 0;
    scene.loaded = false;
    unloaded++;
    debug("mods: %s taken out of the map\n", it->first.c_str());
  }

  // a map file that changed on disk while the game ran
  for (std::map<std::string, SceneRecord>::iterator it = s_scenes.begin();
       it != s_scenes.end(); ++it) {
    SceneRecord &scene = it->second;
    if (!scene.reloadable || scene.source.empty() || !scene.loaded)
      continue;
    if (scene.stamp == SceneStamp(scene.source.c_str()))
      continue;

    RemoveSceneEntities(scene);
    s_instancesOnly = true;
    LoadScene(it->first.c_str());
    s_instancesOnly = false;

    debug("mods: %s rebuilt, %d objects\n", it->first.c_str(),
          (int)scene.entities.size());
    rebuilt++;
  }

  // A level reload re-reads every IDE that was read at the level load, the
  // game's own included: a mod can replace one without adding a line of its
  // own. Model ids are spelled out in the IDE and defining an id again
  // replaces it, so nothing moves; the objects that already point at those ids
  // pick the new definition up. This runs after the scenes were taken out,
  // because removing them uses the bounds they were added with.
  if (reloadDefinitions) {
    // The CARS sections are added to per-class tables and the 2DFX sections
    // to a shared effect store; both only grow. Reading the IDEs again
    // without clearing them first adds every car a second time, fills the
    // class rows past their end and corrupts whatever table follows.
    int carsBefore = 0;
    for (int i = 0; i < CCarCtrl::TOTAL_CUSTOM_CLASSES; i++)
      carsBefore += CCarCtrl::TotalNumOfCarsOfRating[i];
    CCarCtrl::ResetCarClassTables();
    CModelInfo::ReInit2dEffects();

    std::unordered_set<std::string> ides = s_runtimeIdes;
    s_runtimeIdes.clear();
    for (std::unordered_set<std::string>::iterator it = ides.begin();
         it != ides.end(); ++it) {
      LoadObjectTypes(it->c_str());
      models++;
    }

    // The same tables, refilled from the same IDEs, must hold the same
    // number of cars. A second read that did not clear them would double it.
    int carsAfter = 0;
    for (int i = 0; i < CCarCtrl::TOTAL_CUSTOM_CLASSES; i++)
      carsAfter += CCarCtrl::TotalNumOfCarsOfRating[i];
    debug("mods: car classes %d entries, re-read to %d\n", carsBefore,
          carsAfter);
  }

  // map files a mod has now but did not have when the world was built: the
  // models first, then their collision, then the instances
  std::vector<std::string> newIpls;

  for (int f = 0; f < CModLoader::GetLevelFileCount(); f++) {
    const char *file = CModLoader::GetLevelFile(f);
    int fd = CFileMgr::OpenFile(file, "r");
    if (fd <= 0)
      continue;

    for (const char *line = LoadLine(fd); line; line = LoadLine(fd)) {
      if (strncmp(line, "IDE ", 4) == 0) {
        const char *path = line + 4;
        if (s_runtimeIdes.count(SceneKey(path)) != 0)
          continue;
        if (!CModLoader::Resolve(path, resolved, sizeof(resolved)))
          continue; // the game's own IDE, already loaded
        s_runtimeIdes.insert(SceneKey(path));
        LoadObjectTypes(path);
        models++;
      } else if (strncmp(line, "COLFILE ", 8) == 0) {
        // COLFILE <level> <path>
        const char *path = strchr(line + 8, ' ');
        if (path == nil)
          continue;
        path++;
        if (s_runtimeCols.count(SceneKey(path)) != 0)
          continue;
        if (!CModLoader::Resolve(path, resolved, sizeof(resolved)))
          continue;
        s_runtimeCols.insert(SceneKey(path));
        LoadCollisionFile(path, 0);
        collisions++;
      } else if (strncmp(line, "IPL ", 4) == 0) {
        newIpls.push_back(line + 4);
      }
    }
    CFileMgr::CloseFile(fd);
  }

  // the new models need their loose files bound before the instances ask for
  // them
  if (models > 0)
    CModLoader::RegisterLooseFiles();

  // The IDE lines were read again, so the anim file names in them are names
  // again and have to become block indexes before a model is requested, just
  // like at the end of a level load.
  if (reloadDefinitions)
    for (int32 i = 0; i < MODELINFOSIZE; i++)
      if (CBaseModelInfo *mi = CModelInfo::GetModelInfo(i))
        mi->ConvertAnimFileIndex();

  for (size_t i = 0; i < newIpls.size(); i++) {
    std::string key = SceneKey(newIpls[i].c_str());
    std::map<std::string, SceneRecord>::iterator it = s_scenes.find(key);
    if (it != s_scenes.end() && it->second.loaded)
      continue; // already there
    if (!CModLoader::Resolve(key.c_str(), resolved, sizeof(resolved)))
      continue; // the game's own scene, loaded with the level

    s_instancesOnly = true;
    LoadScene(newIpls[i].c_str());
    s_instancesOnly = false;

    it = s_scenes.find(key);
    if (it != s_scenes.end() && it->second.loaded) {
      added++;
      debug("mods: %s added to the map, %d objects\n", key.c_str(),
            (int)it->second.entities.size());
    }
  }

  // like the end of a level load: put the dynamic objects back on the ground
  if (rebuilt > 0 || added > 0)
    CWorld::RepositionCertainDynamicObjects();

  // An object whose collision changed between going in and coming out (a
  // reloaded COL, a model that lost its collision) computes different sectors
  // on the way out, so its node stays in the list it was added to. Sweep those
  // out before anything walks the sectors; the cranes do that on the next line
  // of the caller.
  RemoveDeadSectorNodes();

  debug("mods: map %d removed, %d rebuilt, %d added (%d IDEs, %d col files), "
        "buildings %d -> %d, dummies %d -> %d\n",
        unloaded, rebuilt, added, models, collisions, buildingsBefore,
        CPools::GetBuildingPool()->GetNoOfUsedSpaces(), dummiesBefore,
        CPools::GetDummyPool()->GetNoOfUsedSpaces());
}

void CFileLoader::LoadScene(const char *filename) {
  enum {
    NONE,
    INST,
    ZONE,
    CULL,
    OCCL,
    PICK,
    PATH,
  };
  const char *line;
  int fd;
  int section;
  int pathType, pathIndex;
  section = NONE;
  pathIndex = -1;

  std::string sceneKey = SceneKey(filename);
  SceneRecord &scene = s_scenes[sceneKey];
  for (size_t i = 0; i < scene.entities.size(); i++)
    s_sceneEntityIndex.erase(scene.entities[i]);
  scene.entities.clear();
  scene.reloadable = true;
  scene.loaded = false;
  scene.source.clear();
  scene.stamp = 0;

  char resolved[260];
  if (CModLoader::Resolve(sceneKey.c_str(), resolved, sizeof(resolved))) {
    scene.source = resolved;
    scene.stamp = SceneStamp(resolved);
  }
  // the instances in this file are resolved against what the same mod
  // declared, so the registry has to know which mod that is
  CModelRegistry::SetSource(scene.source.empty() ? filename
                                                 : scene.source.c_str());
  s_recording = &scene;

  debug("Creating objects from %s...\n", filename);

  s_sceneFile = filename;
  s_sceneLine = 0;
  s_pending.clear();

  fd = CFileMgr::OpenFile(filename, "rb");
  assert(fd > 0);
  if (fd <= 0) {
    s_recording = nil;
    return;
  }
  for (line = CFileLoader::LoadLine(fd); line;
       line = CFileLoader::LoadLine(fd)) {
    s_sceneLine++;
    if (*line == '\0' || *line == '#')
      continue;

    if (section == NONE) {
      if (isLine4(line, 'i', 'n', 's', 't')) {
        section = INST;
        s_pending.clear();
      } else if (isLine4(line, 'z', 'o', 'n', 'e'))
        section = ZONE;
      else if (isLine4(line, 'c', 'u', 'l', 'l'))
        section = CULL;
      else if (isLine4(line, 'p', 'i', 'c', 'k'))
        section = PICK;
      else if (isLine4(line, 'p', 'a', 't', 'h'))
        section = PATH;
      else if (isLine4(line, 'o', 'c', 'c', 'l'))
        section = OCCL;
    } else if (isLine3(line, 'e', 'n', 'd')) {
      if (section == INST)
        PlacePendingInstances();
      section = NONE;
    } else
      switch (section) {
      case INST:
        LoadObjectInstance(line);
        break;
      case ZONE:
        if (!s_instancesOnly)
          LoadZone(line);
        break;
      case CULL:
        if (!s_instancesOnly)
          LoadCullZone(line);
        break;
      case OCCL:
        if (!s_instancesOnly)
          LoadOcclusionVolume(line);
        break;
      case PICK:
        // unused
        if (!s_instancesOnly)
          LoadPickup(line);
        break;
      case PATH:
        if (s_instancesOnly)
          break;
        if (pathIndex == -1) {
          LoadPathHeader(line, pathType);
          pathIndex = 0;
        } else {
          if (pathType == 0)
            LoadPedPathNode(line, -1, pathIndex);
          else if (pathType == 1)
            LoadCarPathNode(line, -1, pathIndex, false);
          else if (pathType == 2)
            LoadCarPathNode(line, -1, pathIndex, true);
          pathIndex++;
          if (pathIndex == 12)
            pathIndex = -1;
        }
        break;
      }
  }
  CFileMgr::CloseFile(fd);
  // a file whose inst section has no `end` still places what it read
  if (section == INST)
    PlacePendingInstances();
  s_pending.clear();
  s_recording = nil;
  scene.loaded = true;

  debug("Finished loading IPL\n");
}

// Reads one inst line into the pending list. Nothing is placed here: the lod
// column of a line may name a line that comes after it, so the section has to
// be complete before the models it pairs are told about it, and before the
// stand-in entities are created with the flags the pairing gives them.
void CFileLoader::LoadObjectInstance(const char *line) {
  InstFields fields;
  const char *name;

  // Every line of the section takes the next number, whether it places
  // anything or not: the lod column of `name` is such a number.
  int32 index = (int32)s_pending.size();
  s_pending.push_back(PendingInstance(s_sceneLine));
  PendingInstance &inst = s_pending[index];
  // a line that is skipped still ends up with model -1, so an index that
  // points at it is caught by the pairing instead of landing on a model

  fields.Split(line);
  if (fields.count < 2)
    return;
  if (!IsNumberField(fields[0]))
    return;
  const int32 id = atoi(fields[0]);

  // The model name may be missing - a converter can write only the number,
  // which leaves the coordinates to fill the same fields - so the field is
  // looked at before it is read as one.
  int f = 1;
  name = "";
  if (!IsNumberField(fields[f])) {
    name = fields[f];
    f++;
  }

  // The fork's own lines carry the interior area right after the name, the
  // plain ones do not: eleven numbers are the area and the placement, ten are
  // the placement alone. Eleven are never read as placement and a lod index,
  // because that is what the vanilla map's own lines would look like: a file
  // that wants the lod column writes the area too, `id, name, area, x, y, z,
  // sx, sy, sz, rx, ry, rz, rw, lod`.
  if (fields.count - f >= 11) {
    inst.area = (float)atof(fields[f]);
    f++;
  }
  if (fields.count - f < 10)
    return;

  inst.trans.x = (float)atof(fields[f + 0]);
  inst.trans.y = (float)atof(fields[f + 1]);
  inst.trans.z = (float)atof(fields[f + 2]);
  inst.scale.x = (float)atof(fields[f + 3]);
  inst.scale.y = (float)atof(fields[f + 4]);
  inst.scale.z = (float)atof(fields[f + 5]);
  inst.axis.x = (float)atof(fields[f + 6]);
  inst.axis.y = (float)atof(fields[f + 7]);
  inst.axis.z = (float)atof(fields[f + 8]);
  inst.angle = (float)atof(fields[f + 9]);
  // the column after the placement is the stand-in this instance has at a
  // distance, as an index into this section (0 is its first inst line). A
  // column that is not a number is not an index.
  if (fields.count - f >= 11 && IsNumberField(fields[f + 10]))
    inst.lod = atoi(fields[f + 10]);

  // An IPL belongs to the same mod as the IDE that defined the models, and
  // that IDE already said which slot each of its numbers means: ask for the
  // number first. Only when this mod never declared that number is the name
  // used, and only when there is no name either does the base game's own
  // numbering answer, which is what a vanilla file and a mod that ships no IDE
  // were written against.
  int32 slot = CModelRegistry::SlotFor(id);
  if (slot < 0 && name[0] != '\0')
    slot = CModelRegistry::Find(name);
  if (slot < 0 && name[0] == '\0')
    slot = CModelRegistry::BaseSlotFor(id);
  if (slot < 0 && name[0] != '\0')
    slot = id; // a named line always went to its own number last, as before
  if (slot < 0) {
    // With no name and no IDE of its own to ask, the number is all there is,
    // and no numbering the file could mean declares it. Placing whatever
    // lives there now is worse than a hole.
    static int32 reported;
    if (reported < 8) {
      reported++;
      debug("ipl: %s line %d places model %d, which no IDE declares and which "
            "has no name; skipped\n",
            s_sceneFile.c_str(), s_sceneLine, id);
    }
    return;
  }
  if (slot != id) {
    static int32 reported;
    if (reported < 8) {
      reported++;
      if (name[0] != '\0')
        debug("models: %s is placed with id %d but lives in %d\n", name, id,
              slot);
      else
        debug("models: an instance with no name is placed with id %d but "
              "lives in %d\n",
              id, slot);
    }
  }

  CSimpleModelInfo *mi = (CSimpleModelInfo *)CModelInfo::GetModelInfo(slot);
  if (mi == nil)
    return;
  if (!mi->IsSimple())
    return;
  inst.model = slot;
}

// Gives the model of a placed line its entity. The model already knows
// everything the lines of this file said about it, the pairing included.
static void PlaceInstance(const PendingInstance &inst) {
  const int32 id = inst.model;
  CSimpleModelInfo *mi = (CSimpleModelInfo *)CModelInfo::GetModelInfo(id);
  RwMatrix *xform;
  CEntity *entity;
  RwV3d trans = inst.trans;
  RwV3d axis = inst.axis;
  const float area = inst.area;
  float angle = inst.angle;

  if (mi == nil || !mi->IsSimple())
    return;

  // An authored stand-in is placed like any other instance, in both modes: the
  // generated chain only decides whether it is drawn, never whether the world
  // has it. That is what makes switching modes a runtime decision instead of a
  // restart - the entities are already there, waiting.
  if (mi->m_isLodModel && LodGen::Generated())
    LodGen::SkippedStandIns++;

  // IslandLOD models are the whole-map silhouette stand-ins. They exist once
  // per world and only make sense for the vanilla map; with a bigger world the
  // engine cannot decide when to drop them, so they are simply not created.
  if (strncmp(mi->GetModelName(), "IslandLOD", 9) == 0)
    return;

  if (!CStreaming::IsObjectInCdImage(id))
    debug("Not in cdimage %s\n", mi->GetModelName());

  angle = -RADTODEG(2.0f * Acos(angle));
  xform = RwMatrixCreate();
  RwMatrixRotate(xform, &axis, angle, rwCOMBINEREPLACE);
  RwMatrixTranslate(xform, &trans, rwCOMBINEPOSTCONCAT);

  if (mi->GetObjectID() == -1) {
    if (ThePaths.IsPathObject(id)) {
      entity = new CTreadable;
      if (entity == nil) {
        debug("Out of treadable pool at %s\n", mi->GetModelName());
        RwMatrixDestroy(xform);
        return;
      }
      ThePaths.RegisterMapObject((CTreadable *)entity);
    } else
      entity = new CBuilding;
    if (entity == nil) {
      // building pool exhausted, skip this instance instead of crashing
      debug("Out of building pool at %s (%.1f %.1f %.1f)\n", mi->GetModelName(),
            trans.x, trans.y, trans.z);
      RwMatrixDestroy(xform);
      return;
    }
    entity->SetModelIndexNoCreate(id);
    entity->GetMatrix() = CMatrix(xform);
    entity->m_level = CTheZones::GetLevelFromPosition(&entity->GetPosition());
    entity->m_area = area;
    if (mi->IsBuilding()) {
      if (mi->m_isBigBuilding)
        entity->SetupBigBuilding();
      if (mi->m_isSubway)
        entity->bIsSubway = true;
    }
    if (mi->GetLargestLodDistance() < 2.0f)
      entity->bIsVisible = false;
    CWorld::Add(entity);

    CColModel *col = entity->GetColModel();
    if (col == nil || !(col->numSpheres || col->numBoxes || col->numTriangles))
      entity->bUsesCollision = false;

    if (col != nil && entity->GetPosition().z + col->boundingBox.min.z < 6.0f)
      entity->bUnderwater = true;
  } else {
    entity = new CDummyObject;
    if (entity == nil) {
      // dummy pool exhausted, skip this instance instead of crashing
      debug("Out of dummy pool at %s (%.1f %.1f %.1f)\n", mi->GetModelName(),
            trans.x, trans.y, trans.z);
      RwMatrixDestroy(xform);
      return;
    }
    entity->SetModelIndexNoCreate(id);
    entity->GetMatrix() = CMatrix(xform);
    CWorld::Add(entity);
    if (IsGlass(entity->GetModelIndex()) && !mi->m_isArtistGlass)
      entity->bIsVisible = false;
    entity->m_level = CTheZones::GetLevelFromPosition(&entity->GetPosition());
    entity->m_area = area;
  }

  // The COL store looks a COL file up by the box its models were placed in, so
  // every placed instance widens that box, wherever it is. A copy of the map
  // therefore needs no list of its own: the box grows to cover it, and the
  // same shared collision streams in there as well. Dummies count too, or a
  // file whose models are only props would keep an empty box.
  {
    CColModel *col = entity->GetColModel();
    if (col != nil && col->level != 0)
      CColStore::GetBoundingBox(col->level).ContainRect(entity->GetBoundRect());
  }

  if (s_recording != nil) {
    s_sceneEntityIndex[entity] =
        std::make_pair(s_recording, s_recording->entities.size());
    s_recording->entities.push_back(entity);
    if (entity->IsBuilding() && ((CBuilding *)entity)->GetIsATreadable())
      s_recording->reloadable = false;
  }

  s_placedInstances++;
  RwMatrixDestroy(xform);
}

// The lod column of an inst line names the instance of the same section that
// stands in for it at a distance. The pairing can only be completed once the
// whole section is in, because the stand-in may come after the model it stands
// in for. Where the data is nonsense, the name pairing the IDE already did is
// left as it is: it is a guess, but a wrong stand-in in the far scenery is
// better than a pair the file cannot mean.
static void ApplyLodPairs(void) {
  // a stand-in can only stand in for one model
  std::map<int32, int32> claimed;
  int32 declared = 0, paired = 0, rejected = 0, different = 0, reported = 0;

  for (int32 i = 0; i < (int32)s_pending.size(); i++) {
    PendingInstance &inst = s_pending[i];
    if (inst.lod == -1)
      continue;
    declared++;

    const char *why = nil;
    int32 standIn = -1;
    if (inst.lod < 0 || inst.lod >= (int32)s_pending.size())
      why = "is not an instance of this file";
    else if (inst.lod == i)
      why = "is the instance itself";
    else if (inst.model < 0 || s_pending[inst.lod].model < 0)
      why = "belongs to a line that placed no model";
    else if (s_pending[inst.lod].lod != -1)
      why = "is itself a stand-in";
    else if (s_pending[inst.lod].model == inst.model)
      why = "is another instance of the same model";
    else if (claimed.count(s_pending[inst.lod].model) != 0)
      why = "already stands in for an earlier instance";
    else {
      standIn = s_pending[inst.lod].model;
      claimed[standIn] = i;
    }

    if (why != nil) {
      rejected++;
      if (reported++ < 8)
        debug("lod: %s line %d: stand-in %d %s; the name pairing decides this "
              "one\n",
              s_sceneFile.c_str(), inst.line, inst.lod, why);
      continue;
    }

    CSimpleModelInfo *main =
        (CSimpleModelInfo *)CModelInfo::GetModelInfo(inst.model);
    CSimpleModelInfo *lod =
        (CSimpleModelInfo *)CModelInfo::GetModelInfo(standIn);
    if (main == nil || lod == nil || !main->IsSimple() || !lod->IsSimple()) {
      rejected++;
      if (reported++ < 8)
        debug("lod: %s line %d: stand-in %d is not a simple model; the name "
              "pairing decides this one\n",
              s_sceneFile.c_str(), inst.line, inst.lod);
      continue;
    }

    // The number the report wants: how often the file and the name disagreed.
    // Not pairing at all, pairing the other way round, and pairing another
    // model all count as different answers.
    if (!(lod->m_isLodModel && lod->GetRelatedModel() == main &&
          !main->m_isLodModel))
      different++;
    paired++;

    if (main->m_isLodModel)
      main->ClearAuthoredStandIn();
    lod->SetAuthoredStandIn(main);
  }

  s_lodDeclared += declared;
  s_lodPaired += paired;
  s_lodRejected += rejected;
  s_lodDifferent += different;

  if (declared > 0)
    debug("lod: %s: %d inst lines name a stand-in, %d paired by field, %d "
          "rejected, %d the name pairing had different\n",
          s_sceneFile.c_str(), declared, paired, rejected, different);
}

// The inst section is done: pair the instances by the lod column, and only
// then create the entities, so a stand-in is already known to be one when
// SetupBigBuilding looks at it.
static void PlacePendingInstances(void) {
  ApplyLodPairs();
  for (size_t i = 0; i < s_pending.size(); i++)
    if (s_pending[i].model >= 0)
      PlaceInstance(s_pending[i]);
  s_pending.clear();
}

void CFileLoader::LoadZone(const char *line) {
  char name[24];
  int type, level;
  float minx, miny, minz;
  float maxx, maxy, maxz;

  if (sscanf(line, "%s %d %f %f %f %f %f %f %d", name, &type, &minx, &miny,
             &minz, &maxx, &maxy, &maxz, &level) == 9)
    CTheZones::CreateZone(name, (eZoneType)type, minx, miny, minz, maxx, maxy,
                          maxz, (eLevelName)level);
}

void CFileLoader::LoadCullZone(const char *line) {
  CVector pos;
  float minx, miny, minz;
  float maxx, maxy, maxz;
  int flags;
  int wantedLevelDrop = 0;

  sscanf(line, "%f %f %f %f %f %f %f %f %f %d %d", &pos.x, &pos.y, &pos.z,
         &minx, &miny, &minz, &maxx, &maxy, &maxz, &flags, &wantedLevelDrop);
  CCullZones::AddCullZone(pos, minx, maxx, miny, maxy, minz, maxz, flags,
                          wantedLevelDrop);
}

// unused
void CFileLoader::LoadPickup(const char *line) {
  int id;
  float x, y, z;

  sscanf(line, "%d %f %f %f", &id, &x, &y, &z);
}

void CFileLoader::LoadOcclusionVolume(const char *line) {
  float x, y, z;
  float width, length, height;
  float angle;

  sscanf(line, "%f %f %f %f %f %f %f", &x, &y, &z, &width, &length, &height,
         &angle);
  COcclusion::AddOne(x, y, z + height / 2.0f, width, length, height, angle);
}

// unused
void CFileLoader::ReloadPaths(const char *filename) {
  enum {
    NONE,
    PATH,
  };
  const char *line;
  int section = NONE;
  int id, pathType, pathIndex = -1;
  debug("Reloading paths from %s...\n", filename);

  int fd = CFileMgr::OpenFile(filename, "r");
  assert(fd > 0);
  for (line = CFileLoader::LoadLine(fd); line;
       line = CFileLoader::LoadLine(fd)) {
    if (*line == '\0' || *line == '#')
      continue;

    if (section == NONE) {
      if (isLine4(line, 'p', 'a', 't', 'h')) {
        section = PATH;
        ThePaths.AllocatePathFindInfoMem(4500);
      }
    } else if (isLine3(line, 'e', 'n', 'd')) {
      section = NONE;
    } else {
      switch (section) {
      case PATH:
        if (pathIndex == -1) {
          id = LoadPathHeader(line, pathType);
          pathIndex = 0;
        } else {
          if (pathType == 0)
            LoadPedPathNode(line, id, pathIndex);
          else if (pathType == 1)
            LoadCarPathNode(line, id, pathIndex, false);
          else if (pathType == 2)
            LoadCarPathNode(line, id, pathIndex, true);
          pathIndex++;
          if (pathIndex == 12)
            pathIndex = -1;
        }
        break;
      default:
        break;
      }
    }
  }
  CFileMgr::CloseFile(fd);
}

void CFileLoader::ReloadObjectTypes(const char *filename) {
  enum { NONE, OBJS, TOBJ, TWODFX };
  const char *line;
  int section = NONE;
  CModelInfo::ReInit2dEffects();
  debug("Reloading object types from %s...\n", filename);

  CFileMgr::ChangeDir("\\DATA\\MAPS\\");
  int fd = CFileMgr::OpenFile(filename, "r");
  assert(fd > 0);
  CFileMgr::ChangeDir("\\");
  for (line = CFileLoader::LoadLine(fd); line;
       line = CFileLoader::LoadLine(fd)) {
    if (*line == '\0' || *line == '#')
      continue;

    if (section == NONE) {
      if (isLine4(line, 'o', 'b', 'j', 's'))
        section = OBJS;
      else if (isLine4(line, 't', 'o', 'b', 'j'))
        section = TOBJ;
      else if (isLine4(line, '2', 'd', 'f', 'x'))
        section = TWODFX;
    } else if (isLine3(line, 'e', 'n', 'd')) {
      section = NONE;
    } else {
      switch (section) {
      case OBJS:
      case TOBJ:
        ReloadObject(line);
        break;
      case TWODFX:
        Load2dEffect(line);
        break;
      default:
        break;
      }
    }
  }
  CFileMgr::CloseFile(fd);
}

void CFileLoader::ReloadObject(const char *line) {
  int id, numObjs;
  char model[24], txd[24];
  float dist[3];
  uint32 flags;
  CSimpleModelInfo *mi;

  if (sscanf(line, "%d %s %s %d", &id, model, txd, &numObjs) != 4)
    return;

  switch (numObjs) {
  case 1:
    sscanf(line, "%d %s %s %d %f %d", &id, model, txd, &numObjs, &dist[0],
           &flags);
    break;
  case 2:
    sscanf(line, "%d %s %s %d %f %f %d", &id, model, txd, &numObjs, &dist[0],
           &dist[1], &flags);
    break;
  case 3:
    sscanf(line, "%d %s %s %d %f %f %f %d", &id, model, txd, &numObjs, &dist[0],
           &dist[1], &dist[2], &flags);
    break;
  }

  mi = (CSimpleModelInfo *)CModelInfo::GetModelInfo(id);
  if (
#ifdef FIX_BUGS
      mi &&
#endif
      mi->GetModelType() == MITYPE_SIMPLE &&
      !strcmp(mi->GetModelName(), model) && mi->m_numAtomics == numObjs) {
    mi->SetLodDistances(dist);
    SetModelInfoFlags(mi, flags);
  } else {
    printf("Can't reload %s\n", model);
  }
}

// unused mobile function - crashes
void CFileLoader::ReLoadScene(const char *filename) {
  const char *line;
  CFileMgr::ChangeDir("\\DATA\\");
  int fd = CFileMgr::OpenFile(filename, "r");
  assert(fd > 0);
  CFileMgr::ChangeDir("\\");

  for (line = CFileLoader::LoadLine(fd); line;
       line = CFileLoader::LoadLine(fd)) {
    if (*line == '#')
      continue;

    if (strncmp(line, "EXIT", 4) == 0)
      break;

    if (strncmp(line, "IDE", 3) == 0) {
      LoadObjectTypes(line + 4);
    }
  }
  CFileMgr::CloseFile(fd);
}
