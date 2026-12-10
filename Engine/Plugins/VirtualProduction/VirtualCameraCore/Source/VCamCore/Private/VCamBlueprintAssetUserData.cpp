// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VCamBlueprintAssetUserData.h"

#include "VCamComponent.h"

#if WITH_EDITOR
void UVCamBlueprintAssetUserData::PostEditUndo()
{
	GetOuterUVCamComponent()->OnAssetUserDataPostEditUndo();
}
#endif