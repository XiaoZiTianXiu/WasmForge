# GraphDsl

A dialect-agnostic core for projecting an Unreal graph asset into an
S-expression text form, editing the text, and writing it back. The text exists so
that an LLM agent can read and modify a graph; it is an interchange format, not a
storage format, and nothing persists in it.

This document is for **writing a dialect** — a `IGraphDslDomain` implementation
that teaches the core about one kind of graph. The core has no tools of its own;
each dialect's toolset exposes them, and its `Docs` tool returns the grammar. For
a worked example, read the Blueprint dialect in
`BlueprintToolsets/Private/BlueprintDsl*`. A variant of an existing graph kind
derives from it; see "Building on another dialect".

## What the core does, and what it leaves to you

The core owns the *text* and the *edit machinery*. You own the *graph*.

| Core's job | Your job |
|---|---|
| Parse, format and canonicalize the text | Convert graph ↔ forms (`Raise` / `Lower`) |
| Sessions, revision tokens, staleness detection | Report your change counter, or return `0` |
| Diff the old text against the new, plan an edit | Apply individual deltas, or decline them |
| Open, commit and roll back the editor transaction | Call `Modify()` on everything you touch |
| Escalate to a full rebuild whenever anything is uncertain | Say *when* you are uncertain |
| Layered graph layout | Supply clusters, sizes and pinned positions |
| A stable error-code vocabulary for shared failures | Pick the right code, and the right severity |

**Dialects are independent, or derived.** An independent dialect declares its own
heads, metadata keywords and error codes, and nothing it declares can affect another
dialect. Your names are yours; you do not need to check what other dialects use. A
derived dialect is independent in the same way, and also builds on another dialect
through the public API that dialect publishes (see "Building on another dialect"). If
two independent dialects need to coordinate, that is a core bug.

The single most important thing to internalize: **`NotImplemented` is not an
error.** It means "I cannot do this incrementally — rebuild instead," and the core
handles it by re-lowering. Returning it liberally is correct and safe. Returning
`Failed` when you meant `NotImplemented` turns a working write into a failing
edit.

## The minimum viable dialect

`GetInfo`, `Raise`, `Lower`. That is genuinely all, and it gets you Read, Write,
Edit, sessions, revisions, transactions and rollback. Every `Edit` will take the
slow path, because every granular op defaults to `NotImplemented` and the core
escalates in place, adding a warning that says so. That is a shippable dialect; make
it work before you make it fast.

## Building on another dialect

A variant of an existing graph kind is a derived dialect, not a copy of the base. The
Animation Blueprint is a Blueprint with extra graphs, so it derives from the Blueprint
dialect. Follow this pattern:

- Give the variant its own `IGraphDslDomain`, `GetInfo`, vocabulary, error codes,
  `Docs` and toolset, and validate the vocabulary as in step 1. It shares no state with
  the base dialect.
- Reuse the base dialect's expressions and node naming through its public API. Do not
  copy its tables. The Blueprint dialect publishes `RaiseExpressionInputs` and
  `LowerExpressionInputs` for pins fed by expressions, and
  `IBlueprintNodeReferenceProvider` for naming and creating node kinds the Blueprint
  library cannot.
- Split graphs by asset and graph schema so each graph has exactly one dialect. The
  Blueprint dialect writes the event and function graphs of an Animation Blueprint, and
  the animation dialect writes the animation graphs.
- If you need something the base does not publish, ask its owner for an extension
  point. Do not include its private files.
- A base dialect adds only what every derived dialect can use, and knows nothing about
  any of them.

## The authoring path

Each step lists what becomes testable, because the sequence is driven by what you
can verify rather than by what is interesting.

### 1. `GetInfo` — declare your grammar

Fill in `FGraphDslDomainInfo`. Two rules that are not obvious:

**`StatementHeads` and `bExecStatementBodies` are alternatives, not
complements.** The scope model classifies each body form as a bind, then a
declared statement head, then — only if `bExecStatementBodies` is set — an opaque
ordered statement, and otherwise fails as unclassifiable. So an exec dialect with
`if`/`for`/`while`/`return` sets the flag and declares *no* statement heads
(Blueprint does exactly this). A dataflow dialect must enumerate its statement
heads exhaustively, and forgetting one silently kills the fast path for every
document containing it.

**`Vocabulary` is every head your dialect claims, and must contain every entry in
`StatementHeads`, `ValueFormHeads` and `DisplayBlockHeads`, matched
case-sensitively.** Value-form heads ending in `:` are prefixes and need no entry.
It must not contain a core-reserved head (`bind`, `if`, `for` and the rest of
`DslReservedHeads.h`), and no head may be both a statement head and a container
head.

