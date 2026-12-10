// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasWidgetProbe.h"

#include "Types/ISlateMetaData.h"
#include "Widgets/SWidget.h"
#include "Widgets/Text/STextBlock.h"

namespace UE::UnrealCanvas::WidgetProbe
{
	namespace Private
	{
		static void CollectTags(const TSharedRef<SWidget>& Widget, TArray<FString>& OutTags)
		{
			for (const TSharedRef<FTagMetaData>& Meta : Widget->GetAllMetaData<FTagMetaData>())
			{
				OutTags.Add(Meta->Tag.ToString());
			}

			FChildren* Children = Widget->GetChildren();
			for (int32 Index = 0; Children != nullptr && Index < Children->Num(); ++Index)
			{
				CollectTags(Children->GetChildAt(Index), OutTags);
			}
		}

		static void CollectTexts(const TSharedRef<SWidget>& Widget, TArray<FString>& OutTexts)
		{
			// By type name rather than by cast, so this stays out of every text-bearing widget's header
			// and keeps working for the ones a viewer brings with it.
			if (Widget->GetType() == TEXT("STextBlock"))
			{
				OutTexts.Add(StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString());
			}

			FChildren* Children = Widget->GetChildren();
			for (int32 Index = 0; Children != nullptr && Index < Children->Num(); ++Index)
			{
				CollectTexts(Children->GetChildAt(Index), OutTexts);
			}
		}

		static void CountEnabled(const TSharedRef<SWidget>& Widget, const TCHAR* Tag, int32& OutCount)
		{
			for (const TSharedRef<FTagMetaData>& Meta : Widget->GetAllMetaData<FTagMetaData>())
			{
				if (Meta->Tag != Tag)
				{
					continue;
				}

				/**
				 * Evaluated before it is read, and this is not a nicety.
				 *
				 * `IsEnabled` returns a CACHED Slate attribute, and the engine's default is not to
				 * evaluate a binding when it is assigned (UE_SLATE_WITH_ATTRIBUTE_INITIALIZATION_ON_BIND
				 * is 0) -- it is refreshed on the widget's first paint. A widget that has never been
				 * painted, which is every widget in a headless test and in a commandlet audit, therefore
				 * reports the DEFAULT rather than what its binding says. The default is `true`.
				 *
				 * So without this, this function answers "how many widgets carry the tag" while reading
				 * like "how many are live" -- it can only ever over-count, every assertion that a control
				 * is correctly DEAD passes for free, and an audit reporting every trigger on the corpus as
				 * armed would report exactly that with none of them wired. STextBlock::GetText does the
				 * same update for the same reason, which is why text reads back correctly here and enabled
				 * did not.
				 */
				Widget->UpdateAllAttributes();

				if (Widget->IsEnabled())
				{
					++OutCount;
				}

				// One per widget, not one per matching tag: a widget carrying the same tag twice is still
				// one button, and counting it twice would inflate the corpus figures this feeds.
				break;
			}

			FChildren* Children = Widget->GetChildren();
			for (int32 Index = 0; Children != nullptr && Index < Children->Num(); ++Index)
			{
				CountEnabled(Children->GetChildAt(Index), Tag, OutCount);
			}
		}
	}

	TArray<FString> Tags(const TSharedRef<SWidget>& Widget)
	{
		TArray<FString> Found;
		Private::CollectTags(Widget, Found);

		return Found;
	}

	TArray<FString> Texts(const TSharedRef<SWidget>& Widget)
	{
		TArray<FString> Found;
		Private::CollectTexts(Widget, Found);

		return Found;
	}

	int32 CountTag(const TArray<FString>& InTags, const TCHAR* Tag)
	{
		int32 Count = 0;
		for (const FString& Found : InTags)
		{
			Count += (Found == Tag) ? 1 : 0;
		}

		return Count;
	}

	TSharedPtr<SWidget> Find(const TSharedRef<SWidget>& Widget, const FString& Tag)
	{
		for (const TSharedRef<FTagMetaData>& Meta : Widget->GetAllMetaData<FTagMetaData>())
		{
			if (Meta->Tag.ToString() == Tag)
			{
				return Widget;
			}
		}

		FChildren* Children = Widget->GetChildren();
		for (int32 Index = 0; Children != nullptr && Index < Children->Num(); ++Index)
		{
			if (const TSharedPtr<SWidget> Found = Find(Children->GetChildAt(Index), Tag))
			{
				return Found;
			}
		}

		return nullptr;
	}

	int32 CountEnabledTagged(const TSharedRef<SWidget>& Widget, const TCHAR* Tag)
	{
		int32 Count = 0;
		Private::CountEnabled(Widget, Tag, Count);

		return Count;
	}
}
