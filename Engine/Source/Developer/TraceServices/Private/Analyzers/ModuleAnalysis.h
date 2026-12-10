// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreTypes.h"
#include "Trace/Analyzer.h"

namespace TraceServices
{

class IAnalysisSession;
class IModuleAnalysisProvider;

class FModuleAnalyzer
	: public UE::Trace::IAnalyzer
{
public:
	FModuleAnalyzer(IAnalysisSession& Session);
	virtual void OnAnalysisBegin(const FOnAnalysisContext& Context) override;
	virtual void OnAnalysisEnd() override;
	virtual bool OnEvent(uint16 RouteId, EStyle Style, const FOnEventContext& Context) override;

private:
	uint64 GetBaseAddress(const FEventData& EventData) const;

private:
	IAnalysisSession& Session;
	IModuleAnalysisProvider* Provider;
	uint8 ModuleBaseShift;
};

} // namespace TraceServices
