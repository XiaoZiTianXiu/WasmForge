// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimPreviewInstance.h"
#include "Rig/IKRigProcessor.h"
#include "AnimNodes/AnimNode_IKRig.h"

#include "IKRigAnimInstance.generated.h"

class UIKRigDefinition;

UCLASS(transient, NotBlueprintType, NotBlueprintable)
class UIKRigAnimInstance : public UAnimPreviewInstance
{
	GENERATED_UCLASS_BODY()

public:

	void SetIKRigAsset(UIKRigDefinition* IKRigAsset);

	void SetProcessorNeedsInitialized();

	FIKRigProcessor* GetCurrentlyRunningProcessor();

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;

	UPROPERTY(Transient)
	FAnimNode_IKRig IKRigNode;
};
