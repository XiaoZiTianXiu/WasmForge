// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "NavLogUI.h"
#include "Algo/StableSort.h"

namespace NavLogUI
{
	FLinearColor EventTypeColor(ENavLogEventType T)
	{
		switch (T)
		{
		case ENavLogEventType::FocusReceived:     return FLinearColor(0.30f, 0.85f, 0.30f);
		case ENavLogEventType::FocusLost:         return FLinearColor(0.90f, 0.55f, 0.15f);
		case ENavLogEventType::FocusChanging:     return FLinearColor(0.60f, 0.60f, 0.60f);
		case ENavLogEventType::AttemptNavigation: return FLinearColor(0.35f, 0.60f, 1.00f);
		case ENavLogEventType::ExecuteNavigation: return FLinearColor(0.30f, 0.80f, 0.90f);
		case ENavLogEventType::Input:             return FLinearColor(0.50f, 0.50f, 0.50f);
		default:                                  return FLinearColor(0.75f, 0.75f, 0.75f);
		}
	}

	FString FormatEntryLine(const FNavLogTimelineEntry& E)
	{
		const TCHAR* TypeName = NavLogTypes::EventTypeName(E.EventType);
		const FString CauseOrDir = !E.FocusCause.IsEmpty() ? E.FocusCause : E.NavDirection;
		FString Line = FString::Printf(TEXT("seq %lld  %s"), E.Seq, TypeName);
		if (!CauseOrDir.IsEmpty()) { Line += FString::Printf(TEXT("  %s"), *CauseOrDir); }
		if (!E.KeyName.IsEmpty())  { Line += FString::Printf(TEXT("  key=%s"), *E.KeyName); }
		Line += FString::Printf(TEXT("  %s -> %s"),
			E.FromLeaf.IsEmpty() ? TEXT("-") : *E.FromLeaf,
			E.ToLeaf.IsEmpty()   ? TEXT("-") : *E.ToLeaf);
		if (E.bHasContext) { Line += TEXT("  [context]"); }
		return Line;
	}

	void SortEntries(TArray<TSharedPtr<FNavLogTimelineEntry>>& InOut, FName Column, bool bAscending)
	{
		auto Cmp = [Column](const TSharedPtr<FNavLogTimelineEntry>& A, const TSharedPtr<FNavLogTimelineEntry>& B) -> bool
		{
			if (!A.IsValid() || !B.IsValid()) { return false; }
			if (Column == FName("Time")) { return A->TimeSeconds < B->TimeSeconds; }
			if (Column == FName("User")) { return A->UserIndex   < B->UserIndex; }
			if (Column == FName("Type")) { return (int32)A->EventType < (int32)B->EventType; }
			return A->Seq < B->Seq; // default + "Seq"
		};
		if (Column != FName("Seq") && Column != FName("Time") && Column != FName("User") && Column != FName("Type"))
		{
			return; // unknown column: leave order unchanged
		}
		Algo::StableSort(InOut, [&](const TSharedPtr<FNavLogTimelineEntry>& A, const TSharedPtr<FNavLogTimelineEntry>& B)
		{
			return bAscending ? Cmp(A, B) : Cmp(B, A);
		});
	}

	FString WidgetRefSummary(const FString& ClassName, const FString& DebugName)
	{
		const bool bC = !ClassName.IsEmpty();
		const bool bD = !DebugName.IsEmpty();
		if (!bC && !bD) { return TEXT("(none)"); }
		if (bC && !bD)  { return ClassName; }
		// Slate debug names usually already start with the class: "SButton [SComboButton.cpp(52)]".
		if (!bC || DebugName.StartsWith(ClassName)) { return DebugName; }
		return FString::Printf(TEXT("%s [%s]"), *ClassName, *DebugName);
	}

	FString WidgetRefSummary(const FNavLogWidgetRef& Ref)
	{
		return WidgetRefSummary(Ref.ClassName, Ref.DebugName);
	}

	FString FormatWidgetPath(const TArray<FNavLogWidgetRef>& Path)
	{
		if (Path.Num() == 0) { return TEXT("(no path)"); }
		TArray<FString> Lines;
		Lines.Reserve(Path.Num());
		for (int32 Index = Path.Num() - 1; Index >= 0; --Index) { Lines.Add(WidgetRefSummary(Path[Index])); }
		return FString::Join(Lines, TEXT("\n"));
	}

	FString DescribeEvent(const FNavLogRecord& R)
	{
		const FString Cause = !R.FocusCause.IsEmpty() ? FString::Printf(TEXT(" (cause=%s)"), *R.FocusCause) : FString();
		switch (R.EventType)
		{
		case ENavLogEventType::FocusChanging:
			return FString::Printf(TEXT("Focus is moving from %s to %s%s"), *WidgetRefSummary(R.OldWidget), *WidgetRefSummary(R.NewWidget), *Cause);
		case ENavLogEventType::FocusLost:
			return FString::Printf(TEXT("%s lost focus to %s%s"), *WidgetRefSummary(R.OldWidget), *WidgetRefSummary(R.NewWidget), *Cause);
		case ENavLogEventType::AttemptNavigation:
			return R.DestinationWidget.ClassName.IsEmpty()
				? FString::Printf(TEXT("%s navigation from %s found no destination"), *R.NavDirection, *WidgetRefSummary(R.SourceWidget))
				: FString::Printf(TEXT("%s navigation from %s to %s"), *R.NavDirection, *WidgetRefSummary(R.SourceWidget), *WidgetRefSummary(R.DestinationWidget));
		case ENavLogEventType::Input:
			return FString::Printf(TEXT("%s %s handled by %s"), *R.InputEventName, *R.KeyName.ToString(), *WidgetRefSummary(R.HandlerWidget));
		default:
			return NavLogTypes::EventTypeName(R.EventType);
		}
	}

	FString FormatCallstack(const TArray<FString>& Callstack)
	{
		if (Callstack.Num() == 0) { return TEXT("(no callstack captured)"); }
		return FString::Join(Callstack, TEXT("\n"));
	}
}
