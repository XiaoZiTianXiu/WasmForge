// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/**
 * Blend Space 1D. Contains 1 axis blend 'space'
 *
 */

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Animation/BlendSpace.h"
#include "BlendSpace1D.generated.h"

 /**
  * Allows multiple animations to be blended between based on input parameters
  */
UCLASS(config=Engine, hidecategories=Object, MinimalAPI, BlueprintType)
class UBlendSpace1D : public UBlendSpace
{
	GENERATED_UCLASS_BODY()

public:

#if WITH_EDITORONLY_DATA
	UPROPERTY()
	bool bDisplayEditorVertically_DEPRECATED;
#endif

	/** Whether to scale the animation playback speed along the axis to match the input; the two effects are those of UBlendSpace::AxisToScaleAnimation. */
	UPROPERTY(EditAnywhere, Category = InputInterpolation)
	bool bScaleAnimation;

	//~ Begin UBlendSpace Interface
	virtual int32 GetNumAxes() const override
	{
		return 1;
	}
	//~ End UBlendSpace Interface

protected:
	//~ Begin UBlendSpace Interface
	virtual EBlendSpaceAxis GetAxisToScale() const override;
#if WITH_EDITOR
	virtual void GetSnappedSampleValues(TArray<FVector>& OutSampleValues) const override;
#endif
	//~ End UBlendSpace Interface
};
