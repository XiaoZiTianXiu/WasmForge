// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveDebugTracker.h"

#include "Algo/BinarySearch.h"
#include "Containers/ArrayView.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/World.h"
#include "Hash/CityHash.h"
#include "LiveDebugTrackerStats.h"
#include "LiveDebugViewEvaluator.h"

namespace UE::LiveDebugView
{

namespace Private
{

/** The table is rebuilt at most this often, however fast the metrics are sampled. */
constexpr double TableRebuildSeconds = 0.1;

/** Index of the first value at or after OldestTime; Values are in time order. */
template <typename TimedType>
int32 FirstInWindow(const TArray<TimedType>& Values, double OldestTime)
{
	return Algo::LowerBoundBy(Values, OldestTime, &TimedType::Time);
}

/**
 * Drops values older than OldestTime once they're a quarter of the array, so each value is moved a bounded number of
 * times rather than the whole array shifting every sample. Readers skip the rest with FirstInWindow.
 */
template <typename TimedType>
void PruneOlderThan(TArray<TimedType>& Values, double OldestTime)
{
	const int32 FirstKept = FirstInWindow(Values, OldestTime);
	if (FirstKept == Values.Num())
	{
		Values.Reset();
	}
	else if (FirstKept > 0 && FirstKept * 4 >= Values.Num())
	{
		Values.RemoveAt(0, FirstKept, EAllowShrinking::No);
	}
}

/** Long text is cut to display length before it's kept for each row and metric. */
FValue TruncateForKeeping(FValue Value)
{
	const FString* Text = Value.TryGetString();
	return Text != nullptr && Text->Len() > MaxDisplayStringLength ? FValue::MakeString(TruncateForDisplay(*Text)) : Value;
}

TSharedPtr<FJsonValue> VariablesToJson(const TMap<FString, FValue>& Variables, const FString& Name, bool bAlive, bool bSelected)
{
	TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
	Object->SetStringField(TEXT("_object"), Name);
	Object->SetBoolField(TEXT("_alive"), bAlive);
	Object->SetBoolField(TEXT("_selected"), bSelected);
	for (const TPair<FString, FValue>& Variable : Variables)
	{
		Object->SetField(Variable.Key, Variable.Value.ToJson());
	}
	return MakeShared<FJsonValueObject>(Object);
}

const TCHAR* const TotalRowName = TEXT("TOTAL");

const TCHAR* const CountSuffixes[] = { TEXT(""), TEXT("_total"), TEXT("_rate"), TEXT("_ago"), TEXT("_amount") };
const TCHAR* const SampleSuffixes[] = { TEXT(""), TEXT("_min"), TEXT("_mean"), TEXT("_max"), TEXT("_p95") };
const TCHAR* const SampleStatSuffixes[] = { TEXT("_min"), TEXT("_mean"), TEXT("_max"), TEXT("_p95") };
const TCHAR* const HistorySuffixes[] = { TEXT(""), TEXT("_history"), TEXT("_changes"), TEXT("_ago") };

/** ASCII so the canvas font can draw it. */
const TCHAR* const HistorySeparator = TEXT(" > ");

TArrayView<const TCHAR* const> GetStatSuffixes(EMetricKind Kind)
{
	switch (Kind)
	{
	case EMetricKind::Sample:
		return SampleSuffixes;
	case EMetricKind::History:
		return HistorySuffixes;
	default:
		return CountSuffixes;
	}
}

} // namespace Private

FTracker::FTracker(FTrackerSpec InSpec, double InStartTime)
	: Spec(MoveTemp(InSpec))
	, Errors(MakeUnique<TrackerStats::FRecentErrors>())
	, StartTime(InStartTime)
{
	for (const FMetricSpec& Metric : Spec.Metrics)
	{
		if (Metric.Kind == EMetricKind::Count)
		{
			StatFormats.Add(Metric.Name, TEXT("%d"));
			StatFormats.Add(Metric.Name + TEXT("_total"), TEXT("%d"));
			StatFormats.Add(Metric.Name + TEXT("_rate"), TEXT("%.1f/min"));
			StatFormats.Add(Metric.Name + TEXT("_ago"), TEXT("%.1fs"));
			StatFormats.Add(Metric.Name + TEXT("_amount"), Metric.Format.IsEmpty() ? TEXT("%.1f") : Metric.Format);
		}
		else if (Metric.Kind == EMetricKind::History)
		{
			// The values themselves are formatted once, when recorded.
			StatFormats.Add(Metric.Name + TEXT("_changes"), TEXT("%d"));
			StatFormats.Add(Metric.Name + TEXT("_ago"), TEXT("%.1fs"));
		}
		else
		{
			for (const TCHAR* Suffix : Private::SampleSuffixes)
			{
				StatFormats.Add(Metric.Name + Suffix, Metric.Format.IsEmpty() ? TEXT("%.2f") : Metric.Format);
			}
		}
	}
	for (const FComputedSpec& Computed : Spec.Computed)
	{
		StatFormats.Add(Computed.Name, Computed.Format);
	}

	if (!Spec.ShowColumns.IsEmpty())
	{
		// Each column is formatted for every row, so a repeated one is shown once.
		for (const FString& Column : Spec.ShowColumns)
		{
			Columns.AddUnique(Column);
		}
	}
	else
	{
		for (const FMetricSpec& Metric : Spec.Metrics)
		{
			if (Metric.Kind == EMetricKind::Count)
			{
				Columns.Append({ Metric.Name, Metric.Name + TEXT("_total"), Metric.Name + TEXT("_rate") });
			}
			else if (Metric.Kind == EMetricKind::History)
			{
				Columns.Append({ Metric.Name + TEXT("_history"), Metric.Name + TEXT("_ago") });
			}
			else
			{
				Columns.Append({ Metric.Name, Metric.Name + TEXT("_min"), Metric.Name + TEXT("_mean"), Metric.Name + TEXT("_max") });
			}
		}
		for (const FComputedSpec& Computed : Spec.Computed)
		{
			Columns.Add(Computed.Name);
		}
	}
}

FTracker::~FTracker() = default;

FEvalContext FTracker::MakeContext(UWorld& World, UObject* Viewer) const
{
	FEvalContext Context;
	Context.World = &World;
	Context.Viewer = Viewer;
	Context.Time = World.GetTimeSeconds();
	return Context;
}

void FTracker::RecordError(const FString& Message, double Time) const
{
	Errors->Add(Message, Time);
}

void FTracker::Tick(UWorld& World, UObject* Viewer, float DeltaTime)
{
	const FEvalContext Context = MakeContext(World, Viewer);

	SecondsUntilSelect -= DeltaTime;
	if (SecondsUntilSelect <= 0.0)
	{
		SelectRows(Context);
		SecondsUntilSelect = 1.0;
	}

	SecondsUntilSample -= DeltaTime;
	if (SecondsUntilSample <= 0.0)
	{
		Sample(Context);
		// Keeps the leftover time so off-rate ticks don't sample slower; after a hitch samples once, no catch-up.
		SecondsUntilSample = FMath::Max(SecondsUntilSample + 1.0 / Spec.RateHz, 0.0);
	}

	// Sampling can run at up to 120 Hz; the table only needs to be readable.
	SecondsUntilTable -= DeltaTime;
	if (SecondsUntilTable <= 0.0)
	{
		BuildTable(Context);
		SecondsUntilTable = Private::TableRebuildSeconds;
	}
}

void FTracker::SelectRows(const FEvalContext& Context)
{
	FViewResult SelectErrors;
	const FSelection Selection = SelectObjects(Spec.Select, Context, SelectErrors);
	for (const FString& Error : SelectErrors.Errors)
	{
		RecordError(Error, Context.Time);
	}

	for (FTrackedRow& Row : Rows)
	{
		Row.bSelected = false;
	}
	for (UObject* Object : Selection.Objects)
	{
		if (const int32* RowIndex = RowIndices.Find(Object))
		{
			FTrackedRow& Row = Rows[*RowIndex];
			Row.bSelected = true;
			Row.LastSelectedTime = Context.Time;
			continue;
		}

		RowIndices.Add(Object, Rows.Num());
		FTrackedRow& Row = Rows.AddDefaulted_GetRef();
		Row.Object = Object;
		Row.Name = Object->GetName();
		Row.FirstSeenTime = Context.Time;
		Row.bSelected = true;
		Row.LastSelectedTime = Context.Time;
		Row.Metrics.SetNum(Spec.Metrics.Num());
	}

	EvictRows(Context.Time);
}

void FTracker::MarkDeadIfDestroyed(FTrackedRow& Row, double Now)
{
	if (!Row.bDead && !Row.Object.IsValid())
	{
		Row.bDead = true;
		Row.bSelected = false;
		Row.DeathTime = Now;
	}
}

void FTracker::EvictRows(double Now)
{
	if (Rows.Num() <= Spec.MaxRows)
	{
		return;
	}

	// Rows destroyed since the last sample must rank as dead, not as live rows still holding their slot.
	for (FTrackedRow& Row : Rows)
	{
		MarkDeadIfDestroyed(Row, Now);
	}

	// Dead rows first (earliest death first), then live rows out of the selection longest. Selected rows are never evicted.
	TArray<int32> Candidates;
	for (int32 RowIndex = 0; RowIndex < Rows.Num(); ++RowIndex)
	{
		if (!Rows[RowIndex].bSelected || Rows[RowIndex].bDead)
		{
			Candidates.Add(RowIndex);
		}
	}
	Candidates.Sort([this](int32 Left, int32 Right)
	{
		const FTrackedRow& LeftRow = Rows[Left];
		const FTrackedRow& RightRow = Rows[Right];
		if (LeftRow.bDead != RightRow.bDead)
		{
			return LeftRow.bDead;
		}
		return LeftRow.bDead ? LeftRow.DeathTime < RightRow.DeathTime : LeftRow.LastSelectedTime < RightRow.LastSelectedTime;
	});

	const int32 EvictCount = FMath::Min(Rows.Num() - Spec.MaxRows, Candidates.Num());
	TSet<int32> Evicted;
	for (int32 Index = 0; Index < EvictCount; ++Index)
	{
		Evicted.Add(Candidates[Index]);
	}

	TArray<FTrackedRow> Kept;
	Kept.Reserve(Rows.Num() - EvictCount);
	for (int32 RowIndex = 0; RowIndex < Rows.Num(); ++RowIndex)
	{
		if (!Evicted.Contains(RowIndex))
		{
			Kept.Add(MoveTemp(Rows[RowIndex]));
		}
	}
	Rows = MoveTemp(Kept);

	RowIndices.Reset();
	for (int32 RowIndex = 0; RowIndex < Rows.Num(); ++RowIndex)
	{
		if (UObject* Object = Rows[RowIndex].Object.Get(); Object != nullptr && !Rows[RowIndex].bDead)
		{
			RowIndices.Add(Object, RowIndex);
		}
	}
}

void FTracker::Sample(const FEvalContext& Context)
{
	const double OldestTime = Context.Time - Spec.WindowSeconds;

	for (FTrackedRow& Row : Rows)
	{
		MarkDeadIfDestroyed(Row, Context.Time);
		FEvalContext RowContext = Context;
		RowContext.Self = Row.Object.Get();

		for (int32 MetricIndex = 0; MetricIndex < Spec.Metrics.Num(); ++MetricIndex)
		{
			const FMetricSpec& Metric = Spec.Metrics[MetricIndex];
			FMetricState& State = Row.Metrics[MetricIndex];

			if (RowContext.Self != nullptr)
			{
				FString Error;
				const FValue Raw = Metric.Expression.Evaluate(RowContext, Error);
				const FValue Current = Private::TruncateForKeeping(Raw.Detach());
				if (!Error.IsEmpty())
				{
					// A failed evaluation gives null, which isn't the value changing, so it's neither counted nor sampled.
					RecordError(FString::Printf(TEXT("metric '%s': %s"), *Metric.Name, *Error), Context.Time);
				}
				else if (Metric.Kind == EMetricKind::Count)
				{
					double Amount = 1.0;
					double PreviousNumber = 0.0;
					double CurrentNumber = 0.0;
					const bool bNumeric = State.Previous.TryGetNumber(PreviousNumber) && Current.TryGetNumber(CurrentNumber);

					bool bTransition = false;
					if (Metric.CountMode == ECountMode::Change && !bNumeric)
					{
						const FString Identity = TrackerStats::ValueIdentity(Raw);
						const uint64 IdentityHash = CityHash64(reinterpret_cast<const char*>(*Identity), Identity.Len() * sizeof(TCHAR));
						if (State.bHasPrevious)
						{
							bTransition = State.bHasPreviousIdentity
								? IdentityHash != State.PreviousIdentityHash
								: TrackerStats::IsTransition(Metric.CountMode, State.Previous, Current, Amount);
						}
						State.PreviousIdentityHash = IdentityHash;
						State.bHasPreviousIdentity = true;
					}
					else
					{
						if (State.bHasPrevious)
						{
							bTransition = TrackerStats::IsTransition(Metric.CountMode, State.Previous, Current, Amount);
						}
						State.bHasPreviousIdentity = false;
					}

					if (bTransition)
					{
						State.Events.Add({ Context.Time, Amount });
						++State.TotalCount;
						State.LastEventTime = Context.Time;
					}
					// A number within tolerance keeps the old baseline, so slow drift still adds up to a change.
					if (!bNumeric || !TrackerStats::IsSameNumber(PreviousNumber, CurrentNumber))
					{
						State.Previous = Current;
					}
					State.bHasPrevious = true;
				}
				else if (Metric.Kind == EMetricKind::History)
				{
					// Same identity as "change" counts, so objects and arrays compare by value, not text.
					const FString Identity = TrackerStats::ValueIdentity(Raw);
					const uint64 IdentityHash = CityHash64(reinterpret_cast<const char*>(*Identity), Identity.Len() * sizeof(TCHAR));
					if (!State.bHasPreviousIdentity || IdentityHash != State.PreviousIdentityHash)
					{
						// The first value is where the history starts, not a change.
						if (State.bHasPreviousIdentity)
						{
							++State.TotalCount;
						}
						State.History.Add({ Context.Time, TruncateForDisplay(Current.ToDisplayString(Metric.Format)) });
						if (State.History.Num() > Metric.HistoryLength)
						{
							State.History.RemoveAt(0, State.History.Num() - Metric.HistoryLength, EAllowShrinking::No);
						}
						State.LastEventTime = Context.Time;
					}
					State.PreviousIdentityHash = IdentityHash;
					State.bHasPreviousIdentity = true;
				}
				else
				{
					// NaN would break the percentile's ordering and infinity the mean.
					double Number = 0.0;
					if (Current.TryGetNumber(Number) && FMath::IsFinite(Number))
					{
						State.Samples.Add({ Context.Time, Number });
					}
				}
				if (Error.IsEmpty())
				{
					State.Latest = Current;
				}
			}

			Private::PruneOlderThan(State.Events, OldestTime);
			Private::PruneOlderThan(State.Samples, OldestTime);
		}
	}
}

TMap<FString, FValue> FTracker::BuildVariables(const FTrackedRow& Row, const FEvalContext& Context, bool bRecordErrors) const
{
	TMap<FString, FValue> Variables;
	const double Elapsed = FMath::Max(1.0, FMath::Min(Spec.WindowSeconds, Context.Time - Row.FirstSeenTime));
	// Pruning happens only when sampling, and lazily, so the arrays can still hold values from before the window.
	const double OldestTime = Context.Time - Spec.WindowSeconds;

	for (int32 MetricIndex = 0; MetricIndex < Spec.Metrics.Num(); ++MetricIndex)
	{
		const FMetricSpec& Metric = Spec.Metrics[MetricIndex];
		const FMetricState& State = Row.Metrics[MetricIndex];

		if (Metric.Kind == EMetricKind::Count)
		{
			const TConstArrayView<FTimedValue> Events = MakeConstArrayView(State.Events).RightChop(Private::FirstInWindow(State.Events, OldestTime));
			double Amount = 0.0;
			for (const FTimedValue& Event : Events)
			{
				Amount += Event.Value;
			}
			Variables.Add(Metric.Name, FValue::MakeNumber(Events.Num()));
			Variables.Add(Metric.Name + TEXT("_total"), FValue::MakeNumber(static_cast<double>(State.TotalCount)));
			Variables.Add(Metric.Name + TEXT("_rate"), FValue::MakeNumber(Events.Num() * 60.0 / Elapsed));
			Variables.Add(Metric.Name + TEXT("_ago"), State.LastEventTime >= 0.0 ? FValue::MakeNumber(Context.Time - State.LastEventTime) : FValue::MakeNull());
			Variables.Add(Metric.Name + TEXT("_amount"), FValue::MakeNumber(Amount));
		}
		else if (Metric.Kind == EMetricKind::History)
		{
			TArray<FString> Texts;
			Texts.Reserve(State.History.Num());
			for (const FHistoryEntry& Entry : State.History)
			{
				Texts.Add(Entry.Text);
			}
			Variables.Add(Metric.Name, State.Latest);
			Variables.Add(Metric.Name + TEXT("_history"), Texts.IsEmpty() ? FValue::MakeNull() : FValue::MakeString(FString::Join(Texts, Private::HistorySeparator)));
			Variables.Add(Metric.Name + TEXT("_changes"), FValue::MakeNumber(static_cast<double>(State.TotalCount)));
			Variables.Add(Metric.Name + TEXT("_ago"), State.LastEventTime >= 0.0 ? FValue::MakeNumber(Context.Time - State.LastEventTime) : FValue::MakeNull());
		}
		else
		{
			Variables.Add(Metric.Name, State.Latest);

			const TConstArrayView<FTimedValue> Samples = MakeConstArrayView(State.Samples).RightChop(Private::FirstInWindow(State.Samples, OldestTime));
			TArray<double> Values;
			Values.Reserve(Samples.Num());
			for (const FTimedValue& SampleValue : Samples)
			{
				Values.Add(SampleValue.Value);
			}
			TrackerStats::FSampleStats Stats;
			const bool bHasStats = TrackerStats::ComputeSampleStats(Values, Stats);
			Variables.Add(Metric.Name + TEXT("_min"), bHasStats ? FValue::MakeNumber(Stats.Min) : FValue::MakeNull());
			Variables.Add(Metric.Name + TEXT("_mean"), bHasStats ? FValue::MakeNumber(Stats.Mean) : FValue::MakeNull());
			Variables.Add(Metric.Name + TEXT("_max"), bHasStats ? FValue::MakeNumber(Stats.Max) : FValue::MakeNull());
			Variables.Add(Metric.Name + TEXT("_p95"), bHasStats ? FValue::MakeNumber(Stats.P95) : FValue::MakeNull());
		}
	}

	FEvalContext RowContext = Context;
	RowContext.Self = Row.Object.Get();
	EvaluateComputed(Variables, RowContext, bRecordErrors);
	return Variables;
}

TMap<FString, FValue> FTracker::BuildTotals(const TArray<TMap<FString, FValue>>& RowVariables, const FEvalContext& Context) const
{
	TMap<FString, FValue> Totals;
	for (const FMetricSpec& Metric : Spec.Metrics)
	{
		// History changes add up like counts; its text stats have no numbers, so their totals are null.
		const bool bCount = Metric.Kind != EMetricKind::Sample;
		for (const TCHAR* Suffix : Private::GetStatSuffixes(Metric.Kind))
		{
			const FString Key = Metric.Name + Suffix;
			TArray<double> Values;
			for (const TMap<FString, FValue>& Variables : RowVariables)
			{
				double Number = 0.0;
				const FValue* Value = Variables.Find(Key);
				if (Value != nullptr && Value->TryGetNumber(Number))
				{
					Values.Add(Number);
				}
			}
			// Decided by the suffix this loop generated; metric names can themselves end in "_min" or similar.
			Totals.Add(Key, Values.IsEmpty() ? FValue::MakeNull() : FValue::MakeNumber(TrackerStats::Combine(TrackerStats::GetCombine(Suffix, bCount), Values)));
		}
	}

	FEvalContext TotalContext = Context;
	TotalContext.Self = nullptr;
	EvaluateComputed(Totals, TotalContext, /*bRecordErrors*/ false);
	return Totals;
}

void FTracker::EvaluateComputed(TMap<FString, FValue>& Variables, const FEvalContext& Context, bool bRecordErrors) const
{
	FEvalContext ComputedContext = Context;
	ComputedContext.Variables = &Variables;
	for (const FComputedSpec& Computed : Spec.Computed)
	{
		FString Error;
		const FValue Value = Computed.Expression.Evaluate(ComputedContext, Error).Detach();
		if (bRecordErrors && !Error.IsEmpty())
		{
			RecordError(FString::Printf(TEXT("computed '%s': %s"), *Computed.Name, *Error), Context.Time);
		}
		// Added after evaluation so later computed columns can use earlier ones.
		Variables.Add(Computed.Name, Value);
	}
}

FString FTracker::FormatStat(const FString& Name, const FValue& Value) const
{
	const FString* Format = StatFormats.Find(Name);
	return Value.ToDisplayString(Format != nullptr ? *Format : FString());
}

void FTracker::BuildTable(const FEvalContext& Context)
{
	Result = FViewResult();
	Result.CandidateCount = Rows.Num();

	// Without a table, rows are only built for the errors their computed columns record.
	TArray<TMap<FString, FValue>> RowVariables;
	if (Spec.bShowTable || !Spec.Computed.IsEmpty())
	{
		RowVariables.Reserve(Rows.Num());
		for (const FTrackedRow& Row : Rows)
		{
			RowVariables.Add(BuildVariables(Row, Context, /*bRecordErrors*/ true));
		}
	}
	Errors->Prune(Context.Time);
	Result.Errors = Errors->ToStrings();

	if (!Spec.bShowTable)
	{
		return;
	}

	FTableResult& Table = Result.Tables.AddDefaulted_GetRef();
	Table.Title = FString::Printf(TEXT("%s (last %.0fs)"), Spec.Title.IsEmpty() ? *Spec.Id : *Spec.Title, Spec.WindowSeconds);
	Table.Anchor = Spec.Anchor;
	Table.Headers.Add(TEXT("Row"));
	Table.Headers.Append(Columns);

	auto AddTableRow = [this, &Table](const FString& Name, const TMap<FString, FValue>& Variables, const FColor& NameColor)
	{
		TArray<FTableCell>& Cells = Table.Cells.AddDefaulted_GetRef();
		Cells.Add({ Name, NameColor });
		for (const FString& Column : Columns)
		{
			const FValue* Value = Variables.Find(Column);
			const FValue CellValue = Value != nullptr ? *Value : FValue::MakeNull();
			FTableCell& Cell = Cells.AddDefaulted_GetRef();
			Cell.Text = FormatStat(Column, CellValue);
			for (const FTableRuleSpec& Rule : Spec.Rules)
			{
				if (Rule.Column == Column && DoesRuleMatch(Rule, CellValue))
				{
					Cell.Color = Rule.Color;
				}
			}
		}
	};

	for (int32 RowIndex = 0; RowIndex < Rows.Num(); ++RowIndex)
	{
		const FTrackedRow& Row = Rows[RowIndex];
		const FColor NameColor = Row.bDead ? DeadRowColor : (Row.bSelected ? SelectedRowColor : UnselectedRowColor);
		AddTableRow(Row.Name, RowVariables[RowIndex], NameColor);
	}
	if (Rows.Num() > 1)
	{
		AddTableRow(Private::TotalRowName, BuildTotals(RowVariables, Context), FColor::Cyan);
		Table.bHasTotalRow = true;
	}
}

TSharedRef<FJsonObject> FTracker::GetStatsJson(UWorld& World, UObject* Viewer) const
{
	const FEvalContext Context = MakeContext(World, Viewer);

	TArray<TMap<FString, FValue>> RowVariables;
	TArray<TSharedPtr<FJsonValue>> JsonRows;
	for (const FTrackedRow& Row : Rows)
	{
		RowVariables.Add(BuildVariables(Row, Context, /*bRecordErrors*/ false));
		// A row destroyed since the last selection is still flagged selected until the next sample marks it dead.
		const bool bAlive = !Row.bDead && Row.Object.IsValid();
		const TSharedPtr<FJsonValue> JsonRow = Private::VariablesToJson(RowVariables.Last(), Row.Name, bAlive, bAlive && Row.bSelected);

		// Each history metric's timeline: when each value began (seconds since the tracker started) and how long ago.
		TSharedRef<FJsonObject> Timelines = MakeShared<FJsonObject>();
		for (int32 MetricIndex = 0; MetricIndex < Spec.Metrics.Num(); ++MetricIndex)
		{
			if (Spec.Metrics[MetricIndex].Kind != EMetricKind::History)
			{
				continue;
			}
			TArray<TSharedPtr<FJsonValue>> Timeline;
			for (const FHistoryEntry& Entry : Row.Metrics[MetricIndex].History)
			{
				TSharedRef<FJsonObject> JsonEntry = MakeShared<FJsonObject>();
				JsonEntry->SetNumberField(TEXT("t"), Entry.Time - StartTime);
				JsonEntry->SetNumberField(TEXT("ago"), Context.Time - Entry.Time);
				JsonEntry->SetStringField(TEXT("value"), Entry.Text);
				Timeline.Add(MakeShared<FJsonValueObject>(JsonEntry));
			}
			Timelines->SetArrayField(Spec.Metrics[MetricIndex].Name, Timeline);
		}
		if (Timelines->Values.Num() > 0)
		{
			JsonRow->AsObject()->SetObjectField(TEXT("_history"), Timelines);
		}
		JsonRows.Add(JsonRow);
	}

	TArray<TSharedPtr<FJsonValue>> JsonErrors;
	for (const FString& Error : Errors->ToStrings())
	{
		JsonErrors.Add(MakeShared<FJsonValueString>(Error));
	}

	TSharedRef<FJsonObject> Response = MakeShared<FJsonObject>();
	Response->SetBoolField(TEXT("ok"), true);
	Response->SetStringField(TEXT("id"), Spec.Id);
	Response->SetNumberField(TEXT("window_s"), Spec.WindowSeconds);
	Response->SetNumberField(TEXT("elapsed_s"), Context.Time - StartTime);
	Response->SetNumberField(TEXT("max_rows"), Spec.MaxRows);
	Response->SetArrayField(TEXT("rows"), JsonRows);
	Response->SetField(TEXT("total"), Private::VariablesToJson(BuildTotals(RowVariables, Context), Private::TotalRowName, true, true));
	Response->SetArrayField(TEXT("errors"), JsonErrors);
	return Response;
}

} // namespace UE::LiveDebugView