Meta keywords are two fields: `MetaKeywords`, the `:!` keywords your dialect owns
(a table with static storage), and `AcceptedCoreMetaKeywords`, the core keywords you
apply, such as `pos` and `pinned`. Accept only what you implement. The core only
validates these lists; what happens to a keyword you do not accept is up to your
`Lower`, which receives it like any other.

Node *type* names are never declared here. They are graph-owned data, not
grammar.

**Call `ValidateDomainVocabulary(GetInfo(), Error)` in your module's
`StartupModule`, and do not register your toolset if it fails.** Blueprint does
this. Nothing in the core calls it, so a malformed declaration otherwise
produces a dialect that silently does not exist.

Add a one-line test asserting your real `GetInfo()` validates. Nothing else will
catch it.

### 2. `Raise` — graph to forms

Three obligations, each of which fails quietly if you skip it:

- **Stamp `InternalNodeId` on every form a granular edit can address as a whole
  node** — in practice, your binds. Use `StampNodeId(Form, Node)`. Nested value
  forms, positional arguments and control statements are deliberately *not*
  stamped. Skip this and the planner cannot address the node, so the edit rebuilds
  the whole entry, or the whole document if you have no container heads — correct
  output, no error, and the fast path silently unavailable.
- **Emit `:!pos` on every positioned node, unconditionally.** Do not gate it on
  the caller's request or on the position being non-default; the core strips it
  from display text when it wasn't asked for, but keeps it in the planner's
  baseline.
- **Distinguish graph-owned names from document-local ones.** A name you invented
  (a bind, a temporary, a loop variable) is local; a name the graph owns (a node
  type, a pin, an event, an entry) is external. Get this wrong and references
  either fail to parse or become indistinguishable from literal values. Use the
  helpers in `GraphDsl/DslValueForms.h`, as Blueprint does:

| Helper | For |
|---|---|
| `Values::LocalName` | document-introduced names: bare when it can be, backticked only to preserve a spelling |
| `Values::GraphName` | graph-owned names: always backticked |
| `Values::KeywordName` | graph-owned keyword names (`` `:Pin` ``) |
| `Values::BareOrString` | type paths: a value, never backticked |

**Raise must be deterministic.** The same graph must produce byte-identical text
every time, or sessions go stale immediately and canonical-stability tests fail.
Two traps: iterating a `TMap` or `TSet` whose order reaches the output, and
sorting generated names as plain strings once auto-numbering reaches two digits
(`_tmp10` sorts before `_tmp2`). Order by something stable and graph-derived.

**Name graph objects in English.** DSL text must be portable across localized
editors, so read titles and pin names from their source strings, never the
display text. Blueprint has a locale test proving it.

Testable now: golden decompile text. Nothing round-trips yet.

### 3. `Lower` — forms to graph

Four things the core has already done to `Forms` before you see them, in order:

1. Removed tombstoned forms, rejecting malformed or conflicting ones.
2. Stripped `:!id`.
3. Validated your top-level heads, *if* `ContainerHeads` is non-empty.
4. Appended `:!pos [x y]` to every bind that has none, **if `bDomainOwnsLayout` is
   false**. If your `Lower` validates an exact node-form shape, this will break
   you — see step 4.

Then, inside the transaction, it called `DeleteEntry` for each tombstone before
calling you.

And one rule about semantics: **writes upsert.** Omitting an entry never deletes
it. Keep it, and warn using `UpsertKeptWarning`, which tells the author the
tombstone spelling to use instead. Treating omission as deletion means a scoped
write silently destroys the rest of the asset.

**Lower in two passes: names before bodies.** Build a table of every container,
entry and bind name first, then resolve references. Otherwise forward references
fail and you are implicitly requiring the model to emit definitions before uses,
which it will not reliably do.

**Within the second pass, bake literal values and wire producers before you
type-check anything.** Dynamic pin types only settle once values are written, so
checking compatibility early mints spurious conversion nodes.

Testable now: **everything that matters.** Wire up
`TestKit::TDialectConformance<YourAsset>` with `RoundTripCases` and you get
write-equals-`Doc` plus idempotency in one line per case. Do this before writing
another line of dialect code.

### 4. Decide `bDomainOwnsLayout`

Set it **false** only if both hold: every node you want laid out is a
`(bind Name (Type ...))` form, either at the top level or a direct child of a
top-level form — that is all the core's `InjectAutoLayout` recognizes, and it
silently skips anything deeper — **and** your `Lower` tolerates an extra keyword
pair appended to any node form.

