// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "ToolsetRegistry/ToolsetDefinition.h"
#include "UObject/ObjectMacros.h"

#include "KnowledgeBaseTools.generated.h"

/** A tool that uses a knowledge base, and how. */
USTRUCT(BlueprintType)
struct FKnowledgeBaseConsumer
{
	GENERATED_BODY()

	/** Fully qualified tool name, e.g. "ControlRigKnowledgeToolset.ControlRigGraphTools.ValidateRigGraph". */
	UPROPERTY(BlueprintReadWrite, Category = "KnowledgeBase")
	FString Tool;

	/** "reads", "writes", or "vocabulary". A vocabulary consumer spells its input from strings this base publishes, so query the base before calling it. */
	UPROPERTY(BlueprintReadWrite, Category = "KnowledgeBase")
	FString Access;

	/** What the tool takes from the base, or puts into it. */
	UPROPERTY(BlueprintReadWrite, Category = "KnowledgeBase")
	FString Purpose;
};

/** One registered knowledge base. */
USTRUCT(BlueprintType)
struct FKnowledgeBaseSummary
{
	GENERATED_BODY()

	/** The handle every other tool takes. */
	UPROPERTY(BlueprintReadWrite, Category = "KnowledgeBase")
	FString Alias;

	/** What the base holds, what question it answers, and the tag vocabulary a query can filter on. Choose a base by this. */
	UPROPERTY(BlueprintReadWrite, Category = "KnowledgeBase")
	FString Description;

	/** "markdown" for a directory of files, "derived" for a base built from live engine state. */
	UPROPERTY(BlueprintReadWrite, Category = "KnowledgeBase")
	FString Kind;

	/** The tools that use this base and how. Empty when the base is for you to read directly. */
	UPROPERTY(BlueprintReadWrite, Category = "KnowledgeBase")
	TArray<FKnowledgeBaseConsumer> Consumers;

	/** True if WriteKnowledge can target this base. Derived bases are read-only. */
	UPROPERTY(BlueprintReadWrite, Category = "KnowledgeBase")
	bool bWritable = false;
};

/** One tag in a knowledge base and how many entries carry it. */
USTRUCT(BlueprintType)
struct FKnowledgeBaseTagSummary
{
	GENERATED_BODY()

	/** The tag exactly as QueryKnowledgeBase's Tags filter needs it. */
	UPROPERTY(BlueprintReadWrite, Category = "KnowledgeBase")
	FString Tag;

	/** How many entries carry the tag. */
	UPROPERTY(BlueprintReadWrite, Category = "KnowledgeBase")
	int32 NumEntries = 0;
};

/** One search result. Bodies may be truncated; GetKnowledgeEntry returns the full payload. */
USTRUCT(BlueprintType)
struct FKnowledgeBaseHit
{
	GENERATED_BODY()

	/** Pass to GetKnowledgeEntry for the full body, or to WriteKnowledge as EntryId to replace this entry. */
	UPROPERTY(BlueprintReadWrite, Category = "KnowledgeBase")
	FString Id;

	/** One line describing the entry. */
	UPROPERTY(BlueprintReadWrite, Category = "KnowledgeBase")
	FString Summary;

	UPROPERTY(BlueprintReadWrite, Category = "KnowledgeBase")
	TArray<FString> Tags;

	/** The entry payload as JSON. Truncated unless this came from GetKnowledgeEntry. */
	UPROPERTY(BlueprintReadWrite, Category = "KnowledgeBase")
	FString Body;

	/** True if Body was shortened, so GetKnowledgeEntry will return more. */
	UPROPERTY(BlueprintReadWrite, Category = "KnowledgeBase")
	bool bBodyTruncated = false;

	/** Where the entry came from. For a markdown base, the file path relative to the base, e.g. "limbs/ik-setup.md"; drop ".md" to reuse it as a WriteKnowledge FileId. */
	UPROPERTY(BlueprintReadWrite, Category = "KnowledgeBase")
	FString Source;

	/** The id of the prose entry explaining this one, or empty. Fetch it to learn why the entry exists. */
	UPROPERTY(BlueprintReadWrite, Category = "KnowledgeBase")
	FString Parent;

	/** Relevance, lower is better. Zero when the query carried no text. */
	UPROPERTY(BlueprintReadWrite, Category = "KnowledgeBase")
	float Score = 0.0f;
};

/** Tools for discovering, searching, and writing knowledge bases. */
UCLASS(BlueprintType, MinimalAPI)
class UKnowledgeBaseTools : public UToolsetDefinition
{
	GENERATED_BODY()

public:

