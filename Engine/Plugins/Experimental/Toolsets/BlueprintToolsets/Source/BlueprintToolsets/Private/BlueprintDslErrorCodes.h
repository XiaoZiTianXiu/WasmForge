// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GraphDsl/GraphDslErrorCodes.h"

// Stable model-facing codes specific to Blueprint. Existing spellings are public API.
namespace UE::GraphDsl::BlueprintDsl::ErrorCodes
{
	// The core codes, so ErrorCodes:: in this dialect names both.
	using namespace UE::GraphDsl::ErrorCodes;

	// --- Asset and entry routing ---
	inline constexpr FLazyName UnsupportedGraph(TEXT("unsupported-graph"));
	inline constexpr FLazyName WidgetDesignerUnsupported(TEXT("widget-designer-unsupported"));
	// A function a Widget Blueprint's designer binding names may not be deleted, or have its signature changed, from text.
	inline constexpr FLazyName BoundFunctionDelete(TEXT("bound-function-delete"));
	inline constexpr FLazyName BoundFunctionSignature(TEXT("bound-function-signature"));
	inline constexpr FLazyName LevelNotOpen(TEXT("level-not-open"));
	inline constexpr FLazyName LevelActorReference(TEXT("level-actor-reference"));
	inline constexpr FLazyName EventDeleteNeedsScope(TEXT("event-delete-needs-scope"));
	inline constexpr FLazyName EntrySharesNodes(TEXT("entry-shares-nodes"));
	inline constexpr FLazyName FnGraphMissing(TEXT("fn-graph-missing"));
	// A (macro ...) or (collapsed ...) entry names a graph the Blueprint does not have.
	inline constexpr FLazyName TunnelGraphMissing(TEXT("tunnel-graph-missing"));
	// A (macro ...) or (collapsed ...) entry cannot be deleted from text.
	inline constexpr FLazyName EntryDeleteUnsupported(TEXT("entry-delete-unsupported"));
	inline constexpr FLazyName NoEventGraph(TEXT("no-event-graph"));
	inline constexpr FLazyName EntryCreateFailed(TEXT("entry-create-failed"));
	inline constexpr FLazyName CompileErrors(TEXT("compile-errors"));

	// --- Expression inputs ---
	inline constexpr FLazyName ExpressionInputNotInGraph(TEXT("expression-input-not-in-graph"));
	inline constexpr FLazyName ExpressionInputHasExecPins(TEXT("expression-input-has-exec-pins"));
	inline constexpr FLazyName ExpressionInputPinMissing(TEXT("expression-input-pin-missing"));
	inline constexpr FLazyName ExpressionInputBadBind(TEXT("expression-input-bad-bind"));
	inline constexpr FLazyName ExpressionInputImpure(TEXT("expression-input-impure"));
	inline constexpr FLazyName ExpressionInputDuplicate(TEXT("expression-input-duplicate"));
	inline constexpr FLazyName ExpressionInputBadParameter(TEXT("expression-input-bad-parameter"));

