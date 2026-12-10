// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SAvaRundownChannelStatusList.h"
#include "AvaMediaDefines.h"
#include "Broadcast/AvaBroadcast.h"
#include "Misc/EnumClassFlags.h"
#include "SAvaRundownChannelStatus.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/Layout/SWrapBox.h"
#include "UObject/NameTypes.h"

void SAvaRundownChannelStatusList::Construct(const FArguments& InArgs)
{
	BroadcastWeak = UAvaBroadcast::GetBroadcast();
	
	check(BroadcastWeak.IsValid());
	
	BroadcastWeak->AddChangeListener(FOnAvaBroadcastChanged::FDelegate::CreateSP(this
		, &SAvaRundownChannelStatusList::OnBroadcastChanged));
	
	ChildSlot
	[
		SAssignNew(WrapBox, SWrapBox)
		.UseAllottedSize(true)
		.HAlign(EHorizontalAlignment::HAlign_Center)
	];

	RefreshList();
}

SAvaRundownChannelStatusList::~SAvaRundownChannelStatusList()
{
	if (BroadcastWeak.IsValid())
	{
		BroadcastWeak->RemoveChangeListener(this);
	}
}

void SAvaRundownChannelStatusList::RefreshList()
{
	UAvaBroadcast* const Broadcast = BroadcastWeak.Get();
	
	if (!Broadcast || !WrapBox.IsValid())
	{
		return;
	}

	WrapBox->ClearChildren();

	const TArray<FAvaBroadcastOutputChannel*>& Channels = Broadcast->GetCurrentProfile().GetChannels();
	
	for (const FAvaBroadcastOutputChannel* Channel : Channels)
	{
		WrapBox->AddSlot()
			[
				SNew(SAvaRundownChannelStatus, *Channel)
			];
	}
}

void SAvaRundownChannelStatusList::OnBroadcastChanged(EAvaBroadcastChange InChange)
{
	if (EnumHasAnyFlags(InChange, EAvaBroadcastChange::CurrentProfile
		| EAvaBroadcastChange::ChannelGrid
		| EAvaBroadcastChange::ChannelRename))
	{
		RefreshList();
	}
}
