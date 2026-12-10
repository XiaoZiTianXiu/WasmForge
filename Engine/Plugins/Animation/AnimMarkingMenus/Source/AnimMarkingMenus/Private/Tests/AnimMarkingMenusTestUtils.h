// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreTypes.h"
#include "Containers/UnrealString.h"
#include "MarkingMenuLayout.h"
#include "MarkingMenuTypes.h"
#include "Misc/AutomationTest.h"
#include "Templates/SharedPointer.h"
#include "ToolMenuContext.h"
#include "UObject/NameTypes.h"

class SLevelViewport;

namespace UE::AnimMarkingMenus::Tests
{
	/** Puts Animation mode in the level editor into the requested state, and restores the previous state on destruction. */
	struct FScopedControlRigMode
	{
		explicit FScopedControlRigMode(bool bInActive = true);
		~FScopedControlRigMode();

		FScopedControlRigMode(const FScopedControlRigMode&) = delete;
		FScopedControlRigMode& operator=(const FScopedControlRigMode&) = delete;

	private:
		bool bWasActive = false;
	};

	/** The first active level viewport, or null when there is no Level Editor UI to test against. */
	TSharedPtr<SLevelViewport> FindLevelViewport();

	/** A menu context like the level viewport provider builds: the viewport's context object and command list. */
	FToolMenuContext MakeViewportMenuContext(const TSharedRef<SLevelViewport>& InViewport);

	/** Generates the named menu and lays it out. Empty when the menu does not exist. */
	FMarkingMenuLayout GenerateLayout(FName InMenuName, const FToolMenuContext& InContext);

	/** Expects the slot to hold an item with this entry name and a bound action. The label prefixes the failure messages. */
	void ExpectBoundSlot(FAutomationTestBase& InTest, const FMarkingMenuLayout& InLayout, EMarkingMenuSlot InSlot, FName InEntryName, const FString& InLabel);
}

#endif // WITH_DEV_AUTOMATION_TESTS
