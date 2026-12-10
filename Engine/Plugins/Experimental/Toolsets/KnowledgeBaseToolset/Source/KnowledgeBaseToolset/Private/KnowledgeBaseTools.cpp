// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "KnowledgeBaseTools.h"

#include "Algo/Sort.h"
#include "Dom/JsonObject.h"
#include "KnowledgeBaseProvider.h"
#include "KnowledgeBaseRegistry.h"
#include "Kismet/KismetSystemLibrary.h"
#include "MarkdownKnowledgeBaseProvider.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Templates/SharedPointer.h"
#include "Types/KnowledgeBaseEntry.h"
#include "Types/KnowledgeBaseInfo.h"
#include "Types/KnowledgeBaseQuery.h"
#include "UObject/NameTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(KnowledgeBaseTools)

namespace UE::KnowledgeBaseToolset::Private
{
	using namespace UE::KnowledgeBase;

	void RaiseError(const FString& Message)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("KnowledgeBaseToolset: %s"), *Message));
	}

	/** Describes the writable bases for an error message, so a read-only refusal can name an alternative. */
	FString DescribeWritableBases()
	{
		TArray<FString> Writable;
		for (const FKnowledgeBaseInfo& Info : FKnowledgeBaseRegistry::Get().GetRegisteredBases())
		{
			if (Info.bWritable)
			{
				Writable.Add(Info.Alias.ToString());
			}
		}

		if (Writable.IsEmpty())
		{
			return TEXT("There are no writable bases; use CreateMarkdownKnowledgeBase to make one.");
		}

		Algo::Sort(Writable);
		return FString::Printf(TEXT("Writable bases: %s."), *FString::Join(Writable, TEXT(", ")));
	}

	/**
	 * Returns the nearest ids to a missed one, for the error text. A missed id is usually a path or signature one
	 * segment wrong, so it is run as free text: the query tokenizer already splits it on punctuation. Empty when
	 * nothing is close.
	 */
	FString DescribeNearEntries(const FName Alias, const FString& MissedId)
	{
		FKnowledgeBaseQuery Query;
		Query.Base = Alias;
		Query.Text = MissedId;
		Query.Limit = 5;

		const FKnowledgeBaseQueryResult Result = FKnowledgeBaseRegistry::Get().Query(Query);
		if (!Result.IsValid() || Result.Entries.IsEmpty())
		{
			return FString();
		}

		TArray<FString> Ids;
		for (const FKnowledgeBaseResultEntry& Near : Result.Entries)
		{
			Ids.Add(FString::Printf(TEXT("'%s'"), *Near.Entry.Id));
		}

		return FString::Printf(TEXT(" Nearest ids: %s."), *FString::Join(Ids, TEXT(", ")));
	}

	FKnowledgeBaseHit ToHit(const FKnowledgeBaseResultEntry& Result)
	{
		FKnowledgeBaseHit Hit;
		Hit.Id = Result.Entry.Id;
		Hit.Summary = Result.Entry.Summary;
		Hit.Tags = Result.Entry.Tags;
		Hit.Body = Result.Entry.Body;
		Hit.bBodyTruncated = Result.bBodyTruncated;
		Hit.Source = Result.Entry.Source;
		Hit.Parent = Result.Entry.Parent;
		Hit.Score = static_cast<float>(Result.Rank);
		return Hit;
	}

	/**
	 * Resolves an alias, raising the not-registered error and returning null when it is unknown. FNAME_Find, so an
	 * agent-supplied string is never added to the name table: a registered alias already has a name, and an
	 * unregistered one would otherwise grow the table on every guess and crash past NAME_SIZE characters.
	 */
	TSharedPtr<IKnowledgeBaseProvider> ResolveProvider(const FString& Alias, FName& OutAlias)
	{
		// FNAME_Find already answers None past NAME_SIZE; the guard keeps that refusal out of the name table's hands.
		OutAlias = Alias.Len() < NAME_SIZE ? FName(*Alias, FNAME_Find) : FName(NAME_None);
		TSharedPtr<IKnowledgeBaseProvider> Provider = OutAlias.IsNone() ? nullptr : FKnowledgeBaseRegistry::Get().FindProvider(OutAlias);
		if (!Provider.IsValid())
		{
			RaiseError(FString::Printf(
				TEXT("base '%s' is not registered. Call ListKnowledgeBases to see the available aliases."),
				*Alias));
		}

		return Provider;
	}

	/** Lowercase identifier characters only, and short enough to become an FName; the only path that adds a name. */
	bool IsValidAlias(const FString& Alias)
	{
		if (Alias.IsEmpty() || Alias.Len() > FKnowledgeBaseRegistry::MaxAliasLength)
		{
			return false;
		}

		for (const TCHAR Char : Alias)
		{
			const bool bAllowed = (Char >= TEXT('a') && Char <= TEXT('z'))
				|| (Char >= TEXT('0') && Char <= TEXT('9'))
				|| Char == TEXT('.') || Char == TEXT('-') || Char == TEXT('_');
			if (!bAllowed)
			{
				return false;
			}
		}

		return true;
	}
}

