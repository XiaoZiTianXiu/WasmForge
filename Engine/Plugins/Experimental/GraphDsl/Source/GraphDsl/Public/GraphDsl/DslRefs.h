// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GraphDsl/DslForm.h"
#include "GraphDsl/DslNames.h"
#include "Math/IntPoint.h"

/** Shared reference and note grammar. Plain references are Bind or Bind.Pin; '$' and '@' symbols
 * and graph-owned names are never plain references. Notes use trailing comments with '\n' and
 * '\\' escapes. */
namespace UE::GraphDsl::Refs
{
	// Splits at the first dot; a symbol without one has no pin name.
	inline void SplitDottedRef(const FString& Symbol, FString& OutNode, FString& OutPin)
	{
		int32 Dot = INDEX_NONE;
		if (Symbol.FindChar(TEXT('.'), Dot))
		{
			OutNode = Symbol.Left(Dot);
			OutPin = Symbol.Mid(Dot + 1);
		}
		else
		{
			OutNode = Symbol;
			OutPin.Reset();
		}
	}

	// True when Value's node part matches Names exactly, regardless of bExternalName.
	inline bool MatchesAnyName(const FDslForm& Value, const TSet<FDslName>& Names)
	{
		if (Value.Kind != EDslFormKind::Symbol || Value.IsKeyword())
		{
			return false;
		}
		if (Value.StringValue.StartsWith(TEXT("$")) || Value.StringValue.StartsWith(TEXT("@")))
		{
			return false;
		}
		FString NodePart, PinPart;
		SplitDottedRef(Value.StringValue, NodePart, PinPart);
		return Names.Contains(FDslName(NodePart));
	}

	/** True when Value names a local bind that the caller can resolve directly. External names require
	 * graph lookup even when their spelling matches a bind; use MatchesAnyName when only spelling matters. */
	inline bool IsPlainNodeRef(const FDslForm& Value, const TSet<FDslName>& BindNames)
	{
		return !Value.bExternalName && MatchesAnyName(Value, BindNames);
	}

	// Encodes note text as one trailing-comment line after normalizing line endings. The parser trims the comment, so the encoding does too.
	inline FString EncodeNoteText(const FString& Note)
	{
		FString Normalized = Note.Replace(TEXT("\r\n"), TEXT("\n")).Replace(TEXT("\r"), TEXT("\n"));
		return Normalized.Replace(TEXT("\\"), TEXT("\\\\")).Replace(TEXT("\n"), TEXT("\\n")).TrimStartAndEnd();
	}

	// Decodes '\n' and '\\'; other backslashes remain verbatim.
	inline FString DecodeNoteText(const FString& Comment)
	{
		FString Out;
		Out.Reserve(Comment.Len());
		for (int32 Index = 0; Index < Comment.Len(); ++Index)
		{
			if (Comment[Index] == TEXT('\\') && Index + 1 < Comment.Len())
			{
				if (Comment[Index + 1] == TEXT('n'))
				{
					Out.AppendChar(TEXT('\n'));
					++Index;
					continue;
				}
				if (Comment[Index + 1] == TEXT('\\'))
				{
					Out.AppendChar(TEXT('\\'));
					++Index;
					continue;
				}
			}
			Out.AppendChar(Comment[Index]);
		}
		return Out;
	}

	// Returns the decoded note; the node-form trailing comment takes precedence over the bind's.
	inline FString ResolveNodeNote(const FDslForm* NodeForm, const FDslForm* BindForm)
	{
		if (NodeForm != nullptr && !NodeForm->TrailingComment.IsEmpty())
		{
			return DecodeNoteText(NodeForm->TrailingComment);
		}
		return BindForm != nullptr ? DecodeNoteText(BindForm->TrailingComment) : FString();
	}

	// Parses exactly two finite numeric slots into int32 coordinates. Floats round to nearest.
	inline bool TryParsePosValue(const FDslForm& Value, FIntPoint& OutPos)
	{
		auto SlotValue = [](const FDslForm& Slot, int32& Out) -> bool
		{
			if (Slot.Kind == EDslFormKind::Int)
			{
				if (Slot.IntValue < MIN_int32 || Slot.IntValue > MAX_int32)
				{
					return false;
				}
				Out = (int32)Slot.IntValue;
				return true;
			}
			if (Slot.Kind == EDslFormKind::Float)
			{
				if (!FMath::IsFinite(Slot.FloatValue))
				{
					return false;
				}
				const double Rounded = FMath::RoundToDouble(Slot.FloatValue);
				if (Rounded < (double)MIN_int32 || Rounded > (double)MAX_int32)
				{
					return false;
				}
				Out = (int32)Rounded;
				return true;
			}
			return false;
		};
		int32 PosX = 0, PosY = 0;
		if (Value.Kind == EDslFormKind::Array && Value.Items.Num() == 2
			&& SlotValue(Value.Items[0], PosX) && SlotValue(Value.Items[1], PosY))
		{
			OutPos = FIntPoint(PosX, PosY);
			return true;
		}
		return false;
	}
}
