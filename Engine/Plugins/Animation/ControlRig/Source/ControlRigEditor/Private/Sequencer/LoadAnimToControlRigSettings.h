// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "UObject/Object.h"
#include "Filters/CurveEditorSmartReduceFilter.h"
#include "ControlRigReduceKeysType.h"
#include "LoadAnimToControlRigSettings.generated.h"

//settings used when loading animation sequences into a control rig section
UCLASS(BlueprintType, config = EditorSettings)
class  ULoadAnimToControlRigSettings : public UObject
{
public:
	ULoadAnimToControlRigSettings(const FObjectInitializer& Initializer);

	GENERATED_BODY()
	/** Load animation onto only selected controls */
	UPROPERTY(EditAnywhere, Category = "Controls")
	bool bOntoSelectedControls = false;

	/** How keys should be processed after loading the animation onto the control rig. */
	UPROPERTY(EditAnywhere, Category = "Reduce Keys")
	EControlRigReduceKeysType ReduceType = EControlRigReduceKeysType::None;

	/** Reduce Keys */
	UE_DEPRECATED(5.8, "Use ReduceType instead.")
	UPROPERTY()
	bool bReduceKeys = false;

	UPROPERTY(EditAnywhere, Category = "Reduce Keys", meta = (EditCondition = "ReduceType == EControlRigReduceKeysType::SmartReduce"))
	FSmartReduceParams SmartReduce;

	/** Interval, in display-rate frames, between baked keys when Reduce Type is Baking. */
	UPROPERTY(EditAnywhere, Category = "Reduce Keys", meta = (EditCondition = "ReduceType == EControlRigReduceKeysType::Bake", ClampMin = "1", UIMin = "1"))
	FFrameNumber BakeInterval = FFrameNumber(1);

	UPROPERTY(EditAnywhere, Category = "Animation Time Range")
	bool bUseCustomTimeRange = false;

	UPROPERTY(EditAnywhere, Category = "Animation Time Range", meta = (EditCondition = "bUseCustomTimeRange"))
	FFrameNumber StartFrame;

	UPROPERTY(EditAnywhere, Category = "Animation Time Range", meta = (EditCondition = "bUseCustomTimeRange"))
	FFrameNumber EndFrame;

	/** Reset controls to initial value on every frame */
	UPROPERTY(EditAnywhere, Category = "Reset Controls")
	bool bResetControls = false;

	//~ Begin UObject interface
	virtual void PostLoad() override;
	//~ End UObject interface

	/** Resets the default properties. */
	void Reset();
};


