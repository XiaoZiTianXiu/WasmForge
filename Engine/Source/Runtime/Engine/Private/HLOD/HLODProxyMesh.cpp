// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HLOD/HLODProxyMesh.h"
#include "Engine/LODActor.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(HLODProxyMesh)

FHLODProxyMesh::FHLODProxyMesh()
	: StaticMesh(nullptr)
{
}

#if WITH_EDITOR
FHLODProxyMesh::FHLODProxyMesh(ALODActor* InLODActor, UStaticMesh* InStaticMesh, const FName& InKey)
	: LODActorRef(InLODActor)
	, StaticMesh(InStaticMesh)
	, Key(InKey)
{
}

FHLODProxyMesh::FHLODProxyMesh(UStaticMesh* InStaticMesh, const FName& InKey)
	: StaticMesh(InStaticMesh)
	, Key(InKey)
{
}

bool FHLODProxyMesh::operator==(const FHLODProxyMesh& InHLODProxyMesh) const
{
	return LODActorRef == InHLODProxyMesh.LODActorRef &&
		   StaticMesh == InHLODProxyMesh.StaticMesh &&
		   Key == InHLODProxyMesh.Key;
}
#endif

const UStaticMesh* FHLODProxyMesh::GetStaticMesh() const
{
	return StaticMesh;
}

const TSoftObjectPtr<ALODActor>& FHLODProxyMesh::GetLODActor() const
{
	return LODActorRef;
}

const FName& FHLODProxyMesh::GetKey() const
{
	return Key;
}

bool FHLODProxyMesh::TryMigrateLazyLODActorToSoftPath()
{
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	// Migrate the deprecated TLazyObjectPtr GUID to the new TSoftObjectPtr using the live object or resolver mapping
	// Keep the reference if we can't migrate
	if (LODActorRef.IsNull() && LODActor_DEPRECATED.GetUniqueID().IsValid())
	{
		const FSoftObjectPath MigratedPath = LODActor_DEPRECATED.ToSoftObjectPath();
		if (MigratedPath.IsValid())
		{
			LODActorRef = MigratedPath;
			LODActor_DEPRECATED.Reset();
			return true;
		}
		return false;
	}
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	// Nothing to migrate, return true
	return true;
}

