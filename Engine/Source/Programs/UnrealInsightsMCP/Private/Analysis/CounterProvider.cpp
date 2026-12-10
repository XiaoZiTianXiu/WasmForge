// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CounterProvider.h"

#include "TraceExport.h"

namespace TraceAnalysisCore
{

void FCounterEditable::InitializeSessionInfo()
{
	// Eager registration mirrors the server's original FInsightsCounter ctor: the counter appears in
	// the info map with its id set even if the trace never sends a name for it.
	FCounterInfo& Info = CounterInfoMap->FindOrAdd(CounterId);
	Info.CounterId = CounterId;
}

void FCounterEditable::SetName(const TCHAR* InName)
{
	Name = InName;
	if (Policy == ERetentionPolicy::RetainInSession)
	{
		CounterInfoMap->FindOrAdd(CounterId).Name = InName;
	}
}

void FCounterEditable::SetGroup(const TCHAR* Group)
{
	// Server keeps the group for its FCounterInfo; the CLI never emitted it.
	if (Policy == ERetentionPolicy::RetainInSession)
	{
		CounterInfoMap->FindOrAdd(CounterId).Group = Group;
	}
}

void FCounterEditable::SetIsFloatingPoint(bool bIsFloatingPoint)
{
	bIsFloat = bIsFloatingPoint;
	if (Policy == ERetentionPolicy::RetainInSession)
	{
		CounterInfoMap->FindOrAdd(CounterId).bIsFloat = bIsFloatingPoint;
	}
}

void FCounterEditable::SetValue(double Time, int64 Value)
{
	if (Policy == ERetentionPolicy::RetainInSession)
	{
		// int64 values are promoted to double in the session store (FCounterSample::Value is double).
		AppendSessionSample(Time, static_cast<double>(Value));
		return;
	}
	EmitStreamValue(Time, ETraceCounterValueType::Type_Int64, Value, 0.0);
}

void FCounterEditable::SetValue(double Time, double Value)
{
	if (Policy == ERetentionPolicy::RetainInSession)
	{
		AppendSessionSample(Time, Value);
		return;
	}
	EmitStreamValue(Time, ETraceCounterValueType::Type_Double, 0, Value);
}

void FCounterEditable::AppendSessionSample(double Time, double Value)
{
	FCounterSample Sample;
	Sample.Time = Time;
	Sample.Value = Value;
	CounterSamples->FindOrAdd(CounterId).Add(Sample);
}

void FCounterEditable::EmitStreamValue(double Time, ETraceCounterValueType ValueType, int64 IntValue, double DoubleValue)
{
	// Count every value first -- NumCounterValues tallies the raw sample count even in summary-only
	// mode, before any filter early-return.
	if (NumCounterValues)
	{
		++(*NumCounterValues);
	}

	if (!Options || Options->bSummaryOnly)
	{
		return;
	}

	if (TimeFilterCallback && !TimeFilterCallback(Time))
	{
		return;
	}

	if (Options && !Options->CounterFilter.IsEmpty() && !Name.Contains(Options->CounterFilter))
	{
		return;
	}

	if (TraceCounterCallback)
	{
		FTraceCounterValue CounterValue;
		CounterValue.Time = Time;
		CounterValue.CounterId = CounterId;
		CounterValue.Name = Name;
		CounterValue.ValueType = ValueType;
		if (ValueType == ETraceCounterValueType::Type_Int64)
		{
			CounterValue.Int64Value = IntValue;
		}
		else
		{
			CounterValue.DoubleValue = DoubleValue;
		}

		TraceCounterCallback(CounterValue);
	}
}

TraceServices::IEditableCounter* FCounterProvider::CreateEditableCounter()
{
	const uint16 NewCounterId = NextCounterId++;
	TUniquePtr<FCounterEditable> Counter = MakeUnique<FCounterEditable>(NewCounterId, Policy);

	if (Policy == ERetentionPolicy::RetainInSession)
	{
		Counter->CounterInfoMap = CounterInfoMap;
		Counter->CounterSamples = CounterSamples;
		Counter->InitializeSessionInfo();
	}
	else
	{
		Counter->Options = Options;
		Counter->TraceCounterCallback = TraceCounterCallback;
		Counter->TimeFilterCallback = TimeFilterCallback;
		Counter->NumCounterValues = NumCounterValues;
	}

	// Spec count is CLI-only (NumCounterSpecs is null for the server); the guard keeps this branch-free.
	if (NumCounterSpecs)
	{
		++(*NumCounterSpecs);
	}

	FCounterEditable* Ptr = Counter.Get();
	Counters.Add(MoveTemp(Counter));
	return Ptr;
}

} // namespace TraceAnalysisCore
