// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimBlueprintExtension_CallFunction.h"
#include "AnimGraphNode_Base.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimBlueprintExtension_CallFunction)

void UAnimBlueprintExtension_CallFunction::HandleStartCompilingClass(const UClass* InClass, IAnimBlueprintCompilationBracketContext& InCompilationContext, IAnimBlueprintGeneratedClassCompiledData& OutCompiledData)
{
	Counter = 0;
	CustomEventNames.Empty();
}

FName UAnimBlueprintExtension_CallFunction::AddCustomEventName(UAnimGraphNode_Base* InNode)
{
	static FName BaseName(TEXT("AnimNode_CallFunction_EventStub"));
	FName Name(BaseName, Counter++);
	CustomEventNames.Add(InNode, Name);

	return Name;
}

FName UAnimBlueprintExtension_CallFunction::FindCustomEventName(UAnimGraphNode_Base* InNode) const
{
	if(const FName* ExistingName = CustomEventNames.Find(InNode))
	{
		return *ExistingName;
	}
	return NAME_None;
}
