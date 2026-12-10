// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GraphDsl/DslForm.h"
#include "GraphDsl/DslMetaKeywords.h"
#include "GraphDsl/GraphDslError.h"
#include "GraphDsl/GraphDslErrorCodes.h"
#include "GraphDsl/GraphDslStatementMatch.h"
#include "UObject/UObjectBaseUtility.h"

class UObject;
class UClass;

namespace UE::GraphDsl
{
	/** SchemaDslText is the `(node ...)` form returned by Schema. DeterminingKeys lists properties
	 * whose values change the pin set, so edits to them rebuild the entry. */
	struct FGraphDslNodeSchema
	{
		FString SchemaDslText;
		TArray<FString> DeterminingKeys;
	};

	// One endpoint of a graph connection, addressed by domain-issued node ID and pin name.
	struct FGraphDslEndpoint
	{
		FString NodeId;
		FString Pin;
	};

	/** Scope identifies the edited subdocument. EntryHead and Entry identify its independently
	 * rebuildable container and are empty at document scope. A domain unable to resolve this context
	 * must return NotImplemented so the service rebuilds safely. */
	struct FGraphDslOpContext
	{
		FString Scope;
		FString Entry;

		// Container head that, together with Entry, identifies the target; empty at document scope.
		FString EntryHead;
	};

	/** Stores Node's object path as Form's non-textual identity. Raise should stamp each node-backed
	 *  form so later edits and rename remapping can address the same graph object. */
	inline void StampNodeId(FDslForm& Form, const UObjectBaseUtility& Node)
	{
		Form.InternalNodeId = Node.GetPathName();
	}

	// Static metadata used for routing, validation, diffing, documentation, and layout ownership.
	struct FGraphDslDomainInfo
	{
		// Stable identifier for this domain.
		FName DomainName;

		// Asset classes handled by this domain.
		TArray<UClass*> AssetClasses;

		// Top-level heads whose named forms can be diffed and rebuilt independently.
		TArray<FString> ContainerHeads;

		/** Case-sensitive heads for statements the planner does not edit internally. Unchanged forms
		 *  pass through; content changes or structural edits to referenced binds require a rebuild. */
		TArray<FString> StatementHeads;

		/** Case-sensitive heads for list-shaped values. A trailing ':' matches a symbol prefix. Values
		 *  containing references to nodes in the current scope require a rebuild. */
		TArray<FString> ValueFormHeads;

		/** Case-sensitive heads whose forms display as blocks when they contain a list item: the
		 *  signature stays on the head line and each remaining item takes its own line. Display-only
		 *  formatting metadata; parsing accepts any layout and the planner is unaffected. */
		TArray<FString> DisplayBlockHeads;

		/** In executable bodies, every form other than a simple bind declaration is an ordered
		 *  statement whose internals are not edited. Reordering and forward references require a rebuild. */
		bool bExecStatementBodies = false;

		/** The dialect lowers a (wire Ref...) keyword value as edges into that keyword's pin, so the
		 *  planner diffs wire lists incrementally. Dialects without wire forms leave this false and the
		 *  planner treats (wire ...) values as unclassifiable. */
		bool bWireValueForms = false;

		/** Opts into statement-aligned entry edits. A changed entry the planner cannot express as
		 *  granular operations reaches LowerEntryMatched with its body aligned against the baseline,
		 *  an added entry rebuilds only itself, and an Edit or Write carrying (head Name :!delete)
		 *  deletes only that entry instead of rebuilding the document. */
		bool bStatementMatching = false;

		/** The dialect accepts a statement of exactly (Head :!delete) inside an entry body and documents
		 *  what it deletes. The service passes that form through to the dialect instead of refusing it as a
		 *  misplaced tombstone; any other nested :!delete is still refused. */
		bool bStatementDeleteForms = false;

		/** The ':!' keywords this domain owns. Only this domain's lookups see them, so another
		 *  domain may own the same name. The table must outlive the domain, so use static storage. */
		TConstArrayView<Meta::FDslMetaKeywordDesc> MetaKeywords;

		// Core ':!' keywords this domain applies, such as "pos" and "pinned".
		TArray<FString> AcceptedCoreMetaKeywords;

		// Case-sensitive form heads claimed by this domain.
		TArray<FString> Vocabulary;

		// Domain-specific text returned by Docs.
		FString DialectDocs;

		// True when the domain handles layout; otherwise the service adds positions before Lower.
		bool bDomainOwnsLayout = false;
	};

	/** Result of an incremental operation. NotImplemented requests a safe rebuild; after mutation,
	 *  use it only when that rebuild will replace the partial change. Failed rolls back. */
	enum class EGraphDslOpResult : uint8
	{
		Succeeded,
		NotImplemented,
		Failed,
	};

	// Result of deleting an explicitly tombstoned entry.
	enum class EGraphDslDeleteEntry : uint8
	{
		Deleted,
		/** No entry of that head and name exists; the service warns and the write proceeds
		 *  (tombstones are idempotent: the desired state already holds). */
		NotFound,
		Failed,
		NotSupported,
	};

