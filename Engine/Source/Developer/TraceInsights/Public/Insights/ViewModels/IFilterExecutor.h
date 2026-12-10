// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// TraceInsightsCore
#include "InsightsCore/Filter/ViewModels/IFilterExecutor.h"

// TraceInsights
#include "Insights/Config.h"

#if UE_INSIGHTS_BACKWARD_COMPATIBILITY_UE54
namespace Insights { using IFilterExecutor = UE::Insights::IFilterExecutor; }
#endif
