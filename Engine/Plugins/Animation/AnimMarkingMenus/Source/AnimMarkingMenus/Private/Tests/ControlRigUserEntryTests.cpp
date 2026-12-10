// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimMarkingMenusTestUtils.h"
#include "Containers/UnrealString.h"
#include "ControlRigMarkingMenuUtils.h"
#include "EditorModeManager.h"
#include "Framework/Commands/UICommandInfo.h"
#include "Internationalization/Text.h"
#include "MarkingMenuCustomization.h"
#include "MarkingMenuLayout.h"
#include "MarkingMenusLevelEditorContext.h"
#include "MarkingMenusLevelEditorNames.h"
#include "MarkingMenuTypes.h"
#include "SLevelViewport.h"
#include "Templates/SharedPointer.h"
#include "ToolMenu.h"
#include "ToolMenuContext.h"
#include "ToolMenus.h"
#include "UObject/NameTypes.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FControlRigUserEntryRunsControlRigCommandTest,
	"Editor.MarkingMenus.ControlRig.UserEntryRunsControlRigCommand",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FControlRigUserEntryRunsControlRigCommandTest::RunTest(const FString& InParameters)
{
	using namespace UE::AnimMarkingMenus;
	using namespace UE::MarkingMenus::LevelEditor;

	const TSharedPtr<SLevelViewport> Viewport = Tests::FindLevelViewport();
	if (!Viewport.IsValid())
	{
		AddWarning(TEXT("Requires the Level Editor UI"));
		return true;
	}

	const Tests::FScopedControlRigMode ScopedMode;

	const TSharedPtr<FUICommandInfo> ZeroCommand = Private::FindControlRigCommand("ZeroTransforms");
	if (!TestTrue(TEXT("The ZeroTransforms command exists"), ZeroCommand.IsValid()))
	{
		return false;
	}

	FToolMenuContext Context = Tests::MakeViewportMenuContext(Viewport.ToSharedRef());
	AppendModeCommandLists(GLevelEditorModeTools(), Context);
	TestNotNull(TEXT("The context maps ZeroTransforms"), Context.GetActionForCommand(ZeroCommand));

	UToolMenu* GeneratedMenu = UToolMenus::Get()->GenerateMenu(TranslateMenuName.Resolve(), Context);
	TestNotNull(TEXT("The Translate menu generates"), GeneratedMenu);
	if (GeneratedMenu == nullptr)
	{
		return false;
	}

	FMarkingMenuUserEntry UserEntry;
	UserEntry.Name = "UserZero";
	UserEntry.Label = FText::GetEmpty();
	UserEntry.Slot = EMarkingMenuSlot::W;
	UserEntry.ActionType = EMarkingMenuUserActionType::EditorCommand;
	UserEntry.Command = "ControlRigEditMode.ZeroTransforms";

	FMarkingMenuCustomization Customization;
	Customization.MenuName = TranslateMenuName.Resolve();
	Customization.UserEntries.Add(UserEntry);

	const FMarkingMenuLayout Layout = UE::MarkingMenus::ResolveLayout(*GeneratedMenu, &Customization);
	Tests::ExpectBoundSlot(*this, Layout, EMarkingMenuSlot::W, "UserZero", TEXT("Translate W"));

	const FMarkingMenuItem* Item = Layout.GetSlotItem(EMarkingMenuSlot::W);
	if (Item != nullptr)
	{
		TestEqual(TEXT("The user entry takes Control Rig's label"), Item->Label.ToString(), FString(TEXT("Zeros Transforms")));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
