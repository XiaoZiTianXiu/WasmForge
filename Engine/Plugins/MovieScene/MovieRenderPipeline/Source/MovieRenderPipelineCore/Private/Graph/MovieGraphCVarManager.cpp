// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/MovieGraphCVarManager.h"

#include "Engine/World.h"
#include "Graph/MovieGraphConfig.h"
#include "Graph/Nodes/MovieGraphApplyCVarPresetNode.h"
#include "Graph/Nodes/MovieGraphSetCVarValueNode.h"
#include "Graph/Nodes/MovieGraphSetStartEndConsoleCommandsNode.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/DefaultValueHelper.h"
#include "MoviePipelineConsoleVariableUtils.h"
#include "MoviePipelineQueue.h"
#include "MovieRenderPipelineCoreModule.h"
#include "Sections/MovieSceneConsoleVariableTrackInterface.h"

namespace UE::MovieGraph::Private
{
namespace
{
const TCHAR* GetConsoleVariableTypeName(const EMoviePipelineConsoleVariableType InType)
{
	switch (InType)
	{
	case EMoviePipelineConsoleVariableType::Float: return TEXT("Float");
	case EMoviePipelineConsoleVariableType::Int: return TEXT("Int");
	case EMoviePipelineConsoleVariableType::Bool: return TEXT("Bool");
	case EMoviePipelineConsoleVariableType::String: return TEXT("String");
	default: return TEXT("Unknown");
	}
}
}

void FMovieGraphCVarManager::AddCVar(const FString& InName, const float Value)
{
	AddCVar(FMoviePipelineConsoleVariableEntry(InName, Value));
}

void FMovieGraphCVarManager::AddCVar(const FMoviePipelineConsoleVariableEntry& InEntry)
{
	const FString& InName = InEntry.Name;
	FMovieGraphCVarOverride* CVarOverride = CVars.FindByPredicate([&InName](const FMovieGraphCVarOverride& Override)
	{
		return Override.Name == InName;
	});

	if (CVarOverride)
	{
		*CVarOverride = FMovieGraphCVarOverride(InEntry);
	}
	else
	{
		CVars.Add(FMovieGraphCVarOverride(InEntry));
	}
}

void FMovieGraphCVarManager::AddPreset(const TScriptInterface<IMovieSceneConsoleVariableTrackInterface>& InPreset)
{
	if (!InPreset)
	{
		UE_LOGF(LogMovieRenderPipeline, Warning, "Invalid CVar preset specified. Ignoring.");
		return;
	}

	constexpr bool bOnlyIncludeChecked = true;
	TArray<TTuple<FString, FString>> PresetCVars;
	InPreset->GetConsoleVariablesForTrack(bOnlyIncludeChecked, PresetCVars);

	for (const TTuple<FString, FString>& CVarPair : PresetCVars)
	{
		float CVarFloatValue = 0.0f;
		bool bCvarBoolValue = false;
		if (FDefaultValueHelper::ParseFloat(CVarPair.Value, CVarFloatValue))
		{
			AddCVar(CVarPair.Key, CVarFloatValue);
		}
		else if (FDefaultValueHelper::ParseBool(CVarPair.Value, bCvarBoolValue))
		{
			AddCVar(CVarPair.Key, bCvarBoolValue ? 1.0f : 0.0f);
		}
		else
		{
			UE_LOGF(LogMovieRenderPipeline, Warning, "Failed to apply CVar \"%ls\" (from preset \"%ls\") because value could not be parsed into a float. Ignoring.",
				*CVarPair.Key, *InPreset.GetObject()->GetName());
		}
	}
}

void FMovieGraphCVarManager::AddStartConsoleCommands(const TArray<FString>& InStartConsoleCommands)
{
	StartConsoleCommands = InStartConsoleCommands;
}

void FMovieGraphCVarManager::AddEndConsoleCommands(const TArray<FString>& InEndConsoleCommands)
{
	EndConsoleCommands = InEndConsoleCommands;
}

void FMovieGraphCVarManager::AddEvaluatedGraph(const UMovieGraphEvaluatedConfig* InEvaluatedGraph)
{
	const FMovieGraphEvaluatedBranchConfig* GlobalsBranchConfig = InEvaluatedGraph->BranchConfigMapping.Find(UMovieGraphNode::GlobalsPinName);
	if (!GlobalsBranchConfig)
	{
		return;
	}

	// Nodes which set cvars can only be created in the Globals branch, so we only need to look for nodes in that branch
	const TArray<TObjectPtr<UMovieGraphNode>> GlobalsNodes = GlobalsBranchConfig->GetNodes();

	// Iterate the evaluated graph in reverse. Nodes which come first in the array appear furthest downstream in the
	// graph, so they should be applied last.
	for (int32 NodeIndex = GlobalsNodes.Num() - 1; NodeIndex >= 0; --NodeIndex)
	{
		const TObjectPtr<UMovieGraphNode>& Node = GlobalsNodes[NodeIndex];

		if (const UMovieGraphSetCVarValueNode* CVarValueNode = Cast<UMovieGraphSetCVarValueNode>(Node))
		{
			for (const FMoviePipelineConsoleVariableEntry& CVarValue : CVarValueNode->GetResolvedConsoleVariables())
			{
				AddCVar(CVarValue);
			}
		}
		else if (const UMovieGraphApplyCVarPresetNode* ApplyPresetNode = Cast<UMovieGraphApplyCVarPresetNode>(Node))
		{
			AddPreset(ApplyPresetNode->ConsoleVariablePreset);

			// Preset nodes can optionally have overrides on top of the preset via promoted pins (and variables connected to them)
			for (const TPair<FString, float>& CvarOverride : ApplyPresetNode->GetConsoleVariableOverrides())
			{
				AddCVar(CvarOverride.Key, CvarOverride.Value);
			}
		}
		else if (const UMovieGraphSetStartEndConsoleCommandsNode* ConsoleCommandsNode = Cast<UMovieGraphSetStartEndConsoleCommandsNode>(Node))
		{
			AddStartConsoleCommands(ConsoleCommandsNode->ConsoleCommands->AddStartCommands);
			AddEndConsoleCommands(ConsoleCommandsNode->ConsoleCommands->AddEndCommands);
		}
	}
}

void FMovieGraphCVarManager::AddShot(const TObjectPtr<UMoviePipelineExecutorShot>& InShot)
{
// UMoviePipelineExecutorShot and UMoviePipelineExecutorJob don't share a common base class, hence the need for a define vs. a lambda.
#define ADD_CVARS(Owner) \
	for (const FMoviePipelineConsoleVariableEntry& CVarEntry : Owner->ConsoleVariableOverrides) \
	{ \
		if (CVarEntry.bIsEnabled && !CVarEntry.Name.TrimStartAndEnd().IsEmpty()) \
		{ \
			AddCVar(CVarEntry); \
		} \
	}
	
	if (InShot)
	{
		// Add cvars specified on the parent job first. The shot's cvars will have a chance to override these if needed.
		if (const UMoviePipelineExecutorJob* ParentJob = InShot->GetTypedOuter<UMoviePipelineExecutorJob>())
		{
			ADD_CVARS(ParentJob)
		}

		// Then add the shot's cvar overrides.
		ADD_CVARS(InShot)
	}
#undef ADD_CVARS
}

void FMovieGraphCVarManager::ApplyAllCVars()
{
	PreviousConsoleVariableValues.Reset();
	PreviousConsoleVariableValues.SetNum(CVars.Num());

	for (int32 CVarIndex = 0; CVarIndex < CVars.Num(); ++CVarIndex)
	{
		const FMovieGraphCVarOverride& CVarEntry = CVars[CVarIndex];
		const FString TrimmedCvar = CVarEntry.Name.TrimStartAndEnd();
	
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(*TrimmedCvar))
		{
			PreviousConsoleVariableValues[CVarIndex] = CVar->GetString();
			const TOptional<EMoviePipelineConsoleVariableType> ActualType =
				UE::MovieRenderPipeline::GetConsoleVariableType(CVar, TrimmedCvar);
			if (CVarEntry.ValueType != EMoviePipelineConsoleVariableType::Float && ActualType.IsSet() && ActualType.GetValue() != CVarEntry.ValueType)
			{
				UE_LOGF(LogMovieRenderPipeline, Warning,
					"Applying CVar \"%ls\" with declared type %ls, but the registered CVar type is %ls. The MRG cvar manager will convert the value.",
					*CVarEntry.Name, GetConsoleVariableTypeName(CVarEntry.ValueType), GetConsoleVariableTypeName(ActualType.GetValue()));
			}
			ApplyCVar(CVar, CVarEntry);
			UE_LOGF(LogMovieRenderPipeline, Log, "Applying CVar \"%ls\", PreviousValue: %ls NewValue: %ls",
				*CVarEntry.Name, *PreviousConsoleVariableValues[CVarIndex], *CVarEntry.GetValueAsString());
		}
		else
		{
			UE_LOGF(LogMovieRenderPipeline, Warning, "Failed to apply CVar \"%ls\" due to no cvar by that name. Ignoring.", *CVarEntry.Name);
		}
	}
}

