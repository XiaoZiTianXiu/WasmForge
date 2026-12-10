// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "NavLogTypes.h"   // ENavLogEventType, FNavLogTimelineEntry

namespace NavLogUI
{
	// Row/glyph color per event type (distinct, readable in the editor dark theme).
	FLinearColor EventTypeColor(ENavLogEventType T);

	// One-line summary used as the row tooltip: "seq · Type · cause/dir · key · from -> to [context]".
	FString FormatEntryLine(const FNavLogTimelineEntry& E);

	// Stable in-place sort by Column (one of: Seq, Time, Type, User), ascending or descending.
	// Unknown column leaves order unchanged.
	void SortEntries(TArray<TSharedPtr<FNavLogTimelineEntry>>& InOut, FName Column, bool bAscending);

	// Human-readable one-line summary of a widget reference.
	// Both empty -> "(none)"; DebugName empty -> ClassName; DebugName already starting with
	// ClassName (or no ClassName) -> DebugName; else "ClassName [DebugName]".
	FString WidgetRefSummary(const FString& ClassName, const FString& DebugName);
	FString WidgetRefSummary(const FNavLogWidgetRef& Ref);

	// One WidgetRefSummary per line, leaf first (the stored path is root->leaf). Empty -> "(no path)".
	FString FormatWidgetPath(const TArray<FNavLogWidgetRef>& Path);

	// One-line description of a record for the details header, e.g. "SButton lost focus to SCheckBox (cause=Mouse)".
	// FocusReceived records get the correlated summary from NavLogQuery instead.
	FString DescribeEvent(const FNavLogRecord& R);

	// Callstack frames joined by newlines. Empty -> "(no callstack captured)".
	FString FormatCallstack(const TArray<FString>& Callstack);
}