Blueprint sets it **true**. You still get the layered layout engine
either way; owning layout means you supply the clusters, sizes and pinned positions
and call `RunLayeredLayout` yourself (the overload taking `ClusterParents` handles
nested comment boxes). `LayeredLayout::EstimateNodeSize` and `PlaceCreatedNode`
cover granular placement.

If you set it true, treat authored `:!pos` as "layout must not move this" and pass
those nodes as `bPinned`.

### 5. The mutation bracket and `VerifyAfterMutation`

Derive from `TGraphDslDomainBase<YourAsset, YourScratch>` and override the typed
`OnBeginMutation`/`OnEndMutation` hooks. Your scratch needs a
`TArray<FString> Warnings`; in practice it also wants a list of nodes created
granularly but not yet positioned, drained in `OnEndMutation`. The core drains
warnings before `EndMutation`, so `OnEndMutation` cannot warn.

The bracket is also where to suspend anything that would fire per node, such as
editor notifications: turn them off on entry and send one coalesced notification on
exit.

**Do not manage the transaction.** The core opens one around the whole write and
rolls it back on failure; your only obligation is `Modify()` on every object you
mutate. Nesting an `FScopedTransaction` inside it is harmless, but **never call
`Cancel()`** on one: `UTransBuffer` cannot cancel part of a record, so it destroys
the core's, and a failed write then leaves the asset half-written. Blueprint opens
no transaction anywhere in its dialect. Mark your toolset's Write
and Edit `NonTransactableToolCall` so the toolset framework does not wrap them in
another.

Do not re-resolve your scope in `EndMutation` — the mutation may have removed the
path it names. Capture what you need in `OnBeginMutation`.

**Implement `VerifyAfterMutation` before you implement any granular op.** It is
where you check the one global invariant your per-delta ops cannot see — a walk for
dangling references, say. Blueprint compiles and rejects only errors that weren't
there before, against a baseline captured in `OnBeginMutation`. It must not add warnings.

Testable now: a write that produces an invalid graph must fail and leave the asset
untouched.

### 6. `DeleteEntry`, if you have container heads

Tombstones only match declared container heads, so a headless dialect can never
receive one. Implement this when upsert semantics would otherwise make an entry
permanently undeletable. `NotFound` is an idempotent success — the core warns and
proceeds. The default, `NotSupported`, fails the write.

### 7. `GetNodeSchema` — before the granular tier, not after

`DeterminingKeys` is a *planner input*: the core uses it to decide whether a value
edit reshapes a node's pins. Without a schema, the planner assumes no key is
determining, emits `SetValue` for keys that do reshape pins, and correctness then
depends entirely on your op noticing and declining (`Granular::WriteCheckingShape`
does that). Providing the schema makes the fast path correct by construction
instead. Blueprint does not populate `DeterminingKeys` and relies on the shape
check.

The core calls `GetNodeSchema` during every Edit plan and discards its errors, so
keep it cheap and free of side effects. That is harder than it sounds: obtaining a
node's pin template usually requires instantiating one, so a nominally `const` read
mutates. Either probe a throwaway transient graph, or do as Blueprint does and
suppress your change counter around the probe.

### 8. `GetChangeCounter` — return `0` until you can prove otherwise

Returning `0` selects raise-and-hash staleness detection: one extra `Raise` per
`Edit`, and impossible to get wrong. Return non-zero **only** when every mutation
path advances the counter, because the core trusts it completely and a missed
increment admits a stale edit with no detection anywhere.

Blueprint returns a real counter. `TGraphDslChangeTracker` builds one
from your graph's change delegates; unsubscribe it in `ShutdownModule`, since a
function-static domain outlives the module. Turn on `bExpectChangeCounter` in your
conformance suite and let it prove the claim.

### 9. The granular tier — where the difficulty is

The core applies deltas in a fixed order: re-lowers, creates, renames,
**disconnects, values, connects**, deletes. Disconnects precede values so no domain
ever sees a pin carrying both a literal and a connection.

**Implement in this order**, because a granular op returning `NotImplemented`
escalates to a whole-document rebuild — *not* to `LowerEntry` — so an unimplemented
op costs you everything downstream of it:

1. `SetValue` and `ClearValue` — the most common edit by a wide margin, and one id
   to resolve. One conformance edit case with `bExpectFastPath = true` proves it.
2. `Connect` and `Disconnect` — a retarget is a pair.
3. `CreateNode` and `Connect` together. `CreateNode` alone is useless: the planner
   strips references out of the create form and emits them as separate `Connect`
   deltas.
