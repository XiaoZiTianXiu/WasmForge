// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PCGToolsetSkills.h"

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ToolsetRegistry/AgentSkill.h"
#include "UObject/Class.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPCGToolsetSkillDiscoveryTest, "AIAssistant.Toolsets.PCGToolset.SkillDiscovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPCGToolsetSkillDiscoveryTest::RunTest(const FString& Parameters)
{
	UClass* const SkillClasses[] =
	{
		UPCGSkill::StaticClass(),
		UPCGRuntimeGenerationSetupSkill::StaticClass(),
		UPCGLandscapeGrassSetupSkill::StaticClass(),
		UPCGMeshTerrainGrassSetupSkill::StaticClass(),
		UPCGRuntimeGenerationValidationSkill::StaticClass(),
		UPCGLandscapeGrassValidationSkill::StaticClass(),
		UPCGMeshTerrainGrassValidationSkill::StaticClass(),
		UPCGRuntimeGenerationLowEndDevicesSkill::StaticClass(),
		UPCGPerformanceSkill::StaticClass(),
		UPCGInspectDebugSkill::StaticClass(),
		UPCGManualEditSkill::StaticClass(),
	};

	TArray<FString> SkillPaths;
	for (UClass* SkillClass : SkillClasses)
	{
		SkillPaths.Add(SkillClass->GetPathName());
	}

	const TMap<FString, FString> Summaries = UAgentSkillToolset::ListSkills();
	const TMap<FString, FAgentSkillDetails> Skills = UAgentSkillToolset::GetSkills(SkillPaths);
	for (const FString& SkillPath : SkillPaths)
	{
		const FString* Description = Summaries.Find(SkillPath);
		TestNotNull(*SkillPath, Description);
		if (Description == nullptr)
		{
			return false;
		}

		TestFalse(TEXT("Skill has a discovery description"), Description->IsEmpty());
		const FAgentSkillDetails* Details = Skills.Find(SkillPath);
		TestNotNull(TEXT("Skill can be loaded through GetSkills"), Details);
		if (Details == nullptr)
		{
			return false;
		}

		TestTrue(TEXT("Instructions contain the Markdown source"), Details->Instructions.Contains(TEXT("\n# ")));
		FString SourceLine;
		FString RemainingInstructions;
		if (!Details->Instructions.Split(TEXT("\n"), &SourceLine, &RemainingInstructions))
		{
			AddError(TEXT("Missing Markdown source path"));
			return false;
		}

		TestTrue(TEXT("Instructions identify the source file"), SourceLine.RemoveFromStart(TEXT("Source file: ")));
		TestFalse(TEXT("Source path is absolute"), FPaths::IsRelative(SourceLine));
		FString Markdown;
		if (!FFileHelper::LoadFileToString(Markdown, *SourceLine))
		{
			AddError(TEXT("Markdown source file cannot be read"));
			return false;
		}

		TestTrue(TEXT("Markdown is preserved verbatim, including relative links"), RemainingInstructions.EndsWith(Markdown, ESearchCase::CaseSensitive));
	}

	const FAgentSkillDetails* Root = Skills.Find(UPCGSkill::StaticClass()->GetPathName());
	TestNotNull(TEXT("Root skill"), Root);
	if (Root == nullptr)
	{
		return false;
	}

	const TCHAR* const Sections[] =
	{
		TEXT("(runtime-generation-setup/SKILL.md)"),
		TEXT("(runtime-generation-validation/SKILL.md)"),
		TEXT("(performance/SKILL.md)"),
		TEXT("(debug-inspection/SKILL.md)"),
		TEXT("(manual-edit/SKILL.md)"),
	};

	for (const TCHAR* Section : Sections)
	{
		TestTrue(TEXT("Root links to each section through its relative file path"), Root->Instructions.Contains(Section));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
