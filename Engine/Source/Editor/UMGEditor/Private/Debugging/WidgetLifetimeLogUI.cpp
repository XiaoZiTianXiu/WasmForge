// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Debugging/WidgetLifetimeLogUI.h"

#include "Algo/StableSort.h"

namespace UE::UMGEditor::WidgetLifetimeLogUI
{
	const TCHAR* EventTypeName(EUMGWidgetLifetimeEventType EventType)
	{
		return LexToString(EventType);
	}

	FLinearColor EventTypeColor(EUMGWidgetLifetimeEventType EventType)
	{
		switch (EventType)
		{
		case EUMGWidgetLifetimeEventType::Constructed:
			return FLinearColor(0.30f, 0.85f, 0.30f);
		case EUMGWidgetLifetimeEventType::Destructed:
			return FLinearColor(0.90f, 0.35f, 0.30f);
		// Same amber as the CommonUI Event Log's WidgetRebuilt.
		case EUMGWidgetLifetimeEventType::Rebuilt:
			return FLinearColor(0.85f, 0.75f, 0.25f);
		case EUMGWidgetLifetimeEventType::Invalidated:
			return FLinearColor(0.35f, 0.60f, 1.00f);
		default:
			return FLinearColor(0.75f, 0.75f, 0.75f);
		}
	}

	FString DescribePlayer(int32 PlayerIndex, int32 PIEInstance)
	{
		if (PlayerIndex == INDEX_NONE)
		{
			return FString();
		}
		return PIEInstance == INDEX_NONE
			? FString::Printf(TEXT("P%d"), PlayerIndex)
			: FString::Printf(TEXT("P%d (PIE %d)"), PlayerIndex, PIEInstance);
	}

	FString DescribePlayer(const FUMGWidgetLifetimeEvent& Event)
	{
		return DescribePlayer(Event.PlayerIndex, Event.PIEInstance);
	}

	FString FormatEntryLine(const FUMGWidgetLifetimeEvent& Event)
	{
		FString Line = FString::Printf(TEXT("seq %lld  %s  %s"), Event.Seq, EventTypeName(Event.EventType), *Event.WidgetName);
		if (!Event.ClassName.IsEmpty())
		{
			Line += FString::Printf(TEXT("  (%s)"), *Event.ClassName);
		}
		const FString Player = DescribePlayer(Event);
		if (!Player.IsEmpty())
		{
			Line += FString::Printf(TEXT("  %s"), *Player);
		}
		if (!Event.Detail.IsEmpty())
		{
			Line += FString::Printf(TEXT("  %s"), *Event.Detail);
		}
		return Line;
	}

	FString FormatObjectPath(const FString& PathName)
	{
		if (PathName.IsEmpty())
		{
			return TEXT("(no path)");
		}

		TArray<FString> Segments;
		PathName.ParseIntoArray(Segments, TEXT("."));

		// ':' separates the package from its first object and gets its own line too.
		TArray<FString> Lines;
		for (const FString& Segment : Segments)
		{
			TArray<FString> Parts;
			Segment.ParseIntoArray(Parts, TEXT(":"));
			Lines.Append(Parts);
		}
		return FString::Join(Lines, TEXT("\n"));
	}

