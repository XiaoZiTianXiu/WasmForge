// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "MarkingMenuTypes.h"

namespace UE::AnimMarkingMenus::Private
{
	/** Console variable that switches Tab in Animation mode between the marking menu and Control Rig's classic Tab menu. */
	inline const TCHAR* const UseTabMarkingMenuCVarName = TEXT("AnimMarkingMenus.UseTabMarkingMenu");

	/**
	 * Registers the Control Rig marking menu. It has entries only while Animation mode is active in the viewport and
	 * AnimMarkingMenus.UseTabMarkingMenu is true; an empty menu never arms, so Tab then reaches Control Rig.
	 * Call it while the bridge's tool menu owner scope is open.
	 */
	void RegisterControlRigTabMarkingMenu();

	/** Opens the Control Rig marking menu on Tab, the chord of Control Rig's space picker command. Tapping Tab still reaches Control Rig. */
	FMarkingMenuTrigger MakeControlRigTabTrigger();
}