TArray<FKnowledgeBaseSummary> UKnowledgeBaseTools::ListKnowledgeBases()
{
	using namespace UE::KnowledgeBase;

	TArray<FKnowledgeBaseSummary> Summaries;
	for (const FKnowledgeBaseInfo& Info : FKnowledgeBaseRegistry::Get().GetRegisteredBases())
	{
		FKnowledgeBaseSummary& Summary = Summaries.AddDefaulted_GetRef();
		Summary.Alias = Info.Alias.ToString();
		Summary.Description = Info.Description;
		Summary.Kind = Info.Kind;
		Summary.bWritable = Info.bWritable;

		Summary.Consumers.Reserve(Info.Consumers.Num());
		for (const FKnowledgeBaseConsumerInfo& ConsumerInfo : Info.Consumers)
		{
			FKnowledgeBaseConsumer& Consumer = Summary.Consumers.AddDefaulted_GetRef();
			Consumer.Tool = ConsumerInfo.Tool;
			Consumer.Access = ConsumerInfo.Access;
			Consumer.Purpose = ConsumerInfo.Purpose;
		}
	}

	Algo::Sort(Summaries, [](const FKnowledgeBaseSummary& A, const FKnowledgeBaseSummary& B)
	{
		return A.Alias < B.Alias;
	});

	return Summaries;
}

TArray<FKnowledgeBaseTagSummary> UKnowledgeBaseTools::ListKnowledgeBaseTags(const FString& Alias, const FString& Prefix, int32 Limit)
{
	using namespace UE::KnowledgeBaseToolset::Private;
	using namespace UE::KnowledgeBase;

	TArray<FKnowledgeBaseTagSummary> Summaries;
	FName AliasName;
	if (!ResolveProvider(Alias, AliasName).IsValid())
	{
		return Summaries;
	}

	TArray<FKnowledgeBaseTagCount> TagCounts;
	FString Error;
	if (!FKnowledgeBaseRegistry::Get().GetTagCounts(AliasName, Prefix, Limit, TagCounts, Error))
	{
		RaiseError(Error);
		return Summaries;
	}

	Summaries.Reserve(TagCounts.Num());
	for (const FKnowledgeBaseTagCount& TagCount : TagCounts)
	{
		FKnowledgeBaseTagSummary& Summary = Summaries.AddDefaulted_GetRef();
		Summary.Tag = TagCount.Tag;
		Summary.NumEntries = TagCount.NumEntries;
	}

	return Summaries;
}