	FString DescribeLifetime(const FUMGWidgetLifetimeEvent& Selected, const TArray<TSharedPtr<FUMGWidgetLifetimeEvent>>& AllEntries)
	{
		if (Selected.ObjectId.IsEmpty())
		{
			return TEXT("(no object id)");
		}

		// Rebuilt fires before the NativeConstruct it leads to, so its showing is the next Constructed.
		int64 AnchorSeq = Selected.Seq;
		if (Selected.EventType == EUMGWidgetLifetimeEventType::Rebuilt)
		{
			const TSharedPtr<FUMGWidgetLifetimeEvent>* NextConstructed = AllEntries.FindByPredicate(
				[&Selected](const TSharedPtr<FUMGWidgetLifetimeEvent>& Entry)
				{
					return Entry.IsValid() && Entry->ObjectId == Selected.ObjectId
						&& Entry->EventType == EUMGWidgetLifetimeEventType::Constructed && Entry->Seq > Selected.Seq;
				});
			if (!NextConstructed)
			{
				return FString::Printf(TEXT("Rebuilt at seq %lld and has not entered the hierarchy yet."), Selected.Seq);
			}
			AnchorSeq = (*NextConstructed)->Seq;
		}

		int32 ShownCount = 0;
		const FUMGWidgetLifetimeEvent* LastConstructed = nullptr;
		const FUMGWidgetLifetimeEvent* MatchingDestructed = nullptr;
		for (const TSharedPtr<FUMGWidgetLifetimeEvent>& Entry : AllEntries)
		{
			if (!Entry.IsValid() || Entry->ObjectId != Selected.ObjectId)
			{
				continue;
			}
			if (Entry->EventType == EUMGWidgetLifetimeEventType::Constructed)
			{
				++ShownCount;
				if (Entry->Seq <= AnchorSeq)
				{
					LastConstructed = Entry.Get();
				}
			}
			else if (Entry->EventType == EUMGWidgetLifetimeEventType::Destructed
				&& Entry->Seq >= AnchorSeq && LastConstructed && !MatchingDestructed)
			{
				MatchingDestructed = Entry.Get();
			}
		}

		FString Text;
		if (!LastConstructed)
		{
			// Constructed before recording started, or already evicted.
			Text = TEXT("Entered the hierarchy before the retained log begins.");
		}
		else if (MatchingDestructed)
		{
			Text = FString::Printf(TEXT("In the hierarchy from seq %lld to seq %lld (%.2f s)."),
				LastConstructed->Seq, MatchingDestructed->Seq, MatchingDestructed->TimeSeconds - LastConstructed->TimeSeconds);
		}
		else
		{
			Text = FString::Printf(TEXT("Entered the hierarchy at seq %lld and has not left it yet."), LastConstructed->Seq);
		}

		if (ShownCount > 1)
		{
			Text += FString::Printf(TEXT(" Shown %d times in this recording."), ShownCount);
		}
		return Text;
	}

	void SortEntries(TArray<TSharedPtr<FUMGWidgetLifetimeEvent>>& InOut, FName Column, bool bAscending)
	{
		if (Column != WidgetLifetimeLogCol::Seq && Column != WidgetLifetimeLogCol::Time && Column != WidgetLifetimeLogCol::Type
			&& Column != WidgetLifetimeLogCol::Player && Column != WidgetLifetimeLogCol::Widget && Column != WidgetLifetimeLogCol::Class)
		{
			return;
		}

		auto Compare = [Column](const TSharedPtr<FUMGWidgetLifetimeEvent>& A, const TSharedPtr<FUMGWidgetLifetimeEvent>& B) -> bool
		{
			if (!A.IsValid() || !B.IsValid())
			{
				return false;
			}
			if (Column == WidgetLifetimeLogCol::Time)
			{
				return A->TimeSeconds < B->TimeSeconds;
			}
			if (Column == WidgetLifetimeLogCol::Type)
			{
				return static_cast<int32>(A->EventType) < static_cast<int32>(B->EventType);
			}
			if (Column == WidgetLifetimeLogCol::Player)
			{
				return A->PIEInstance != B->PIEInstance ? A->PIEInstance < B->PIEInstance : A->PlayerIndex < B->PlayerIndex;
			}
			if (Column == WidgetLifetimeLogCol::Widget)
			{
				return A->WidgetName < B->WidgetName;
			}
			if (Column == WidgetLifetimeLogCol::Class)
			{
				return A->ClassName < B->ClassName;
			}
			return A->Seq < B->Seq;
		};

		Algo::StableSort(InOut, [&Compare, bAscending](const TSharedPtr<FUMGWidgetLifetimeEvent>& A, const TSharedPtr<FUMGWidgetLifetimeEvent>& B)
		{
			return bAscending ? Compare(A, B) : Compare(B, A);
		});
	}
}
