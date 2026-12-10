// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDsl/DslTextEdits.h"

#include "GraphDsl/GraphDslErrorCodes.h"

namespace UE::GraphDsl
{
	namespace
	{
		int32 CountOccurrences(const FString& Haystack, const FString& Needle)
		{
			int32 Count = 0;
			int32 From = 0;
			/** From must stay in range: FString::Find clamps an out-of-range StartPosition to
			 * Len()-1 rather than failing, which re-finds a match ending at the last character
			 * forever. */
			while (From < Haystack.Len())
			{
				const int32 Found = Haystack.Find(Needle, ESearchCase::CaseSensitive, ESearchDir::FromStart, From);
				if (Found == INDEX_NONE)
				{
					break;
				}
				++Count;
				From = Found + Needle.Len();
			}
			return Count;
		}

		FString ReplaceFirst(const FString& Text, const FString& Old, const FString& New)
		{
			const int32 Found = Text.Find(Old, ESearchCase::CaseSensitive, ESearchDir::FromStart, 0);
			return Text.Left(Found) + New + Text.RightChop(Found + Old.Len());
		}

		TValueOrError<FString, FDslTextEditError> Fail(int32 Index, FName ErrorCode, FString&& Message)
		{
			return MakeError(FDslTextEditError{ Index, ErrorCode, MoveTemp(Message) });
		}
	}

	TValueOrError<FString, FDslTextEditError> ApplyTextEdits(
		const FString& BaseText, const TArray<FDslTextEdit>& Edits)
	{
		if (Edits.Num() == 0)
		{
			return Fail(INDEX_NONE, ErrorCodes::MalformedEdit, TEXT("edits must be a non-empty list of {old_string, new_string} objects"));
		}

		FString Text = BaseText;
		for (int32 Index = 0; Index < Edits.Num(); ++Index)
		{
			const FDslTextEdit& Edit = Edits[Index];

			if (Edit.OldString.IsEmpty())
			{
				return Fail(Index, ErrorCodes::MalformedEdit, FString::Printf(TEXT("edit %d: old_string is empty"), Index));
			}
			if (Edit.OldString == Edit.NewString)
			{
				continue;
			}

			const int32 Count = CountOccurrences(Text, Edit.OldString);
			if (Count == 0)
			{
				return Fail(Index, ErrorCodes::EditAnchorMissing, FString::Printf(
					TEXT("edit %d: old_string was not found in the current DSL:\n%s"), Index, *Edit.OldString));
			}
			if (Count > 1 && !Edit.bReplaceAll)
			{
				return Fail(Index, ErrorCodes::EditAnchorAmbiguous, FString::Printf(
					TEXT("edit %d: old_string is not unique (%d matches) - include more surrounding context, or set replace_all=true:\n%s"),
					Index, Count, *Edit.OldString));
			}

			if (Edit.bReplaceAll)
			{
				Text = Text.Replace(*Edit.OldString, *Edit.NewString, ESearchCase::CaseSensitive);
			}
			else
			{
				Text = ReplaceFirst(Text, Edit.OldString, Edit.NewString);
			}
		}

		return MakeValue(MoveTemp(Text));
	}
}
