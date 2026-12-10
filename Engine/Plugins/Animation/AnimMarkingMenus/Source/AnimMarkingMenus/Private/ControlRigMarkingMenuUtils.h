// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class FControlRigEditMode;
class FUICommandInfo;
class SLevelViewport;
struct FToolMenuContext;

namespace UE::AnimMarkingMenus::Private
{
	/** The Control Rig edit mode command with this name, or null when Control Rig has no such command. */
	TSharedPtr<FUICommandInfo> FindControlRigCommand(FName InCommandName);

	/** The Control Rig constraints command (binding context ControlRigConstraints) with this name, or null when there is no such command. */
	TSharedPtr<FUICommandInfo> FindControlRigConstraintsCommand(FName InCommandName);

	/** The Control Rig edit mode when it is active in the viewport's mode tools, otherwise null. */
	FControlRigEditMode* FindActiveControlRigEditMode(const SLevelViewport& InViewport);

	/** As above, for the level viewport in the menu context. Null when the context has no level viewport. */
	FControlRigEditMode* FindActiveControlRigEditMode(const FToolMenuContext& InContext);

	/**
	 * Runs the Control Rig edit mode command with this name through the mode's command list, for the level viewport in the
	 * menu context. False when Animation mode is not active there, Control Rig has no such command, or it cannot run now.
	 */
	bool ExecuteControlRigModeCommand(const FToolMenuContext& InContext, FName InCommandName);
}
