// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/DelegateCombinations.h"

// TraceInsights
#include "Insights/IUnrealInsightsModule.h"

namespace Insights
{

////////////////////////////////////////////////////////////////////////////////////////////////////

/** Interface for an Insights manager. */
class IInsightsManager : public IInsightsComponent
{
public:
	/** The event to execute when the session has changed. */
	DECLARE_MULTICAST_DELEGATE(FSessionChangedEvent);
	virtual FSessionChangedEvent& GetSessionChangedEvent() = 0;

	/** The event to execute when session analysis is complete. */
	DECLARE_MULTICAST_DELEGATE(FSessionAnalysisCompletedEvent);
	virtual FSessionAnalysisCompletedEvent& GetSessionAnalysisCompletedEvent() = 0;
};

////////////////////////////////////////////////////////////////////////////////////////////////////

} // namespace Insights
