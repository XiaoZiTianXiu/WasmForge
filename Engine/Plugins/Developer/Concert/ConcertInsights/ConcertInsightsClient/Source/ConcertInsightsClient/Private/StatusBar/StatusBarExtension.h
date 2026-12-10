// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::ConcertInsightsClient
{
	class FClientTraceControls;
	
	/** Adds a sub-menu to the Multi User status bar. */
	void ExtendMultiUserStatusBarWithInsights(FClientTraceControls& Controls);
}

