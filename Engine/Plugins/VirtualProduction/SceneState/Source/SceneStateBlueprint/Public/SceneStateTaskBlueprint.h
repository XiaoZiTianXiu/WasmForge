// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/Blueprint.h"
#include "SceneStateTaskBlueprint.generated.h"

UCLASS(MinimalAPI, DisplayName="Motion Design Scene State Task Blueprint")
class USceneStateTaskBlueprint : public UBlueprint
{
	GENERATED_BODY()

	//~ Begin UBlueprint
	virtual UClass* GetBlueprintClass() const override;
	virtual void GetReparentingRules(TSet<const UClass*>& OutAllowedChildrenOfClasses, TSet<const UClass*>& OutDisallowedChildrenOfClasses) const override;
	virtual bool SupportedByDefaultBlueprintFactory() const override;
	//~ End UBlueprint
};
