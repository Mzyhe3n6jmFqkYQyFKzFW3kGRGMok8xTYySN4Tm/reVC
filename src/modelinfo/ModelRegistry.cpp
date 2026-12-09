#include "common.h"

#include <map>
#include <string>
#include <unordered_map>

#include "General.h"
#include "ModelIndices.h"
#include "ModelInfo.h"
#include "ModelRegistry.h"

extern int32 gModelInfoSize;

namespace {

struct Entry {
  std::string name;
  std::string source;
  std::string owner; // "base" or the mod's folder name
  int32 type;
  bool reported; // the declared id disagreed with the slot, said so already
};

std::unordered_map<std::string, int32> s_byName; // lower case name -> slot
std::map<std::string, int32> s_byDeclared;       // owner + declared id -> slot
std::map<int32, std::string>
    s_baseDeclared; // the number the base game uses -> name
std::map<int32, Entry> s_bySlot;
std::string s_source;
std::string s_owner = "base";
int32 s_nextHigh; // moved models come from the top, see Allocate
int32 s_moved;
int32 s_foreign;

// "mods\artemowsk city\..." -> "artemowsk city"
std::string OwnerOf(const char *path) {
  if (path == nil)
    return "base";
  for (const char *p = path; *p; p++) {
    if (p[0] == '\\' || p[0] == '/') {
      const char *q = p + 1;
      if (tolower(q[0]) == 'm' && tolower(q[1]) == 'o' &&
          tolower(q[2]) == 'd' && tolower(q[3]) == 's' &&
          (q[4] == '\\' || q[4] == '/')) {
        const char *name = q + 5;
        const char *end = name;
        while (*end && *end != '\\' && *end != '/')
          end++;
        if (end > name)
          return std::string(name, end);
        return "base";
      }
    }
  }
  return "base";
}

std::string Normalise(const char *name) {
  std::string s(name);
  for (size_t i = 0; i < s.size(); i++)
    if (s[i] >= 'A' && s[i] <= 'Z')
      s[i] = s[i] - 'A' + 'a';
  return s;
}

bool IsTaken(int32 slot) {
  if (slot < 0 || slot >= gModelInfoSize)
    return true;
  return CModelInfo::GetModelInfo(slot) != nil || s_bySlot.count(slot) != 0;
}

const char *SlotOwnerName(int32 slot) {
  std::map<int32, Entry>::const_iterator it = s_bySlot.find(slot);
  return it == s_bySlot.end() ? "a model from the base game"
                              : it->second.name.c_str();
}

// A model that has to move gets the highest free id, not the next one in the
// middle: another mod can place models by bare id with no name at all (an IPL
// line like `4847, , 0, x, y, z`), and a hole in the middle is exactly where it
// expects a model of its own. Moving onto one makes that mod place this model.
int32 Allocate(int32 declared) {
  if (s_nextHigh <= 0)
    s_nextHigh = gModelInfoSize - 1;
  for (int32 slot = s_nextHigh; slot >= NUM_DEFAULT_MODELS; slot--) {
    if (!IsTaken(slot)) {
      s_nextHigh = slot - 1;
      return slot;
    }
  }
  // no room at the top, look next to where it wanted to be
  for (int32 slot = declared + 1; slot < gModelInfoSize; slot++)
    if (!IsTaken(slot))
      return slot;
  return -1;
}

} // namespace

