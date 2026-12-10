// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Rigs/RigModuleDefines.h"

#include "ModularRigModel.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigModuleDefines)

bool FRigModuleConnector::operator==(const FRigModuleConnector& Other) const
{
	return Name == Other.Name && GetTypeHash(Settings) == GetTypeHash(Other.Settings);
}

FModuleReferenceData::FModuleReferenceData(const FRigModuleReference* InModule)
{
	if (InModule)
	{
		ModulePath = InModule->GetModulePath();
		// The path keeps the identity of a module whose asset is not in memory
		ReferencedModuleAsset = FControlRigAssetSoftReference(InModule->GetModuleAssetPath());
	}
}

void FModuleReferenceData::PostSerialize(const FArchive& Ar)
{
	if (Ar.IsLoading())
	{
		if (ReferencedModule_DEPRECATED.IsValid())
		{
			ReferencedModuleAsset.Set(TSoftClassPtr<UControlRig>(ReferencedModule_DEPRECATED));
			ReferencedModule_DEPRECATED.Reset();
		}
	}
}
