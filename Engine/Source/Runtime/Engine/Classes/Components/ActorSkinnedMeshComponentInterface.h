// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once 

#include "Components/ComponentInterfaces.h"

class FActorSkinnedMeshComponentInterface : public ISkinnedMeshComponent
{
public:
#if WITH_EDITOR
	virtual void PostAssetCompilation() override;
	virtual void PostSkeletalHierarchyChange() override;
#endif
	virtual USkinnedAsset* GetSkinnedAsset() const override;
	virtual IPrimitiveComponent* GetPrimitiveComponentInterface() override;
};
