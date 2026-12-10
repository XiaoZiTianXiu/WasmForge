// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Engine/AssetUserData.h"
#include "Interfaces/Interface_AssetUserData.h"
#include "UObject/Interface.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetUserData)


UAssetUserData::UAssetUserData(const FObjectInitializer& ObjectInitializer)
	: UObject(ObjectInitializer)
{

}

//////////////////////////////////////////////////////////////////////////

UInterface_AssetUserData::UInterface_AssetUserData(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

