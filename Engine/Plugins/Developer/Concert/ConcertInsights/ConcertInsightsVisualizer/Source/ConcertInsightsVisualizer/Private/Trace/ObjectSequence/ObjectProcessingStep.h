// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::ConcertInsightsVisualizer
{
	/** Nested under FObjectNetworkScope. Describes what an endpoint spent CPU time on while processing an object in a sequence. */
	struct FObjectProcessingStep
	{
		/** Name of the processing step */
		const TCHAR* EventName;
	};
}