4. `DeleteNode`, which is the only op useful on its own.
5. Everything else, as the profile demands.

**Statement matching is opt-in.** Set `FGraphDslDomainInfo::bStatementMatching` and
implement `LowerEntryMatched` to keep nodes across statement edits. An entry the
planner cannot express as granular ops then reaches `LowerEntryMatched` with its body
aligned against the baseline by `AlignStatements` (`GraphDslStatementMatch.h`):
keep `Unchanged` statements, update `Changed` ones in place, create `Added` and
delete `Removed`. The baseline entry's statements carry the `InternalNodeId`s your
`Raise` stamped. `NotImplemented` falls back to `LowerEntry`. An alignment that
cannot decide rebuilds only that entry and counts in `FGraphDslResult::EntryFallbacks`.
The same flag makes an added entry rebuild only itself and lets an edit carrying
`(head Name :!delete)` delete only that entry.

**Two decisions with no default.**

*`EUnresolvedIdPolicy`.* Choose `FailStale` only if you can prove your node ids are
not unstable through your own doing — ids derived from stable graph names, for
example. Blueprint cannot — its own compilation reconstructs nodes and changes object paths
without any text change — so it escalates instead. Picking `FailStale` in a domain
that churns its own ids produces spurious stale-session errors and sends the model
into a re-read loop.

*`NotImplemented` versus `Failed`.* `NotImplemented` for anything merely ambiguous
or unsupported. `Failed` only for an edit a full `Lower` would also reject. An op
may mutate and *then* return `NotImplemented` only when the rebuild will replace
what it did; if it might not, use `Granular::FScopedOpCleanup`.
`Granular::WriteCheckingShape` handles the common "write it, and escalate if the
node's shape moved" case.

## Warnings versus errors

**Fail loud by default. Warn only where refusing would make a legitimate operation
impossible.** This is the `Lower` contract in `GraphDslDomain.h`.

The clean case for a warning, and possibly the only one, is an entry the author
omitted from the text: you cannot refuse an omission, because omission is how they
say "leave this alone." So you keep the entry and warn, using
`UpsertKeptWarning`. Almost everything else — an edge you could not wire, a property
key that does not exist, a value the target rejected — should fail the write, as
they do in Blueprint.

Two reasons this is the right posture for a tool an agent drives, rather than a
person:

- **A model often does not read your warnings.** Returning success with a list of
  things you quietly skipped is a worse contract than refusing, because the caller's
  next move is usually to proceed as though the write was complete.
- **Retry is cheap.** The revision protocol means a rejected write costs one round
  trip, not a lost session. The usual reason to be permissive — don't throw away the
  work — barely applies.

**If you want a lenient mode, put it on the entry point, not inside your ops.**
Strict by default, with an explicit opt-in the caller chooses per call: the shape is
a per-call flag on the public read, off unless the caller sets it. That is better
than deciding inside a domain op which failures a caller can tolerate, because the
caller knows and you do not.

**Fail in batches.** `FGraphDslError` carries a `TArray<FGraphDslErrorItem>`;
`FLowerDiagnostics::Fail` records the first failure and `AddItem` appends the rest.
Collect every independent problem in one pass and report them together, the way a
compiler does. Fail-loud plus one-error-at-a-time turns a single bad write into a
sequence of round trips; fail-loud plus batching does not. Blueprint's `Lower`
does not do this yet, though it batches in `Raise` and `VerifyAfterMutation`.

When you do warn, phrase it so it names the difference the *next* read will show —
"ignored", "skipped", "left unchanged", "was kept (writes upsert)". A warning the
author cannot act on is noise.

## Error codes

Codes shared across dialects live in the core's `GraphDslErrorCodes.h`. Codes only
your dialect raises live with your dialect, in `XDslErrorCodes.h` under
`UE::GraphDsl::X::ErrorCodes`, which pulls in the core codes with
`using namespace UE::GraphDsl::ErrorCodes` so one namespace reaches both, as
Blueprint does. Every spelling, core or dialect, is public API that models depend
on: never rename one, and never redefine a core spelling. When a
second dialect needs one of your codes, move it to the core.

For messages: state the problem, then an imperative remedy, and quote the offending
form as its DSL spelling rather than a C++ type. Enumerate the legal alternatives
wherever there are some — `". Available: %s"` via `NameListText` — which is
materially more useful to a model than a bare rejection. Blueprint does this
throughout.

## File layout

Blueprint uses this decomposition, and it is the one to copy: one stateful context
class per direction, with its methods split across translation units as it grows,
and the domain class itself split into a coarse file and a granular-tier file.

