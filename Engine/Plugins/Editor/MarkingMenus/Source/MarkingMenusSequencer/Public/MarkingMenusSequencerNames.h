// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "UObject/NameTypes.h"

namespace UE::MarkingMenus::SequencerMenus
{
	/** Context provider that matches the Sequencer widget under the cursor. */
	inline const FLazyName ProviderName(TEXT("Sequencer"));

	/** ToolMenus name of the main Sequencer marking menu (keying, stepping and jumping). Extend it to add entries. */
	inline const FLazyName MainMenuName(TEXT("MarkingMenus.Sequencer.Main"));

	/** Trigger that opens the main Sequencer marking menu: the Play key, held over a Sequencer panel. */
	inline const FLazyName MainTriggerName(TEXT("Sequencer.Main"));

	/**
	 * ToolMenus name of the Key Interpolation marking menu, shared by Sequencer and the Curve Editor: both Play key plus
	 * right mouse button triggers open it. Each entry keeps the Sequencer command's name in both views and runs the command
	 * of the view under the cursor. Extend it to add entries.
	 */
	inline const FLazyName InterpolationMenuName(TEXT("MarkingMenus.Sequencer.Interpolation"));

	/** Trigger that opens the Key Interpolation marking menu over Sequencer: the Play key plus the right mouse button. */
	inline const FLazyName InterpolationTriggerName(TEXT("Sequencer.Interpolation"));

	/** Binding context of FSequencerCommands, suggested to the customization panel for the Sequencer Main, Key Interpolation and Curve Editor Main menus. */
	inline const FLazyName CommandContextName(TEXT("Sequencer"));

	/** Context provider that matches the Curve Editor panel of the level editor's Sequencer under the cursor. */
	inline const FLazyName CurveEditorProviderName(TEXT("SequencerCurveEditor"));

	/** ToolMenus name of the main Curve Editor marking menu (Euler filter, Blend Sliders and Tangents submenus, fit and smart snap; bake in Overflow). Extend it to add entries. */
	inline const FLazyName CurveEditorMainMenuName(TEXT("MarkingMenus.SequencerCurveEditor.Main"));

	/** Trigger that opens the main Curve Editor marking menu: the Play key, held over the Curve Editor. */
	inline const FLazyName CurveEditorMainTriggerName(TEXT("SequencerCurveEditor.Main"));

	/** Entry of the main Curve Editor menu that opens the Key Interpolation menu (InterpolationMenuName). */
	inline const FLazyName CurveEditorTangentsEntryName(TEXT("Tangents"));

	/** Trigger that opens the Key Interpolation marking menu (InterpolationMenuName) over the Curve Editor: the Play key plus the right mouse button. */
	inline const FLazyName CurveEditorTangentsTriggerName(TEXT("SequencerCurveEditor.Tangents"));

	/** Binding context of FCurveEditorCommands, suggested to the customization panel for the Curve Editor Main and the shared Key Interpolation menus. */
	inline const FLazyName CurveEditorCommandContextName(TEXT("GenericCurveEditor"));

	/** ToolMenus name of the Blend Sliders marking menu: the tween commands of the TweeningUtils plugin. Extend it to add entries. */
	inline const FLazyName BlendSlidersMenuName(TEXT("MarkingMenus.BlendSliders"));

	/** Entry that opens the Blend Sliders menu (BlendSlidersMenuName); a menu that adds it registers it as a submenu target. */
	inline const FLazyName BlendSlidersEntryName(TEXT("BlendSliders"));

	/** Trigger that opens the Blend Sliders marking menu over the Curve Editor. It has no key of its own: the user assigns one. */
	inline const FLazyName CurveEditorBlendSlidersTriggerName(TEXT("SequencerCurveEditor.BlendSliders"));

	/** Binding context of FTweeningUtilsCommands, suggested to the customization panel for the Blend Sliders menu. */
	inline const FLazyName TweeningCommandContextName(TEXT("TweeningUtils"));

	/** Entry that the level editor's Cameras marking menu shows in place of Bookmarks while the level sequence has a camera cut track. It toggles the viewport's lock to the camera cuts. */
	inline const FLazyName CamerasCameraCutsEntryName(TEXT("CameraCuts"));

	/** Owner of every menu entry, provider and trigger this module registers. */
	inline const FLazyName OwnerName(TEXT("MarkingMenusSequencer"));
}
