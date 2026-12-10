// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDsl/DslValueForms.h"

#include "GraphDsl/DslAtomClassify.h"

namespace UE::GraphDsl::Values
{
	FDslForm BareOrString(const FString& Text)
	{
		return Atoms::IsSafeBareAtom(Text) ? FDslForm::MakeSymbol(Text) : FDslForm::MakeString(Text);
	}

	FDslForm LocalName(const FString& Name)
	{
		return Atoms::IsSafeBareAtom(Name) ? FDslForm::MakeSymbol(Name) : FDslForm::MakeExternalName(Name);
	}

	bool StripRefPrefix(const FString& Text, FString& OutPath)
	{
		for (const TCHAR* Prefix : { ObjPrefix, ClassPrefix, SoftPrefix })
		{
			if (Text.StartsWith(Prefix, ESearchCase::CaseSensitive))
			{
				OutPath = Text.Mid(FCString::Strlen(Prefix));
				return true;
			}
		}
		return false;
	}

	bool IsTupleForm(const FDslForm& Form)
	{
		if (Form.Kind != EDslFormKind::List || Form.Items.Num() < 2)
		{
			return false;
		}
		for (const FDslForm& Item : Form.Items)
		{
			if (Item.Kind != EDslFormKind::Int && Item.Kind != EDslFormKind::Float)
			{
				return false;
			}
		}
		return true;
	}

	bool IsStructForm(const FDslForm& Form)
	{
		return Form.Kind == EDslFormKind::List && !Form.Items.IsEmpty()
			&& Form.Items[0].Kind == EDslFormKind::Symbol
			&& Form.Items[0].StringValue.Equals(TEXT("struct"), ESearchCase::CaseSensitive);
	}

	bool ParseStructPairs(const FDslForm& Form, TArray<TPair<FString, const FDslForm*>>& OutPairs)
	{
		OutPairs.Reset();
		if (!IsStructForm(Form))
		{
			return false;
		}
		// Skip an informational type tag.
		return ParseKeywordPairs(Form, Form.Items.Num() > 1 && !Form.Items[1].IsKeyword() ? 2 : 1, OutPairs);
	}

	bool ParseKeywordPairs(const FDslForm& Form, int32 First, TArray<TPair<FString, const FDslForm*>>& OutPairs)
	{
		OutPairs.Reset();
		for (int32 Index = First; Index < Form.Items.Num(); Index += 2)
		{
			const FDslForm& Key = Form.Items[Index];
			if (!Key.IsKeyword() || Index + 1 >= Form.Items.Num())
			{
				return false;
			}
			OutPairs.Emplace(Key.KeywordBody(), &Form.Items[Index + 1]);
		}
		return true;
	}
}
