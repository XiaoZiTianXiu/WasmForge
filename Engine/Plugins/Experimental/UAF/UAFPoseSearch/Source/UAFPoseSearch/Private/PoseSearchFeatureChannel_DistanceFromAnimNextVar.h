// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PoseSearch/PoseSearchFeatureChannel_Distance.h"
#include "Variables/AnimNextVariableReference.h"
#include "PoseSearchFeatureChannel_DistanceFromAnimNextVar.generated.h"

UCLASS(Experimental, EditInlineNew, Blueprintable, meta = (DisplayName = "Distance Channel (AnimNext Variable)"), CollapseCategories)
class UPoseSearchFeatureChannel_DistanceFromAnimNextVar : public UPoseSearchFeatureChannel_Distance
{
	GENERATED_BODY()

#if WITH_EDITORONLY_DATA
	UPROPERTY()
	FName DistanceVariableName_DEPRECATED;
#endif

	UPROPERTY(DisplayName = "Variable", EditAnywhere, Category="Variable")
	FAnimNextVariableReference DistanceVariable;

	virtual void BuildQuery(UE::PoseSearch::FSearchContext& SearchContext) const override;
	virtual void Serialize(FArchive& Ar) override;
};
