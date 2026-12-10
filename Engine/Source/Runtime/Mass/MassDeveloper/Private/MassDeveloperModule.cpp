// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Features/IModularFeatures.h"
#include "Modules/ModuleManager.h"

#if UE_MASS_TRACE_ANALYSIS_ENABLED
#include "MassTraceAnalysisModule.h"
#include "TraceServices/ModuleService.h"
#endif // UE_MASS_TRACE_ANALYSIS_ENABLED

/**
 * Class to create and register the Analyzer and Provider for MassTrace.
 * Implements both a plugin module and the TraceServices::IModule modular feature.
 */
class FMassDeveloperModule : public IModuleInterface
{
protected:
	//~ Begin IModuleInterface interface
	virtual void StartupModule() override
	{
#if UE_MASS_TRACE_ANALYSIS_ENABLED
		IModularFeatures::Get().RegisterModularFeature(TraceServices::ModuleFeatureName, &MassAnalysisModule);
#endif
	}

	virtual void ShutdownModule() override
	{
#if UE_MASS_TRACE_ANALYSIS_ENABLED
		IModularFeatures::Get().UnregisterModularFeature(TraceServices::ModuleFeatureName, &MassAnalysisModule);
#endif
	}
	//~ End IModuleInterface interface

private:
#if UE_MASS_TRACE_ANALYSIS_ENABLED
	UE::Mass::Trace::FAnalysisModule MassAnalysisModule;
#endif
};
IMPLEMENT_MODULE(FMassDeveloperModule, MassDeveloper);