void FMovieGraphCVarManager::RevertAllCVars()
{
	for (int32 CVarIndex = 0; CVarIndex < CVars.Num(); ++CVarIndex)
	{
		const FMovieGraphCVarOverride& CVarEntry = CVars[CVarIndex];
		const FString TrimmedCvar = CVarEntry.Name.TrimStartAndEnd();
	
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(*TrimmedCvar))
		{
			RestoreCVar(CVar, PreviousConsoleVariableValues[CVarIndex]);
			UE_LOGF(LogMovieRenderPipeline, Log, "Restoring CVar \"%ls\", PreviousValue: %ls NewValue: %ls",
				*CVarEntry.Name, *CVarEntry.GetValueAsString(), *PreviousConsoleVariableValues[CVarIndex]);
		}
		else
		{
			UE_LOGF(LogMovieRenderPipeline, Warning, "Failed to revert CVar \"%ls\" due to no cvar by that name. Ignoring.", *CVarEntry.Name);
		}
	}

	CVars.Reset();
	PreviousConsoleVariableValues.Reset();
}

void FMovieGraphCVarManager::RunStartConsoleCommands()
{
	for (const FString& StartCommand : StartConsoleCommands)
	{
		UE_LOGF(LogMovieRenderPipeline, Log, "Executing Console Command \"%ls\" before shot starts.", *StartCommand);
		UKismetSystemLibrary::ExecuteConsoleCommand(WorldContext, StartCommand, nullptr);
	}
}