	/** Interface implemented by each graph domain. Raise and Lower are required; unsupported
	 * incremental operations request a rebuild. All methods run on the game thread. A dialect derived
	 * from another keeps its own domain and reuses the base dialect's public API. */
	class IGraphDslDomain
	{
	public:
		virtual ~IGraphDslDomain() = default;

		// Returns the domain's routing, grammar, documentation, and layout metadata.
		virtual const FGraphDslDomainInfo& GetInfo() const = 0;

		/**
		 * Decompile the scoped content of Asset into DSL forms. Scope selects a sub-document (empty
		 * means the whole asset). Raise must emit :!pos on positioned nodes so the service can retain an
		 * annotated baseline for edit planning. The service removes positions from display text when
		 * they were not requested.
		 */
		virtual bool Raise(UObject* Asset, const FString& Scope, TArray<FDslForm>& OutForms, FGraphDslError& OutError) = 0;

		/**
		 * Builds or rebuilds the scoped content of Asset from Forms. Invalid or inapplicable input
		 * returns false with OutError filled, causing the transaction to roll back. Use OutWarnings
		 * only for recoverable cases where the DSL cannot express a stricter alternative, such as an
		 * omitted key that means "leave unchanged." On failure, report every detected problem:
		 * FLowerDiagnostics::Fail records the first and AddItem appends the rest.
		 */
		virtual bool Lower(UObject* Asset, const FString& Scope, const TArray<FDslForm>& Forms, TArray<FString>& OutWarnings, FGraphDslError& OutError) = 0;

		/** Delete an explicitly tombstoned top-level entry. Omission never deletes because writes
		 *  upsert. Verification covers the deletion and rolls back invalid dependencies. */
		virtual EGraphDslDeleteEntry DeleteEntry(UObject* Asset, const FString& Scope, const FString& Head, const FString& Name, FGraphDslError& OutError)
		{
			OutError = FGraphDslError::Make(ErrorCodes::DeleteNotSupported, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("the '%s' dialect does not support deleting entries with :!delete."),
				*GetInfo().DomainName.ToString()));
			return EGraphDslDeleteEntry::NotSupported;
		}

		/** Creates the node named BindName from NodeForm and returns its ID. It applies literals and
		 * metadata only; references arrive later as Connect calls. */
		virtual EGraphDslOpResult CreateNode(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& BindName, const FDslForm& NodeForm, FString& OutNodeId, FGraphDslError& OutError)
		{
			return EGraphDslOpResult::NotImplemented;
		}

		// Deletes an existing node by its domain-issued ID.
		virtual EGraphDslOpResult DeleteNode(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, FGraphDslError& OutError)
		{
			return EGraphDslOpResult::NotImplemented;
		}

		/** Rename a node. Return its new ID when IDs are name-derived; the service remaps later
		 *  deltas. Leave OutNewId empty when identity survives renaming. */
		virtual EGraphDslOpResult RenameNode(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, const FString& NewName, FString& OutNewId, FGraphDslError& OutError)
		{
			return EGraphDslOpResult::NotImplemented;
		}

		// Wires two domain-issued node IDs; incremental operations never receive bind names.
		virtual EGraphDslOpResult Connect(UObject* Asset, const FGraphDslOpContext& Ctx, const FGraphDslEndpoint& Src, const FGraphDslEndpoint& Dst, FGraphDslError& OutError)
		{
			return EGraphDslOpResult::NotImplemented;
		}

		// Removes one exact connection between domain-issued node IDs.
		virtual EGraphDslOpResult Disconnect(UObject* Asset, const FGraphDslOpContext& Ctx, const FGraphDslEndpoint& Src, const FGraphDslEndpoint& Dst, FGraphDslError& OutError)
		{
			return EGraphDslOpResult::NotImplemented;
		}

		// Sets one literal property or input pin value on an existing node.
		virtual EGraphDslOpResult SetValue(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, const FString& Key, const FDslForm& Value, FGraphDslError& OutError)
		{
			return EGraphDslOpResult::NotImplemented;
		}

		// Restore Key's default. A missing key is an idempotent success; a missing node fails.
		virtual EGraphDslOpResult ClearValue(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, const FString& Key, FGraphDslError& OutError)
		{
			return EGraphDslOpResult::NotImplemented;
		}

		// Moves an existing node to an exact graph position.
		virtual EGraphDslOpResult SetPosition(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, int32 X, int32 Y, FGraphDslError& OutError)
		{
			return EGraphDslOpResult::NotImplemented;
		}

		// Replaces an existing node's note text; an empty string clears it.
		virtual EGraphDslOpResult SetNote(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, const FString& Note, FGraphDslError& OutError)
		{
			return EGraphDslOpResult::NotImplemented;
		}

		// Sets an existing node's note-bubble pinned state (the :!pinned meta keyword).
		virtual EGraphDslOpResult SetNotePinned(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, bool bPinned, FGraphDslError& OutError)
		{
			return EGraphDslOpResult::NotImplemented;
		}