	// --- Node calls and arguments ---
	inline constexpr FLazyName ClassPathNeedsQuotes(TEXT("class-path-needs-quotes"));
	inline constexpr FLazyName InvalidCallHead(TEXT("invalid-call-head"));
	inline constexpr FLazyName KeywordMissingValue(TEXT("keyword-missing-value"));
	inline constexpr FLazyName DuplicateKeyword(TEXT("duplicate-keyword"));
	inline constexpr FLazyName PositionalAfterKeyword(TEXT("positional-after-keyword"));
	inline constexpr FLazyName UnknownExecOutput(TEXT("unknown-exec-output"));
	inline constexpr FLazyName UnknownArrivalPin(TEXT("unknown-arrival-pin"));
	inline constexpr FLazyName NodeRefTakesKeywordsOnly(TEXT("node-ref-takes-keywords-only"));
	inline constexpr FLazyName AnchorRestated(TEXT("anchor-restated"));
	// A (Head :!delete) statement names no anchored node kind, or contradicts another statement of the document.
	inline constexpr FLazyName AnchorDeleteInvalid(TEXT("anchor-delete-invalid"));
	// A timeline statement's (tracks ...) section is malformed or its tracks cannot be set.
	inline constexpr FLazyName TimelineTracksInvalid(TEXT("timeline-tracks-invalid"));
	// An (exit ...) statement is malformed or sits in a graph with no exit tunnel.
	inline constexpr FLazyName ExitMalformed(TEXT("exit-malformed"));
	inline constexpr FLazyName TypeMetaNotApplicable(TEXT("type-meta-not-applicable"));
	inline constexpr FLazyName PureMetaNotApplicable(TEXT("pure-meta-not-applicable"));
	inline constexpr FLazyName CastPurityMismatch(TEXT("cast-purity-mismatch"));
	inline constexpr FLazyName WildcardPinValue(TEXT("wildcard-pin-value"));
	inline constexpr FLazyName ValueFormMisplaced(TEXT("value-form-misplaced"));
	// A (links ...) form is malformed or stands where no input pin takes it.
	inline constexpr FLazyName LinksFormInvalid(TEXT("links-form-invalid"));
	// A (links ...) form names several sources for a pin that holds one link.
	inline constexpr FLazyName SeveralLinksRefused(TEXT("several-links-refused"));
	inline constexpr FLazyName UnknownStringTableEntry(TEXT("unknown-string-table-entry"));
	inline constexpr FLazyName EmptyExpression(TEXT("empty-expression"));
	inline constexpr FLazyName AddComponentExhausted(TEXT("add-component-exhausted"));
	inline constexpr FLazyName ExecNodeAsValue(TEXT("exec-node-as-value"));

	// --- Entry signatures ---
	inline constexpr FLazyName EntryConfigInvalid(TEXT("entry-config-invalid"));
	inline constexpr FLazyName EntrySectionRequired(TEXT("entry-section-required"));
	inline constexpr FLazyName DuplicateEntryLabel(TEXT("duplicate-entry-label"));
	inline constexpr FLazyName SectionNotApplicable(TEXT("section-not-applicable"));
	inline constexpr FLazyName SectionMisplaced(TEXT("section-misplaced"));
	inline constexpr FLazyName SignatureNotEditable(TEXT("signature-not-editable"));
	inline constexpr FLazyName DeclarationNeedsType(TEXT("declaration-needs-type"));

	// --- Statements and control flow ---
	inline constexpr FLazyName StatementNotList(TEXT("statement-not-list"));
	inline constexpr FLazyName UnreachableCode(TEXT("unreachable-code"));
	inline constexpr FLazyName BreakOutsideLoop(TEXT("break-outside-loop"));
	inline constexpr FLazyName BreakInWhile(TEXT("break-in-while"));
	inline constexpr FLazyName ElseNotLast(TEXT("else-not-last"));
	inline constexpr FLazyName MissingCondition(TEXT("missing-condition"));
	inline constexpr FLazyName MalformedFor(TEXT("malformed-for"));
	inline constexpr FLazyName MalformedRange(TEXT("malformed-range"));
	inline constexpr FLazyName MalformedSwitch(TEXT("malformed-switch"));
	inline constexpr FLazyName MalformedCase(TEXT("malformed-case"));
	inline constexpr FLazyName BindNeedsNodeCall(TEXT("bind-needs-node-call"));
	inline constexpr FLazyName BindNoOutput(TEXT("bind-no-output"));
	inline constexpr FLazyName MultiBindCountMismatch(TEXT("multi-bind-count-mismatch"));
	inline constexpr FLazyName ReturnCountMismatch(TEXT("return-count-mismatch"));
	inline constexpr FLazyName SugarArity(TEXT("sugar-arity"));
	inline constexpr FLazyName MalformedComponent(TEXT("malformed-component"));
	inline constexpr FLazyName UnsupportedComponent(TEXT("unsupported-component"));
	inline constexpr FLazyName MalformedDelegate(TEXT("malformed-delegate"));
	inline constexpr FLazyName UnknownDelegateEvent(TEXT("unknown-delegate-event"));
	inline constexpr FLazyName NoDelegateOutput(TEXT("no-delegate-output"));
	inline constexpr FLazyName TrailingNoteInvalid(TEXT("trailing-note-invalid"));

