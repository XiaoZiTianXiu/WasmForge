// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConcertServerTabs.h"
#include "UObject/NameTypes.h"

FName ConcertServerTabs::GetSessionBrowserTabId()
{
	static FName SessionBrowserTabId("SessionBrowserTabId");
	return SessionBrowserTabId;
}

FName ConcertServerTabs::GetClientsTabID()
{
	static FName ClientsTabID("ClientsTabID");
	return ClientsTabID;
}
