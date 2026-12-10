// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Math/Color.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "Debugging/WidgetLifetimeLogTypes.h"

namespace UE::UMGEditor::WidgetLifetimeLogCol
{
	const FName Status("Status");
	const FName Seq("Seq");
	const FName Time("Time");
	const FName Type("Type");
	const FName Player("Player");
	const FName Widget("Widget");
	const FName Class("Class");
	const FName Detail("Detail");
	const FName Path("Path");
	const FName Frame("Frame");
	const FName ObjectId("ObjectId");
}

/** Slate-free presentation helpers for the Widget Lifetime Log tab. */
namespace UE::UMGEditor::WidgetLifetimeLogUI
{
	/** Value count of EUMGWidgetLifetimeEventType. */
	constexpr int32 EventTypeCount = static_cast<int32>(EUMGWidgetLifetimeEventType::Invalidated) + 1;

	/** Same spelling as the GetWidgetLifetimeEvents filter. */
	const TCHAR* EventTypeName(EUMGWidgetLifetimeEventType EventType);

	/** Per-type colour for the row glyph and Type column. */
	FLinearColor EventTypeColor(EUMGWidgetLifetimeEventType EventType);

	/** "P0", or "P0 (PIE 1)" inside a PIE world; empty when the widget has no owning player. */
	FString DescribePlayer(int32 PlayerIndex, int32 PIEInstance);
	FString DescribePlayer(const FUMGWidgetLifetimeEvent& Event);

	/** One-line summary used as the row tooltip. */
	FString FormatEntryLine(const FUMGWidgetLifetimeEvent& Event);

	/** One outer per line, root first. */
	FString FormatObjectPath(const FString& PathName);

	/** Entry, exit, duration and showing count for the selected widget, paired by ObjectId. A Rebuilt row describes the showing it leads into. */
	FString DescribeLifetime(const FUMGWidgetLifetimeEvent& Selected, const TArray<TSharedPtr<FUMGWidgetLifetimeEvent>>& AllEntries);

	/** Stable sort by Seq, Time, Type, Player, Widget or Class; other columns leave the order unchanged. */
	void SortEntries(TArray<TSharedPtr<FUMGWidgetLifetimeEvent>>& InOut, FName Column, bool bAscending);
}