int32 CModelRegistry::Reserve(const char *name, int32 declared, int32 type) {
  if (name == nil || name[0] == '\0')
    return declared;

  std::string key = Normalise(name);
  std::unordered_map<std::string, int32>::iterator it = s_byName.find(key);
  if (it != s_byName.end()) {
    // The model already exists.
    Entry &e = s_bySlot[it->second];
    if (declared == it->second) {
      // Defined again at its own id: a replacement mod, or the same IDE
      // read twice. The newer definition wins.
      e.source = s_source;
      if (e.owner != "base" || s_owner == "base")
        e.owner = s_owner;
      return it->second;
    }
    // The same name at another number. A map does this to get a model of
    // its own out of one the game already has (a lamppost model with a sign
    // texture on it). It becomes a model of its own; replacing the existing
    // one would change every placement of it in the world.
    std::map<int32, Entry>::iterator alias = s_bySlot.find(declared);
    if (alias != s_bySlot.end())
      return Normalise(alias->second.name.c_str()) == key ? declared : -1;
    if (declared >= 0 && !IsTaken(declared)) {
      Entry &created = s_bySlot[declared];
      created.name = name;
      created.source = s_source;
      created.owner = s_owner;
      created.type = type;
      created.reported = true;
      s_byName[key] = it->second; // by name it is still the first one
      s_byDeclared[s_owner + "#" + std::to_string(declared)] = declared;
      return declared;
    }
    if (!e.reported) {
      e.reported = true;
      debug("models: %s already exists as id %d, and id %d belongs to another "
            "model; keeping the first\n",
            name, it->second, declared);
    }
    return -1;
  }

  int32 slot = declared;
  if (IsTaken(slot) && s_owner == "base" && declared > 0) {
    // A base game model always keeps its own number: the engine compares
    // against those numbers in a thousand places. A mod that has taken the
    // slot is moved out of the way instead.
    std::map<int32, Entry>::iterator squatter = s_bySlot.find(declared);
    if (squatter != s_bySlot.end() && squatter->second.owner != "base") {
      std::string squatterName = squatter->second.name;
      std::string squatterSource = squatter->second.source;
      std::string squatterOwner = squatter->second.owner;
      int32 type2 = squatter->second.type;
      int32 moved = Allocate(declared);
      if (moved >= 0) {
        CModelInfo::MoveModelInfo(declared, moved);
        s_bySlot.erase(squatter);
        Entry &e2 = s_bySlot[moved];
        e2.name = squatterName;
        e2.source = squatterSource;
        e2.owner = squatterOwner;
        e2.type = type2;
        e2.reported = true;
        s_byName[Normalise(squatterName.c_str())] = moved;
        debug("models: %s is a mod model on vanilla id %d; moving it to %d for "
              "%s\n",
              squatterName.c_str(), declared, moved, name);
      } else
        debug("models: no room to move %s off vanilla id %d\n",
              squatterName.c_str(), declared);
    }
  }
  if (IsTaken(slot)) {
    int32 wanted = slot;
    slot = Allocate(declared);
    if (slot < 0) {
      debug("models: no room for %s, which wanted id %d\n", name, wanted);
      return -1;
    }
    s_moved++;
    debug("models: %s declares id %d, which is used by %s; giving it %d\n",
          name, wanted, SlotOwnerName(wanted), slot);
  }

  if (s_nextHigh >= slot)
    s_nextHigh = slot - 1;

  Entry &e = s_bySlot[slot];
  e.name = name;
  e.source = s_source;
  e.owner = s_owner;
  e.type = type;
  e.reported = false;
  s_byName[key] = slot;
  s_byDeclared[s_owner + "#" + std::to_string(declared)] = slot;
  if (s_owner == "base" &&
      s_baseDeclared.find(declared) == s_baseDeclared.end())
    s_baseDeclared[declared] = name;
  return slot;
}

int32 CModelRegistry::ForScript(int32 id) {
  if (id < 0)
    return id;
  std::map<int32, std::string>::const_iterator it = s_baseDeclared.find(id);
  if (it == s_baseDeclared.end())
    return id;
  int32 slot = Find(it->second.c_str());
  return slot < 0 ? id : slot;
}

int32 CModelRegistry::SlotFor(int32 declared) {
  if (declared < 0)
    return -1;
  std::map<std::string, int32>::const_iterator it =
      s_byDeclared.find(s_owner + "#" + std::to_string(declared));
  return it == s_byDeclared.end() ? -1 : it->second;
}

int32 CModelRegistry::BaseSlotFor(int32 declared) {
  if (declared < 0)
    return -1;
  std::map<int32, std::string>::const_iterator it =
      s_baseDeclared.find(declared);
  if (it == s_baseDeclared.end())
    return -1;
  // by name, so a base model the data had to move is still found by the number
  // the file was written with
  return Find(it->second.c_str());
}

