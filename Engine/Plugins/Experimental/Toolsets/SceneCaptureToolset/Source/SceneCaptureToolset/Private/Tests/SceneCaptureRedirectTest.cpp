// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneCaptureToolset.h"

#include "Misc/AutomationTest.h"
#include "UObject/Class.h"
#include "UObject/SoftObjectPath.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSceneCaptureLegacyTypePathsTest, "AIAssistant.Toolsets.SceneCaptureToolset.LegacyTypePaths",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FSceneCaptureLegacyTypePathsTest::RunTest(const FString& Parameters)
{
	const auto TestRedirect = [this](const TCHAR* OldName, UObject* Expected)
	{
		FSoftObjectPath Path(OldName);
		TestTrue(FString(OldName) + TEXT("_RedirectConfigured"), Path.FixupCoreRedirects());
		TestEqual(FString(OldName) + TEXT("_LoadsRenamedType"), Path.TryLoad(), Expected);
	};
	TestRedirect(TEXT("/Script/CaptureToolset.CaptureToolset"), USceneCaptureToolset::StaticClass());
	TestRedirect(TEXT("/Script/CaptureToolsetEditor.CaptureEditorToolset"), USceneCaptureToolset::StaticClass());
	TestRedirect(TEXT("/Script/SceneCaptureToolsetEditor.SceneCaptureEditorToolset"), USceneCaptureToolset::StaticClass());
	TestRedirect(TEXT("/Script/CaptureToolset.CaptureView"), FSceneCaptureCamera::StaticStruct());
	TestRedirect(TEXT("/Script/CaptureToolset.CaptureWorldInfo"), FSceneCaptureWorldInfo::StaticStruct());
	TestRedirect(TEXT("/Script/CaptureToolset.CaptureViewInfo"), FSceneCaptureCameraInfo::StaticStruct());
	TestRedirect(TEXT("/Script/CaptureToolset.CaptureMode"), FSceneCaptureMode::StaticStruct());
	TestRedirect(TEXT("/Script/CaptureToolset.CaptureSubMode"), FSceneCaptureSubMode::StaticStruct());
	TestRedirect(TEXT("/Script/CaptureToolset.CaptureModeDetails"), FSceneCaptureModeDetails::StaticStruct());
	TestRedirect(TEXT("/Script/CaptureToolset.CaptureOptions"), FSceneCaptureOptions::StaticStruct());
	TestRedirect(TEXT("/Script/CaptureToolset.CaptureMetadata"), FSceneCaptureMetadata::StaticStruct());
	TestRedirect(TEXT("/Script/CaptureToolset.CaptureResult"), FSceneCaptureResult::StaticStruct());
	TestRedirect(TEXT("/Script/CaptureToolset.ECaptureModeGroup"), StaticEnum<ESceneCaptureModeGroup>());
	TestRedirect(TEXT("/Script/CaptureToolset.ECaptureViewSource"), StaticEnum<ESceneCaptureViewSource>());
	TestRedirect(TEXT("/Script/CaptureToolset.ECapturePath"), StaticEnum<ESceneCapturePath>());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
