// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDsl/DslMetaKeywords.h"

#include "GraphDsl/DslFormArgs.h"
#include "GraphDsl/DslRefs.h"

namespace UE::GraphDsl::Meta
{
	namespace
	{
		const FDslMetaKeywordDesc CoreKeywords[] =
		{
			{ TEXT("pos"),    PosToken,    EDslMetaValueShape::Pos,  /*bAdvisory*/ true,  /*bServiceOwned*/ false, /*bRefuse*/ false, TEXT("[x y] with two numbers") },
			{ TEXT("pinned"), PinnedToken, EDslMetaValueShape::Bool, /*bAdvisory*/ true,  /*bServiceOwned*/ false, /*bRefuse*/ false, TEXT("true or false (the note bubble's pinned state)") },
			{ TEXT("id"),     IdToken,     EDslMetaValueShape::Name, /*bAdvisory*/ true,  /*bServiceOwned*/ true,  /*bRefuse*/ false, TEXT("read-side node identity; stripped by the service before Lower") },
			{ TEXT("delete"), DeleteToken, EDslMetaValueShape::Name, /*bAdvisory*/ false, /*bServiceOwned*/ true,  /*bRefuse*/ false, TEXT("marks a top-level (head Name :!delete) entry tombstone, consumed by the service, or a (Head :!delete) statement a dialect opts into") },
		};
	}

	TConstArrayView<FDslMetaKeywordDesc> CoreMetaKeywords()
	{
		return CoreKeywords;
	}

	const FDslMetaKeywordDesc* FindMetaKeyword(const FString& MetaName, TConstArrayView<FDslMetaKeywordDesc> DomainKeywords)
	{
		for (const TConstArrayView<FDslMetaKeywordDesc> Table : { CoreMetaKeywords(), DomainKeywords })
		{
			for (const FDslMetaKeywordDesc& Desc : Table)
			{
				// Metadata matching must agree with FindKeywordValue and the diff planner.
				if (MetaName.Equals(Desc.Name, ESearchCase::IgnoreCase))
				{
					return &Desc;
				}
			}
		}
		return nullptr;
	}

	EDslMetaExtract ExtractPair(
		const FString& MetaName, const FDslForm& Value, TConstArrayView<FDslMetaKeywordDesc> DomainKeywords,
		const TArray<FString>& Supported, FDslMetaValue& OutValue, FString& OutIssue)
	{
		const FDslMetaKeywordDesc* Desc = FindMetaKeyword(MetaName, DomainKeywords);
		if (Desc == nullptr)
		{
			OutIssue = FString::Printf(TEXT("unknown metadata keyword ':!%s'; ignored"), *MetaName);
			return EDslMetaExtract::Ignored;
		}
		if (Desc->bServiceOwned)
		{
			// Direct domain calls must not treat service-owned metadata as authored state.
			OutIssue = FString::Printf(TEXT("%s is consumed by the service before a dialect sees the document; ignored"), Desc->Token);
			return EDslMetaExtract::Ignored;
		}
		bool bSupported = false;
		for (const FString& Name : Supported)
		{
			bSupported |= Name.Equals(Desc->Name, ESearchCase::IgnoreCase);
		}
		if (!bSupported)
		{
			if (Desc->bRefuseWhereUnsupported)
			{
				OutIssue = FString::Printf(TEXT("%s does not belong here"), Desc->Token);
				return EDslMetaExtract::Error;
			}
			OutIssue = FString::Printf(TEXT("%s is not supported here; ignored"), Desc->Token);
			return EDslMetaExtract::Ignored;
		}

		bool bWellFormed = false;
		switch (Desc->Shape)
		{
		case EDslMetaValueShape::Pos:
			bWellFormed = Refs::TryParsePosValue(Value, OutValue.Pos);
			break;
		case EDslMetaValueShape::Bool:
			bWellFormed = Value.Kind == EDslFormKind::Bool;
			OutValue.bFlag = Value.bBoolValue;
			break;
		case EDslMetaValueShape::Name:
			bWellFormed = Forms::TryNameText(Value, OutValue.Name) && !OutValue.Name.IsEmpty();
			break;
		}
		if (bWellFormed)
		{
			OutValue.Keyword = Desc;
			return EDslMetaExtract::Applied;
		}
		// A malformed semantic value fails because dropping it would silently build something else; an advisory one is ignored.
		OutIssue = FString::Printf(TEXT("%s expects %s, got %s%s"), Desc->Token, Desc->ValueShapeDoc,
			*DescribeForm(Value), Desc->bAdvisory ? TEXT("; ignored") : TEXT(""));
		return Desc->bAdvisory ? EDslMetaExtract::Ignored : EDslMetaExtract::Error;
	}

	void AppendPos(TArray<FDslForm>& Items, const FIntPoint& Pos)
	{
		Items.Add(FDslForm::MakeSymbol(PosToken));
		Items.Add(FDslForm::MakeArray({ FDslForm::MakeInt(Pos.X), FDslForm::MakeInt(Pos.Y) }));
	}

	void AppendPinned(TArray<FDslForm>& Items)
	{
		Items.Add(FDslForm::MakeSymbol(PinnedToken));
		Items.Add(FDslForm::MakeBool(true));
	}
}
