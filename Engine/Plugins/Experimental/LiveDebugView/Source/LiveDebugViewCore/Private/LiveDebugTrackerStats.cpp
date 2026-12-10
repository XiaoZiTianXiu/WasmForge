// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveDebugTrackerStats.h"

#include "Hash/CityHash.h"
#include "UObject/Object.h"

namespace UE::LiveDebugView::TrackerStats
{

bool IsSameNumber(double Previous, double Current)
{
	if (FMath::IsNaN(Previous) || FMath::IsNaN(Current))
	{
		return FMath::IsNaN(Previous) && FMath::IsNaN(Current);
	}
	// Equal infinities subtract to NaN, so compare them directly.
	return Previous == Current || FMath::IsNearlyZero(Current - Previous, ChangeTolerance);
}

bool IsTransition(ECountMode Mode, const FValue& Previous, const FValue& Current, double& OutAmount)
{
	OutAmount = 1.0;

	if (Previous.IsNull() || Current.IsNull())
	{
		// Acquiring or losing a value (e.g. a target) is a change, but has no direction.
		return Mode == ECountMode::Change && Previous.IsNull() != Current.IsNull();
	}

	double PreviousNumber = 0.0;
	double CurrentNumber = 0.0;
	if (Previous.TryGetNumber(PreviousNumber) && Current.TryGetNumber(CurrentNumber))
	{
		if (IsSameNumber(PreviousNumber, CurrentNumber))
		{
			return false;
		}
		const double Delta = CurrentNumber - PreviousNumber;
		if (!FMath::IsFinite(Delta))
		{
			// To or from NaN or infinity: a change of no measurable size, rising or falling only when ordered.
			return Mode == ECountMode::Rising ? CurrentNumber > PreviousNumber
				: Mode == ECountMode::Falling ? CurrentNumber < PreviousNumber
				: true;
		}
		OutAmount = FMath::Abs(Delta);
		switch (Mode)
		{
		case ECountMode::Rising:
			return Delta > 0.0;
		case ECountMode::Falling:
			return Delta < 0.0;
		default:
			return true;
		}
	}

	if (Mode != ECountMode::Change)
	{
		return false;
	}
	// Values that display the same, such as the number 1 and the text "1", can still differ.
	if (Previous.GetType() != Current.GetType() || Previous.GetContentHash() != Current.GetContentHash())
	{
		return true;
	}
	if (Previous.GetType() == EValueType::Object && Current.GetType() == EValueType::Object)
	{
		return Previous.GetObject() != Current.GetObject();
	}
	return !Previous.ToDisplayString().Equals(Current.ToDisplayString(), ESearchCase::CaseSensitive);
}

/** Identities longer than MaxIdentityLength are replaced by their length and hash, to bound what's kept and compared. */
FString CapIdentity(FString Identity)
{
	constexpr int32 MaxIdentityLength = 1024;
	if (Identity.Len() <= MaxIdentityLength)
	{
		return Identity;
	}
	const uint64 Hash = CityHash64(reinterpret_cast<const char*>(*Identity), Identity.Len() * sizeof(TCHAR));
	return FString::Printf(TEXT("hashed:%d:%016llx"), Identity.Len(), static_cast<unsigned long long>(Hash));
}

FString ValueIdentity(const FValue& Raw)
{
	switch (Raw.GetType())
	{
	case EValueType::Object:
	{
		// A destroyed object is the same as null, so losing it is one change, not a second one when the reference clears.
		const UObject* Object = Raw.GetObject();
		return Object != nullptr ? FString::Printf(TEXT("object:%p:%u"), Object, Object->GetUniqueID()) : FString();
	}
	case EValueType::Bool:
		return Raw.IsTruthy() ? TEXT("bool:true") : TEXT("bool:false");
	case EValueType::String:
		// Text detached from a container summarizes it ("[3 items]"), so its content hash tells changes apart.
		return Raw.GetContentHash() != 0
			? CapIdentity(FString::Printf(TEXT("detached:%016llx:"), static_cast<unsigned long long>(Raw.GetContentHash())) + *Raw.TryGetString())
			: CapIdentity(TEXT("string:") + *Raw.TryGetString());
	case EValueType::Number:
	{
		// Display strings round, which would hide small changes; %.17g round-trips a double.
		double Number = 0.0;
		Raw.TryGetNumber(Number);
		return FString::Printf(TEXT("number:%.17g"), Number);
	}
	case EValueType::Vector:
	{
		const FVector& Vector = *Raw.TryGetVector();
		return FString::Printf(TEXT("vector:%.17g,%.17g,%.17g"), Vector.X, Vector.Y, Vector.Z);
	}
	case EValueType::Rotator:
	{
		const FRotator& Rotator = *Raw.TryGetRotator();
		return FString::Printf(TEXT("rotator:%.17g,%.17g,%.17g"), Rotator.Pitch, Rotator.Yaw, Rotator.Roll);
	}
	case EValueType::PropertyRef:
		return FString::Printf(TEXT("property:%016llx"), static_cast<unsigned long long>(Raw.TryGetPropertyRef()->HashContent()));
	case EValueType::Null:
		return FString();
	default:
		return CapIdentity(TEXT("value:") + Raw.ToDisplayString());
	}
}

/** Moves the K-th smallest value to Values[K], with smaller ones before it (Hoare-style quickselect); average linear time. */
void SelectNth(TArrayView<double> Values, int32 K)
{
	int32 Low = 0;
	int32 High = Values.Num() - 1;
	while (Low < High)
	{
		const double Pivot = Values[Low + (High - Low) / 2];
		int32 Left = Low;
		int32 Right = High;
		while (Left <= Right)
		{
			while (Values[Left] < Pivot)
			{
				++Left;
			}
			while (Values[Right] > Pivot)
			{
				--Right;
			}
			if (Left <= Right)
			{
				Swap(Values[Left], Values[Right]);
				++Left;
				--Right;
			}
		}
		if (K <= Right)
		{
			High = Right;
		}
		else if (K >= Left)
		{
			Low = Left;
		}
		else
		{
			return;
		}
	}
}

/** Sum / Num, unless the sum of finite values overflowed, when the values are divided before they're added. */
double MeanOf(TConstArrayView<double> Values, double Sum)
{
	if (FMath::IsFinite(Sum))
	{
		return Sum / Values.Num();
	}
	double Mean = 0.0;
	for (const double Value : Values)
	{
		Mean += Value / Values.Num();
	}
	return Mean;
}

bool ComputeSampleStats(TArrayView<double> Values, FSampleStats& OutStats)
{
	if (Values.IsEmpty())
	{
		return false;
	}

	double Sum = 0.0;
	OutStats.Min = Values[0];
	OutStats.Max = Values[0];
	for (const double Value : Values)
	{
		Sum += Value;
		OutStats.Min = FMath::Min(OutStats.Min, Value);
		OutStats.Max = FMath::Max(OutStats.Max, Value);
	}
	OutStats.Mean = MeanOf(Values, Sum);

	const int32 P95Index = FMath::Clamp(FMath::CeilToInt32(Values.Num() * 0.95) - 1, 0, Values.Num() - 1);
	SelectNth(Values, P95Index);
	OutStats.P95 = Values[P95Index];
	return true;
}

ECombine GetCombine(FStringView StatSuffix, bool bCountMetric)
{
	if (StatSuffix == TEXT("_min") || StatSuffix == TEXT("_ago"))
	{
		return ECombine::Min;
	}
	if (StatSuffix == TEXT("_max") || StatSuffix == TEXT("_p95"))
	{
		return ECombine::Max;
	}
	return bCountMetric ? ECombine::Sum : ECombine::Mean;
}

double Combine(ECombine Rule, TConstArrayView<double> Values)
{
	if (Values.IsEmpty())
	{
		return 0.0;
	}
	switch (Rule)
	{
	case ECombine::Min:
	case ECombine::Max:
	{
		double Combined = Values[0];
		for (const double Value : Values)
		{
			Combined = Rule == ECombine::Min ? FMath::Min(Combined, Value) : FMath::Max(Combined, Value);
		}
		return Combined;
	}
	default:
	{
		double Sum = 0.0;
		for (const double Value : Values)
		{
			Sum += Value;
		}
		return Rule == ECombine::Mean ? MeanOf(Values, Sum) : Sum;
	}
	}
}

void FRecentErrors::Add(const FString& Message, double Time)
{
	FEntry& Entry = Entries.FindOrAdd(Message);
	// An entry that should already have expired starts counting again.
	if (Entry.Count > 0 && Time - Entry.LastTime > KeepSeconds)
	{
		Entry.Count = 0;
	}
	if (Entry.Count < TNumericLimits<int64>::Max())
	{
		++Entry.Count;
	}
	Entry.LastTime = Time;

	while (Entries.Num() > MaxMessages)
	{
		FString OldestMessage;
		bool bFound = false;
		double OldestTime = TNumericLimits<double>::Max();
		for (const TPair<FString, FEntry>& Candidate : Entries)
		{
			if (!bFound || Candidate.Value.LastTime < OldestTime)
			{
				OldestMessage = Candidate.Key;
				OldestTime = Candidate.Value.LastTime;
				bFound = true;
			}
		}
		// Can't happen while Entries is over the cap; guards against an endless loop.
		if (!bFound || Entries.Remove(OldestMessage) == 0)
		{
			break;
		}
	}
}

void FRecentErrors::Prune(double Now)
{
	for (auto It = Entries.CreateIterator(); It; ++It)
	{
		if (Now - It->Value.LastTime > KeepSeconds)
		{
			It.RemoveCurrent();
		}
	}
}

TArray<FString> FRecentErrors::ToStrings() const
{
	TArray<const TPair<FString, FEntry>*> Sorted;
	for (const TPair<FString, FEntry>& Entry : Entries)
	{
		Sorted.Add(&Entry);
	}
	Sorted.Sort([](const TPair<FString, FEntry>& Left, const TPair<FString, FEntry>& Right) { return Left.Value.LastTime > Right.Value.LastTime; });

	TArray<FString> Strings;
	for (const TPair<FString, FEntry>* Entry : Sorted)
	{
		Strings.Add(Entry->Value.Count > 1 ? FString::Printf(TEXT("%s (x%lld)"), *Entry->Key, static_cast<long long>(Entry->Value.Count)) : Entry->Key);
	}
	return Strings;
}

} // namespace UE::LiveDebugView::TrackerStats
