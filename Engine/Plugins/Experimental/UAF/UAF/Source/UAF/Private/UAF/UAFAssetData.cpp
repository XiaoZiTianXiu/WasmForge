// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/UAFAssetData.h"

#if WITH_EDITOR
FString FUAFAssetData::GetName() const
{
	TArray<const UObject*> Objects;
	GetObjectReferences(Objects);
	return Objects.Num() > 0 ? GetNameSafe(Objects[0]) : FString();
}
#endif

