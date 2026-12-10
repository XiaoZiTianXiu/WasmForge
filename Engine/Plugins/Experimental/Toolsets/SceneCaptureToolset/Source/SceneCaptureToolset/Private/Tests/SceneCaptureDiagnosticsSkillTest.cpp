// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneCaptureDiagnosticsSkill.h"

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Misc/AutomationTest.h"
#include "ToolsetRegistry/AgentSkill.h"
#include "UObject/Class.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSceneCaptureDiagnosticsSkillTest, "AIAssistant.Toolsets.SceneCaptureToolset.SkillDiscovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FSceneCaptureDiagnosticsSkillTest::RunTest(const FString& Parameters)
{
	const FString SkillPath = USceneCaptureDiagnosticsSkill::StaticClass()->GetPathName();
	const TMap<FString, FString> Summaries = UAgentSkillToolset::ListSkills();
	const FString* Description = Summaries.Find(SkillPath);
	if (!TestNotNull(TEXT("SceneDiagnostics_Discoverable"), Description))
	{
		return false;
	}
	TestFalse(TEXT("SceneDiagnostics_HasDescription"), Description->IsEmpty());

	const TMap<FString, FAgentSkillDetails> Skills = UAgentSkillToolset::GetSkills({ SkillPath });
	const FAgentSkillDetails* Details = Skills.Find(SkillPath);
	if (!TestNotNull(TEXT("SceneDiagnostics_Loadable"), Details))
	{
		return false;
	}
	TestFalse(TEXT("SceneDiagnostics_HasInstructions"), Details->Instructions.IsEmpty());
	TestTrue(TEXT("SceneDiagnostics_UsesLiveModeDiscovery"), Details->Instructions.Contains(TEXT("ListModes")));
	TestTrue(TEXT("SceneDiagnostics_UsesLiveInterpretation"), Details->Instructions.Contains(TEXT("DescribeMode")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