void CModelRegistry::SetSource(const char *path) {
  s_source = path ? path : "";
  s_owner = OwnerOf(path);
}

const char *CModelRegistry::Owner(void) { return s_owner.c_str(); }

const char *CModelRegistry::OwnerOfSlot(int32 slot) {
  std::map<int32, Entry>::const_iterator it = s_bySlot.find(slot);
  return it == s_bySlot.end() ? "base" : it->second.owner.c_str();
}

int32 CModelRegistry::Foreign(void) { return s_foreign; }

int32 CModelRegistry::Find(const char *name) {
  if (name == nil || name[0] == '\0')
    return -1;
  std::unordered_map<std::string, int32>::const_iterator it =
      s_byName.find(Normalise(name));
  return it == s_byName.end() ? -1 : it->second;
}

const char *CModelRegistry::NameOf(int32 slot) {
  std::map<int32, Entry>::const_iterator it = s_bySlot.find(slot);
  return it == s_bySlot.end() ? nil : it->second.name.c_str();
}

const char *CModelRegistry::SourceOf(int32 slot) {
  std::map<int32, Entry>::const_iterator it = s_bySlot.find(slot);
  return it == s_bySlot.end() ? nil : it->second.source.c_str();
}

int32 CModelRegistry::Count(void) { return (int32)s_bySlot.size(); }

int32 CModelRegistry::Moved(void) { return s_moved; }

void CModelRegistry::ResolveVanilla(void) {
  int32 set = 0, missing = 0;
  for (int32 i = 0; i < gNumVanillaModelNames; i++) {
    int32 slot = Find(gVanillaModelNames[i].name);
    if (slot < 0) {
      missing++;
      continue;
    }
    *gVanillaModelNames[i].var = (int16)slot;
    set++;
  }
  debug("models: %d vanilla ids taken from the data, %d have no definition "
        "here\n",
        set, missing);
}

int32 CModelRegistry::VerifyVanilla(void) {
  int32 bad = 0, shown = 0;
  for (int32 i = 0; i < gNumVanillaModelNames; i++) {
    const VanillaModelName &v = gVanillaModelNames[i];
    int32 slot = *v.var;
    if (slot < 0 || slot >= gModelInfoSize)
      continue;
    CBaseModelInfo *mi = CModelInfo::GetModelInfo(slot);
    if (mi == nil || CGeneral::faststricmp(mi->GetModelName(), v.name) == 0)
      continue;
    bad++;
    if (shown++ < 10)
      debug("models: %s points at id %d, which holds %s\n", v.name, slot,
            mi->GetModelName());
  }
  debug("models: %d of %d vanilla ids do not match their model\n", bad,
        gNumVanillaModelNames);
  return bad;
}

void CModelRegistry::Dump(void) {
  std::map<std::string, int32> byOwner;
  for (std::map<int32, Entry>::const_iterator it = s_bySlot.begin();
       it != s_bySlot.end(); ++it)
    byOwner[it->second.owner]++;
  debug("models: %d definitions, %d of them moved off their declared id, %d "
        "instances on another mod's model\n",
        Count(), s_moved, s_foreign);
  for (std::map<std::string, int32>::const_iterator it = byOwner.begin();
       it != byOwner.end(); ++it)
    debug("models:   %-24s %d\n", it->first.c_str(), it->second);
  for (std::map<int32, Entry>::const_iterator it = s_bySlot.begin();
       it != s_bySlot.end(); ++it)
    debug("models:   %5d  %-24s %s\n", it->first, it->second.name.c_str(),
          it->second.source.c_str());
}

void CModelRegistry::Reset(void) {
  s_byName.clear();
  s_bySlot.clear();
  s_byDeclared.clear();
  s_baseDeclared.clear();
  s_source.clear();
  s_nextHigh = gModelInfoSize - 1;
  s_moved = 0;
  s_foreign = 0;
}
