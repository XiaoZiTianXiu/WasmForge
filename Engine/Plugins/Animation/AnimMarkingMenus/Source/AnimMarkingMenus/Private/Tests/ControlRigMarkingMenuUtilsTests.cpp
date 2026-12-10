// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimMarkingMenusTestUtils.h"
#include "Containers/UnrealString.h"
#include "ControlRigMarkingMenuUtils.h"
#include "EditMode/ControlRigEditMode.h"
#include "Framework/Commands/UICommandInfo.h"
#include "SLevelViewport.h"
#include "Templates/SharedPointer.h"
#include "ToolMenuContext.h"
#include "UObject/NameTypes.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FControlRigMarkingMenuCommandsResolveByNameTest,
	"Editor.MarkingMenus.ControlRig.CommandsResolveByName",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FControlRigMarkingMenuCommandsResolveByNameTest::RunTest(const FString& InParameters)
{
	using namespace UE::AnimMarkingMenus::Private;

	static const FName CommandNames[] =
	{
		"FrameSelection",
		"ZeroTransforms",
		"SaveWholePose",
		"PastePose",
		"PasteMirrorPose",
		"SelectMirroredControls",
		"TogglePivotMode",
		"OpenSpacePickerWidget",
		"SelectAllControls",
		"ZeroAllTransforms",
		"InvertTransforms",
		"MirrorSelectedControls",
		"ToggleAllManipulators",
		"ToggleMotionTrails",
		"OpenConstraintsTab",
		"OpenSpacesTab",
		"OpenSnapperTab",
		"AddMirroredControlsToSelection",
		"SetAnimLayerPassthroughKey",
	};

	for (const FName CommandName : CommandNames)
	{
		TestTrue(*FString::Printf(TEXT("Control Rig command %s resolves"), *CommandName.ToString()), FindControlRigCommand(CommandName).IsValid());
	}
	TestFalse(TEXT("An unknown command does not resolve"), FindControlRigCommand("NotACommand").IsValid());

	// Their own binding context, so these resolve only through FindControlRigConstraintsCommand.
	static const FName ConstraintsCommandNames[] =
	{
		"CreateConstraint",
		"Bake",
		"ToggleCycle",
	};

	for (const FName CommandName : ConstraintsCommandNames)
	{
		TestTrue(*FString::Printf(TEXT("Control Rig constraints command %s resolves"), *CommandName.ToString()), FindControlRigConstraintsCommand(CommandName).IsValid());
	}
	TestFalse(TEXT("An unknown constraints command does not resolve"), FindControlRigConstraintsCommand("NotACommand").IsValid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FControlRigMarkingMenuFindsModeOnlyWhenActiveTest,
	"Editor.MarkingMenus.ControlRig.FindsModeOnlyWhenActive",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FControlRigMarkingMenuFindsModeOnlyWhenActiveTest::RunTest(const FString& InParameters)
{
	using namespace UE::AnimMarkingMenus;

	const TSharedPtr<SLevelViewport> Viewport = Tests::FindLevelViewport();
	if (!Viewport.IsValid())
	{
		AddWarning(TEXT("Requires the Level Editor UI"));
		return true;
	}

	// A previous test may have left Animation mode on.
	const Tests::FScopedControlRigMode InactiveMode(false);
	TestNull(TEXT("No mode is found while Animation mode is inactive"), Private::FindActiveControlRigEditMode(*Viewport));

	{
		const Tests::FScopedControlRigMode ScopedMode;
		TestNotNull(TEXT("The mode is found through the viewport while Animation mode is active"), Private::FindActiveControlRigEditMode(*Viewport));

		const FToolMenuContext Context = Tests::MakeViewportMenuContext(Viewport.ToSharedRef());
		TestNotNull(TEXT("The mode is found through the menu context while Animation mode is active"), Private::FindActiveControlRigEditMode(Context));
	}
	TestNull(TEXT("The mode is not found after the scoped activation ends"), Private::FindActiveControlRigEditMode(*Viewport));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
