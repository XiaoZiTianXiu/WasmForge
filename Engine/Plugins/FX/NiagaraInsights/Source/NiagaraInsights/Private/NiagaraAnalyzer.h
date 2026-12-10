// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Trace/Analyzer.h"

namespace TraceServices { class IAnalysisSession; }

namespace UE::NiagaraInsights
{

class FNiagaraProvider;

class FNiagaraAnalyzer : public UE::Trace::IAnalyzer
{
public:
	FNiagaraAnalyzer(TraceServices::IAnalysisSession& InSession, FNiagaraProvider& InProvider);

	virtual void OnAnalysisBegin(const FOnAnalysisContext& Context) override;
	virtual void OnAnalysisEnd() override {}
	virtual bool OnEvent(uint16 RouteId, EStyle Style, const FOnEventContext& Context) override;

private:
	enum : uint16
	{
		RouteId_SystemPerformance_GT,
		RouteId_SystemPerformance_RT,

		RouteId_ComponentActivate,
		RouteId_ComponentDeactivate,
		RouteId_ComponentComplete,

		RouteId_DataChannelPublish,
		RouteId_DataChannelWrite,
	};

	TraceServices::IAnalysisSession&	Session;
	FNiagaraProvider&					Provider;
};

} //namespace UE::NiagaraInsights
