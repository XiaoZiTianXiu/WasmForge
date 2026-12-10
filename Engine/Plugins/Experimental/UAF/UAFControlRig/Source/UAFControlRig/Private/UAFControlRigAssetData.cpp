// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFControlRigAssetData.h"

#include "ControlRig.h"

bool FUAFGraphFactoryAsset_ControlRig::Validate() const
{
	return ControlRigAssetReference.IsValid();
}

void FUAFGraphFactoryAsset_ControlRig::GetObjectReferences(TArray<const UObject*>& OutReferencedObjects) const
{
	OutReferencedObjects.Add(ControlRigAssetReference.Get());
}

#if WITH_EDITORONLY_DATA
void FUAFGraphFactoryAsset_ControlRig::PostSerialize(const FArchive& Ar)
{
	if (ControlRigClass_DEPRECATED)
	{
		ControlRigAssetReference.Set(ControlRigClass_DEPRECATED);
		ControlRigClass_DEPRECATED = nullptr;
	}
}
#endif
