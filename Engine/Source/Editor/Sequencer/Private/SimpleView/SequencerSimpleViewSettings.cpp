// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SimpleView/SequencerSimpleViewSettings.h"

bool USequencerSimpleViewSettings::HasFullViewTabWellRestore() const
{
	return FullViewTabWellRestoreState != ESimpleViewTabWellRestoreState::Unset;
}

bool USequencerSimpleViewSettings::GetFullViewTabWellRestoreHidden() const
{
	return FullViewTabWellRestoreState == ESimpleViewTabWellRestoreState::Hidden;
}

void USequencerSimpleViewSettings::SetFullViewTabWellRestore(const bool bInHidden)
{
	const ESimpleViewTabWellRestoreState NewRestoreState = bInHidden
		? ESimpleViewTabWellRestoreState::Hidden : ESimpleViewTabWellRestoreState::Visible;
	if (FullViewTabWellRestoreState != NewRestoreState)
	{
		FullViewTabWellRestoreState = NewRestoreState;
		SaveConfig();
	}
}

void USequencerSimpleViewSettings::ClearFullViewTabWellRestore()
{
	if (FullViewTabWellRestoreState != ESimpleViewTabWellRestoreState::Unset)
	{
		FullViewTabWellRestoreState = ESimpleViewTabWellRestoreState::Unset;
		SaveConfig();
	}
}

bool USequencerSimpleViewSettings::IsTabWellHidden() const
{
	return bSimpleViewTabWellHidden;
}

void USequencerSimpleViewSettings::SetTabWellHidden(const bool bInHidden)
{
	if (bSimpleViewTabWellHidden != bInHidden)
	{
		bSimpleViewTabWellHidden = bInHidden;
		SaveConfig();
	}
}
