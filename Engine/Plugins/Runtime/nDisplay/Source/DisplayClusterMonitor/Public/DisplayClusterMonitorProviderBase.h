// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DisplayClusterMonitorTypes.h"
#include "DisplayClusterMonitorMessenger.h"


namespace UE::nDisplay::Monitor
{
	class FDCMessenger;

	/**
	 * Base class for cluster observable providers
	 */
	class DISPLAYCLUSTERMONITOR_API FDisplayClusterMonitorProviderBase
	{
	public:

		FDisplayClusterMonitorProviderBase();
		virtual ~FDisplayClusterMonitorProviderBase() = default;

	public:

		/** Start provider activity */
		virtual bool Start();

		/** Stop provider activity */
		virtual void Stop();

		/**
		 * Get messenger name to use during messenger initialization
		 * 
		 * @return - Messenger name
		 */
		virtual FString GetMessengerName() const = 0;

	protected:

		/** The Message Bus messenger */
		TUniquePtr<FDCMessenger> Messenger;
	};
}
