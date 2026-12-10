// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Internationalization/Text.h"
#include "Misc/Attribute.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class SLevelViewport;
struct FToolMenuSection;

namespace UE::AnimMarkingMenus::Private
{
	/**
	 * Extends the level viewport marking menus: Frame Selected in Navigation SE frames selected
	 * Control Rig controls first, and Navigation gets Constraints (N), Spaces (NW), Snapper (NE), Toggle Pivot Mode (W),
	 * Toggle Motion Paths Tool (E) and the Blend Sliders submenu entry (SW) while Animation mode is active. Its Overflow
	 * gets Add Constraint, Bake Constraint and Toggle Cycle while the mode has a toolkit. The Translate, Rotate and Scale
	 * menus get no Control Rig entries. Call it while the bridge's tool menu owner scope is open.
	 */
	void ExtendLevelViewportMarkingMenus();

	/**
	 * Adds Toggle Pivot Mode as a toggle entry that is greyed out when Sequencer's pivot tool cannot start (nothing
	 * selected) and checked while the tool is on. Adds nothing when Animation mode is not active in the viewport or
	 * Control Rig has no TogglePivotMode command.
	 */
	void AddControlRigPivotToolEntry(FToolMenuSection& InSection, const TSharedRef<SLevelViewport>& InViewport);

	/**
	 * Adds the Control Rig edit mode command as a menu entry, named by the command, that runs through the mode's command list.
	 * Adds nothing when Animation mode is not active in the viewport or Control Rig has no command with this name.
	 *
	 * @param InLabelOverride Replaces the command's label when set.
	 */
	void AddControlRigCommandEntry(
		FToolMenuSection& InSection,
		FName InCommandName,
		const TSharedRef<SLevelViewport>& InViewport,
		const TAttribute<FText>& InLabelOverride = TAttribute<FText>());
}