	// --- (goto ...) / :!label statement labels ---
	inline constexpr FLazyName MalformedGoto(TEXT("malformed-goto"));
	inline constexpr FLazyName GotoUnknownLabel(TEXT("goto-unknown-label"));
	inline constexpr FLazyName GotoNoExecInput(TEXT("goto-no-exec-input"));
	inline constexpr FLazyName DuplicateLabel(TEXT("duplicate-label"));

	// --- Cross-scope (stale ...) references ---
	inline constexpr FLazyName MalformedStaleRef(TEXT("malformed-stale-ref"));
	inline constexpr FLazyName StaleRefMisplaced(TEXT("stale-ref-misplaced"));
	inline constexpr FLazyName StaleUnknownBinding(TEXT("stale-unknown-binding"));
	inline constexpr FLazyName StaleAmbiguousBinding(TEXT("stale-ambiguous-binding"));
	inline constexpr FLazyName StaleEntryOutsideScope(TEXT("stale-entry-outside-scope"));
	inline constexpr FLazyName StaleNotAParameter(TEXT("stale-not-a-parameter"));

	// --- Read failures: no faithful DSL representation exists ---
	inline constexpr FLazyName UnresolvedNodeType(TEXT("unresolved-node-type"));
	inline constexpr FLazyName ExecReentry(TEXT("exec-reentry"));
	inline constexpr FLazyName ExecArrivalUnspellable(TEXT("exec-arrival-unspellable"));
	inline constexpr FLazyName TunnelEscape(TEXT("tunnel-escape"));
	inline constexpr FLazyName CollapsedGraphUnreadable(TEXT("collapsed-graph-unreadable"));
	inline constexpr FLazyName StaleUnbound(TEXT("stale-unbound"));
	inline constexpr FLazyName BreakUnspellable(TEXT("break-unspellable"));
	inline constexpr FLazyName MakeUnspellable(TEXT("make-unspellable"));
	inline constexpr FLazyName SplitStructInvalid(TEXT("split-struct-invalid"));
	inline constexpr FLazyName PinDefaultUnreadable(TEXT("pin-default-unreadable"));
	inline constexpr FLazyName ComponentAttrCollision(TEXT("component-attr-collision"));

	// --- Apply failures: an editor operation refused or failed ---
	inline constexpr FLazyName NodeDeleteFailed(TEXT("node-delete-failed"));
	inline constexpr FLazyName GraphDeleteFailed(TEXT("graph-delete-failed"));
	inline constexpr FLazyName NoteSetFailed(TEXT("note-set-failed"));
	inline constexpr FLazyName PuritySetFailed(TEXT("purity-set-failed"));
	inline constexpr FLazyName SwitchCaseSetFailed(TEXT("switch-case-set-failed"));
	inline constexpr FLazyName DelegateEventFailed(TEXT("delegate-event-failed"));
	inline constexpr FLazyName SignatureEditFailed(TEXT("signature-edit-failed"));

	// --- Internal invariants: the graph or conversion bookkeeping is in an invalid state ---
	inline constexpr FLazyName NodeInfoUnreadable(TEXT("node-info-unreadable"));
	inline constexpr FLazyName KnotCycle(TEXT("knot-cycle"));
	inline constexpr FLazyName TunnelCycle(TEXT("tunnel-cycle"));
	inline constexpr FLazyName DataflowCycle(TEXT("dataflow-cycle"));
	inline constexpr FLazyName PinIndexOutOfRange(TEXT("pin-index-out-of-range"));
	inline constexpr FLazyName SplitPinModelMismatch(TEXT("split-pin-model-mismatch"));
	inline constexpr FLazyName PaletteLookupFailed(TEXT("palette-lookup-failed"));
	inline constexpr FLazyName ReshapeLostPin(TEXT("reshape-lost-pin"));
	inline constexpr FLazyName SuppressedFailures(TEXT("suppressed-failures"));
}
