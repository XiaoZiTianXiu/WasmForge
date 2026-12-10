// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

struct FToolMenuSection;

namespace UE::MarkingMenus::SequencerMenus
{
	/**
	 * Adds the entry (BlendSlidersEntryName) that opens BlendSlidersMenuName, greyed when the context can't run the blend slider commands.
	 * The caller registers the entry as a submenu target of its menu. Adds nothing when the TweeningUtils commands are not registered.
	 */
	MARKINGMENUSSEQUENCER_API void AddBlendSlidersSubMenuEntry(FToolMenuSection& InSection);
}
