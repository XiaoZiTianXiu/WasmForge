// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GraphDsl/GraphDslDomain.h"
#include "GraphDsl/GraphDslSession.h"
#include "GraphDsl/DslTextEdits.h"
#include "Templates/Function.h"
#include "Templates/ValueOrError.h"

namespace UE::GraphDsl
{
	struct FGraphDslEditPlan;

	// Successful operation result with canonical text, revision, and non-fatal warnings.
	struct FGraphDslResult
	{
		// Canonical DSL after the operation.
		FString Dsl;

		// Revision token for a later Edit call.
		FString Revision;

		// Non-fatal issues reported while building the graph.
		TArray<FString> Warnings;

		// True only when Edit completed through granular operations.
		bool bUsedFastPath = false;

		// True when the caller's input or patched baseline is already the canonical result.
		bool bDslMatchesInput = false;

		/** Entries rebuilt whole because statement matching could not decide how they changed,
		 *  summed over the operation. */
		int32 EntryFallbacks = 0;
	};

	/**
	 * One top-level (head `Name` :!delete) marker removed from a written document before Lower.
	 * Head is a declared container head, Name is the parsed entry name, and Line is its source line.
	 */
	struct FGraphDslTombstone
	{
		FString Head;
		FString Name;
		int32 Line = 0;
	};

	/**
	 * Game-thread service for Read, Write, Edit, and NodeSchema, with revisioned edit sessions.
	 * Each call supplies the domain that interprets the asset and its DSL.
	 */
	class FGraphDslService
	{
	public:
		// Returns the process-wide service instance.
		GRAPHDSL_API static FGraphDslService& Get();

		// Returns the store of revisioned read sessions.
		FGraphDslSessionManager& GetSessionManager() { return Sessions; }

		// Reads one scope as canonical DSL and records an edit session. Positions are optional.
		GRAPHDSL_API TValueOrError<FGraphDslResult, FGraphDslError> Read(IGraphDslDomain& Domain, const FString& AssetPath, const FString& Scope, bool bIncludePositions);

		/** Parses, validates, lays out, and applies DSL in a transaction that rolls back on failure. With a
		 *  current session for the scope, the document is planned against it like an Edit. */
		GRAPHDSL_API TValueOrError<FGraphDslResult, FGraphDslError> Write(IGraphDslDomain& Domain, const FString& AssetPath, const FString& Dsl, const FString& Scope);

		// Applies staged edits to the matching session revision, using granular operations when safe.
		GRAPHDSL_API TValueOrError<FGraphDslResult, FGraphDslError> Edit(IGraphDslDomain& Domain, const FString& AssetPath, const TArray<FDslTextEdit>& Edits, const FString& Revision, const FString& Scope = FString());

		// Returns one node type's schema. NodeType may be plain or a backtick-delimited call head copied from DSL.
		GRAPHDSL_API TValueOrError<FString, FGraphDslError> NodeSchema(IGraphDslDomain& Domain, const FString& AssetPath, const FString& NodeType);

	private:
		// Runs a mutation transaction, including domain hooks, verification, session recording, and rollback.
		TValueOrError<FGraphDslResult, FGraphDslError> RunMutation(
			UObject* Asset, const FString& AssetPath, const FString& Scope, IGraphDslDomain& Domain,
			const TCHAR* ContextPrefix, const FText& Description, bool bUsedFastPath,
			TFunctionRef<bool(TArray<FString>& OutWarnings, bool& bInOutUsedFastPath, FGraphDslError& OutError)> Mutate);

		// Shared whole-document Lower path for Write and Edit fallbacks.
		TValueOrError<FGraphDslResult, FGraphDslError> BuildFromForms(
			UObject* Asset, const FString& AssetPath, const FString& Scope, IGraphDslDomain& Domain,
			TArray<FDslForm> Forms, TArray<FGraphDslTombstone> Tombstones = TArray<FGraphDslTombstone>());

		/** Applies a granular plan after deleting Tombstones' entries, falling back to a whole-document
		 *  Lower when necessary. */
		TValueOrError<FGraphDslResult, FGraphDslError> ApplyFastPath(
			UObject* Asset, const FString& AssetPath, const FString& Scope, IGraphDslDomain& Domain,
			const FGraphDslEditPlan& EditPlan, TArray<FDslForm> NewForms, TArray<FGraphDslTombstone> Tombstones);

		/** Plans NewForms against a current session and applies the plan, rebuilding the whole document
		 *  when the planner cannot. bWarnOnRebuild reports that rebuild as an edit fallback. Tombstoned
		 *  entries leave the baseline before planning, so only they are deleted. */
		TValueOrError<FGraphDslResult, FGraphDslError> ApplyAgainstSession(
			UObject* Asset, const FString& AssetPath, const FString& Scope, IGraphDslDomain& Domain,
			const FGraphDslSession& Session, TArray<FDslForm> NewForms, bool bWarnOnRebuild,
			TArray<FGraphDslTombstone> Tombstones = TArray<FGraphDslTombstone>());

		// Reads back canonical post-mutation text and records its session before commit.
		bool FinishBuild(
			UObject* Asset, const FString& AssetPath, const FString& Scope, IGraphDslDomain& Domain,
			TArray<FString> Warnings, bool bUsedFastPath, FGraphDslResult& OutResult, FGraphDslError& OutError);

		FGraphDslSessionManager Sessions;
	};

	/** Extracts valid top-level deletion markers before Lower. Head and entry-name comparisons are
	 *  case-insensitive; stray or malformed :!delete usage fails. */
	GRAPHDSL_API bool ExtractTombstones(
		TArray<FDslForm>& Forms, const FGraphDslDomainInfo& Info,
		TArray<FGraphDslTombstone>& OutTombstones, FGraphDslError& OutError);
}
