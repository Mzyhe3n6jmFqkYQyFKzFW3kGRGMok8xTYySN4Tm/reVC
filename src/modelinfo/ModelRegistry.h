#ifndef __GTA_MODELREGISTRY_H__
#define __GTA_MODELREGISTRY_H__

// Model identity is the name, not the number in front of it.
//
// An IDE line is `id, name, txd, ...`. The id is only what the author hoped the
// model would be called: it is a slot number, and every map that ships its own
// models picks numbers from the same free range. Two mods that pick the same
// number overwrite each other, which is why one map shows the other map's
// models.
//
// The registry keeps one slot per name. A definition gets the slot it declares
// when nobody else has it, and a free one when somebody does. Names keep their
// slot for the whole session, so a reload (or turning a mod off and on) puts
// the same model back in the same place and the entities that already exist do
// not have to be touched.
// One vanilla model: the variable the code compares against, and the name the
// data uses for it.
struct VanillaModelName {
  int16 *var;
  const char *name;
};
extern const VanillaModelName gVanillaModelNames[];
extern const int32 gNumVanillaModelNames;

class CModelRegistry {
public:
  // The slot this definition has to be created in, or -1 when there is no
  // room. `type` is a ModelInfoType; it is only kept for the dump.
  static int32 Reserve(const char *name, int32 declared, int32 type);
  // Which file the next definitions come from, for the dump.
  static void SetSource(const char *path);
  static int32 Find(const char *name);
  // The slot the model that this mod declared as `declared` lives in, or -1.
  // Data that names a model by its declared number instead of by name (2dfx
  // lines, and IPL lines with no name at all) is resolved through this, so a
  // model that had to move is still found by the number its own author used.
  static int32 SlotFor(int32 declared);
  // The slot of the model the base game calls `declared`, or -1 when the base
  // IDEs have no such number. A map file that writes an instance with no name
  // has nothing but the number it was written with: this is where a mod's file
  // finds a base model it places by number, the same way the vanilla files do.
  static int32 BaseSlotFor(int32 declared);
  // The name the base game's data gives the model with this number, or nil.
  // It is what a converted script's model id means, and the compatibility
  // layer (scripts/core/cmd.lua) turns the id into this name before it reaches
  // the engine: the engine's own entry points take names, never numbers.
  static const char *BaseName(int32 declared);
  static const char *NameOf(int32 slot);
  // Which mod (or "base") a definition came from.
  static const char *OwnerOfSlot(int32 slot);
  static const char *Owner(void);
  // Instances that end up on a model from another mod than their own file.
  static int32 Foreign(void);
  static const char *SourceOf(int32 slot);
  static int32 Count(void);
  // How many definitions had to be moved away from their declared id.
  static int32 Moved(void);
  // Checks that every vanilla id still holds the model the code thinks it
  // does. A map that renumbers a vanilla model would make every `MI_*` label
  // in the engine point at another model, so this has to be visible.
  static int32 VerifyVanilla(void);
  // Sets each vanilla id to the slot the data gave that model. Called once the
  // definitions are in, so the engine compares against the number the model
  // really has instead of the one its code was written with.
  static void ResolveVanilla(void);
  static void Dump(void);
  static void Reset(void);
};

#endif
