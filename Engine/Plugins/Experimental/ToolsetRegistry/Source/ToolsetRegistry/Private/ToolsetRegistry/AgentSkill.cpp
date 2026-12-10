// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetRegistry/AgentSkill.h"

#if WITH_EDITOR
#include "AssetToolsModule.h"
#include "EditorAssetLibrary.h"
#include "Factories/BlueprintFactory.h"
#endif
#include "Internationalization/Regex.h"
#include "Misc/NamePermissionList.h"

#include "ToolsetRegistry/ClassDiscovery.h"
#include "ToolsetRegistry/MarkdownAgentSkills.h" // UE 5.9: Markdown skills
#include "ToolsetRegistry/Module.h"
#include "ToolsetRegistry/NamePatternFilter.h"
#include "ToolsetRegistry/RaiseScriptError.h"
#include "ToolsetRegistry/ToolsetRegistrySettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AgentSkill)

FAgentSkillDetails UAgentSkill::GetDetails() const
{
	FAgentSkillDetails SkillDetails;
	SkillDetails.Instructions = GeneratePrompt(Instructions);
	return SkillDetails;
}

FPathPermissionList UAgentSkillToolset::SkillPathPermissions;

const FPathPermissionList& UAgentSkillToolset::GetSkillPathPermissionList()
{
	return SkillPathPermissions;
}

FPathPermissionList& UAgentSkillToolset::SetSkillPathPermissionList()
{
	return SkillPathPermissions;
}

TMap<FString, FString> UAgentSkillToolset::ListSkills()
{
	const UToolsetRegistrySettings* Settings = GetDefault<UToolsetRegistrySettings>();
	const TArray<FRegexPattern> BlockPatterns =
		UE::ToolsetRegistry::Internal::CompilePatterns(Settings->AgentSkillBlockedNames);
	const TArray<FRegexPattern> AllowPatterns =
		UE::ToolsetRegistry::Internal::CompilePatterns(Settings->AgentSkillAllowedNames);

	TMap<FString, FString> Summaries;
	TArray<FSoftClassPath> DerivedClasses = UE::ToolsetRegistry::GetDerivedClasses(UAgentSkill::StaticClass());

	for (const auto& DerivedClass : DerivedClasses)
	{
		if (!SkillPathPermissions.PassesStartsWithFilter(DerivedClass.ToString()))
		{
			continue;
		}
		UClass* AgentSkillClass = DerivedClass.TryLoadClass<UAgentSkill>();
		if (!AgentSkillClass)
		{
			UE_LOGF(LogToolsetRegistry, Warning,
				"Unable to load agent skill: %ls", *DerivedClass.ToString());
			continue;
		}
		const FString SkillPath = AgentSkillClass->GetPathName();
		if (!SkillPathPermissions.PassesStartsWithFilter(SkillPath)
			|| !UE::ToolsetRegistry::Internal::IsNameAllowed(SkillPath, BlockPatterns, AllowPatterns))
		{
			continue;
		}
		UAgentSkill* AgentSkill = Cast<UAgentSkill>(AgentSkillClass->GetDefaultObject());
		if (AgentSkill && !AgentSkill->Description.IsEmpty())
		{
			Summaries.Add(SkillPath, AgentSkill->Description);
		}
	}

	// UE 5.9: every enabled plugin's Skills/**/SKILL.md, Engine/Extras/AgentTools/**/SKILL.md and <Project>/Skills.
	for (const UE::ToolsetRegistry::MarkdownSkills::FMarkdownSkill& Skill : UE::ToolsetRegistry::MarkdownSkills::Discover())
	{
		if (!Skill.Description.IsEmpty() && SkillPathPermissions.PassesStartsWithFilter(Skill.Key)
			&& UE::ToolsetRegistry::Internal::IsNameAllowed(Skill.Key, BlockPatterns, AllowPatterns))
		{
			Summaries.Add(Skill.Key, Skill.Description);
		}
	}

	return Summaries;
}

