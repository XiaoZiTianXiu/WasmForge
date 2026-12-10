// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "GraphDslServiceTypes.generated.h"

/**
 * One ordered replacement against the DSL returned by the latest Read. The complete batch is
 * validated before mutation, so an invalid match leaves the asset unchanged.
 */
USTRUCT(BlueprintType)
struct FGraphDslTextReplacement
{
	GENERATED_BODY()

	/** Exact DSL slice to replace, including whitespace. It must be unique unless bReplaceAll is
	 *  set; include enough context to identify it unambiguously. */
	UPROPERTY(BlueprintReadWrite, Category = "GraphDsl",
		meta = (ToolTip = "Exact slice of the working DSL to replace. It must match verbatim and be unique unless bReplaceAll is true; include enough surrounding context to make it unambiguous."))
	FString OldString;

	// Replacement text. Must differ from OldString.
	UPROPERTY(BlueprintReadWrite, Category = "GraphDsl",
		meta = (ToolTip = "Replacement text. Must differ from OldString."))
	FString NewString;

	// Replace every occurrence of OldString instead of requiring a single unique match.
	UPROPERTY(BlueprintReadWrite, Category = "GraphDsl",
		meta = (ToolTip = "Replace every occurrence of OldString instead of requiring a single unique match."))
	bool bReplaceAll = false;
};

/**
 * Return value from a domain toolset's Read: the selected scope's canonical DSL and the
 * revision token needed to anchor a subsequent Edit call.
 */
USTRUCT(BlueprintType)
struct FGraphDslReadResult
{
	GENERATED_BODY()

	// The selected scope's DSL in canonical form. Use this text as the basis for Edit.
	UPROPERTY(BlueprintReadWrite, Category = "GraphDsl",
		meta = (ToolTip = "The selected scope's DSL in canonical form. Use it as the basis for Edit."))
	FString Dsl;

	// Opaque revision token passed unchanged to Edit for staleness detection.
	UPROPERTY(BlueprintReadWrite, Category = "GraphDsl",
		meta = (ToolTip = "Opaque revision token. Pass this unchanged to Edit to guard against the asset changing between Read and Edit."))
	FString Revision;
};

/**
 * Result of Write or Edit: canonical DSL when needed, a new revision, and non-fatal warnings.
 */
USTRUCT(BlueprintType)
struct FGraphDslWriteResult
{
	GENERATED_BODY()

	/** Canonical DSL after the operation. Empty when bDslOmitted because the caller already has
	 *  byte-identical text. */
	UPROPERTY(BlueprintReadWrite, Category = "GraphDsl",
		meta = (ToolTip = "The canonical DSL after the operation. Empty when bDslOmitted is true: the result is exactly the text you could predict, so it is not repeated."))
	FString Dsl;

	/** True when the canonical result matches the Write input or the patched Edit baseline, so Dsl
	 *  is omitted. */
	UPROPERTY(BlueprintReadWrite, Category = "GraphDsl",
		meta = (ToolTip = "True when Dsl is omitted: the canonical result is byte-identical to the text you could already predict, so your copy is correct as-is."))
	bool bDslOmitted = false;

	// New revision token for the asset. Use this to anchor subsequent Edit calls.
	UPROPERTY(BlueprintReadWrite, Category = "GraphDsl",
		meta = (ToolTip = "New revision token. Use this to anchor subsequent Edit calls."))
	FString Revision;

	/** Non-fatal domain issues. Warnings do not affect whether Dsl is omitted; when present, Dsl is
	 *  authoritative. */
	UPROPERTY(BlueprintReadWrite, Category = "GraphDsl",
		meta = (ToolTip = "Non-fatal issues; empty on a clean apply. Warnings do not mean the text changed: when bDslOmitted is true your copy still matches; when Dsl is present, it is the authoritative text."))
	TArray<FString> Warnings;

	// Entries rebuilt whole because statement matching could not decide how they changed.
	UPROPERTY(BlueprintReadWrite, Category = "GraphDsl",
		meta = (ToolTip = "Number of entries rebuilt whole because the edit's statements could not be matched to the existing graph. Zero when every changed statement kept its nodes."))
	int32 EntryFallbacks = 0;
};
