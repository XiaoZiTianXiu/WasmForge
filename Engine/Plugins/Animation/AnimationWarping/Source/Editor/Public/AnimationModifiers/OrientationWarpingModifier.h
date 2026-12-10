// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimationModifier.h"
#include "OrientationWarpingModifier.generated.h"

class UAnimSequence;

//@TODO: Add comments/tooltips.
UCLASS(Experimental)
class UOrientationWarpingModifier : public UAnimationModifier
{
	GENERATED_BODY()

public:

	virtual void OnApply_Implementation(UAnimSequence* Animation) override;
	virtual void OnRevert_Implementation(UAnimSequence* Animation) override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Experimental)
	FName EnableWarpingCurveName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Experimental)
	FName EnableOffsetCurveName;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Experimental)
	float BlendInTime = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Experimental)
	float BlendOutTime = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Experimental)
	float StopSpeedThreshold = 10.0f;
};