	/**
	 * Lists every registered knowledge base. Call this first: aliases are the handle every other tool takes
	 * and they vary by project. Choose a base by its Description. A base with a "vocabulary" consumer is the
	 * catalogue that tool's input is spelled from, so query it before calling that tool. Builds nothing.
	 * @return One summary per registered base, sorted by alias.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "KnowledgeBase")
	static KNOWLEDGEBASETOOLSET_API TArray<FKnowledgeBaseSummary> ListKnowledgeBases();

	/**
	 * Lists the tags a base's entries carry, most common first, so a Tags filter is spelled from what exists
	 * rather than guessed. Tags are exact strings: "simulation" does not match "Simulation".
	 * Raises an error if the alias is not registered or the base fails to build.
	 * @param Alias The base to inspect, from ListKnowledgeBases.
	 * @param Prefix Only tags starting with this, e.g. "layer:" for one family; empty for every tag.
	 * @param Limit Maximum tags to return, or zero for all of them.
	 * @return Tags with the number of entries carrying each, most common first.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "KnowledgeBase")
	static KNOWLEDGEBASETOOLSET_API TArray<FKnowledgeBaseTagSummary> ListKnowledgeBaseTags(
		const FString& Alias,
		const FString& Prefix,
		int32 Limit = 50);

	/**
	 * Searches one base. Text is matched as plain words and ranked; Tags keep only entries carrying all of
	 * them; both empty lists the whole base. Bodies are truncated; GetKnowledgeEntry returns a hit's full payload.
	 * Raises an error if the alias is not registered or the base fails to build.
	 * @param Alias The base to search, from ListKnowledgeBases.
	 * @param Text Words to match, or empty to filter by tags alone.
	 * @param Tags Tags an entry must all carry, spelled as ListKnowledgeBaseTags reports them; empty for no filter.
	 * @param Limit Maximum results to return, or zero for all of them.
	 * @return Hits, best first.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "KnowledgeBase")
	static KNOWLEDGEBASETOOLSET_API TArray<FKnowledgeBaseHit> QueryKnowledgeBase(
		const FString& Alias,
		const FString& Text,
		const TArray<FString>& Tags,
		int32 Limit = 20);

	/**
	 * Returns one entry by id with its full body. Ids are exact, so take them from QueryKnowledgeBase hits
	 * rather than composing them; a miss names the nearest ids the base holds.
	 * Raises an error if the alias is not registered or no entry has that id.
	 * @param Alias The base holding the entry.
	 * @param EntryId The entry id, exactly as a hit reported it.
	 * @return The entry, with bBodyTruncated false.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "KnowledgeBase")
	static KNOWLEDGEBASETOOLSET_API FKnowledgeBaseHit GetKnowledgeEntry(const FString& Alias, const FString& EntryId);

	/**
	 * Writes a structured entry into a markdown base as a JSON block, preserving the prose and other blocks
	 * in the file. An existing EntryId is replaced in the file that holds it, wherever that is; an empty
	 * EntryId appends a new entry to the file FileId names, creating the file if absent. Reuse the stem of a
	 * hit's Source as FileId so a topic accumulates rather than sprawls.
	 * Only markdown bases are writable; check bWritable in ListKnowledgeBases first.
	 * Raises an error if the alias is not registered, the base is read-only, BodyJson is not a JSON object,
	 * or the file cannot be written.
	 * @param Alias The markdown base to write into.
	 * @param FileId The file to add a new entry to, without extension, e.g. "ik-setup" or "limbs/ik-setup". Ignored when EntryId already exists.
	 * @param Summary One line describing the entry. This is what search ranks and returns.
	 * @param Tags Tags to attach to the entry.
	 * @param BodyJson The entry payload as a JSON object. Stored verbatim when it carries no "_parent" member; one at the end is cut out, one anywhere else is removed by reserialising the object condensed.
	 * @param EntryId Existing entry id to replace, or empty to append a new entry.
	 * @return The id of the written entry.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "KnowledgeBase")
	static KNOWLEDGEBASETOOLSET_API FString WriteKnowledge(
		const FString& Alias,
		const FString& FileId,
		const FString& Summary,
		const TArray<FString>& Tags,
		const FString& BodyJson,
		const FString& EntryId);

	/**
	 * Creates an empty markdown base under the project's Content/KnowledgeBases folder, writes the marker
	 * file that lets it be rediscovered on restart, and registers it. An empty base is valid; the first
	 * WriteKnowledge creates its first file.
	 * Raises an error if the alias is already registered or not a valid identifier, if RelativePath is not
	 * one or two plain segments, if the directory already belongs to another base, or if it cannot be written.
	 * @param Alias A short identifier for the base, e.g. "rigging". Lowercase, no spaces.
	 * @param Description What belongs in this base and what question its entries answer, written for whoever reads ListKnowledgeBases next and has to choose between this base and the others.
	 * @param RelativePath Where under Content/KnowledgeBases the base lives, e.g. "Rigging" or "Rigging/Conventions". No absolute paths, no "..".
	 * @return The alias of the created base.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = "KnowledgeBase")
	static KNOWLEDGEBASETOOLSET_API FString CreateMarkdownKnowledgeBase(
		const FString& Alias,
		const FString& Description,
		const FString& RelativePath);
};
