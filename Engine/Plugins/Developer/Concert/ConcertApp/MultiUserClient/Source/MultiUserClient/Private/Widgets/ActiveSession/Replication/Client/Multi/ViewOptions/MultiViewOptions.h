// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"

namespace UE::MultiUserClient::Replication
{
	/** The view options for the SMultiClientView. */
	class FMultiViewOptions
	{
	public:

		bool ShouldShowOfflineClients() const { return bShowOfflineClients; }
		void SetShouldShowOfflineClients(bool bValue)
		{
			if (bShowOfflineClients != bValue)
			{
				bShowOfflineClients = bValue;
				OnOptionsChangedDelegate.Broadcast();
			}
		}
		void ToggleShouldShowOfflineClients() { SetShouldShowOfflineClients(!ShouldShowOfflineClients()); }

		/** Broadcasts when a view option changes. */
		FSimpleMulticastDelegate& OnOptionsChanged() { return OnOptionsChangedDelegate; }
		
	private:

		/** Whether offline clients should be shown. */
		bool bShowOfflineClients = true;

		/** Broadcasts when a view option changes. */
		FSimpleMulticastDelegate OnOptionsChangedDelegate;
	};
}

