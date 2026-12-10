// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FunctionReferenceTestTypes.h"

#include "UObject/AssetRegistryTagsContext.h"
#include "UObject/Package.h"

// Kept unguarded (unlike the rest of the test code) because the reflected class always needs its vtable.
void UUAFTestCreateObjectOnTagQueryAsset::GetAssetRegistryTags(FAssetRegistryTagsContext Context) const
{
	Super::GetAssetRegistryTags(Context);

	NewObject<UUAFTestFunctionReferenceHolder>(GetTransientPackage());
	++NumObjectsCreated;
}
