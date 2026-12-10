// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once 

#include "Modules/ModuleInterface.h"
#include "Logging/LogMacros.h"
#include "Logging/LogVerbosity.h"

#define UE_API HTTPINSIGHTS_API

UE_API DECLARE_LOG_CATEGORY_EXTERN(LogHttpInsights, Log, All);

namespace UE::HttpInsights
{

////////////////////////////////////////////////////////////////////////////////////////////////////
class IHttpInsightsModule
	: public IModuleInterface
{
public:
};

} // namespace UE:HttpInsights

#undef UE_API