| File | Required? |
|---|---|
| `XDslDomain.{h,cpp}` — the `IGraphDslDomain` impl, `Info`, brackets, verify, counter | yes |
| `XDslRaise.{h,cpp}` — graph → forms | yes |
| `XDslLower.{h,cpp}` — forms → graph | yes |
| `XDslDocs.{h,cpp}` — one function returning your dialect reference | yes; it is a large string, keep it isolated |
| `XDslToolset.{h,cpp}` — the five AI-callable entry points: Read, Write, Edit, Docs, Schema | yes |
| `XDslErrorCodes.h` | yes |
| `XModule.cpp` — validate, register, unsubscribe on shutdown | yes |
| `XDslShared.h` or `XDslLowerInternal.h` — grammar predicates and vocabulary tables | in practice, yes |
| `XDslGraphOps.{h,cpp}` — one named layer for every graph mutation | yes; see below |
| `XDslDomainOps.cpp` — the granular tier | if you implement granular ops |
| `XDslSchema.{h,cpp}` | if you implement schemas |
| `XDslLayout.cpp` | if `bDomainOwnsLayout` |

**Route every mutation through one named helper layer**, so the granular tier and
the coarse `Lower` provably share semantics. Blueprint's (`BlueprintDslOps`) is not
virtual, and its tests run against real assets through the service. If your plugin
already has non-DSL tools that edit the same graphs, put the layer beneath both:
each surface keeps its own transaction, and they cannot drift apart.

## Your dialect reference (`DialectDocs`)

This is what a model reads to learn your dialect, and it is the difference between
a usable tool and an unusable one. Blueprint ships about 12 KB of flat,
ALL-CAPS-sectioned prose with a worked example roughly every third line, and
deliberately no Markdown — the core's half is Markdown, so the caps mark where the
dialect half begins. Do not emit a `# Dialect:` heading; the core prepends one. MSVC
caps a string literal at 16 KiB, so split a long reference into several raw-string
chunks.

Document exactly the meta keywords you own in `MetaKeywords` and accept in
`AcceptedCoreMetaKeywords`, and no others. A one-line `DialectDocs` is a common
early mistake and it makes the dialect unusable regardless of how good the code is.

## Testing

Use `TestKit::TDialectConformance<YourAsset>`. It asserts the two properties the
core exists to guarantee: that text round-trips byte-identically and is
idempotent, and that an incremental `Edit` produces exactly what a full `Write`
would have. The cases are yours to supply, as `RoundTripCases`, `RefusedCases` and
`EditCases`.

At minimum, cover:

- A canonical document per container head, round-tripping and idempotent.
- One edit per delta kind you implement, with `bExpectFastPath = true`.
- At least one edit you expect to *escalate*, with `bExpectFastPath = false`,
  asserting the result is still correct. The whole value of a fast path is that
  escalation is invisible.
- A refused write per error class you raise, as an `FRefusedCase`.
- A failing write, with a read before and after proving the asset is unchanged.
  `FRefusedCase` does not re-read, so write this one by hand.
- Your tombstone path: delete succeeds, repeat-delete warns and succeeds,
  define-and-delete conflicts.
- `ValidateDomainVocabulary` on your real `GetInfo()`.

Blueprint registers its round-trip and refused cases with the harness and is the
model for those. It has no edit cases yet, so nothing tests its fast path or that
its edits match a full write; do not copy that gap.

## Known sharp edges

- **A granular `NotImplemented` escalates to the whole document, not to the
  entry.** Implementing `LowerEntry` does not soften a missing granular op.
- **Escalation keeps scratch warnings and drops the rest.** When an edit escalates,
  the core discards `OutWarnings` from earlier entry rebuilds, but warnings your ops
  already wrote to scratch survive, even if the rebuild replaced the work they
  describe. And a full Write never drains scratch, so warnings raised inside `Lower`
  must go to `OutWarnings`, not `AddOpWarning`.
- **`Ctx.EntryHead` disambiguates two entries with the same name under different
  container heads.** Use it together with `Ctx.Entry`; Blueprint does
  not yet, and hand-rolls a refusal instead.
- **`FGraphDslDomainInfo::AssetClasses` does nothing.** The core no longer routes by
  asset class — your toolset binds asset type to domain explicitly. Validate the
  asset class yourself in `Raise`/`Lower` and return `WrongAssetClass`.
- **Nodes with no textual representation do not survive a full rebuild.** Reroute
  and knot nodes are preserved on the granular path only. If that matters for your
  graph, plan for it.
