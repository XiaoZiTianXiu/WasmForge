// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetTypeActions_DeletedObjectPlaceholder.h"

#if WITH_EDITOR

FString FAssetTypeActions_DeletedObjectPlaceholder::GetObjectDisplayName(UObject* InObject) const
{
	if (UDeletedObjectPlaceholder* Object = Cast<UDeletedObjectPlaceholder>(InObject))
	{
		return Object->GetDisplayName();
	}
	return FAssetTypeActions_Base::GetObjectDisplayName(InObject);
}

#endif