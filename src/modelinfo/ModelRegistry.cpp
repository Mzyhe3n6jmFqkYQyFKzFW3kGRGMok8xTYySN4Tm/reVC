#include "common.h"

#include <map>
#include <string>
#include <unordered_map>

#include "ModelInfo.h"
#include "ModelIndices.h"
#include "ModelRegistry.h"

extern int32 gModelInfoSize;

namespace {

struct Entry
{
	std::string name;
	std::string source;
	int32 type;
	bool reported;	// the declared id disagreed with the slot, said so already
};

std::unordered_map<std::string, int32> s_byName;	// lower case name -> slot
std::map<std::string, int32> s_byDeclared;		// source + declared id -> slot
std::map<int32, Entry> s_bySlot;
std::string s_source;
int32 s_nextFree;
int32 s_moved;

std::string
Normalise(const char *name)
{
	std::string s(name);
	for(size_t i = 0; i < s.size(); i++)
		if(s[i] >= 'A' && s[i] <= 'Z')
			s[i] = s[i] - 'A' + 'a';
	return s;
}

bool
IsTaken(int32 slot)
{
	if(slot < 0 || slot >= gModelInfoSize)
		return true;
	return CModelInfo::GetModelInfo(slot) != nil || s_bySlot.count(slot) != 0;
}

const char *
Owner(int32 slot)
{
	std::map<int32, Entry>::const_iterator it = s_bySlot.find(slot);
	return it == s_bySlot.end() ? "a model from the base game" : it->second.name.c_str();
}

int32
Allocate(int32 declared)
{
	int32 start = declared + 1;
	if(start < NUM_DEFAULT_MODELS)
		start = NUM_DEFAULT_MODELS;
	if(s_nextFree > start)
		start = s_nextFree;
	for(int32 slot = start; slot < gModelInfoSize; slot++){
		if(!IsTaken(slot)){
			s_nextFree = slot + 1;
			return slot;
		}
	}
	return -1;
}

}	// namespace

int32
CModelRegistry::Reserve(const char *name, int32 declared, int32 type)
{
	if(name == nil || name[0] == '\0')
		return declared;

	std::string key = Normalise(name);
	std::unordered_map<std::string, int32>::iterator it = s_byName.find(key);
	if(it != s_byName.end()){
		// The same model, defined again: a replacement mod, or an IDE read for
		// the second time. It keeps its slot and the newer definition wins.
		Entry &e = s_bySlot[it->second];
		e.source = s_source;
		if(declared != it->second && !e.reported){
			e.reported = true;
			debug("models: %s lives in %d, ignoring the id %d it is given here\n",
			      name, it->second, declared);
		}
		return it->second;
	}

	int32 slot = declared;
	if(IsTaken(slot)){
		int32 wanted = slot;
		slot = Allocate(declared);
		if(slot < 0){
			debug("models: no room for %s, which wanted id %d\n", name, wanted);
			return -1;
		}
		s_moved++;
		debug("models: %s declares id %d, which is used by %s; giving it %d\n",
		      name, wanted, Owner(wanted), slot);
	}

	if(s_nextFree <= slot)
		s_nextFree = slot + 1;

	Entry &e = s_bySlot[slot];
	e.name = name;
	e.source = s_source;
	e.type = type;
	e.reported = false;
	s_byName[key] = slot;
	if(slot != declared){
		char buf[32];
		snprintf(buf, sizeof(buf), "#%d", declared);
		s_byDeclared[s_source + buf] = slot;
	}
	return slot;
}

int32
CModelRegistry::SlotFor(int32 declared)
{
	if(declared < 0)
		return declared;
	char buf[32];
	snprintf(buf, sizeof(buf), "#%d", declared);
	std::map<std::string, int32>::const_iterator it = s_byDeclared.find(s_source + buf);
	return it == s_byDeclared.end() ? declared : it->second;
}

void
CModelRegistry::SetSource(const char *path)
{
	s_source = path ? path : "";
}

int32
CModelRegistry::Find(const char *name)
{
	if(name == nil || name[0] == '\0')
		return -1;
	std::unordered_map<std::string, int32>::const_iterator it = s_byName.find(Normalise(name));
	return it == s_byName.end() ? -1 : it->second;
}

const char *
CModelRegistry::NameOf(int32 slot)
{
	std::map<int32, Entry>::const_iterator it = s_bySlot.find(slot);
	return it == s_bySlot.end() ? nil : it->second.name.c_str();
}

const char *
CModelRegistry::SourceOf(int32 slot)
{
	std::map<int32, Entry>::const_iterator it = s_bySlot.find(slot);
	return it == s_bySlot.end() ? nil : it->second.source.c_str();
}

int32
CModelRegistry::Count(void)
{
	return (int32)s_bySlot.size();
}

int32
CModelRegistry::Moved(void)
{
	return s_moved;
}

void
CModelRegistry::Dump(void)
{
	debug("models: %d definitions, %d of them moved off their declared id\n",
	      Count(), s_moved);
	for(std::map<int32, Entry>::const_iterator it = s_bySlot.begin(); it != s_bySlot.end(); ++it)
		debug("models:   %5d  %-24s %s\n",
		      it->first, it->second.name.c_str(), it->second.source.c_str());
}

void
CModelRegistry::Reset(void)
{
	s_byName.clear();
	s_bySlot.clear();
	s_byDeclared.clear();
	s_source.clear();
	s_nextFree = NUM_DEFAULT_MODELS;
	s_moved = 0;
}
