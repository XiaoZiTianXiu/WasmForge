// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDsl/DslForm.h"

#include "GraphDsl/DslNumberText.h"

namespace UE::GraphDsl
{
	FString FDslForm::Head() const
	{
		if (Kind == EDslFormKind::List && Items.Num() > 0 && Items[0].Kind == EDslFormKind::Symbol)
		{
			return Items[0].StringValue;
		}
		return FString();
	}

	bool FDslForm::IsKeyword() const
	{
		return Kind == EDslFormKind::Symbol && StringValue.StartsWith(TEXT(":"), ESearchCase::CaseSensitive);
	}

	bool FDslForm::IsMetaKeyword() const
	{
		return Kind == EDslFormKind::Symbol && StringValue.StartsWith(TEXT(":!"), ESearchCase::CaseSensitive);
	}

	FString FDslForm::KeywordBody() const
	{
		return IsKeyword() ? StringValue.RightChop(1) : FString();
	}

	FString FDslForm::MetaName() const
	{
		return IsMetaKeyword() ? StringValue.RightChop(2) : FString();
	}

	const FDslForm* FDslForm::FindKeywordValue(FStringView Key) const
	{
		for (int32 Index = 0; Index + 1 < Items.Num(); ++Index)
		{
			const FDslForm& Item = Items[Index];
			if (Item.Kind == EDslFormKind::Symbol && FStringView(Item.StringValue) == Key)
			{
				return &Items[Index + 1];
			}
		}
		return nullptr;
	}

	namespace
	{
		void GatherItemsSkippingMeta(const TArray<FDslForm>& Items, TArray<const FDslForm*>& OutItems)
		{
			for (int32 Index = 0; Index < Items.Num(); ++Index)
			{
				const FDslForm& Item = Items[Index];
				if (Item.IsMetaKeyword())
				{
					++Index;
					continue;
				}
				OutItems.Add(&Item);
			}
		}
	}

	bool FDslForm::Equals(const FDslForm& Other, bool bIgnoreMetaKeywords) const
	{
		if (Kind != Other.Kind)
		{
			return false;
		}

		switch (Kind)
		{
		case EDslFormKind::Symbol:
			/** Symbol text is case-sensitive. bExternalName is also part of identity because an external
			 * name requests graph lookup while the same bare spelling may be a local reference or literal. */
			return bExternalName == Other.bExternalName
				&& StringValue.Equals(Other.StringValue, ESearchCase::CaseSensitive);
		case EDslFormKind::String:
			/** FString::operator== is case-insensitive; string contents are case-significant
			 * (a case-only edit must not compare equal). */
			return StringValue.Equals(Other.StringValue, ESearchCase::CaseSensitive);
		case EDslFormKind::Int:
			return IntValue == Other.IntValue;
		case EDslFormKind::Float:
			// Treat two NaNs as equal so Equals stays reflexive (a form always equals itself).
			return FloatValue == Other.FloatValue
				|| (FMath::IsNaN(FloatValue) && FMath::IsNaN(Other.FloatValue));
		case EDslFormKind::Bool:
			return bBoolValue == Other.bBoolValue;
		case EDslFormKind::List:
		case EDslFormKind::Array:
			break;
		}

		if (bIgnoreMetaKeywords && Kind == EDslFormKind::List)
		{
			TArray<const FDslForm*> LeftItems;
			TArray<const FDslForm*> RightItems;
			GatherItemsSkippingMeta(Items, LeftItems);
			GatherItemsSkippingMeta(Other.Items, RightItems);
			if (LeftItems.Num() != RightItems.Num())
			{
				return false;
			}
			for (int32 Index = 0; Index < LeftItems.Num(); ++Index)
			{
				if (!LeftItems[Index]->Equals(*RightItems[Index], bIgnoreMetaKeywords))
				{
					return false;
				}
			}
			return true;
		}

		if (Items.Num() != Other.Items.Num())
		{
			return false;
		}
		for (int32 Index = 0; Index < Items.Num(); ++Index)
		{
			if (!Items[Index].Equals(Other.Items[Index], bIgnoreMetaKeywords))
			{
				return false;
			}
		}
		return true;
	}

