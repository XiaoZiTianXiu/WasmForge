// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

// TraceServices
#include "TraceServices/Model/AllocationsProvider.h"
#include "TraceServices/Model/Memory.h"

// TraceInsights
#include "ViewModels/MemoryExporter.h"

namespace UE::Insights::MemoryProfiler
{

DECLARE_LOG_CATEGORY_EXTERN(LogMemoryCommandParser, Log, All);

class FMemoryExportCommandParser
{
public:
	typedef TraceServices::IAllocationsProvider::EQueryRule EQueryRule;

public:
	FMemoryExportCommandParser();
	~FMemoryExportCommandParser() {}

	bool ParseParameters(const TCHAR* Cmd, FOutputDevice& Ar);
	bool ValidateParameters(const FMemoryExporter& Exporter);

	// Getters
	const FString& GetRuleName() const { return RuleName; }
	uint32 GetRuleNumTimeMarkers() const { return TraceServices::GetQueryRuleNumTimeMarkers(RuleEnum); }
	const EQueryRule GetRuleEnum() const { return RuleEnum; }
	const FString& GetOutputPathName() const { return OutputPath; }
	const FString& GetBookmarkA() const { return BookmarkA; }
	const FString& GetBookmarkB() const { return BookmarkB; }
	const FString& GetBookmarkC() const { return BookmarkC; }
	const FString& GetBookmarkD() const { return BookmarkD; }
	double GetTimeA() const { return TimeA; }
	double GetTimeB() const { return TimeB; }
	double GetTimeC() const { return TimeC; }
	double GetTimeD() const { return TimeD; }
	int32 GetMaxResults() const { return MaxResults; }
	const FString& GetColumns() const { return Columns; }

private:
	bool ValidateTimeParameters(
		EQueryRule Rule,
		uint32 TimeMarkerId,
		const FString& Bookmark,
		double& Time,
		const TCHAR* TimeName,
		const FMemoryExporter& Exporter);

	static FString GetAllRulesString();

private:
	FString RuleName;
	EQueryRule RuleEnum;
	FString OutputPath;
	FString BookmarkA, BookmarkB, BookmarkC, BookmarkD;
	double TimeA, TimeB, TimeC, TimeD;
	int32 MaxResults;
	FString Columns;
};

} // namespace UE::Insights::MemoryProfiler