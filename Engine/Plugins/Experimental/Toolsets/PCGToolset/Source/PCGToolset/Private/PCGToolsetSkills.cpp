// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PCGToolsetSkills.h"

#include "PCGEditorSubsystem.h"
#include "PCGModule.h"
#include "PCGToolset.h"
#include "PCGToolsetModule.h"
#include "PCGToolsetSettings.h"

#include "Editor.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGToolsetSkills)

FString UPCGGraphGenerationSkill::GeneratePrompt_Implementation(const FString& InitialInstructions) const
{
	const UPCGToolsetSettings* Settings = GetDefault<UPCGToolsetSettings>();
	UPCGEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UPCGEditorSubsystem>() : nullptr;
	const TArray<FString> Examples = Subsystem
		? Subsystem->FindGraphPaths(Settings->GetExamplesDirectories(), [](const FString&) { return true; })
		: TArray<FString>();
	const TArray<FString> InstantGraphs = Subsystem
		? Subsystem->FindGraphPaths(Settings->GetInstantGraphDirectories(), [](const FString&) { return true; })
		: TArray<FString>();

	FString CustomInstructions = InitialInstructions;
	CustomInstructions.ReplaceInline(TEXT("{Subgraphs}"), *FString::Join(UPCGToolset::ListAvailableSubgraphs(), TEXT(", ")));
	CustomInstructions.ReplaceInline(TEXT("{Examples}"), *FString::Join(Examples, TEXT(", ")));
	CustomInstructions.ReplaceInline(TEXT("{Instant Graphs}"), *FString::Join(InstantGraphs, TEXT(", ")));
	return CustomInstructions;
}

FString UPCGMarkdownSkill::GeneratePrompt_Implementation(const FString& InitialInstructions) const
{
	const FString PluginBaseDir = FPCGModule::GetPluginBaseDir();
	if (PluginBaseDir.IsEmpty())
	{
		UE_LOGF(LogPCGToolset, Error, "Cannot load PCG skill: PCG plugin was not found.");
		return TEXT("PCG skill unavailable: the PCG plugin could not be located.");
	}

	const FString SkillsDirectory = FPaths::ConvertRelativePathToFull(FPaths::Combine(PluginBaseDir, TEXT("Skills")));
	const FString SkillPath = FPaths::Combine(SkillsDirectory, SkillFile);
	FString Prompt;
	if (!FFileHelper::LoadFileToString(Prompt, *SkillPath))
	{
		UE_LOGF(LogPCGToolset, Error, "Cannot load PCG skill from '%ls'.", *SkillPath);
		return FString::Printf(TEXT("PCG skill unavailable: could not read %s. Restore the installed skill file before proceeding."), *SkillPath);
	}

	return FString::Printf(TEXT("Source file: %s\nResolve relative Markdown links against this file's directory and read linked files from disk as needed.\n\n"), *SkillPath) + Prompt;
}
