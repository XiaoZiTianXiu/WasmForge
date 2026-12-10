// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "UObject/Object.h"
#include "Filters/CurveEditorSmartReduceFilter.h"
#include "ControlRigReduceKeysType.h"
#include "BakeToControlRigSettings.generated.h"

UCLASS(BlueprintType, config = EditorSettings)
class  UBakeToControlRigSettings : public UObject
{
public:
	UBakeToControlRigSettings(const FObjectInitializer& Initializer);

	GENERATED_BODY()

	/** How keys should be processed after baking onto the control rig. */
	UPROPERTY(EditAnywhere, Category = "Reduce Keys")
	EControlRigReduceKeysType ReduceType = EControlRigReduceKeysType::None;

	/** Reduce Keys */
	UE_DEPRECATED(5.8, "Use ReduceType instead.")
	UPROPERTY()
	bool bReduceKeys = false;

	/** Reduce Keys Tolerance*/
	UE_DEPRECATED(5.5, "Use the SmartReduce parameter instead.")
	UPROPERTY()
	float Tolerance = 0.001f;

	UPROPERTY(EditAnywhere, Category = "Reduce Keys", meta = (EditCondition = "ReduceType == EControlRigReduceKeysType::SmartReduce"))
	FSmartReduceParams SmartReduce;

	/** Interval, in display-rate frames, between baked keys when Reduce Type is Baking. */
	UPROPERTY(EditAnywhere, Category = "Reduce Keys", meta = (EditCondition = "ReduceType == EControlRigReduceKeysType::Bake", ClampMin = "1", UIMin = "1"))
	FFrameNumber BakeInterval = FFrameNumber(2);

	/** Reset controls to initial value on every frame */
	UE_DEPRECATED(5.8, "When baking onto a new control rig always reset controls")
	UPROPERTY()
	bool bResetControls = true;

	//~ Begin UObject interface
	virtual void PostLoad() override;
	//~ End UObject interface

	/** Resets the default properties. */
	void Reset();
};


