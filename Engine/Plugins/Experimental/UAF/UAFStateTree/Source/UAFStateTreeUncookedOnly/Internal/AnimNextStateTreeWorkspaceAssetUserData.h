// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/AssetUserData.h"

#include "AnimNextAnimGraphWorkspaceAssetUserData.h"
#include "AnimNextStateTreeWorkspaceAssetUserData.generated.h"

UCLASS()
class UAnimNextStateTreeWorkspaceAssetUserData : public UAnimNextAnimGraphWorkspaceAssetUserData
{
	GENERATED_BODY()

protected:

	//~ Begin UAnimNextAnimGraphWorkspaceAssetUserData Interface
	virtual void GetRootAssetExport(FAssetRegistryTagsContext Context) const override;
	virtual void GetWorkspaceAssetExports(FAssetRegistryTagsContext Context) const override;
	//~ End UAnimNextAnimGraphWorkspaceAssetUserData Interface
};
