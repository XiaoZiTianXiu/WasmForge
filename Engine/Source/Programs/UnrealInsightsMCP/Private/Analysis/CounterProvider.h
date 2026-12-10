// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Templates/Function.h"
#include "Templates/UniquePtr.h"
#include "TraceServices/Model/Counters.h"

#include "RetentionPolicy.h"

#include "SessionRecords.h"
#include "StreamRecords.h"

// Forward-declared: this header only holds a pointer.
struct FTraceExportOptions;

namespace TraceAnalysisCore
{

/**
 * Single IEditableCounterProvider + IEditableCounter serving both frontends. It receives decoded
 * counter specs / samples from TraceServices' counters analyzer.
 *
 * The creation surface (sequential counter-id assignment) is shared. The value sink diverges on the
 * single ERetentionPolicy axis:
 *
 *   RetainInSession (server): every sample is written as a typed FCounterSample straight into the
 *     session-owned map (int64 promoted to double), and name/group/float flags land in the session's
 *     FCounterInfo. No filtering; the MCP tools query the maps afterwards.
 *   StreamAndEmit (CLI): each sample increments NumCounterValues, then passes the -summary / time /
 *     counter-name filters before a typed FTraceCounterValue is streamed through TraceCounterCallback
 *     (which the CLI analyzer emits as JSONL through the output sink). The int64-vs-double type is
 *     preserved on the wire.
 */
class FCounterEditable : public TraceServices::IEditableCounter
{
public:
	FCounterEditable(uint16 InCounterId, ERetentionPolicy InPolicy)
		: Policy(InPolicy)
		, CounterId(InCounterId)
	{
	}

	// RetainInSession destination (server); wired by the provider on creation.
	// Session-owned maps; this counter holds pointers, so the session must outlive it.
	TMap<uint16, FCounterInfo>* CounterInfoMap = nullptr;
	TMap<uint16, TArray<FCounterSample>>* CounterSamples = nullptr;

	// StreamAndEmit destination (CLI); wired by the provider on creation.
	const FTraceExportOptions* Options = nullptr;
	TFunction<void(const FTraceCounterValue&)> TraceCounterCallback;
	TFunction<bool(double)> TimeFilterCallback;
	uint64* NumCounterValues = nullptr;

	// Register this counter's FCounterInfo entry in the session map. RetainInSession only; called by
	// the provider immediately after wiring so the counter appears even if SetName is never called.
	void InitializeSessionInfo();

	// IEditableCounter -- base interface documents semantics.
	virtual void SetName(const TCHAR* InName) override;
	virtual void SetGroup(const TCHAR* Group) override;
	virtual void SetDescription(const TCHAR* Description) override {}
	virtual void SetIsFloatingPoint(bool bIsFloatingPoint) override;
	virtual void SetIsResetEveryFrame(bool bInIsResetEveryFrame) override {}
	virtual void SetDisplayHint(TraceServices::ECounterDisplayHint DisplayHint) override {}
	virtual void AddValue(double Time, int64 Value) override
	{
		SetValue(Time, Value);
	}
	virtual void SetValue(double Time, int64 Value) override;
	virtual void AddValue(double Time, double Value) override
	{
		SetValue(Time, Value);
	}
	virtual void SetValue(double Time, double Value) override;

private:
	// RetainInSession: append one typed sample into the session map (int64 already promoted to double).
	void AppendSessionSample(double Time, double Value);

	// StreamAndEmit: count, filter (-summary / time / name), then stream a typed FTraceCounterValue.
	void EmitStreamValue(double Time, ETraceCounterValueType ValueType, int64 IntValue, double DoubleValue);

	const ERetentionPolicy Policy;
	uint16 CounterId = 0;
	FString Name;
	bool bIsFloat = false;
};

class FCounterProvider : public TraceServices::IEditableCounterProvider
{
public:
	explicit FCounterProvider(ERetentionPolicy InPolicy)
		: Policy(InPolicy)
	{
	}

	// RetainInSession destination (server); wired by the session before analysis. Session-owned maps
	// -- the session must outlive this provider.
	TMap<uint16, FCounterInfo>* CounterInfoMap = nullptr;
	TMap<uint16, TArray<FCounterSample>>* CounterSamples = nullptr;

	// StreamAndEmit destination (CLI); wired by TraceExport.cpp before analysis.
	const FTraceExportOptions* Options = nullptr;
	TFunction<void(const FTraceCounterValue&)> TraceCounterCallback;
	TFunction<bool(double)> TimeFilterCallback;
	uint64* NumCounterSpecs = nullptr;
	uint64* NumCounterValues = nullptr;

	// IEditableCounterProvider -- base interface documents semantics.
	virtual const TraceServices::ICounter* GetCounter(TraceServices::IEditableCounter* EditableCounter) override
	{
		return nullptr;
	}
	virtual TraceServices::IEditableCounter* CreateEditableCounter() override;
	virtual void AddCounter(const TraceServices::ICounter* Counter) override {}

private:
	const ERetentionPolicy Policy;
	uint16 NextCounterId = 0;
	TArray<TUniquePtr<FCounterEditable>> Counters;
};

} // namespace TraceAnalysisCore
