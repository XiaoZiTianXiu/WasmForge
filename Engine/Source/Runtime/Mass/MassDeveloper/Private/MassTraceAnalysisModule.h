// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if UE_MASS_TRACE_ANALYSIS_ENABLED

#include "TraceServices/ModuleService.h"

namespace UE::Mass::Trace
{
/**
 *  Class to create and register the Analyzer and Provider for MassTrace events.
 */
class FAnalysisModule : public TraceServices::IModule
{
protected:
	//~ Begin TraceServices::IModule interface
	virtual void GetModuleInfo(TraceServices::FModuleInfo& OutModuleInfo) override;
	virtual void GetLoggers(TArray<const TCHAR*>& OutLoggers) override;
	virtual void OnAnalysisBegin(TraceServices::IAnalysisSession& Session) override;
	//~ End TraceServices::IModule interface
};

} // namespace UE::Mass::Trace

#endif // UE_MASS_TRACE_ANALYSIS_ENABLED