	FDslForm FDslForm::MakeSymbol(const FString& Name)
	{
		FDslForm Form;
		Form.Kind = EDslFormKind::Symbol;
		Form.StringValue = Name;
		return Form;
	}

	FDslForm FDslForm::MakeExternalName(const FString& Name)
	{
		FDslForm Form = MakeSymbol(Name);
		Form.bExternalName = true;
		return Form;
	}

	FDslForm FDslForm::MakeString(const FString& Value)
	{
		FDslForm Form;
		Form.Kind = EDslFormKind::String;
		Form.StringValue = Value;
		return Form;
	}

	FDslForm FDslForm::MakeInt(int64 Value)
	{
		FDslForm Form;
		Form.Kind = EDslFormKind::Int;
		Form.IntValue = Value;
		return Form;
	}

	FDslForm FDslForm::MakeFloat(double Value)
	{
		FDslForm Form;
		Form.Kind = EDslFormKind::Float;
		Form.FloatValue = Value;
		return Form;
	}

	FDslForm FDslForm::MakeBool(bool bValue)
	{
		FDslForm Form;
		Form.Kind = EDslFormKind::Bool;
		Form.bBoolValue = bValue;
		return Form;
	}

	FDslForm FDslForm::MakeList(TArray<FDslForm> InItems)
	{
		FDslForm Form;
		Form.Kind = EDslFormKind::List;
		Form.Items = MoveTemp(InItems);
		return Form;
	}

	FDslForm FDslForm::MakeArray(TArray<FDslForm> InItems)
	{
		FDslForm Form;
		Form.Kind = EDslFormKind::Array;
		Form.Items = MoveTemp(InItems);
		return Form;
	}

	FString DescribeForm(const FDslForm& Form)
	{
		FString Rendered;
		switch (Form.Kind)
		{
		case EDslFormKind::List:
		case EDslFormKind::Array:
		{
			TArray<FString> Parts;
			for (const FDslForm& Item : Form.Items)
			{
				Parts.Add(DescribeForm(Item));
			}
			Rendered = Form.Kind == EDslFormKind::Array
				? FString::Printf(TEXT("[%s]"), *FString::Join(Parts, TEXT(" ")))
				: FString::Printf(TEXT("(%s)"), *FString::Join(Parts, TEXT(" ")));
			break;
		}
		case EDslFormKind::Bool:
			Rendered = Form.bBoolValue ? TEXT("true") : TEXT("false");
			break;
		case EDslFormKind::String:
			Rendered = FString::Printf(TEXT("\"%s\""), *Form.StringValue);
			break;
		case EDslFormKind::Symbol:
			Rendered = Form.StringValue;
			break;
		case EDslFormKind::Int:
			Rendered = LexToString(Form.IntValue);
			break;
		case EDslFormKind::Float:
			Rendered = CanonicalDoubleText(Form.FloatValue);
			break;
		}
		if (Rendered.Len() <= 80)
		{
			return Rendered;
		}
		return Rendered.Left(77) + TEXT("...");
	}

	void RemoveMetaKeywordPairs(TArray<FDslForm>& Forms, FStringView MetaKey)
	{
		for (FDslForm& Form : Forms)
		{
			if (Form.Kind == EDslFormKind::List)
			{
				for (int32 Index = 0; Index < Form.Items.Num(); )
				{
					// Metadata matching is case-insensitive throughout the core.
					if (Form.Items[Index].IsMetaKeyword()
						&& Form.Items[Index].StringValue.Equals(FString(MetaKey), ESearchCase::IgnoreCase))
					{
						const int32 Count = (Index + 1 < Form.Items.Num()) ? 2 : 1;
						Form.Items.RemoveAt(Index, Count);
						continue;
					}
					++Index;
				}
			}
			RemoveMetaKeywordPairs(Form.Items, MetaKey);
		}
	}
}
