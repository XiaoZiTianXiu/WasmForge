// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

namespace TraceServices
{

class IAnalysisService;
class IModuleService;

} // namespace TraceServices

class ITraceServicesModule
	: public IModuleInterface
{
public:
	virtual TSharedPtr<TraceServices::IAnalysisService> GetAnalysisService() = 0;
	virtual TSharedPtr<TraceServices::IModuleService> GetModuleService() = 0;
	virtual TSharedPtr<TraceServices::IAnalysisService> CreateAnalysisService() = 0;
	virtual TSharedPtr<TraceServices::IModuleService> CreateModuleService() = 0;

	virtual ~ITraceServicesModule() = default;
};
