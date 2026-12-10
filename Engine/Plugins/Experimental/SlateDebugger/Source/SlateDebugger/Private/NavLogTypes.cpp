// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "NavLogTypes.h"
#include "Widgets/SWidget.h"
#include "Layout/WidgetPath.h"
#include "Types/ReflectionMetadata.h"

namespace NavLogTypes
{
	FNavLogWidgetRef MakeWidgetRef(const SWidget* W)
	{
		FNavLogWidgetRef Ref;
		if (W)
		{
			Ref.ClassName = W->GetTypeAsString();
			Ref.DebugName = FReflectionMetaData::GetWidgetDebugInfo(W);
			Ref.WidgetId = FString::Printf(TEXT("%p"), W);
		}
		return Ref;
	}

	void BuildPathFromWidgetPath(const FWidgetPath& Path, TArray<FNavLogWidgetRef>& Out)
	{
		Out.Reset();
		if (Path.IsValid())
		{
			for (int32 i = 0; i < Path.Widgets.Num(); ++i)
			{
				Out.Add(MakeWidgetRef(&Path.Widgets[i].Widget.Get()));
			}
		}
	}

	const TCHAR* EventTypeName(ENavLogEventType T)
	{
		switch (T)
		{
		case ENavLogEventType::Input:             return TEXT("Input");
		case ENavLogEventType::AttemptNavigation: return TEXT("AttemptNavigation");
		case ENavLogEventType::ExecuteNavigation: return TEXT("ExecuteNavigation");
		case ENavLogEventType::FocusChanging:     return TEXT("FocusChanging");
		case ENavLogEventType::FocusReceived:     return TEXT("FocusReceived");
		case ENavLogEventType::FocusLost:         return TEXT("FocusLost");
		default:                                  return TEXT("Unknown");
		}
	}

	TBitArray<> DefaultEnabledEventTypes()
	{
		const int32 Num = (int32)ENavLogEventType::FocusLost + 1;
		TBitArray<> Bits(false, Num);
		Bits[(int32)ENavLogEventType::FocusReceived]     = true;
		Bits[(int32)ENavLogEventType::FocusChanging]     = true;
		Bits[(int32)ENavLogEventType::FocusLost]         = true;
		Bits[(int32)ENavLogEventType::AttemptNavigation] = true;
		Bits[(int32)ENavLogEventType::ExecuteNavigation] = true;
		return Bits;
	}

	TArray<FNavLogNavCandidate> BuildNavCandidates(
		const TArray<TPair<const SWidget*, FString>>& Considered, const SWidget* Winner)
	{
		TArray<FNavLogNavCandidate> Out;
		Out.Reserve(Considered.Num() + 1);
		bool bWinnerSeen = false;
		for (const TPair<const SWidget*, FString>& Pair : Considered)
		{
			FNavLogNavCandidate Cand;
			Cand.Widget = MakeWidgetRef(Pair.Key);
			Cand.Reason = Pair.Value;
			Cand.bIsWinner = (Winner != nullptr && Pair.Key == Winner);
			bWinnerSeen |= Cand.bIsWinner;
			Out.Add(MoveTemp(Cand));
		}
		if (Winner != nullptr && !bWinnerSeen)
		{
			FNavLogNavCandidate Cand;
			Cand.Widget = MakeWidgetRef(Winner);
			Cand.Reason = TEXT("(winner)");
			Cand.bIsWinner = true;
			Out.Add(MoveTemp(Cand));
		}
		return Out;
	}
}
