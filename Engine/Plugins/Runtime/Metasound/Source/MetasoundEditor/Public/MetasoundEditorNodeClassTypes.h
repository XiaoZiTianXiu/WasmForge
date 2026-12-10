// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "MetasoundFrontendDocument.h"

#include "MetasoundEditorNodeClassTypes.generated.h"

#define UE_API METASOUNDEDITOR_API

// Node class listing as scripts and agents read it.

/** A class input or output (FMetasoundFrontendClassVertex), flattened. */
USTRUCT(MinimalAPI, meta = (PythonType))
struct FMetaSoundNodeClassPin
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	FName Name;

	/** MetaSound data type, e.g. "Audio", "Float". None when the type resolves on connection. */
	UPROPERTY(meta = (PythonReadOnly))
	FName TypeName;

	/** Value for a pin read once at construction, Reference for one read every block. */
	UPROPERTY(meta = (PythonReadOnly))
	EMetasoundFrontendVertexAccessType AccessType = EMetasoundFrontendVertexAccessType::Unset;

	/** What the pin is for, from the class author. Often the only record of its meaning. */
	UPROPERTY(meta = (PythonReadOnly))
	FString Description;

	/** Class default; what clearing an authored value restores. Empty for outputs. */
	UPROPERTY(meta = (PythonReadOnly))
	FString Default;
};

/** Every input and output pin a node class declares. */
USTRUCT(MinimalAPI, meta = (PythonType))
struct FMetaSoundNodeClassPins
{
	GENERATED_BODY()

	FMetaSoundNodeClassPins() = default;
	UE_API explicit FMetaSoundNodeClassPins(const FMetasoundFrontendClassInterface& InInterface);

	UPROPERTY(meta = (PythonReadOnly))
	TArray<FMetaSoundNodeClassPin> Inputs;

	UPROPERTY(meta = (PythonReadOnly))
	TArray<FMetaSoundNodeClassPin> Outputs;
};

/**
 * One node: its matching classes, which differ only in variant or name suffix. Best first.
 *
 * Class triple: Namespace, Name and a Variants entry. Where Suffixes is populated, the name is Name,
 * a space and a suffix, and Variants holds the one variant those classes share.
 */
USTRUCT(MinimalAPI, meta = (PythonType))
struct FMetaSoundNodeClassGroup
{
	GENERATED_BODY()

	/** Empty for an asset. */
	UPROPERTY(meta = (PythonReadOnly))
	FString Namespace;

	/** Shared prefix where Suffixes is populated. A GUID for an asset. */
	UPROPERTY(meta = (PythonReadOnly))
	FString Name;

	/**
	 * Highest registered. A node's classes at different majors form separate groups. Informational:
	 * describing and adding resolve the highest themselves.
	 */
	UPROPERTY(meta = (PythonReadOnly))
	int32 MajorVersion = 0;

	/** Highest registered, of the best-ranked class. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 MinorVersion = 0;

	/** Editor label, empty unless every class shares it. For an asset, its asset name. */
	UPROPERTY(meta = (PythonReadOnly))
	FString DisplayName;

	/** Of the best-ranked class. */
	UPROPERTY(meta = (PythonReadOnly))
	FString Description;

	/** Palette category path of the best-ranked class, outermost first. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FString> Category;

	/** Variant segments, best first. Never empty; an entry is empty for a class registering none. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FString> Variants;

	/**
	 * Name suffixes, best first, e.g. "(Mono, 2)", for nodes generated per channel or input count.
	 * Usually empty.
	 */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FString> Suffixes;

	/** Classes matched. More than listed when the list was capped. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 TotalClasses = 0;
};

/**
 * One page of matching groups, best first. Order depends only on the query and the registered
 * classes.
 */
USTRUCT(MinimalAPI, meta = (PythonType))
struct FMetaSoundNodeClassSearchResult
{
	GENERATED_BODY()

	/** Groups matched across all pages. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 TotalMatches = 0;

	/** Index of this page's first group, clamped to TotalMatches. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 FirstResult = 0;

	UPROPERTY(meta = (PythonReadOnly))
	TArray<FMetaSoundNodeClassGroup> Results;
};

/** Pending node class search. On a cold editor, completes only once the asset scan settles. */
UCLASS(MinimalAPI)
class UMetaSoundNodeClassSearchAsyncResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	// The base resolves schema and payload by this name.
	bool SetValue(FMetaSoundNodeClassSearchResult&& InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}

	UPROPERTY(meta = (PythonReadOnly))
	FMetaSoundNodeClassSearchResult Value;
};

#undef UE_API
