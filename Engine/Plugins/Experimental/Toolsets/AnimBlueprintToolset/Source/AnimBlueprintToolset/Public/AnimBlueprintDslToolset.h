// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GraphDsl/GraphDslServiceTypes.h"
#include "ToolsetRegistry/ToolsetDefinition.h"

#include "AnimBlueprintDslToolset.generated.h"

/**
 * Graph DSL tools for Animation Blueprint assets: AnimGraphs, state machines, and transition rules.
 */
UCLASS(BlueprintType)
class UAnimBlueprintDslToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:

	/**
	 * Reads an Animation Blueprint scope as canonical DSL and returns the revision required by Edit.
	 *
	 * Scope is empty for the whole asset, or an entry name for one entry: an AnimGraph, or a state machine by its path. Backtick-quote a segment containing spaces, syntax characters, or `/`. Set
	 * bIncludePositions only when node positions are needed.
	 *
	 * @param AssetPath         Content-browser path to the Animation Blueprint, e.g. "/Game/Anim/ABP_Hero.ABP_Hero".
	 * @param Scope             Entry name; empty selects the whole asset.
	 * @param bIncludePositions Include :!pos metadata for every node in the output.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "GraphDsl")
	static FGraphDslReadResult Read(
		const FString& AssetPath,
		const FString& Scope = TEXT(""),
		bool bIncludePositions = false);

	/**
	 * Transactionally applies a DSL document and returns its canonical form and a new revision. A
	 * failure leaves the asset unchanged.
	 *
	 * Use Write for a complete document or a large structural change. Use Edit for a targeted
	 * change that can be expressed as exact replacements against text you just read.
	 *
	 * Top-level entries use upsert semantics: omitted entries remain and produce a warning. Entries
	 * cannot be deleted here.
	 *
	 * Dsl is omitted when bDslOmitted is true because the submitted document is already canonical.
	 *
	 * @param AssetPath Content-browser path to the Animation Blueprint.
	 * @param Dsl       Complete DSL document to apply to the selected scope.
	 * @param Scope     Entry name; empty selects the whole asset.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", NonTransactableToolCall), Category = "GraphDsl")
	static FGraphDslWriteResult Write(
		const FString& AssetPath,
		const FString& Dsl,
		const FString& Scope = TEXT(""));

	/**
	 * Applies ordered exact replacements to the latest session text. Revision must come from the
	 * latest Read, Write, or Edit for the same asset and scope; otherwise call Read again.
	 *
	 * The full batch is staged before mutation. The edit fails without a matching session, with a
	 * stale Revision, when an OldString is absent or non-unique unless bReplaceAll is true, or when
	 * the resulting DSL does not parse. Any failure leaves the asset unchanged.
	 *
	 * When bDslOmitted is true, apply the replacements to your existing copy. Otherwise Dsl is the
	 * authoritative canonical text for later edits.
	 *
	 * @param AssetPath Content-browser path to the Animation Blueprint.
	 * @param Edits     Ordered list of text replacements to apply.
	 * @param Revision  Revision token from the most recent Read/Write/Edit on this asset.
	 * @param Scope     Entry selector from the operation that returned Revision.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", NonTransactableToolCall), Category = "GraphDsl")
	static FGraphDslWriteResult Edit(
		const FString& AssetPath,
		const TArray<FGraphDslTextReplacement>& Edits,
		const FString& Revision,
		const FString& Scope = TEXT(""));

	/**
	 * Returns the common grammar followed by the Animation Blueprint dialect reference. Read it
	 * before the first Write or Edit.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "GraphDsl")
	static FString Docs();

	/**
	 * Returns one anim graph node type's schema as a DSL form: its pose inputs and writable properties.
	 * Query unfamiliar node types before writing.
	 *
	 * @param AssetPath Content-browser path to the Animation Blueprint the node would be created in.
	 * @param NodeType  Node type as it appears as a DSL call head; backticks are optional.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "GraphDsl")
	static FString Schema(const FString& AssetPath, const FString& NodeType);
};
