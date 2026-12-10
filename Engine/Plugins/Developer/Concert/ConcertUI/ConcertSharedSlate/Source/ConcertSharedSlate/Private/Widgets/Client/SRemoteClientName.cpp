// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/Client/SRemoteClientName.h"

#include "Widgets/Client/SClientName.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SLocalClientName"

namespace UE::ConcertSharedSlate
{
	void SRemoteClientName::Construct(const FArguments& InArgs)
	{
		ClientDisplayInfo = InArgs._DisplayInfo;
		
		ChildSlot
		[
			SNew(SClientName)
			.ClientInfo(this, &SRemoteClientName::GetClientInfo)
			.DisplayAvatarColor(InArgs._DisplayAvatarColor)
			.HighlightText(InArgs._HighlightText)
			.Font(InArgs._Font)
		];
	}

	TOptional<FConcertClientInfo> SRemoteClientName::GetClientInfo() const
	{
		const TOptional<FConcertClientInfo> NewInfo = ClientDisplayInfo.IsBound()
			? ClientDisplayInfo.Get()
			: TOptional<FConcertClientInfo>{};
					
		if (NewInfo)
		{
			LastKnownClientInfo = NewInfo;
		}
		return LastKnownClientInfo;
	}
}

#undef LOCTEXT_NAMESPACE