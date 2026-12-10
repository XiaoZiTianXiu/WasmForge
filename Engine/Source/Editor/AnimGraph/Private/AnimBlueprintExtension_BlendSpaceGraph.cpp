// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimBlueprintExtension_BlendSpaceGraph.h"
#include "Animation/BlendSpace.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimBlueprintExtension_BlendSpaceGraph)

void UAnimBlueprintExtension_BlendSpaceGraph::HandleStartCompilingClass(const UClass* InClass, IAnimBlueprintCompilationBracketContext& InCompilationContext, IAnimBlueprintGeneratedClassCompiledData& OutCompiledData)
{
	Subsystem.BlendSpaces.Empty();
	Class = const_cast<UClass*>(InClass);
}

UBlendSpace* UAnimBlueprintExtension_BlendSpaceGraph::AddBlendSpace(UBlendSpace* InSourceBlendSpace)
{
	UBlendSpace* CopiedBlendSpace = DuplicateObject(InSourceBlendSpace, Class);
	CopiedBlendSpace->ClearFlags(RF_Transient);

	// RF_Public is required because this blendspace may need to be referenced in child classes
	CopiedBlendSpace->SetFlags(RF_Public);
	
	Subsystem.BlendSpaces.Add(CopiedBlendSpace);
	return CopiedBlendSpace;
}
