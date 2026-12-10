// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassAIBehaviorEditorSubsystem.h"

#include "Kismet/KismetSystemLibrary.h"
#include "MassLookAtSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MassAIBehaviorEditorSubsystem)

namespace UE::MassAIBehaviorEditor::Private
{
	void RaiseScriptError(const FString& Message)
	{
		if (FFrame::GetThreadLocalTopStackFrame())
		{
			UKismetSystemLibrary::RaiseScriptError(Message);
		}
		else
		{
			FFrame::KismetExecutionMessage(*Message, ELogVerbosity::Warning);
		}
	}

	// The priorities the dropdown offers (FMassLookAtPriorityDetails builds it from the same list)
	TArray<FMassLookAtPriorityInfo> GetPriorityInfos()
	{
		TArray<FMassLookAtPriorityInfo> Infos;
		GetDefault<UMassLookAtSettings>()->GetValidPriorityInfos(Infos);
		return Infos;
	}
}

TArray<FName> UMassAIBehaviorEditorSubsystem::GetLookAtPriorityNames() const
{
	TArray<FName> Names;
	for (const FMassLookAtPriorityInfo& Info : UE::MassAIBehaviorEditor::Private::GetPriorityInfos())
	{
		Names.Add(Info.Name);
	}
	return Names;
}

FMassLookAtPriority UMassAIBehaviorEditorSubsystem::MakeLookAtPriority(const FName PriorityName) const
{
	using namespace UE::MassAIBehaviorEditor::Private;

	// Project Settings doesn't keep priority names unique, so a name must pick one priority
	TArray<FMassLookAtPriority> Matches;
	for (const FMassLookAtPriorityInfo& Info : GetPriorityInfos())
	{
		if (Info.Name == PriorityName)
		{
			Matches.Add(Info.Priority);
		}
	}
	if (Matches.Num() == 1)
	{
		return Matches[0];
	}
	if (Matches.IsEmpty())
	{
		RaiseScriptError(FString::Printf(TEXT("MakeLookAtPriority: the project defines no look-at priority '%s' (GetLookAtPriorityNames lists them)"),
			*PriorityName.ToString()));
	}
	else
	{
		RaiseScriptError(FString::Printf(TEXT("MakeLookAtPriority: %d look-at priorities are named '%s'; rename them in Project Settings > Mass LookAt so the name picks one"),
			Matches.Num(), *PriorityName.ToString()));
	}
	return FMassLookAtPriority();
}

FName UMassAIBehaviorEditorSubsystem::GetLookAtPriorityName(const FMassLookAtPriority& Priority) const
{
	if (Priority.IsValid())
	{
		for (const FMassLookAtPriorityInfo& Info : UE::MassAIBehaviorEditor::Private::GetPriorityInfos())
		{
			if (Info.Priority == Priority)
			{
				return Info.Name;
			}
		}
	}
	return NAME_None;
}
