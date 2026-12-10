// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RewindDebugger/UAFTrace.h"

#if UAF_TRACE_ENABLED

#include "CoreMinimal.h"
#include "UAFLayeringProvider.h"
#include "Trace/Analyzer.h"

class FUAFProvider;
namespace TraceServices { class IAnalysisSession; }

class FUAFLayeringAnalyzer : public UE::Trace::IAnalyzer
{
public:
	FUAFLayeringAnalyzer(TraceServices::IAnalysisSession& InSession, FUAFLayeringProvider& InProvider);

	virtual void OnAnalysisBegin(const FOnAnalysisContext& Context) override;
	virtual void OnAnalysisEnd() override {}
	virtual bool OnEvent(uint16 RouteId, EStyle Style, const FOnEventContext& Context) override;

private:
	enum : uint16
	{
		RouteId_LayerState
	};

	TraceServices::IAnalysisSession& Session;
	FUAFLayeringProvider& Provider;
};

#endif // UAF_TRACE_ENABLED
