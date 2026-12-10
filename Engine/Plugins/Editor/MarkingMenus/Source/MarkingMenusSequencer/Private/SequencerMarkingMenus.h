// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class FUICommandInfo;

namespace UE::MarkingMenus::SequencerMenus
{
	/**
	 * Registers the MainMenuName menu and the shared InterpolationMenuName menu. Each interpolation slot resolves, when the
	 * menu is generated, to the Curve Editor command if the context maps it and to the Sequencer command otherwise.
	 * Call from a UToolMenus startup callback, inside an FToolMenuOwnerScoped for OwnerName, after FSequencerCommands is registered.
	 */
	void RegisterSequencerMarkingMenus();

	/**
	 * Registers the CurveEditorMainMenuName menu, whose Blend Sliders and Tangents submenu entries open BlendSlidersMenuName and
	 * InterpolationMenuName once the module registers them as the entries' targets.
	 * Call from a UToolMenus startup callback, inside an FToolMenuOwnerScoped for OwnerName, after FCurveEditorCommands is registered.
	 */
	void RegisterSequencerCurveEditorMarkingMenus();

	/**
	 * Registers the BlendSlidersMenuName menu: the TweeningUtils commands, unmapped ones left out when the menu is generated.
	 * Call from a UToolMenus startup callback, inside an FToolMenuOwnerScoped for OwnerName, after FTweeningUtilsCommands is registered.
	 */
	void RegisterBlendSlidersMarkingMenu();

	/** The promoted Euler filter's command, or null when the Curve Editor has not promoted one. */
	TSharedPtr<FUICommandInfo> FindEulerFilterCommand();
}
