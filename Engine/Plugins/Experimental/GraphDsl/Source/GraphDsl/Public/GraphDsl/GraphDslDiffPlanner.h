// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GraphDsl/DslForm.h"
#include "GraphDsl/GraphDslDomain.h"
#include "GraphDsl/GraphDslStatementMatch.h"
#include "Math/IntPoint.h"
#include "Templates/Function.h"

namespace UE::GraphDsl
{
	// Kinds of change produced by the edit planner.
	enum class EGraphDslDeltaKind : uint8
	{
		CreateNode,
		DeleteNode,
		RenameNode,
		Connect,
		Disconnect,
		SetValue,
		ClearValue,
		SetPosition,
		SetNote,
		SetNotePinned,
		SetParamDefault,
		ClearParamDefault,
		ReLowerEntry,
	};

	/** A baseline node ID or a newly created bind name. The service resolves created names to IDs
	 *  before invoking domain operations. */
	struct FGraphDslNodeRef
	{
		// Baseline object ID or newly created bind name, as selected by bIsCreatedName.
		FString Value;
		bool bIsCreatedName = false;

		// Creates a reference to an object present in the session baseline.
		static FGraphDslNodeRef BaselineId(const FString& Id) { return { Id, false }; }

		// Creates a reference resolved after the named bind is created.
		static FGraphDslNodeRef CreatedName(const FString& Name) { return { Name, true }; }
	};

	/**
	 * One classified change; unused fields retain defaults. CreateNode forms contain literals and
	 * metadata only—references become separate Connect deltas. Set/ClearParamDefault is emitted only
	 * for an otherwise unchanged declaration. ReLowerEntry uses EntryHead and Entry for its target,
	 * with Text carrying the reason. Comment boxes are handled by FGraphDslEntryReconcile.
	 */
	struct FGraphDslDelta
	{
		EGraphDslDeltaKind Kind = EGraphDslDeltaKind::ReLowerEntry;

		// Independently addressable entry containing the change; empty at document scope.
		FString Entry;

		// Container head that, together with Entry, identifies the target; empty at document scope.
		FString EntryHead;

		// Existing node targeted by node operations.
		FString NodeId;

		// New bind name for creation or renaming.
		FString BindName;

		/** Node or value form required by the selected Kind. For a ReLowerEntry carrying
		 *  StatementMatches, the annotated baseline entry the matches index into. */
		FDslForm Form;

		// Value key or parameter name required by the selected Kind.
		FString Key;

		// Connection endpoints and pin names.
		FGraphDslNodeRef Src;
		FString SrcPin;
		FGraphDslNodeRef Dst;
		FString DstPin;

		// New position for SetPosition.
		FIntPoint Position = FIntPoint::ZeroValue;

		// New note text, or the reason for ReLowerEntry.
		FString Text;

		// New pinned state for SetNotePinned.
		bool bPinned = false;

		// 1-based source line for error reporting; zero when unknown.
		int32 Line = 0;

		/** ReLowerEntry only, for domains with bStatementMatching: the entry body aligned against
		 *  the baseline (see IGraphDslDomain::LowerEntryMatched). Empty for added entries and changed
		 *  signatures, which rebuild the entry. */
		TArray<FStatementMatch> StatementMatches;

		// ReLowerEntry only: statement matching could not decide, so the entry rebuilds and counts as a fallback.
		bool bMatchUndecided = false;
	};

	/** An entry whose comment boxes must be rebuilt after its deltas. BindRefs lets the service
	 *  stamp edited forms with surviving or newly created node IDs. */
	struct FGraphDslEntryReconcile
	{
		// Entry whose comment boxes must be rebuilt.
		FString Entry;

		// Container head that, together with Entry, identifies the target; empty at document scope.
		FString EntryHead;

		// Maps each bind name in the edited entry to its live node.
		TMap<FString, FGraphDslNodeRef> BindRefs;

		// Why comment-box reconciliation is required.
		FString Reason;

		// 1-based source line for error reporting; zero when unknown.
		int32 Line = 0;
	};

	// Incremental edit plan. A full rebuild ignores Deltas; otherwise reconciliation follows them.
	struct FGraphDslEditPlan
	{
		TArray<FGraphDslDelta> Deltas;

		/** Entries whose comment boxes must be reconciled after the deltas apply. Never contains
		 *  an entry that also carries a ReLowerEntry delta (a rebuilt entry redraws its own
		 *  boxes). */
		TArray<FGraphDslEntryReconcile> Reconciles;

		// True when the entire scoped document must be rebuilt.
		bool bFullReLower = false;

		// Reason bFullReLower was chosen; empty otherwise.
		FString FallbackReason;
	};

	/**
	 * Compares the annotated session baseline with newly parsed forms. The planned operations must
	 * produce the same graph as rebuilding from the new forms; uncertain changes therefore rebuild
	 * an entry or the whole document. Reorders, duplicate identities, shape-determining values, and
	 * edits inside statement or shorthand forms require a rebuild. Literal tuples and declared value
	 * forms remain incremental when they contain no references to nodes in the current scope.
	 *
	 * Comment-box changes are reconciled after the node operations. Removing an authored
	 * :!pos also requires a rebuild so layout can assign a new position. Domains with container heads
	 * can rebuild one entry; domains without them rebuild the whole document.
	 *
	 * With Info.bStatementMatching, an entry's ReLowerEntry carries its body aligned by
	 * AlignStatements, and an added entry plans as a ReLowerEntry of that entry alone.
	 */
	GRAPHDSL_API FGraphDslEditPlan Plan(
		const TArray<FDslForm>& BaselineAnnotated,
		const TArray<FDslForm>& NewForms,
		const FGraphDslDomainInfo& Info,
		TFunctionRef<bool(const FString& NodeType, const FString& Key)> IsDeterminingKey,
		bool bBaselineHadPositions);
}
