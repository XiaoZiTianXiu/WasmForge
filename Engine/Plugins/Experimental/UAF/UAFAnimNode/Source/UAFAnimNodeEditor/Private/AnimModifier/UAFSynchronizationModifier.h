// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimationModifier.h"

#include "UAFSynchronizationModifier.generated.h"

namespace UE::UAF
{
	class UUAFSynchronizationSettings;
}

// Modifier which adds UAF Synchronization Data to Anim Sequences based on settings from a UAF Synchronization Settings Asset
UCLASS(Blueprintable, meta=(DisplayName="UAF Synchronization Modifier"))
class UUAFSynchronizationModifier : public UAnimationModifier
{
	GENERATED_BODY()

public:
	virtual void OnApply_Implementation(UAnimSequence* AnimationSequence) override;
	virtual void OnRevert_Implementation(UAnimSequence* AnimationSequence) override;

	UPROPERTY(Category=Settings, EditAnywhere)
	TObjectPtr<UE::UAF::UUAFSynchronizationSettings> Settings;


protected:
	virtual int32 GetNativeClassRevision() const override;
};