TArray<FKnowledgeBaseHit> UKnowledgeBaseTools::QueryKnowledgeBase(
	const FString& Alias,
	const FString& Text,
	const TArray<FString>& Tags,
	int32 Limit)
{
	using namespace UE::KnowledgeBaseToolset::Private;
	using namespace UE::KnowledgeBase;

	TArray<FKnowledgeBaseHit> Hits;
	FName AliasName;
	if (!ResolveProvider(Alias, AliasName).IsValid())
	{
		return Hits;
	}

	FKnowledgeBaseQuery Query;
	Query.Base = AliasName;
	Query.Text = Text;
	Query.Tags = Tags;
	Query.Limit = Limit;

	const FKnowledgeBaseQueryResult Result = FKnowledgeBaseRegistry::Get().Query(Query);
	if (!Result.IsValid())
	{
		RaiseError(Result.Error);
		return Hits;
	}

	Hits.Reserve(Result.Entries.Num());
	for (const FKnowledgeBaseResultEntry& Entry : Result.Entries)
	{
		Hits.Add(ToHit(Entry));
	}

	return Hits;
}

FKnowledgeBaseHit UKnowledgeBaseTools::GetKnowledgeEntry(const FString& Alias, const FString& EntryId)
{
	using namespace UE::KnowledgeBaseToolset::Private;
	using namespace UE::KnowledgeBase;

	FKnowledgeBaseHit Hit;
	FName AliasName;
	if (!ResolveProvider(Alias, AliasName).IsValid())
	{
		return Hit;
	}

	if (EntryId.IsEmpty())
	{
		RaiseError(TEXT("EntryId is required. Take it from a QueryKnowledgeBase hit."));
		return Hit;
	}

	FKnowledgeBaseEntry Entry;
	FString Error;
	if (!FKnowledgeBaseRegistry::Get().GetEntry(AliasName, EntryId, Entry, Error))
	{
		RaiseError(Error + DescribeNearEntries(AliasName, EntryId));
		return Hit;
	}

	FKnowledgeBaseResultEntry Result;
	Result.Entry = MoveTemp(Entry);
	return ToHit(Result);
}

FString UKnowledgeBaseTools::WriteKnowledge(
	const FString& Alias,
	const FString& FileId,
	const FString& Summary,
	const TArray<FString>& Tags,
	const FString& BodyJson,
	const FString& EntryId)
{
	using namespace UE::KnowledgeBaseToolset::Private;
	using namespace UE::KnowledgeBase;

	FName AliasName;
	TSharedPtr<IKnowledgeBaseProvider> Provider = ResolveProvider(Alias, AliasName);
	if (!Provider.IsValid())
	{
		return FString();
	}

	IWritableKnowledgeBaseProvider* Writable = Provider->AsWritable();
	if (Writable == nullptr)
	{
		// Name the reason and an alternative; "not writable" alone invites a retry.
		RaiseError(FString::Printf(
			TEXT("base '%s' is %s and read-only. It is rebuilt from engine state on every session, so ")
			TEXT("writes would be discarded. %s"),
			*Alias, *Provider->GetKind(), *DescribeWritableBases()));
		return FString();
	}

	// Only a new entry lands in FileId; an existing EntryId is replaced where it lives and the provider ignores FileId.
	if (EntryId.IsEmpty() && !FMarkdownKnowledgeBaseProvider::IsValidFileId(FileId))
	{
		RaiseError(FString::Printf(
			TEXT("'%s' is not a valid FileId. Pass a file stem such as \"ik-setup\" or \"limbs/ik-setup\", ")
			TEXT("without an extension, a drive, a backslash or '..'."),
			*FileId));
		return FString();
	}

	if (Summary.IsEmpty())
	{
		RaiseError(TEXT("Summary is required: it is what search ranks and returns."));
		return FString();
	}

	// An EntryId means "replace this". The provider refuses an id it does not hold, under its own write lock,
	// so this lookup exists only to give the agent the nearest ids when the id is wrong.
	if (!EntryId.IsEmpty())
	{
		FKnowledgeBaseQuery Lookup;
		Lookup.Base = AliasName;
		Lookup.Id = EntryId;
		Lookup.Limit = 1;

		// A lookup that could not run is not a missing entry: telling the agent to append then would create
		// the duplicate this check exists to prevent.
		const FKnowledgeBaseQueryResult Existing = FKnowledgeBaseRegistry::Get().Query(Lookup);
		if (!Existing.IsValid())
		{
			RaiseError(FString::Printf(TEXT("could not look up EntryId '%s' in base '%s': %s Retry the write."), *EntryId, *Alias, *Existing.Error));
			return FString();
		}

		if (Existing.Entries.IsEmpty())
		{
			RaiseError(FString::Printf(
				TEXT("EntryId '%s' is not an entry in base '%s', so there is nothing to replace. Take the id from a QueryKnowledgeBase hit, ")
				TEXT("or pass an empty EntryId to append a new entry.%s"),
				*EntryId, *Alias, *DescribeNearEntries(AliasName, EntryId)));
			return FString();
		}
	}

	TSharedPtr<FJsonObject> Body;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(BodyJson);
	if (!FJsonSerializer::Deserialize(Reader, Body) || !Body.IsValid())
	{
		RaiseError(FString::Printf(
			TEXT("BodyJson is not a valid JSON object. Pass an object such as ")
			TEXT("{\"rule\": \"...\", \"why\": \"...\"}, not a bare value or array. Received: %s"),
			*BodyJson));
		return FString();
	}

	FKnowledgeBaseEntry Entry;
	Entry.Id = EntryId;
	Entry.Summary = Summary;
	Entry.Tags = Tags;
	Entry.Body = BodyJson;

	FString WriteError;
	FString WrittenId;
	if (!Writable->WriteEntry(FileId, Entry, WriteError, WrittenId))
	{
		RaiseError(WriteError);
		return FString();
	}

	return WrittenId;
}