TMap<FString, FAgentSkillDetails> UAgentSkillToolset::GetSkills(const TArray<FString>& SkillPaths)
{
	const UToolsetRegistrySettings* Settings = GetDefault<UToolsetRegistrySettings>();
	const TArray<FRegexPattern> BlockPatterns =
		UE::ToolsetRegistry::Internal::CompilePatterns(Settings->AgentSkillBlockedNames);
	const TArray<FRegexPattern> AllowPatterns =
		UE::ToolsetRegistry::Internal::CompilePatterns(Settings->AgentSkillAllowedNames);

	TMap<FString, FAgentSkillDetails> Skills;

	for (const auto& SkillPath : SkillPaths)
	{
		if (!SkillPathPermissions.PassesStartsWithFilter(SkillPath)
			|| !UE::ToolsetRegistry::Internal::IsNameAllowed(SkillPath, BlockPatterns, AllowPatterns))
		{
			continue;
		}
		// UE 5.9: Markdown skills are files, not classes.
		if (UE::ToolsetRegistry::MarkdownSkills::IsMarkdownSkillKey(SkillPath))
		{
			if (TOptional<FString> MarkdownInstructions = UE::ToolsetRegistry::MarkdownSkills::LoadInstructions(SkillPath))
			{
				FAgentSkillDetails MarkdownDetails;
				MarkdownDetails.Instructions = MoveTemp(*MarkdownInstructions);
				Skills.Add(SkillPath, MoveTemp(MarkdownDetails));
			}
			continue;
		}
		UClass* AgentSkillClass = LoadObject<UClass>(nullptr, SkillPath);
		if (AgentSkillClass)
		{
			// Redirectors and short names must not bypass permissions on the resolved class.
			const FString ResolvedPath = AgentSkillClass->GetPathName();
			if (!SkillPathPermissions.PassesStartsWithFilter(ResolvedPath)
				|| !UE::ToolsetRegistry::Internal::IsNameAllowed(ResolvedPath, BlockPatterns, AllowPatterns))
			{
				continue;
			}
			UAgentSkill* AgentSkill = Cast<UAgentSkill>(AgentSkillClass->GetDefaultObject());
			if (AgentSkill)
			{
				Skills.Add(SkillPath, AgentSkill->GetDetails());
			}
		}
	}
	return Skills;
}

FString UAgentSkillToolset::CreateSkill(
	const FString& FolderPath, const FString& AssetName, const FString& Description,
	const FAgentSkillDetails& Details)
{
#if WITH_EDITOR
	if (AssetName.IsEmpty())
	{
		UE::ToolsetRegistry::RaiseScriptError(
			FString(TEXT("Cannot create a skill with no name.")));
		return FString();
	}

	if (FolderPath.IsEmpty() || FolderPath[0] != '/')
	{
		UE::ToolsetRegistry::RaiseScriptError(
			FString::Printf(TEXT("%s is not a valid folder path."), *FolderPath));
		return FString();
	}
	
	UBlueprintFactory* BlueprintFactory = NewObject<UBlueprintFactory>();
	BlueprintFactory->ParentClass = UAgentSkill::StaticClass();

	IAssetTools& AssetTools = FAssetToolsModule::GetModule().Get();
	UBlueprint* SkillBlueprint = Cast<UBlueprint>(AssetTools.CreateAsset(
		AssetName, FolderPath, UBlueprint::StaticClass(), BlueprintFactory));

	if (!SkillBlueprint)
	{
		UE::ToolsetRegistry::RaiseScriptError(
			FString::Printf(TEXT("Unable to create AgentSkill Blueprint %s in %s."),
				*AssetName, *FolderPath));
		return FString();
	}

	UClass* AgentSkillClass = SkillBlueprint->GeneratedClass;
	FString AgentClassPath = AgentSkillClass->GetPathName();
	if (!UpdateSkill(AgentClassPath, Description, Details))
	{
		UEditorAssetLibrary::DeleteLoadedAssets({ SkillBlueprint });
		// No need for an error as it will be populated by UpdateSkill.
		return FString();
	}

	return AgentClassPath;
#else
	ensureMsgf(false, TEXT("CreateSkill is editor-only; cooked builds load pre-baked skills."));
	return FString();
#endif
}

bool UAgentSkillToolset::UpdateSkill(
	const FString& SkillPath, const FString& Description, const FAgentSkillDetails& Details)
{
#if WITH_EDITOR
	UClass* AgentSkillClass = LoadObject<UClass>(nullptr, SkillPath);
	if (!AgentSkillClass)
	{
		UE::ToolsetRegistry::RaiseScriptError(
			FString::Printf(TEXT("%s is not an AgentSkill asset."), *SkillPath));
		return false;
	}

	UAgentSkill* AgentSkill = Cast<UAgentSkill>(AgentSkillClass->GetDefaultObject());
	if (!AgentSkill)
	{
		UE::ToolsetRegistry::RaiseScriptError(
			FString::Printf(TEXT("%s is not an AgentSkill asset."), *SkillPath));
		return false;
	}

	// Native C++ classes and transient classes (e.g. Python-generated UClasses) have no
	// saveable asset backing. Mutating the CDO would appear to succeed but the change would
	// be lost the next time the source module is reloaded or the editor restarts. Only
	// Blueprint-asset-backed skills can be edited through this tool.
	if (AgentSkillClass->HasAnyClassFlags(CLASS_Native)
		|| AgentSkillClass->HasAnyFlags(RF_Transient))
	{
		UE::ToolsetRegistry::RaiseScriptError(
			FString::Printf(TEXT("%s cannot be updated through this tool because it is not backed by a saveable asset. Edit the source script or code that defines it."), *SkillPath));
		return false;
	}

	AgentSkill->Description = Description;
	AgentSkill->Instructions = Details.Instructions;
	AgentSkill->Modify();
	AgentSkillClass->GetPackage()->MarkPackageDirty();
	return true;
#else
	ensureMsgf(false, TEXT("UpdateSkill is editor-only; cooked builds load pre-baked skills."));
	return false;
#endif
}
