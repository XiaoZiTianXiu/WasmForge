// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimGraphNode_IdentityPose.h"
#include "AnimBlueprintDslNodeClassTestFixtures.generated.h"

/**
 * Test-only anim graph node whose class name does not start with AnimGraphNode_, as the Fortnite and community nodes.
 * The overrides stand in for virtuals the identity pose node does not export.
 */
UCLASS(Hidden, NotBlueprintable)
class UDslTestPlainAnimNode : public UAnimGraphNode_IdentityPose
{
	GENERATED_BODY()

public:
	virtual FText GetTooltipText() const override { return FText::GetEmpty(); }
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override { return FText::GetEmpty(); }
	virtual FLinearColor GetNodeTitleColor() const override { return FLinearColor::White; }
	virtual FString GetNodeCategory() const override { return FString(); }
};

/** Test-only node with the AnimGraphNode_ prefix, whose short name another test class shares. */
UCLASS(Hidden, NotBlueprintable)
class UAnimGraphNode_DslTestShadow : public UDslTestPlainAnimNode
{
	GENERATED_BODY()
};

/** Test-only node named like the prefixed one without the prefix. */
UCLASS(Hidden, NotBlueprintable)
class UDslTestShadow : public UDslTestPlainAnimNode
{
	GENERATED_BODY()
};
