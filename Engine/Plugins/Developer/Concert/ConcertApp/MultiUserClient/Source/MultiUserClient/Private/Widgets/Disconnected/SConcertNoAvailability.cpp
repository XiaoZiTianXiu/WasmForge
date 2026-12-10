// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SConcertNoAvailability.h"

#include "Layout/Visibility.h"
#include "SConcertDiscovery.h"

void SConcertNoAvailability::Construct(const FArguments& InArgs)
{
	ChildSlot
	[
		// Reuse this panel, but only show the message.
		SNew(SConcertDiscovery) 
			.Text(InArgs._Text)
			.ThrobberVisibility(EVisibility::Collapsed)
			.ButtonVisibility(EVisibility::Collapsed)
	];
}
