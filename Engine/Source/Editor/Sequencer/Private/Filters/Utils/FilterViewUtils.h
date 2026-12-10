// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/SlateDelegates.h"
#include "Templates/SharedPointerFwd.h"

class SComboButton;
class ISequencerTrackFilters;

namespace UE::Sequencer
{
/** Opens a dialog for saving the current filter set as a custom text filter. */
void OpenDialog_SaveCurrentFilterSetAsCustomTextFilter(const TSharedRef<ISequencerTrackFilters>& InFilterBar);

/** Opens a dialog that helps the user for creating custom text expressions. */
void OpenDialog_TextExpressionHelp(const TSharedRef<ISequencerTrackFilters>& InFilterBar);

/** @return Combo button for adding filters to ISequencerTrackFilters. */
TSharedRef<SComboButton> MakeAddFilterButton(
	const TSharedRef<ISequencerTrackFilters>& InTrackFilters,
	FOnGetContent InGetMenuContent
	);
}

