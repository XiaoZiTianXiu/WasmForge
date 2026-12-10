// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SkinWeightProfileDetailsEditLock.h"

#include "Engine/SkeletalMesh.h"

namespace UE::Persona::SkinWeightProfileDetailsEditLockDetails
{
	/** 
	 * Ref counted lock to suspend skin weight profile editing to allow exclusive edits, 
	 * e.g. for the Skin Weights Paint Tool.
	 */
	TMap<TWeakObjectPtr<const USkeletalMesh>, int32>& GetLockCounts()
	{
		static TMap<TWeakObjectPtr<const USkeletalMesh>, int32> LockCounts;
		return LockCounts;
	}
}

FSkinWeightProfileDetailsEditLock::FSkinWeightProfileDetailsEditLock(const USkeletalMesh* InMesh)
	: Mesh(InMesh)
{
	using namespace UE::Persona::SkinWeightProfileDetailsEditLockDetails;

	// The lock map is unsynchronized. All callers run on the game thread.
	check(IsInGameThread());

	if (InMesh)
	{
		++GetLockCounts().FindOrAdd(Mesh);
	}
}

FSkinWeightProfileDetailsEditLock::~FSkinWeightProfileDetailsEditLock()
{
	using namespace UE::Persona::SkinWeightProfileDetailsEditLockDetails;

	check(IsInGameThread());

	if (int32* Count = GetLockCounts().Find(Mesh))
	{
		if (--(*Count) <= 0)
		{
			GetLockCounts().Remove(Mesh);
		}
	}
}

bool FSkinWeightProfileDetailsEditLock::IsLocked(const USkeletalMesh* InMesh)
{
	using namespace UE::Persona::SkinWeightProfileDetailsEditLockDetails;

	check(IsInGameThread());

	const int32* Count = InMesh ? GetLockCounts().Find(InMesh) : nullptr;
	return Count && *Count > 0;
}