		/** Set a parameter default in an otherwise unchanged declaration. Return NotImplemented when
		 *  the entry is ambiguous or the value cannot coerce. */
		virtual EGraphDslOpResult SetParamDefault(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& ParamName, const FDslForm& Value, FGraphDslError& OutError)
		{
			return EGraphDslOpResult::NotImplemented;
		}

		/** Resets ParamName to the zero-init used when :default is absent. Same result contract as
		 *  SetParamDefault. */
		virtual EGraphDslOpResult ClearParamDefault(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& ParamName, FGraphDslError& OutError)
		{
			return EGraphDslOpResult::NotImplemented;
		}

		/**
		 * Applies one changed entry against its session baseline, keeping the graph objects of matched
		 * statements. Called only for domains with bStatementMatching, before LowerEntry. BaselineEntry
		 * is the annotated baseline form, so its statements carry the InternalNodeIds Raise stamped.
		 * EntryForm is the prepared desired form, as LowerEntry would receive it. Matches aligns the two
		 * bodies; its indices address BaselineEntry.Items and EntryForm.Items, and signature items are
		 * never part of it. Unchanged statements keep their objects untouched, Changed ones keep their
		 * objects and apply only the difference, Added ones are created and Removed ones deleted.
		 * NotImplemented falls back to LowerEntry; return it only before mutating anything.
		 */
		virtual EGraphDslOpResult LowerEntryMatched(
			UObject* Asset,
			const FGraphDslOpContext& Ctx,
			const FDslForm& BaselineEntry,
			const FDslForm& EntryForm,
			TConstArrayView<FStatementMatch> Matches,
			TArray<FString>& OutWarnings,
			FGraphDslError& OutError)
		{
			return EGraphDslOpResult::NotImplemented;
		}

		// Rebuilds one independently addressable entry; NotImplemented rebuilds the whole document.
		virtual EGraphDslOpResult LowerEntry(UObject* Asset, const FGraphDslOpContext& Ctx, const FDslForm& EntryForm, TArray<FString>& OutWarnings, FGraphDslError& OutError)
		{
			return EGraphDslOpResult::NotImplemented;
		}

		/**
		 * Rebuild one entry's comment boxes after all incremental changes. Forms has undergone the same
		 * validation and layout preparation as Lower, and its binds carry live InternalNodeIds. Rebuild
		 * membership and boxes without preserving box identity. Return NotImplemented when membership
		 * cannot be determined; Failed rolls back the write.
		 */
		virtual EGraphDslOpResult ReconcileCommentBoxes(UObject* Asset, const FGraphDslOpContext& Ctx, TConstArrayView<FDslForm> Forms, FGraphDslError& OutError)
		{
			return EGraphDslOpResult::NotImplemented;
		}

		// Called once before editing; record undo state for the exact target identified by Scope.
		virtual void BeginMutation(UObject* Asset, const FString& Scope) {}

		/** Ends the recorded mutation bracket. Do not re-resolve Scope because the mutation may have
		 * removed its path. A subsequent canonical-readback failure can still undo the transaction
		 * after EndMutation(true). A domain must not cancel a transaction it did not begin: nesting an
		 * FScopedTransaction inside the core transaction is safe, but Cancel() destroys the whole
		 * record because UTransBuffer cannot cancel only part of one. */
		virtual void EndMutation(UObject* Asset, const FString& Scope, bool bSuccess) {}

		/** Verifies a mutation after warnings are drained but before EndMutation. Failure rolls back;
		 *  this hook must not add warnings. */
		virtual bool VerifyAfterMutation(UObject* Asset, const FString& Scope, FGraphDslError& OutError)
		{
			return true;
		}

		/** Moves accumulated operation warnings into OutWarnings after a successful incremental edit.
		 * BeginMutation must clear the buffer because failed edits do not call this method. */
		virtual void TakeMutationWarnings(UObject* Asset, TArray<FString>& OutWarnings) {}

		/**
		 * Returns NodeType's schema for display and edit planning. Asset provides context when the
		 * available types depend on the asset. Domains with asset-independent schemas may ignore it.
		 * Returns false with OutError when the type is unknown or schemas are unsupported.
		 */
		virtual bool GetNodeSchema(UObject* Asset, const FString& NodeType, FGraphDslNodeSchema& OutSchema, FGraphDslError& OutError) const
		{
			OutError = FGraphDslError::Make(ErrorCodes::SchemaUnsupported, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("the '%s' dialect does not provide node schemas."),
				*GetInfo().DomainName.ToString()));
			return false;
		}

		/** Monotonic graph-change counter, or zero to use raise-and-hash staleness detection. Return
		 * non-zero only when every mutation path advances the counter: the service trusts it, so a
		 * missed increment can admit a stale Edit. External counters may conservatively mark a restored
		 * rollback stale. */
		virtual uint64 GetChangeCounter(UObject* Asset) const
		{
			return 0;
		}
	};
}
