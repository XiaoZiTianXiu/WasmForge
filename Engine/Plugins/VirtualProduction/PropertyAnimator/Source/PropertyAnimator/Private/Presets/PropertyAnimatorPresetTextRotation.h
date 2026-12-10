// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PropertyAnimatorPresetRotation.h"
#include "PropertyAnimatorPresetTextRotation.generated.h"

class AActor;
class UPropertyAnimatorCoreBase;

/**
 * Preset for text character position properties (Roll, Pitch, Yaw) on scene component
 */
UCLASS()
class UPropertyAnimatorPresetTextRotation : public UPropertyAnimatorPresetRotation
{
	GENERATED_BODY()

public:
	UPropertyAnimatorPresetTextRotation()
	{
		PresetName = TEXT("TextCharacterRotation");
	}

protected:
	//~ Begin UPropertyAnimatorCorePresetBase
	virtual void OnPresetRegistered() override;
	virtual void GetPresetProperties(const AActor* InActor, const UPropertyAnimatorCoreBase* InAnimator, TSet<FPropertyAnimatorCoreData>& OutProperties) const override;
	//~ End UPropertyAnimatorCorePresetBase
};