// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "UObject/NameTypes.h"

namespace UE::AnimMarkingMenus
{
	/**
	 * ToolMenus name of the Control Rig marking menu shown over a level viewport in Animation mode. Extend it to add entries.
	 * The AnimMarkingMenus.UseTabMarkingMenu CVar and Animation mode gating live in the bridge's own dynamic section, and a
	 * menu with no entries never arms Tab. A static entry from another plugin would make the menu non-empty, so Tab would
	 * arm even with the CVar off. Extensions must be dynamic entries or sections that add nothing unless Animation mode is
	 * active and AnimMarkingMenus.UseTabMarkingMenu is on.
	 */
	inline const FLazyName ControlRigMenuName(TEXT("MarkingMenus.LevelViewport.ControlRig"));

	/** Trigger that opens the Control Rig marking menu. */
	inline const FLazyName ControlRigTriggerName(TEXT("LevelViewport.ControlRig"));

	/** Trigger that opens the Blend Sliders marking menu over a level viewport. It has no key of its own: the user assigns one. */
	inline const FLazyName LevelViewportBlendSlidersTriggerName(TEXT("LevelViewport.BlendSliders"));

	/** Owner of every menu entry and trigger this module registers. */
	inline const FLazyName OwnerName(TEXT("AnimMarkingMenus"));
}
