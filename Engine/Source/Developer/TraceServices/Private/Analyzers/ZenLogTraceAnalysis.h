// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Trace/Analyzer.h"

namespace TraceServices
{

class IAnalysisSession;
class FLogProvider;

// Routes the ZenLog.* trace events (see zen/src/zencore/logging/tracelog.cpp)
// into the shared FLogProvider. Zen's events parallel UE's built-in Logging.*
// ones but carry fmt-style format templates ("{}"/"{:spec}") and a distinct
// argument-blob encoding, so the printf-based pipeline in FLogTraceAnalyzer
// can't render them. This analyzer pre-renders each message with libfmt at
// analyze time and hands the finished text to the provider, so the Insights
// log views see zen messages alongside printf ones with no UI-side changes.
class FZenLogTraceAnalyzer
	: public UE::Trace::IAnalyzer
{
public:
	FZenLogTraceAnalyzer(IAnalysisSession& Session, FLogProvider& LogProvider);
	virtual void OnAnalysisBegin(const FOnAnalysisContext& Context) override;
	virtual void OnAnalysisEnd() override;
	virtual bool OnEvent(uint16 RouteId, EStyle Style, const FOnEventContext& Context) override;

private:
	enum : uint16
	{
		RouteId_Category,
		RouteId_MessageSpec,
		RouteId_Message,
	};

	// A zen-emitted message that arrived before its MessageSpec. The printf
	// path in FLogProvider handles this via MissingLogPoints + re-render on
	// spec arrival, but that re-render goes through FFormatArgsHelper (printf
	// decoder) and would corrupt fmt-encoded args. We re-render here instead
	// once the matching spec lands.
	struct FPendingMessage
	{
		double Time;
		TArray<uint8> ArgBlob;
	};

	IAnalysisSession& Session;
	FLogProvider& LogProvider;

	// LogPoint -> owned ANSI copy of the fmt template. Kept separate from the
	// TCHAR version stored in FLogMessageSpec so the rendering hot path doesn't
	// re-convert on every message. ANSI matches what tracelog.cpp emits.
	TMap<uint64, TArray<ANSICHAR>> FormatStringByLogPoint;

	TMap<uint64, TArray<FPendingMessage>> PendingByLogPoint;

	uint64 MessageCount = 0;
	uint64 PendingFlushCount = 0;
	uint64 UnresolvedCount = 0;
};

} // namespace TraceServices
