// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/** Stable model-facing error codes shared across dialects. Existing spellings are public API.
 *  Dialect-specific codes live with that dialect; codes shared by multiple dialects live here. */
namespace UE::GraphDsl::ErrorCodes
{
	// --- Asset, domain, and schema routing ---
	inline constexpr FLazyName AssetLoadFailed(TEXT("asset-load-failed"));
	inline constexpr FLazyName AssetPackageNotLoaded(TEXT("asset-package-not-loaded"));
	inline constexpr FLazyName WrongAssetClass(TEXT("wrong-asset-class"));
	inline constexpr FLazyName UnsupportedAssetClass(TEXT("unsupported-asset-class"));
	inline constexpr FLazyName SchemaUnsupported(TEXT("schema-unsupported"));

	// --- Scope addressing ---
	inline constexpr FLazyName MalformedScope(TEXT("malformed-scope"));
	inline constexpr FLazyName UnknownScopeSegment(TEXT("unknown-scope-segment"));

	// --- Sessions and staged edits ---
	inline constexpr FLazyName NoReadSession(TEXT("no-read-session"));
	inline constexpr FLazyName StaleRevision(TEXT("stale-revision"));
	inline constexpr FLazyName RevisionMismatch(TEXT("revision-mismatch"));
	inline constexpr FLazyName MalformedEdit(TEXT("malformed-edit"));
	inline constexpr FLazyName EditAnchorMissing(TEXT("edit-anchor-missing"));
	inline constexpr FLazyName EditAnchorAmbiguous(TEXT("edit-anchor-ambiguous"));

	// --- Parsing and document structure ---
	inline constexpr FLazyName ParseFailed(TEXT("parse-failed"));
	inline constexpr FLazyName UnknownTopLevelForm(TEXT("unknown-top-level-form"));
	inline constexpr FLazyName MissingDocumentName(TEXT("missing-document-name"));
	inline constexpr FLazyName InvalidDocumentName(TEXT("invalid-document-name"));
	inline constexpr FLazyName DuplicateDocument(TEXT("duplicate-document"));
	inline constexpr FLazyName ScopedWriteNotSingle(TEXT("scoped-write-not-single"));
	inline constexpr FLazyName ScopedWriteWrongHead(TEXT("scoped-write-wrong-head"));
	inline constexpr FLazyName ScopedWriteRenamed(TEXT("scoped-write-renamed"));
	inline constexpr FLazyName MultipleGraphForms(TEXT("multiple-graph-forms"));

	// --- Entry deletion tombstones ---
	inline constexpr FLazyName MalformedDeleteTombstone(TEXT("malformed-delete-tombstone"));
	inline constexpr FLazyName DeleteConflictsWithEntry(TEXT("delete-conflicts-with-entry"));
	inline constexpr FLazyName DeleteNotSupported(TEXT("delete-not-supported"));
	inline constexpr FLazyName MainDocumentUndeletable(TEXT("main-document-undeletable"));

	// --- Names and references ---
	inline constexpr FLazyName MalformedBind(TEXT("malformed-bind"));
	inline constexpr FLazyName InvalidBindName(TEXT("invalid-bind-name"));
	inline constexpr FLazyName DuplicateBindName(TEXT("duplicate-bind-name"));
	inline constexpr FLazyName UnknownReference(TEXT("unknown-reference"));

	// --- Node calls and arguments ---
	inline constexpr FLazyName UnknownNodeType(TEXT("unknown-node-type"));
	inline constexpr FLazyName MissingNodeType(TEXT("missing-node-type"));
	inline constexpr FLazyName MalformedArguments(TEXT("malformed-arguments"));
	inline constexpr FLazyName MalformedMeta(TEXT("malformed-meta"));
	inline constexpr FLazyName TooManyPositionals(TEXT("too-many-positionals"));
	inline constexpr FLazyName UnknownPin(TEXT("unknown-pin"));
	inline constexpr FLazyName UnknownProperty(TEXT("unknown-property"));
	inline constexpr FLazyName PinValueRejected(TEXT("pin-value-rejected"));

	// --- Data sources (data-flow dialects) ---
	inline constexpr FLazyName NotADataSource(TEXT("not-a-data-source"));

	// --- Params, inputs, outputs (signature sections) ---
	inline constexpr FLazyName MalformedParamDecl(TEXT("malformed-param-decl"));
	inline constexpr FLazyName DuplicateParam(TEXT("duplicate-param"));
	inline constexpr FLazyName UnknownParameter(TEXT("unknown-parameter"));
	inline constexpr FLazyName UnsupportedParamType(TEXT("unsupported-param-type"));
	inline constexpr FLazyName ParamsMisplaced(TEXT("params-misplaced"));

	// --- Entries and graphs ---
	inline constexpr FLazyName UnknownEntry(TEXT("unknown-entry"));

	// --- Read failures: no faithful DSL representation exists ---
	inline constexpr FLazyName ValueNotRepresentable(TEXT("value-not-representable"));

	// --- Apply failures: an editor operation refused or failed ---
	inline constexpr FLazyName NodeCreateFailed(TEXT("node-create-failed"));
	inline constexpr FLazyName ConnectFailed(TEXT("connect-failed"));
	inline constexpr FLazyName DisconnectFailed(TEXT("disconnect-failed"));
	inline constexpr FLazyName PinGrowFailed(TEXT("pin-grow-failed"));
	inline constexpr FLazyName CommentBoxFailed(TEXT("comment-box-failed"));
	inline constexpr FLazyName OutputNodeMissing(TEXT("output-node-missing"));
	inline constexpr FLazyName UnknownNodeId(TEXT("unknown-node-id"));

	// --- Internal invariants: the graph or conversion bookkeeping is in an invalid state ---
	inline constexpr FLazyName InternalInvariant(TEXT("internal-invariant"));
	inline constexpr FLazyName MalformedGraph(TEXT("malformed-graph"));
	inline constexpr FLazyName UnhandledDelta(TEXT("unhandled-delta"));
	// --- Internal failure aggregation and transaction rollback ---
	inline constexpr FLazyName RollbackUnverified(TEXT("rollback-unverified"));
}
