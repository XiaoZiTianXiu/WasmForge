// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/ObjectMacros.h"

#include "MetaHumanProcessingAsset.generated.h"

UCLASS(MinimalAPI, BlueprintType, Abstract)
class UMetaHumanProcessingAsset : public UObject
{
	GENERATED_BODY()

public:

	virtual bool CanProcess() const PURE_VIRTUAL(UMetaHumanProcessingAsset::CanProcess, return false;)
};
