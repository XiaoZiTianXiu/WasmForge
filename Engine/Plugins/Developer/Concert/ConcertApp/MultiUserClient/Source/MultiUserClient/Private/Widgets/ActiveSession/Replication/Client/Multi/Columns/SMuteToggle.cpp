// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SMuteToggle.h"

#include "MultiUserReplicationStyle.h"
#include "Replication/Muting/MuteChangeTracker.h"

#include "Styling/SlateTypes.h"
#include "Widgets/Input/SCheckBox.h"

#define LOCTEXT_NAMESPACE "SMuteToggle"

namespace UE::MultiUserClient::Replication
{
	void SMuteToggle::Construct(const FArguments& InArgs, FSoftObjectPath InObjectPath, FMuteChangeTracker& InMuteChangeTracker)
	{
		ObjectPath = InObjectPath;
		MuteChangeTracker = &InMuteChangeTracker;
		ChildSlot
		[
			SNew(SCheckBox)
			.IsChecked(this, &SMuteToggle::IsMuted)
			.Visibility(this, &SMuteToggle::GetMuteVisibility)
			.ToolTipText(this, &SMuteToggle::GetToolTipText)
			.OnCheckStateChanged(this, &SMuteToggle::OnCheckboxStateChanged)
			.Style(FMultiUserReplicationStyle::Get(), TEXT("AllClients.MuteToggle.Style"))
		];
	}

	ECheckBoxState SMuteToggle::IsMuted() const
	{
		return MuteChangeTracker->IsMuted(ObjectPath)
			? ECheckBoxState::Checked
			: ECheckBoxState::Unchecked;
	}

	EVisibility SMuteToggle::GetMuteVisibility() const
	{
		return MuteChangeTracker->CanChangeMuteState(ObjectPath)
			? EVisibility::Visible
			: EVisibility::Hidden;
	}

	FText SMuteToggle::GetToolTipText() const
	{
		if (!MuteChangeTracker->CanChangeMuteState(ObjectPath))
		{
			return LOCTEXT("Mute.ToolTip.CannotMute", "Assign some properties to this object or a child object first.");
		}
		
		return MuteChangeTracker->IsMuted(ObjectPath)
			? LOCTEXT("Mute.ToolTip.Muted", "Paused. Press to resume replication.")
			: LOCTEXT("Mute.ToolTip.Unmuted", "Replicating. Press to pause replication.");
	}

	void SMuteToggle::OnCheckboxStateChanged(ECheckBoxState)
	{
		MuteChangeTracker->ToggleMuteState(ObjectPath);
	}
}

#undef LOCTEXT_NAMESPACE