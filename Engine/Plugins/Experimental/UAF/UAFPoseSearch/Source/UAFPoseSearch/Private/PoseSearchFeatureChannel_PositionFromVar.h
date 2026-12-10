// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PoseSearch/PoseSearchFeatureChannel_Position.h"
#include "Variables/AnimNextVariableReference.h"
#include "PoseSearchFeatureChannel_PositionFromVar.generated.h"

UCLASS(Experimental, EditInlineNew, Blueprintable, meta = (DisplayName = "Position Channel (Variable)"), CollapseCategories)
class UPoseSearchFeatureChannel_PositionFromVar : public UPoseSearchFeatureChannel_Position
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Variable")
	FAnimNextVariableReference Variable;

	virtual void BuildQuery(UE::PoseSearch::FSearchContext& SearchContext) const override;
};
