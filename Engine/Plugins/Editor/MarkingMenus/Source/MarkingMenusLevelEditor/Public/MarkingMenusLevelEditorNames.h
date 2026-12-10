// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "UObject/NameTypes.h"

namespace UE::MarkingMenus::LevelEditor
{
	/** Context provider that matches level viewports under the cursor. */
	inline const FLazyName ProviderName(TEXT("LevelViewport"));

	/** ToolMenus name of the Animation marking menu, which keeps its original Navigation name. Extend it to add entries. */
	inline const FLazyName NavigationMenuName(TEXT("MarkingMenus.LevelViewport.Navigation"));

	/** Trigger that opens the Animation marking menu over a level viewport: the Navigation key plus the right mouse button. */
	inline const FLazyName NavigationTriggerName(TEXT("LevelViewport.Navigation"));

	/** ToolMenus name of the Cameras marking menu (free perspective, the orthographic views, Bookmarks or a sequence entry at SW, and the level's camera actors). Extend it to add entries. */
	inline const FLazyName CamerasMenuName(TEXT("MarkingMenus.LevelViewport.Cameras"));

	/** Trigger that opens the Cameras marking menu: the Navigation key, held. */
	inline const FLazyName CamerasTriggerName(TEXT("LevelViewport.Cameras"));

	/** ToolMenus name of the Translate marking menu (Local, World, Parent and Explicit coordinate spaces, and location snap in Overflow). Extend it to add entries. */
	inline const FLazyName TranslateMenuName(TEXT("MarkingMenus.LevelViewport.Translate"));

	/** ToolMenus name of the Rotate marking menu (Local, World, Parent and Explicit coordinate spaces, and rotation snap in Overflow). Extend it to add entries. */
	inline const FLazyName RotateMenuName(TEXT("MarkingMenus.LevelViewport.Rotate"));

	/** ToolMenus name of the Scale marking menu (scale snap in Overflow). Extend it to add entries. */
	inline const FLazyName ScaleMenuName(TEXT("MarkingMenus.LevelViewport.Scale"));

	/** Trigger that opens the Translate marking menu: the Translate Mode key plus the left mouse button. */
	inline const FLazyName TranslateTriggerName(TEXT("LevelViewport.Translate"));

	/** Trigger that opens the Rotate marking menu: the Rotate Mode key plus the left mouse button. */
	inline const FLazyName RotateTriggerName(TEXT("LevelViewport.Rotate"));

	/** Trigger that opens the Scale marking menu: the Scale Mode key plus the left mouse button. */
	inline const FLazyName ScaleTriggerName(TEXT("LevelViewport.Scale"));

	/** Owner of every menu entry, provider and trigger this module registers. */
	inline const FLazyName OwnerName(TEXT("MarkingMenusLevelEditor"));
}
