// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Cache/WFIdentity.h"
#include "Containers/StringConv.h"
#include "Hash/CityHash.h"

namespace UE::WidgetFinder::Private::Identity
{
	/**
	 * Escapes what the grammar treats as structural inside a one-argument `key(value)` term, so the segment
	 * reads back as the literal it came from, eg: the `*` of a templated type such as SListView<UObject*>. Backslash first, or it escapes the escapes added after it.
	 * Comma and `]` are not structural here: a single argument reads through commas, and `]` closes `[...]`.
	 */
	static FString EscapeArg(const FString& Value)
	{
		return Value
			.Replace(TEXT("\\"), TEXT("\\\\"))
			.Replace(TEXT("*"), TEXT("\\*"))
			.Replace(TEXT(")"), TEXT("\\)"));
	}

	FString ComposeSegment(const FString& TypeName, const FString& AnchorKey, const FString& AnchorValue, int32 NthTypeOrNone)
	{
		TArray<FString, TInlineAllocator<3>> Conjuncts;
		Conjuncts.Add(FString::Printf(TEXT("type(%s)"), *EscapeArg(TypeName)));

		if (!AnchorKey.IsEmpty() && !AnchorValue.IsEmpty())
		{
			Conjuncts.Add(FString::Printf(TEXT("%s(%s)"), *AnchorKey, *EscapeArg(AnchorValue)));
		}

		if (NthTypeOrNone != INDEX_NONE)
		{
			Conjuncts.Add(FString::Printf(TEXT("nthtype(%d)"), NthTypeOrNone));
		}

		if (Conjuncts.Num() == 1)
		{
			return Conjuncts[0];
		}
		return FString::Printf(TEXT("and(%s)"), *FString::Join(Conjuncts, TEXT(", ")));
	}

	FWidgetId HashSelector(const FString& Selector)
	{
		const FTCHARToUTF8 Utf8(*Selector);
		const uint64 Hash = CityHash64(Utf8.Get(), Utf8.Length());
		// Zero is the "no widget" id a root's parent uses, so nudge the one hash that would collide with it.
		return FWidgetId(Hash != 0 ? Hash : 1);
	}
}
