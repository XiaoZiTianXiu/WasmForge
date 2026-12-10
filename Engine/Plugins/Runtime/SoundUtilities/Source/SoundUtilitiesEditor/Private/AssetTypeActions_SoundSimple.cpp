// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetTypeActions_SoundSimple.h"
#include "SoundSimple.h"

UClass* FAssetTypeActions_SoundSimple::GetSupportedClass() const
{
	return USoundSimple::StaticClass();
}

