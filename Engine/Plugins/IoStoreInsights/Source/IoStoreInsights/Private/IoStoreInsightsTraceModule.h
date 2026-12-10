// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "TraceServices/ModuleService.h"
#include "ViewModels/IoStoreInsightsTimingViewExtender.h"

namespace UE::IoStoreInsights
{
	class FIoStoreInsightsTraceModule : public TraceServices::IModule
	{
	public:
		virtual ~FIoStoreInsightsTraceModule() = default;

		// TraceServices::IModule interface
		virtual void GetModuleInfo(TraceServices::FModuleInfo& OutModuleInfo) override;
		virtual void OnAnalysisBegin(TraceServices::IAnalysisSession& Session) override;
		virtual void GetLoggers(TArray<const TCHAR *>& OutLoggers) override;
		virtual void GenerateReports(const TraceServices::IAnalysisSession& Session, const TCHAR* CmdLine, const TCHAR* OutputDirectory) override;
		virtual const TCHAR* GetCommandLineArgument() override { return TEXT("iostoretrace"); }

	private:
		static FName ModuleName;
	};

} // namespace UE::IoStoreInsights
