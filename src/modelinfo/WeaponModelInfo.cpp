#include "common.h"

#include "ModelInfo.h"
#include "AnimManager.h"
#include "VisibilityPlugins.h"

void
CWeaponModelInfo::SetAnimFile(const char *file)
{
	if(strcasecmp(file, "null") == 0){
		// no anim file for this definition, and no name from an earlier one
		m_animFileIndex = -1;
		return;
	}

	m_animFileName = new char[strlen(file)+1];
	strcpy(m_animFileName, file);
}

void
CWeaponModelInfo::ConvertAnimFileIndex(void)
{
	// see CClumpModelInfo::ConvertAnimFileIndex
	if(m_animFileIndex == -1 || (uintptr)m_animFileName <= 0x10000)
		return;

	if(!CAnimManager::IsReadableString(m_animFileName)){
		m_animFileIndex = -1;
		return;
	}
	int32 index = CAnimManager::GetAnimationBlockIndex(m_animFileName);
	if(index == -1)
		return;		// keep the name, the block table may fill up later
	delete[] m_animFileName;
	m_animFileName = nil;
	m_animFileIndex = index;
}

int
CWeaponModelInfo::GetAnimFileIndex(void)
{
	// see CClumpModelInfo::GetAnimFileIndex
	if(m_animFileIndex == -1 || (uintptr)m_animFileName <= 0x10000)
		return m_animFileIndex;
	ConvertAnimFileIndex();
	if((uintptr)m_animFileName > 0x10000)
		return -1;	// still a name: the block table does not have it yet
	return m_animFileIndex;
}

void
CWeaponModelInfo::Init(void)
{
	CSimpleModelInfo::Init();
	SetWeaponInfo(0);
}

void
CWeaponModelInfo::SetWeaponInfo(int32 weaponId)
{
	m_atomics[2] = (RpAtomic*)weaponId;
}

eWeaponType
CWeaponModelInfo::GetWeaponInfo(void)
{
	return (eWeaponType)(uintptr)m_atomics[2];
}

void
CWeaponModelInfo::SetAtomic(int n, RpAtomic *atomic)
{
	CSimpleModelInfo::SetAtomic(n, atomic);
	CVisibilityPlugins::SetAtomicRenderCallback(atomic, CVisibilityPlugins::RenderWeaponCB);
}

