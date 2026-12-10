#ifndef __GTA_ZONES_H__
#define __GTA_ZONES_H__

#include "CarCtrl.h"
#include "Game.h"
#include "Gangs.h"
#include "PoolArray.h"

enum eZoneType {
  ZONE_DEFAULT,
  ZONE_NAVIG,
  ZONE_INFO,
  ZONE_MAPZONE,
};

class CZone {
public:
  char name[8];
  float minx;
  float miny;
  float minz;
  float maxx;
  float maxy;
  float maxz;
  eZoneType type;
  eLevelName level;
  int16 zoneinfoDay;
  int16 zoneinfoNight;
  CZone *child;
  CZone *parent;
  CZone *next;

  wchar *GetTranslatedName(void);
};

class CZoneInfo {
public:
  // Car data
  int16 carDensity;
  int16 carThreshold[CCarCtrl::NUM_CAR_CLASSES];
  int16 boatThreshold[CCarCtrl::NUM_BOAT_CLASSES];
  int16 gangThreshold[NUM_GANGS];
  int16 copThreshold;

  // Ped data
  uint16 pedDensity;
  uint16 gangPedThreshold[NUM_GANGS];
  uint16 copPedThreshold;
  uint16 pedGroup;
};

class CTheZones {
  static int16 FindIndex;

  static uint16 NumberOfAudioZones;
  static CPoolArray<int16> AudioZoneArray;
  static uint16 TotalNumberOfMapZones;
  static uint16 TotalNumberOfInfoZones;
  static uint16 TotalNumberOfNavigationZones;
  static CPoolArray<CZone> InfoZoneArray;
  static CPoolArray<CZone> MapZoneArray;
  static CPoolArray<CZone> NavigationZoneArray;
  static uint16 TotalNumberOfZoneInfos;
  static CPoolArray<CZoneInfo> ZoneInfoArray;
  // The compiled ceilings; the zone file commits what it actually needs.
  static int32 ms_maxNavZones, ms_maxInfoZones, ms_maxMapZones,
      ms_maxAudioZones;

public:
  static eLevelName m_CurrLevel;

  static void Init(void);
  static void Update(void);
  // upper-cases the name in place, so the caller passes a writable buffer
  static void CreateZone(char *name, eZoneType type, float minx, float miny,
                         float minz, float maxx, float maxy, float maxz,
                         eLevelName level);
  // Commits room for `nav` navigation zones and so on. Returns false when a
  // count does not fit the reserve.
  static bool EnsureZones(int32 nav, int32 info, int32 map, int32 audio,
                          int32 zoneInfos);
  static CZone *GetInfoZone(uint16 i) { return &InfoZoneArray[i]; }
  static CZone *GetNavigationZone(uint16 i) { return &NavigationZoneArray[i]; }
  static CZone *GetMapZone(uint16 i) { return &MapZoneArray[i]; }
  static CZone *GetAudioZone(uint16 i) {
    return &NavigationZoneArray[AudioZoneArray[i]];
  }
  static void PostZoneCreation(void);
  static void CheckZonesForOverlap(void);

  // The zone values a script can set, for the save. NumZoneInfos is how many
  // there are (day and night are entries of their own) and GetZoneInfoAt one of
  // them. CaptureZoneInfoBaseline copies the whole table: a save writes only
  // the entries that differ from it, which is what keeps the section to what a
  // mission actually changed instead of the map's own densities.
  //
  // The game's levels set their zone table as the story starts (the converted
  // main.scm does, for the whole map), so the baseline is not the zone file: it
  // is taken when the first save of a world has a started game to compare
  // against, and dropped when a level is built (PostZoneCreation).
  static uint16 NumZoneInfos(void) { return TotalNumberOfZoneInfos; }
  static CZoneInfo *GetZoneInfoAt(uint16 i) { return &ZoneInfoArray[i]; }
  static void CaptureZoneInfoBaseline(void);
  static void ForgetZoneInfoBaseline(void);
  static const CZoneInfo *GetZoneInfoDefaultAt(uint16 i);
  static void InsertZoneIntoZoneHierarchy(CZone *zone);
  static bool InsertZoneIntoZoneHierRecursive(CZone *z1, CZone *z2);
  static bool ZoneIsEntirelyContainedWithinOtherZone(CZone *z1, CZone *z2);
  static bool PointLiesWithinZone(const CVector *v, CZone *zone);
  static eLevelName GetLevelFromPosition(const CVector *v);
  static CZone *FindInformationZoneForPosition(const CVector *v);
  static CZone *FindSmallestNavigationZoneForPosition(const CVector *v,
                                                      bool findDefault,
                                                      bool findNavig);
  static int16 FindZoneByLabelAndReturnIndex(const char *name, eZoneType type);
  static int16 FindNextZoneByLabelAndReturnIndex(const char *name, eZoneType type);
  static CZoneInfo *GetZoneInfo(const CVector *v, uint8 day);
  static void GetZoneInfoForTimeOfDay(const CVector *pos, CZoneInfo *info);
  static void SetZoneCarInfo(uint16 zoneid, uint8 day, int16 carDensity,
                             int16 copCarDensity,
                             const int16 *gangCarDensities /*[NUMGANGS]*/);
  static void SetZoneCivilianCarInfo(uint16 zoneid, uint8 day,
                                     const int16 *carDensities,
                                     const int16 *boatDensities);
  static void SetZonePedInfo(uint16 zoneid, uint8 day, int16 pedDensity,
                             int16 gang0Density, int16 gang1Density,
                             int16 gang2Density, int16 gang3Density,
                             int16 gang4Density, int16 gang5Density,
                             int16 gang6Density, int16 gang7Density,
                             int16 gang8Density, int16 copDensity);
  static void SetCarDensity(uint16 zoneid, uint8 day, uint16 cardensity);
  static void SetPedDensity(uint16 zoneid, uint8 day, uint16 peddensity);
  static void SetPedGroup(uint16 zoneid, uint8 day, uint16 pedgroup);
  static int16 FindAudioZone(CVector *pos);
  static void AddZoneToAudioZoneArray(CZone *zone);
  static void InitialiseAudioZoneArray(void);
};

#endif // __GTA_ZONES_H__
