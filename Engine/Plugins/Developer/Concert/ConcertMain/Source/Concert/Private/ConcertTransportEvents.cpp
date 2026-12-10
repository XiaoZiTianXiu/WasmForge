// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConcertTransportEvents.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ConcertTransportEvents)

namespace ConcertTransportEvents
{
	FConcertTransportLoggingEnabledChanged& OnConcertTransportLoggingEnabledChangedEvent()
	{
		static FConcertTransportLoggingEnabledChanged Instance;
		return Instance;
	}
	
	FConcertClientLogEvent& OnConcertClientLogEvent()
	{
		static FConcertClientLogEvent Instance;
		return Instance;
	}

	FConcertServerLogEvent& OnConcertServerLogEvent()
	{
		static FConcertServerLogEvent Instance;
		return Instance;
	}
}

