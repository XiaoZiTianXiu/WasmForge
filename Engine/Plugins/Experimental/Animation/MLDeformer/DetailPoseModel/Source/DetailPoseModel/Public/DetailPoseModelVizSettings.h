// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "NeuralMorphModelVizSettings.h"
#include "DetailPoseModelVizSettings.generated.h"

/**
 * The visualization settings specific to the Detail Pose Model.
 */
UCLASS()
class DETAILPOSEMODEL_API UDetailPoseModelVizSettings
	: public UNeuralMorphModelVizSettings
{
	GENERATED_BODY()

public:
#if WITH_EDITORONLY_DATA
	float GetDetailPoseWeight() const						{ return DetailPoseWeight; }
	void SetDetailPoseWeight(float Factor)					{ DetailPoseWeight = FMath::Clamp(Factor, 0.0f, 1.0f); }

	bool GetDrawDetailPose() const							{ return bDrawDetailPose; }
	void SetDrawDetailPose(bool bDraw)						{ bDrawDetailPose = bDraw; }

	// These getters are defined in the cpp file on purpose, as inline definitions can cause unresolved symbols in monolithic builds.
	static FName GetDetailPoseWeightPropertyName();
	static FName GetDrawDetailPosePropertyName();

private:
	/** 
	 * The weight that specifies how much of the detail poses should be added.
	 * When this value is set to 0 it means the detail poses are not visually active.
	 * When set to 1, they are fully active.
	 */
	UPROPERTY(EditAnywhere, Category = "Live Settings|Detail Poses", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float DetailPoseWeight = 1.0f;

	/** Do we want to draw the closest matching detail pose? */
	UPROPERTY(EditAnywhere, Category = "Live Settings|Detail Poses")
	bool bDrawDetailPose = true;
#endif	// WITH_EDITORONLY_DATA
};
