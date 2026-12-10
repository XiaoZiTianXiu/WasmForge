// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "TraitCore/TraitHandle.h"
#include "TraitCore/TraitSharedData.h"

#include "AnimNextAnimGraphTraitInterfacesTest.generated.h"

USTRUCT()
struct FTraitWithOneChildSharedData : public FAnimNextTraitSharedData
{
	GENERATED_BODY()

	UPROPERTY()
	FAnimNextTraitHandle Child;
};

USTRUCT()
struct FTraitWithChildrenSharedData : public FAnimNextTraitSharedData
{
	GENERATED_BODY()

	UPROPERTY()
	FAnimNextTraitHandle Children[2];
};