FString UKnowledgeBaseTools::CreateMarkdownKnowledgeBase(
	const FString& Alias,
	const FString& Description,
	const FString& RelativePath)
{
	using namespace UE::KnowledgeBaseToolset::Private;
	using namespace UE::KnowledgeBase;

	if (!IsValidAlias(Alias))
	{
		RaiseError(FString::Printf(
			TEXT("'%s' is not a valid alias. Use lowercase letters, digits, dots, dashes and ")
			TEXT("underscores, with no spaces, at most %d characters."),
			*Alias, FKnowledgeBaseRegistry::MaxAliasLength));
		return FString();
	}

	// Validated above, so this is the one place an agent-supplied string may enter the name table.
	const FName AliasName(*Alias);
	if (FKnowledgeBaseRegistry::Get().IsProviderRegistered(AliasName))
	{
		RaiseError(FString::Printf(
			TEXT("alias '%s' is already registered. Call ListKnowledgeBases to see what exists, or ")
			TEXT("pick another alias."),
			*Alias));
		return FString();
	}

	if (!FMarkdownKnowledgeBaseProvider::IsValidRelativePath(RelativePath))
	{
		RaiseError(FString::Printf(
			TEXT("'%s' is not a valid RelativePath. Pass one or two plain segments under ")
			TEXT("Content/KnowledgeBases, such as \"Rigging\" or \"Rigging/Conventions\"."),
			*RelativePath));
		return FString();
	}

	const FString Directory = FPaths::ProjectContentDir() / TEXT("KnowledgeBases") / RelativePath;
	const TSharedPtr<FMarkdownKnowledgeBaseProvider> Created = FMarkdownKnowledgeBaseProvider::FindOrCreate(AliasName, RelativePath, Description);
	if (!Created.IsValid())
	{
		RaiseError(FString::Printf(
			TEXT("could not create the base at '%s'. The directory may already hold a base under another alias, ")
			TEXT("or it could not be written; see the log."),
			*Directory));
		return FString();
	}

	// The registered check above and FindOrCreate run under different locks, and FindOrCreate hands back an
	// existing base for a registered alias. A base at any other path was registered by someone else in between.
	if (!FPaths::IsSamePath(Created->GetRootDirectory(), Directory))
	{
		RaiseError(FString::Printf(
			TEXT("alias '%s' was registered by another caller at '%s' while this base was being created; nothing was created at '%s'. ")
			TEXT("Call ListKnowledgeBases to see what exists, or pick another alias."),
			*Alias, *Created->GetRootDirectory(), *Directory));
		return FString();
	}

	return Alias;
}
