// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PlaySessionUrlOptions.h"
#include "Internationalization/Internationalization.h"
#include "Misc/Char.h"
#include "Templates/UnrealTemplate.h"

#if WITH_EDITOR
namespace UE::PlaySession
{
	bool ParseUrlOptions(const FString& UrlOptions, TArray<FString>& OutOptions, FText& OutError)
	{
		if (!UrlOptions.IsEmpty() && (!UrlOptions.StartsWith(TEXT("?")) || UrlOptions.Len() == 1))
		{
			OutError = NSLOCTEXT("PlaySessionUrlOptions", "InvalidPrefix", "URL options must be empty or use '?Key=Value?Flag', for example '?Teams=1?Difficulty=Hard'. Map paths and command-line parameters are not supported.");
			return false;
		}

		for (const TCHAR Character : UrlOptions)
		{
			if (Character == TEXT('#') || Character == TEXT('"') || FChar::IsControl(Character))
			{
				OutError = NSLOCTEXT("PlaySessionUrlOptions", "InvalidCharacter", "URL options cannot contain fragments, double quotes or control characters.");
				return false;
			}
		}

		TArray<FString> ParsedOptions;
		if (!UrlOptions.IsEmpty())
		{
			UrlOptions.Mid(1).ParseIntoArray(ParsedOptions, TEXT("?"), false);
			for (const FString& Option : ParsedOptions)
			{
				if (Option.IsEmpty() || Option[0] == TEXT('=') || FChar::IsWhitespace(Option[0]))
				{
					OutError = NSLOCTEXT("PlaySessionUrlOptions", "InvalidKey", "URL options require a non-empty key without leading whitespace.");
					return false;
				}
			}
		}

		OutOptions = MoveTemp(ParsedOptions);
		OutError = FText::GetEmpty();
		return true;
	}
}
#endif
