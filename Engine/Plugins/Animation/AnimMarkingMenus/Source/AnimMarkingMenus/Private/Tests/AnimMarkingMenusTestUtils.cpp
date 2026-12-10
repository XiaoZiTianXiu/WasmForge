// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimMarkingMenusTestUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "EditMode/ControlRigEditMode.h"
#include "Containers/UnrealString.h"
#include "EditorModeManager.h"
#include "LevelEditor.h"
#include "LevelEditorMenuContext.h"
#include "MarkingMenuLayout.h"
#include "MarkingMenuTypes.h"
#include "Misc/AutomationTest.h"
#include "Modules/ModuleManager.h"
#include "SLevelViewport.h"
#include "ToolMenu.h"
#include "ToolMenuContext.h"
#include "ToolMenus.h"
#include "UObject/UObjectGlobals.h"

namespace UE::AnimMarkingMenus::Tests
{
	static void SetControlRigModeActive(bool bInActive)
	{
		if (GLevelEditorModeTools().IsModeActive(FControlRigEditMode::ModeName) == bInActive)
		{
			return;
		}

		if (bInActive)
		{
			GLevelEditorModeTools().ActivateMode(FControlRigEditMode::ModeName);
		}
		else
		{
			GLevelEditorModeTools().DeactivateMode(FControlRigEditMode::ModeName);
		}
	}

	FScopedControlRigMode::FScopedControlRigMode(bool bInActive)
		: bWasActive(GLevelEditorModeTools().IsModeActive(FControlRigEditMode::ModeName))
	{
		SetControlRigModeActive(bInActive);
	}

	FScopedControlRigMode::~FScopedControlRigMode()
	{
		SetControlRigModeActive(bWasActive);
	}

	TSharedPtr<SLevelViewport> FindLevelViewport()
	{
		FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor");
		if (LevelEditorModule == nullptr)
		{
			return nullptr;
		}
		return LevelEditorModule->GetFirstActiveLevelViewport();
	}

	FToolMenuContext MakeViewportMenuContext(const TSharedRef<SLevelViewport>& InViewport)
	{
		FToolMenuContext Context;

		ULevelViewportContext* LevelViewportContext = NewObject<ULevelViewportContext>();
		LevelViewportContext->LevelViewport = InViewport;
		Context.AddObject(LevelViewportContext);
		Context.AppendCommandList(InViewport->GetCommandList());
		return Context;
	}

	FMarkingMenuLayout GenerateLayout(FName InMenuName, const FToolMenuContext& InContext)
	{
		const UToolMenu* GeneratedMenu = UToolMenus::Get()->GenerateMenu(InMenuName, InContext);
		if (GeneratedMenu == nullptr)
		{
			return FMarkingMenuLayout();
		}
		return UE::MarkingMenus::ResolveLayout(*GeneratedMenu);
	}

	void ExpectBoundSlot(FAutomationTestBase& InTest, const FMarkingMenuLayout& InLayout, EMarkingMenuSlot InSlot, FName InEntryName, const FString& InLabel)
	{
		const FMarkingMenuItem* Item = InLayout.GetSlotItem(InSlot);
		InTest.TestNotNull(*FString::Printf(TEXT("%ls item exists"), *InLabel), Item);
		if (Item == nullptr)
		{
			return;
		}
		InTest.TestEqual(*FString::Printf(TEXT("%ls entry name"), *InLabel), Item->EntryName, InEntryName);
		InTest.TestTrue(*FString::Printf(TEXT("%ls action is bound"), *InLabel), Item->Action.ExecuteAction.IsBound());
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
