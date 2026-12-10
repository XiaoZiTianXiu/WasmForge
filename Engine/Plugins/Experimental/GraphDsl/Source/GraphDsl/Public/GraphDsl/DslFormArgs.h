// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GraphDsl/DslForm.h"
#include "GraphDsl/DslNames.h"
#include "GraphDsl/DslNumberText.h"

// Shared argument and declaration shape readers. Duplicate-keyword policy remains dialect-specific.
namespace UE::GraphDsl::Forms
{
	// Returns a keyword symbol without its leading ':'.
	inline FString KeywordName(const FDslForm& Form)
	{
		return Form.KeywordBody();
	}

	// Reads a Symbol or String name verbatim; all other shapes fail.
	inline bool TryNameText(const FDslForm& Form, FString& OutName)
	{
		if (Form.Kind == EDslFormKind::Symbol || Form.Kind == EDslFormKind::String)
		{
			OutName = Form.StringValue;
			return true;
		}
		return false;
	}

	// Converts an atom to plain text using canonical numeric spelling. Containers fail.
	inline bool TryValueText(const FDslForm& Form, FString& OutText)
	{
		switch (Form.Kind)
		{
		case EDslFormKind::Symbol:
		case EDslFormKind::String:
			OutText = Form.StringValue;
			return true;
		case EDslFormKind::Int:
			OutText = LexToString(Form.IntValue);
			return true;
		case EDslFormKind::Float:
			OutText = CanonicalDoubleText(Form.FloatValue);
			return true;
		case EDslFormKind::Bool:
			OutText = Form.bBoolValue ? TEXT("true") : TEXT("false");
			return true;
		default:
			return false;
		}
	}

	// Appends parsed arguments and fails on a trailing keyword or a positional after the first keyword.
	inline bool SplitArgs(const TArray<FDslForm>& Items, int32 StartIndex,
		TArray<const FDslForm*>& OutPositionals, TArray<TPair<FString, const FDslForm*>>& OutKeywords,
		FString& OutError)
	{
		int32 Index = StartIndex;
		while (Index < Items.Num() && !Items[Index].IsKeyword())
		{
			OutPositionals.Add(&Items[Index]);
			++Index;
		}
		while (Index < Items.Num())
		{
			if (!Items[Index].IsKeyword())
			{
				OutError = TEXT("expected a :keyword argument");
				return false;
			}
			if (Index + 1 >= Items.Num())
			{
				OutError = FString::Printf(TEXT("keyword '%s' has no value"), *Items[Index].StringValue);
				return false;
			}
			OutKeywords.Add(TPair<FString, const FDslForm*>(KeywordName(Items[Index]), &Items[Index + 1]));
			Index += 2;
		}
		return true;
	}

	/** Reads a declaration into its name, valued keywords, and flags. Stray positionals are
	 * ignored. Keys are case-sensitive: declaration keywords are grammar tokens, not engine
	 * names (FString and FName keys would fold case). */
	inline void ParseDecl(const FDslForm& Decl, FString& OutName,
		TMap<FDslName, const FDslForm*>& OutSpec, TSet<FDslName>& OutFlags)
	{
		if (Decl.Items.Num() == 0)
		{
			return;
		}
		OutName = Decl.Items[0].StringValue;
		int32 Index = 1;
		while (Index < Decl.Items.Num())
		{
			const FDslForm& Tok = Decl.Items[Index];
			if (Tok.IsKeyword())
			{
				FDslName Key(KeywordName(Tok));
				if (Index + 1 < Decl.Items.Num() && !Decl.Items[Index + 1].IsKeyword())
				{
					OutSpec.Add(MoveTemp(Key), &Decl.Items[Index + 1]);
					Index += 2;
				}
				else
				{
					OutFlags.Add(MoveTemp(Key));
					++Index;
				}
			}
			else
			{
				++Index;
			}
		}
	}
}
