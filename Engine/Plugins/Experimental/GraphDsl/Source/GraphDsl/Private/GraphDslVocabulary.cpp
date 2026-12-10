// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDsl/GraphDslVocabulary.h"

#include "GraphDsl/DslMetaKeywords.h"
#include "GraphDsl/DslReservedHeads.h"
#include "GraphDsl/GraphDslDomain.h"

namespace UE::GraphDsl
{
	bool ValidateDomainVocabulary(const FGraphDslDomainInfo& Info, FString& OutError)
	{
		/** Reserved, statement, and value heads are case-sensitive, so a Title Case dialect word may
		 *  coexist with a lowercase core keyword. Container heads are case-insensitive. */
		auto ContainsExact = [](const TArray<FString>& List, const FString& Value)
		{
			for (const FString& Entry : List)
			{
				if (Entry.Equals(Value, ESearchCase::CaseSensitive))
				{
					return true;
				}
			}
			return false;
		};

		// Vocabulary must not overlap the core-reserved heads.
		for (const FString& Head : Info.Vocabulary)
		{
			for (const TCHAR* Reserved : GetReservedHeads())
			{
				if (Head.Equals(Reserved, ESearchCase::CaseSensitive))
				{
					OutError = FString::Printf(
						TEXT("Domain '%s' declares reserved head '%s', which is a core grammar keyword."),
						*Info.DomainName.ToString(), *Head);
					return false;
				}
			}
		}

		// Reject contradictory head classifications before edit planning.
		for (const FString& Head : Info.ContainerHeads)
		{
			for (const TCHAR* Reserved : GetReservedHeads())
			{
				if (Head.Equals(Reserved, ESearchCase::CaseSensitive))
				{
					OutError = FString::Printf(
						TEXT("Domain '%s' declares container head '%s', which is a core grammar keyword."),
						*Info.DomainName.ToString(), *Head);
					return false;
				}
			}
		}
		for (const FString& Head : Info.StatementHeads)
		{
			if (!ContainsExact(Info.Vocabulary, Head))
			{
				OutError = FString::Printf(
					TEXT("Domain '%s' declares statement head '%s' outside its Vocabulary."),
					*Info.DomainName.ToString(), *Head);
				return false;
			}
			if (Info.ContainerHeads.Contains(Head))
			{
				OutError = FString::Printf(
					TEXT("Domain '%s' declares '%s' as both a container head and a statement head."),
					*Info.DomainName.ToString(), *Head);
				return false;
			}
		}
		for (const FString& Head : Info.ValueFormHeads)
		{
			if (Head.EndsWith(TEXT(":")))
			{
				/** A trailing ':' denotes a token prefix, such as "class:" matching
				 * "class:/Script/Pkg.Class", so it has no Vocabulary entry. */
				if (Head.Len() < 2)
				{
					OutError = FString::Printf(
						TEXT("Domain '%s' declares an empty value-form prefix."), *Info.DomainName.ToString());
					return false;
				}
				continue;
			}
			if (!ContainsExact(Info.Vocabulary, Head))
			{
				OutError = FString::Printf(
					TEXT("Domain '%s' declares value-form head '%s' outside its Vocabulary."),
					*Info.DomainName.ToString(), *Head);
				return false;
			}
			if (ContainsExact(Info.StatementHeads, Head) || Info.ContainerHeads.Contains(Head))
			{
				OutError = FString::Printf(
					TEXT("Domain '%s' declares '%s' as a value-form head and a container/statement head."),
					*Info.DomainName.ToString(), *Head);
				return false;
			}
		}
		for (const FString& Head : Info.DisplayBlockHeads)
		{
			if (!ContainsExact(Info.Vocabulary, Head))
			{
				OutError = FString::Printf(
					TEXT("Domain '%s' declares display-block head '%s' outside its Vocabulary."),
					*Info.DomainName.ToString(), *Head);
				return false;
			}
		}

		for (int32 Index = 0; Index < Info.MetaKeywords.Num(); ++Index)
		{
			// The lookup checks the core table first, so a repeated name could never be reached, and ExtractPair ignores service-owned keywords.
			const TCHAR* Name = Info.MetaKeywords[Index].Name;
			if (Info.MetaKeywords[Index].bServiceOwned || Meta::FindMetaKeyword(Name, Info.MetaKeywords.Left(Index)) != nullptr)
			{
				OutError = FString::Printf(
					TEXT("Domain '%s' declares metadata keyword ':!%s' twice, over a core keyword, or as service-owned."),
					*Info.DomainName.ToString(), Name);
				return false;
			}
		}
		for (const FString& Name : Info.AcceptedCoreMetaKeywords)
		{
			const Meta::FDslMetaKeywordDesc* Desc = Meta::FindMetaKeyword(Name, {});
			if (Desc == nullptr || Desc->bServiceOwned)
			{
				OutError = FString::Printf(
					TEXT("Domain '%s' accepts ':!%s', which is not a core keyword a domain can apply."),
					*Info.DomainName.ToString(), *Name);
				return false;
			}
		}

		return true;
	}
}