void FMovieGraphCVarManager::RunEndConsoleCommands()
{
	for (const FString& EndCommand : EndConsoleCommands)
	{
		UE_LOGF(LogMovieRenderPipeline, Log, "Executing Console Command \"%ls\" after shot ends.", *EndCommand);
		UKismetSystemLibrary::ExecuteConsoleCommand(WorldContext, EndCommand, nullptr);
	}
}

void FMovieGraphCVarManager::SetWorld(UWorld* InWorld)
{
	WorldContext = InWorld;
}

void FMovieGraphCVarManager::ApplyCVar(IConsoleVariable* InCVar, const FMoviePipelineConsoleVariableEntry& InEntry)
{
	check(InCVar);

	switch (InEntry.ValueType)
	{
	case EMoviePipelineConsoleVariableType::Float:
		// Preserve the legacy behavior that allowed float entries to drive integer and boolean CVars.
		if (InCVar->IsVariableInt())
		{
			InCVar->SetWithCurrentPriority(static_cast<int32>(InEntry.Value), NAME_None, ECVF_SetByConsole, ECVF_SetByScalability);
		}
		else if (InCVar->IsVariableBool())
		{
			InCVar->SetWithCurrentPriority(InEntry.Value != 0.f, NAME_None, ECVF_SetByConsole, ECVF_SetByScalability);
		}
		else
		{
			InCVar->SetWithCurrentPriority(InEntry.Value, NAME_None, ECVF_SetByConsole, ECVF_SetByScalability);
		}
		break;
	case EMoviePipelineConsoleVariableType::Int:
		InCVar->SetWithCurrentPriority(InEntry.IntValue, NAME_None, ECVF_SetByConsole, ECVF_SetByScalability);
		break;
	case EMoviePipelineConsoleVariableType::Bool:
		InCVar->SetWithCurrentPriority(InEntry.bBoolValue, NAME_None, ECVF_SetByConsole, ECVF_SetByScalability);
		break;
	case EMoviePipelineConsoleVariableType::String:
		InCVar->SetWithCurrentPriority(*InEntry.StringValue, NAME_None, ECVF_SetByConsole, ECVF_SetByScalability);
		break;
	default:
		checkNoEntry();
		break;
	}
}

void FMovieGraphCVarManager::RestoreCVar(IConsoleVariable* InCVar, const FString& InValue)
{
	check(InCVar);
	InCVar->SetWithCurrentPriority(*InValue, NAME_None, ECVF_SetByConsole, ECVF_SetByScalability);
}

} // namespace UE::MovieGraph::Private
