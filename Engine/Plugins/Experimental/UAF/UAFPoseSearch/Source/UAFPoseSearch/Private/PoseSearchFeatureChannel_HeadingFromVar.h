// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PoseSearch/PoseSearchFeatureChannel_Heading.h"
#include "Variables/AnimNextVariableReference.h"

#include "PoseSearchFeatureChannel_HeadingFromVar.generated.h"

UCLASS(Experimental, EditInlineNew, Blueprintable, meta = (DisplayName = "Heading Channel (Variable)"), CollapseCategories)
class UPoseSearchFeatureChannel_HeadingFromVar : public UPoseSearchFeatureChannel_Heading
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Variable")
	FAnimNextVariableReference Variable;

	UPROPERTY(EditAnywhere, Category="Variable")
	FRotator Offset = FRotator::ZeroRotator;

	virtual void BuildQuery(UE::PoseSearch::FSearchContext& SearchContext) const override;
};
