// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Containers/Set.h"
#include "UnrealCanvasBridgeSettings.h"
#include "UnrealCanvasToolList.h"

namespace UE::UnrealCanvasBridge::Tests::ToolList
{
	TSet<FString> ToolNames(const TArray<TSharedRef<IModelContextProtocolTool>>& Tools)
	{
		TSet<FString> Names;
		for (const TSharedRef<IModelContextProtocolTool>& Tool : Tools)
		{
			Names.Add(Tool->GetName());
		}
		return Names;
	}

	/** Tools that need no level, at least one from each feature that registers some. */
	const TCHAR* const PanelToolNames[] = {
		TEXT("GetStatus"), TEXT("PrintToLog"), TEXT("ConvertArtifact"), TEXT("ListMeshOps"), TEXT("BakeMeshTextures"),
		TEXT("ReleaseExecutionScope"), TEXT("SearchConsoleVariables"), TEXT("RunConsoleCommand"),
	};

	/** Level tools, one from each feature that registers some, the opt-in Blueprint tools aside. */
	const TCHAR* const LevelToolNames[] = {
		TEXT("TriggerMRGRender"), TEXT("PromoteAssets"), TEXT("GetViewportCamera"), TEXT("SpawnGsplatFromPLY"),
		TEXT("SpawnCutoutAt"),
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasToolListWithoutLevel,
	"UnrealCanvas.ToolList.WithoutLevel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasToolListWithoutLevel::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::ToolList;

	const TSet<FString> Names = ToolNames(UE::UnrealCanvasBridge::Private::MakeAllTools(false));
	for (const TCHAR* Name : PanelToolNames)
	{
		TestTrue(FString::Printf(TEXT("an app without a level offers %s"), Name), Names.Contains(Name));
	}
	for (const TCHAR* Name : LevelToolNames)
	{
		TestFalse(FString::Printf(TEXT("but not %s"), Name), Names.Contains(Name));
	}
	TestFalse(TEXT("nor CallBlueprintFunction"), Names.Contains(TEXT("CallBlueprintFunction")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasToolListWithLevel,
	"UnrealCanvas.ToolList.WithLevel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasToolListWithLevel::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Tests::ToolList;

	const TArray<TSharedRef<IModelContextProtocolTool>> Tools = UE::UnrealCanvasBridge::Private::MakeAllTools(true);
	const TSet<FString> Names = ToolNames(Tools);
	TestEqual(TEXT("no tool is registered twice"), Names.Num(), Tools.Num());
	TestTrue(TEXT("an editor with a level offers every panel tool"),
		Names.Includes(ToolNames(UE::UnrealCanvasBridge::Private::MakeAllTools(false))));
	for (const TCHAR* Name : LevelToolNames)
	{
		TestTrue(FString::Printf(TEXT("and %s"), Name), Names.Contains(Name));
	}
	TestEqual(TEXT("and the Blueprint tools exactly while they are allowed"), Names.Contains(TEXT("CallBlueprintFunction")),
		GetDefault<UUnrealCanvasBridgeSettings>()->bAllowBlueprintFunctionExecution);
	return true;
}

#endif // WITH_AUTOMATION_TESTS
