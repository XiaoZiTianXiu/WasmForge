// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimGraphNode_Base.h"
#include "AnimBlueprintExtension.h"
#include "Animation/AnimSubsystem_BlendSpaceGraph.h"
#include "AnimBlueprintExtension_BlendSpaceGraph.generated.h"

UCLASS(MinimalAPI)
class UAnimBlueprintExtension_BlendSpaceGraph : public UAnimBlueprintExtension
{
	GENERATED_BODY()

	friend class UAnimGraphNode_BlendSpaceGraphBase;
	
	// UAnimBlueprintExtension interface
	virtual void HandleStartCompilingClass(const UClass* InClass, IAnimBlueprintCompilationBracketContext& InCompilationContext, IAnimBlueprintGeneratedClassCompiledData& OutCompiledData) override;

	// Add a class-internal blendspace
	// @param	InSourceBlendSpace	The blendspace to duplicate
	// @return a duplicate of the blendspace outered to the class
	UBlendSpace* AddBlendSpace(UBlendSpace* InSourceBlendSpace);

private:
	// The class that is being compiled
	UPROPERTY(Transient)
	TObjectPtr<UClass> Class;

private:
	UPROPERTY()
	FAnimSubsystem_BlendSpaceGraph Subsystem;
};