// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "MLDeformerModelInstance.h"
#include "MLDeformerMorphModelInstance.generated.h"

#define UE_API MLDEFORMERFRAMEWORK_API

struct FExternalMorphSetWeights;
class USkeletalMeshComponent;

/** Base instance for morph models that apply neural network weights to an external morph target set.
 * The first target stores the mean deformation and its weight follows the overall model weight. */
UCLASS(MinimalAPI)
class UMLDeformerMorphModelInstance
	: public UMLDeformerModelInstance
{
	GENERATED_BODY()

public:
	// UMLDeformerModelInstance overrides.
	UE_API virtual void Init(USkeletalMeshComponent* SkelMeshComponent) override;
	UE_API virtual void PostMLDeformerComponentInit() override;
	UE_API virtual void Release() override;
	UE_API virtual void BeginDestroy() override;
	UE_API virtual void HandleZeroModelWeight() override;
	UE_API virtual bool IsValidForDataProvider() const override;
	UE_API virtual void PostTick(bool bExecuteCalled) override;
	// ~END UMLDeformerModelInstance overrides.

	UE_API int32 GetExternalMorphSetID() const;

	/**
	 * Find the external morph target weight data for this model instance.
	 * @param LOD The LOD level to get the weight data for.
	 * @return A pointer to the weight data, or a nullptr in case it cannot be found.
	 */
	UE_API FExternalMorphSetWeights* FindWeightData(int32 LOD) const;

protected:
	/** The next free morph target set ID. This is used to generate unique ID's for each morph model. */
	static UE_API TAtomic<int32> NextFreeMorphSetID;

	/** The ID of the external morph target set for this instance. This gets initialized during Init. */
	int32 ExternalMorphSetID = -1;
};

#undef UE_API
