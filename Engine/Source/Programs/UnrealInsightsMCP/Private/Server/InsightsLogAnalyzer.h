// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Trace/Analyzer.h"

struct FLogEntry;

/**
 * Custom IAnalyzer for Logging trace events (LogCategory, LogMessageSpec, LogMessage).
 * Decodes format strings and their arguments into fully formatted log messages and
 * appends them to the session-owned log array.
 */
class FInsightsLogAnalyzer : public UE::Trace::IAnalyzer
{
public:
	/**
	 * @param InLogMessages Session-owned log-entry array that this analyzer appends to.
	 */
	FInsightsLogAnalyzer(TArray<FLogEntry>& InLogMessages);

	// UE::Trace::IAnalyzer -- base interface documents semantics.
	virtual void OnAnalysisBegin(const FOnAnalysisContext& Context) override;
	virtual bool OnEvent(uint16 RouteId, EStyle Style, const FOnEventContext& Context) override;

private:
	static constexpr uint16 RouteId_LogCategory = 0;
	static constexpr uint16 RouteId_LogMessageSpec = 1;
	static constexpr uint16 RouteId_LogMessage = 2;

	struct FLogCategory
	{
		FString Name;
		uint8 DefaultVerbosity = 0;
	};

	struct FLogMessageSpec
	{
		uint64 CategoryPointer = 0;
		FString FormatString;
		FString File;
		int32 Line = 0;
		uint8 Verbosity = 0;
	};

	TMap<uint64, FLogCategory> Categories;   // keyed by CategoryPointer
	TMap<uint64, FLogMessageSpec> Specs;      // keyed by LogPoint
	TArray<FLogEntry>& LogMessagesRef;
};
