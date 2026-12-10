// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GraphDsl/GraphDslServiceTypes.h"
#include "ToolsetRegistry/ToolsetDefinition.h"

#include "BlueprintDslToolset.generated.h"

/**
 * Graph DSL tools for Blueprint assets, including Level Blueprints, whose path is
 * "<MapPath>.<MapName>:PersistentLevel.<MapName>".
 */
UCLASS(BlueprintType)
class UBlueprintDslToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:

	/**
	 * Reads a Blueprint scope as canonical DSL and returns the revision required by Edit.
	 *
	 * Scope is empty for the whole asset, GraphName for one graph, or GraphName/EntryName for one
	 * entry. Backtick-quote a segment containing spaces, syntax characters, or `/`; `` `A/B` `` is
	 * one segment. Set bIncludePositions only when node positions are needed.
	 *
	 * @param AssetPath        Path to the Blueprint, e.g. "/Game/BP/MyActor.MyActor".
	 * @param Scope            Sub-document selector; empty selects the whole asset.
	 * @param bIncludePositions Include :!pos metadata on each named bind's node.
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
	 * Top-level entries use upsert semantics: omitted entries remain and produce a warning. Delete an
	 * entry with a tombstone such as (event `Foo` :!delete). Deleting a missing entry only warns.
	 *
	 * Dsl is omitted when bDslOmitted is true because the submitted document is already canonical.
	 *
	 * @param AssetPath Path to the Blueprint.
	 * @param Dsl       Complete DSL document to apply to the selected scope.
	 * @param Scope     Sub-document selector; empty selects the whole asset.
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
	 * @param AssetPath Path to the Blueprint.
	 * @param Edits     Ordered list of text replacements to apply.
	 * @param Revision  Revision token from the most recent Read/Write/Edit on this asset.
	 * @param Scope     Sub-document selector from the operation that returned Revision.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write", NonTransactableToolCall), Category = "GraphDsl")
	static FGraphDslWriteResult Edit(
		const FString& AssetPath,
		const TArray<FGraphDslTextReplacement>& Edits,
		const FString& Revision,
		const FString& Scope = TEXT(""));

	/**
	 * Returns the common grammar followed by the Blueprint dialect reference. Read it before the
	 * first Write or Edit.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "GraphDsl")
	static FString Docs();

	/**
	 * Returns one node type's schema as a DSL form. Query unfamiliar node types before writing:
	 *
	 *   (node `Type`
	 *     (in (`Pin` Type) ...)              ; data input pins
	 *     (out (`Pin` Type) ...)             ; data output pins
	 *     (params (`Prop` Type [:over]) ...) ; writable properties, baked as :`Prop` value
	 *     (determines `Prop` ...))           ; properties whose value changes the pin set
	 *
	 * (Enum A B ...) lists writable values. :over marks a property with an override input, supplied
	 * as :`Prop` (wire Source). Write an (Instanced /Script/Pkg.Base) property with a concrete
	 * class-headed value: (class:/Script/Pkg.Concrete :`Field` value ...). Empty sections are omitted.
	 *
	 * @param AssetPath Path to the Blueprint the node would be created in.
	 * @param NodeType  Node type as it appears as a DSL call head; backticks are optional.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "GraphDsl")
	static FString Schema(const FString& AssetPath, const FString& NodeType);

	/**
	 * Returns a line diff of two Blueprints: their graphs as DSL, their collapsed nodes' outputs as one
	 * line per pin, their macro graphs as one line per node, and their class defaults. A line that differs only in whitespace or letter case is shown
	 * old and new, each between bars. Empty when they match.
	 *
	 * @param OldAssetPath Path to the Blueprint on the old side of the diff.
	 * @param NewAssetPath Path to the Blueprint on the new side of the diff.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "GraphDsl")
	static FString Diff(const FString& OldAssetPath, const FString& NewAssetPath);

	/**
	 * Returns Graph DSL node references whose palette name, category or reference contains the query
	 * (case and spaces ignored), with each one's palette category and name. The reference, not the
	 * palette name, is what goes in a Write or Edit call head.
	 *
	 * @param AssetPath Path to the Blueprint whose main event graph (else first other event graph, else first function graph) is searched.
	 * @param Query     Text to look for, e.g. "print string".
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "GraphDsl")
	static FString FindNodeReferences(const FString& AssetPath, const FString& Query);

	//~ Begin UToolsetDefinition interface
	virtual bool IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End UToolsetDefinition interface
};
