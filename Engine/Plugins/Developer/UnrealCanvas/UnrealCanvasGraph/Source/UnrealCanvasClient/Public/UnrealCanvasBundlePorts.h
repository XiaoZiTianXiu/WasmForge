// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasGraphEdges.h"

class FJsonObject;
class FUnrealCanvasBoardDoc;
class FUnrealCanvasNodeKindManifest;
struct FUnrealCanvasNodeKind;

/**
 * Bundles: how an Unreal Canvas node collects several same-typed values into one array-valued input, and
 * what dropping a scalar wire onto such an input has to do.
 *
 * The gesture this exists for is the single most common wiring action in the product -- attaching a
 * reference image to a generator. On the 334-canvas reference corpus **266 nodes carry a bound
 * bundle receptacle and 188 of them are already wired**, so a client that cannot make this
 * connection cannot author on the documents that matter. Slate could not: the arity rule refuses a
 * scalar output on a bundle input, correctly, and nothing was inserting the node that bridges them.
 *
 * The model, since the pin flags alone do not give it away:
 *  - A **bundle pin** carries an ARRAY. `dataType` stays the ELEMENT type -- array-ness never enters
 *    a pin data type -- and `bundle: true` is the whole of the arity signal.
 *  - A receiver's reference port has two shapes, chosen per port by `params.bundlePorts[port]
 *    .strategy` and defaulted by `params.bundleDefault`. **Inline**: one scalar pin per reference,
 *    named `<stem><sep><N>`, grown as the user wires more. **Bound**: a single bundle receptacle pin,
 *    and the array arrives down one wire from a FEEDER node upstream. Bound is what every node the
 *    web's factories mint uses; inline is what older documents have and what a user gets by breaking
 *    a port apart.
 *  - A **feeder** is a node whose own inputs are an indexed family of scalars and whose single output
 *    is a bundle. Dropping a scalar onto a bound receptacle therefore means: put a feeder in the
 *    middle, or add a member to the one that is already there.
 *
 * **Nothing here names a node kind, a port name or a naming scheme, and that is not decoration.**
 * The web owns those in a per-kind table (`bundlePorts.ts`) that this editor's tripwire forbids
 * copying, so every question is answered structurally from the document plus the manifest instead:
 * a bound receptacle is an input pin with `bundle: true` whose strategy resolves to bound; a member
 * family is a set of input pins sharing a stem and separator before a trailing integer; a feeder is
 * the capability described above. Swept against the corpus that partition is exact -- see
 * IsScalarFeeder for the numbers -- and it means a reference family the web adds tomorrow works here
 * with no change at all, which the table could never have given us.
 *
 * Headless (no Slate, no EdGraph), so the rules are testable without an editor and the schema layer
 * above cannot grow a second copy of them.
 */
namespace UnrealCanvasBundlePorts
{
	/** How a receiver's reference port is shaped. */
	enum class EStrategy : uint8
	{
		/** One scalar pin per reference, `<stem><sep><N>`. */
		Inline,

		/** One bundle receptacle pin; the array arrives from a feeder. */
		Bound,
	};

	/**
	 * The strategy for one port on one node: the port's own override, else the node default, else
	 * inline.
	 *
	 * Inline last is the web's rule and it is a compatibility floor rather than a preference: a
	 * document written before `bundleDefault` existed has broken-out pins and must keep reading as
	 * inline, or every one of its wired references would be re-interpreted as a receptacle nobody
	 * filled. `PortName` is the receptacle pin's NAME, which is what the strategy map is keyed by.
	 */
	UNREALCANVASCLIENT_API EStrategy ResolveStrategy(const TSharedPtr<FJsonObject>& NodeJson, const FString& PortName);

	/** One input pin of an indexed member family. */
	struct FMemberPin
	{
		FString PinId;
		FString Name;

		/** The trailing integer, verbatim. NOT an ordinal: families are 1-based (`member_1`, `Image 1`)
		 *  or 2-based (`image_2`), and a hole is legal, so this is the name's number and nothing else. */
		int32 Index = 0;
	};

	/**
	 * An indexed family of input pins on one node -- the inline shape of a reference port.
	 *
	 * Keyed by stem AND separator because both vary and the pair is what distinguishes one family
	 * from another on the same node: a videoGenerator carries `image_N`, `video_N`, `audio_N` and
	 * `keyframe_N` at once.
	 */
	struct FMemberFamily
	{
		/** Everything before the separator. Never empty for a valid family. */
		FString Stem;

		/** `_` or a space. Both occur in real documents (`member_1`, `Image 1`). */
		TCHAR Separator = TEXT('_');

		/** Members carry ARRAYS rather than scalars, so the family merges bundles instead of
		 *  collecting values. Such a family cannot absorb a dropped scalar. */
		bool bMemberBundle = false;

		/** In index order. */
		TArray<FMemberPin> Members;

		bool IsValid() const { return Members.Num() > 0 && !Stem.IsEmpty(); }

		/** `<stem><sep><n>`. */
		FString NameForIndex(int32 Index) const;

		/** The highest `Index` present, or 0 for an empty family. */
		int32 MaxIndex() const;
	};

	/**
	 * Split a pin name into stem, separator and trailing integer. False when it is not that shape.
	 *
	 * Deliberately shallow, because deep is not available: this is a NAME rule, and a name that
	 * happens to end in a digit is indistinguishable from a family member by inspection. Real
	 * documents contain both -- a `canvasOutput` carries standalone pins called `image 1`, `Beauty 1`,
	 * `Depth 2`, `Normal 3` -- so every caller pairs this with a structural test that those pins fail
	 * (IsScalarFeeder wants a bundle output; the grow path only ever runs on a family a feeder
	 * already owns). Being a name rule is also what makes it kind-free.
	 */
	UNREALCANVASCLIENT_API bool ParseMemberName(const FString& PinName, FString& OutStem, TCHAR& OutSeparator, int32& OutIndex);

	/** Every indexed input family on a node, in first-appearance order. */
	UNREALCANVASCLIENT_API TArray<FMemberFamily> FindMemberFamilies(const TSharedPtr<FJsonObject>& NodeJson);

	/**
	 * Is this INPUT pin a bound bundle receptacle -- the single pin a whole reference array arrives on?
	 *
	 * `bundle: true` plus a strategy of Bound, and that pair is sufficient on its own. It looks like it
	 * should also have to exclude a bundle-membered family's pins (an Append Bundles node's `bundle_N`
	 * inputs are bundle receptacles too), and it does not need to: the strategy map and
	 * `bundleDefault` are written only by the RECEIVER kinds' factories, so a feeder's own member pins
	 * resolve Inline and fall out here. Verified across the corpus -- `bundleDefault` appears on
	 * imageGenerator, llm, meshGenerator and videoGenerator nodes and on nothing else, and the four
	 * pin names that pass this test are exactly the four the web's own table declares.
	 */
	UNREALCANVASCLIENT_API bool IsBoundReceptacle(const TSharedPtr<FJsonObject>& NodeJson, const TSharedPtr<FJsonObject>& PinJson);

	/**
	 * A bound receptacle's element type, or NAME_None when it is still unresolved (`any`).
	 *
	 * None means "no opinion", so the caller treats it as compatible with anything -- the same
	 * wildcard `FUnrealCanvasNodeKindManifest::CanConnect` applies, and the same one `pinsCompatible` applies
	 * on the web. Mirrors `boundPortElementType`, which returns undefined for `any` because a caller
	 * has to be able to tell "the port has not committed to a type" from "the port wants `any`".
	 *
	 * Note the deliberate ASYMMETRY with the source side, which PlanScalarDrop refuses when it is
	 * `any`: that refusal is not about type compatibility at all, it is the open-arity approximation
	 * standing in for a reroute-chain resolve. See PlanScalarDrop.
	 */
	UNREALCANVASCLIENT_API FName ReceptacleElementType(const TSharedPtr<FJsonObject>& PinJson);

	/**
	 * Does this node collect SCALARS into one bundle? Fills OutFamily with the family it collects into.
	 *
	 * The capability test: a `bundle: true` OUTPUT pin, and an indexed input family whose members are
	 * scalars. Both halves are load-bearing, and the corpus shows exactly why:
	 *  - the output half excludes every receiver. An imageGenerator in inline mode has a textbook
	 *    `Image N` scalar family, and appending a reference into it would be nonsense -- its output is
	 *    a scalar image, not a bundle;
	 *  - the member half excludes a bundle-MERGING node. An Append Bundles node has a bundle output
	 *    and a `bundle_N` family, but its members are receptacles, so a scalar cannot be a member of
	 *    it. This is the web's `!feederSpec.memberBundle` check, derived instead of declared.
	 * Over 2900 corpus nodes the two halves together admit 136 nodes and reject 6, and that split is
	 * precisely kind `bundle` vs `appendBundles` -- with no kind named on either side.
	 *
	 * A node with several scalar families would be ambiguous; none exists, and the first is taken.
	 */
	UNREALCANVASCLIENT_API bool IsScalarFeeder(const TSharedPtr<FJsonObject>& NodeJson, FMemberFamily& OutFamily);

	/**
	 * The manifest kind that mints a scalar feeder, or null when this manifest has none.
	 *
	 * IsScalarFeeder's test again, applied to a kind's DEFAULT pin surface instead of a node's -- which
	 * is what lets the splice create the bridging node without naming it. Ambiguity is resolved by
	 * manifest order; a test asserts the real manifest yields exactly one match, so if a second
	 * feeder kind ever ships that assertion fails and someone chooses deliberately rather than
	 * discovering the choice in a canvas.
	 */
	UNREALCANVASCLIENT_API const FUnrealCanvasNodeKind* FindScalarFeederKind(const FUnrealCanvasNodeKindManifest& Manifest);

	/**
	 * A fresh member pin for a family, as JSON, ready to append to the node's `pins`.
	 *
	 * A deep copy of the family's highest-index member that is actually present on the node, with a new
	 * id and the next name -- rather than a pin built from scratch. Two reasons and both are about
	 * drift: the copy inherits whatever the type-lock resolver has already written onto that family (a
	 * concrete `dataType` once the first member is wired, `promoted`, `systemManaged`, the bundle flag
	 * for a merging family), so a grown pin cannot disagree with its siblings; and there is no second
	 * opinion here about what a member pin looks like, which is exactly where a hand-built pin would
	 * eventually differ from the web's. `value` is dropped: it is a stored literal for a pin nobody has
	 * wired, and a copy of one would give the new member a value the user never entered.
	 *
	 * The next name is `MaxIndex() + 1` of the family PASSED IN, so a caller growing twice bumps its own
	 * copy of the family (append the returned pin to `Family.Members`) and gets consecutive names
	 * without the pins having to be in the document yet.
	 *
	 * Null for an invalid family or one whose members are all absent from the node.
	 */
	UNREALCANVASCLIENT_API TSharedPtr<FJsonObject> GrowMember(const TSharedPtr<FJsonObject>& NodeJson, const FMemberFamily& Family);

	/**
	 * The upper bound on this feeder's member count, unset when it is unbounded.
	 *
	 * Read from `params._bundleCap`, which the web's reconcile pass persists onto every feeder it
	 * touches -- the minimum over the caps of the bound ports the feeder's output feeds, each of which
	 * comes from the receiving model's own metadata (an image model's `maxImageSlots`, a mesh model's
	 * `maxImages`, a video family's `effectiveMax`).
	 *
	 * Reading the persisted number rather than recomputing it is the only option that does not import
	 * the per-kind table the tripwire forbids, and it is exact for any feeder the web has ever
	 * reconciled -- 118 of 142 in the corpus, with caps of 4, 9, 14, 16 and 30. **The residual gap is
	 * real and named:** a feeder created in Slate and never opened in the web carries no `_bundleCap`,
	 * so growth there is unbounded, and if the receiving model's true cap is lower the web's next
	 * reconcile PRUNES the over-cap member pins -- taking their edges with them -- rather than clipping
	 * at resolve time. Closing it needs the cap published per model in the service registry.
	 */
	UNREALCANVASCLIENT_API TOptional<int32> ResolveMemberCap(const TSharedPtr<FJsonObject>& NodeJson);

	// ── The scalar drop ──────────────────────────────────────────────────────────

	/** What dropping a scalar output onto a bound receptacle should do. */
	enum class EDropAction : uint8
	{
		/** Not this gesture. The caller falls through to its ordinary connect path. */
		None,

		/** No feeder on the receptacle yet: mint one, wire the source into its first member, and wire
		 *  its output into the receptacle. */
		Create,

		/** A feeder is already there: wire the source into a member of it, growing the family if every
		 *  existing member is taken. */
		Append,
	};

	/** The plan. Every id in it is resolved; the caller applies it and makes no decisions. */
	struct FScalarDropPlan
	{
		EDropAction Action = EDropAction::None;

		/** Create only: the feeder node entry, ready for UnrealCanvasBoardEdits::InsertNode. Already carries
		 *  its member pins -- AppendPins is empty on this path. */
		TSharedPtr<FJsonObject> FeederNodeJson;

		/** The feeder the source will land on -- the minted one for Create, the existing one for Append. */
		FString FeederNodeId;

		/** The member pin the source wires into. */
		FString MemberPinId;

		/** Create only: the feeder's bundle output, to wire into the receptacle. */
		FString FeederOutPinId;

		/**
		 * Append only: pins to add to the EXISTING feeder's `pins`, in order, before wiring.
		 *
		 * Up to two, and which two is what keeps the family looking the way the web leaves it: the member
		 * MemberPinId names, when every existing one was already taken, and one trailing empty, when
		 * filling MemberPinId would otherwise leave the family with no free member and the cap allows it.
		 * That trailing empty is not tidiness -- it is the pin a user drags a second reference onto
		 * directly on the feeder node, and the web's reconcile maintains exactly one of them. Without it,
		 * a Slate-built bundle could only be extended through the receptacle gesture.
		 */
		TArray<TSharedPtr<FJsonObject>> AppendPins;

		bool IsValid() const { return Action != EDropAction::None; }
	};

	/**
	 * Plan a scalar-output-to-bound-receptacle drop, or answer None when the drop is not that shape.
	 *
	 * A transliteration of the web's `planScalarBundleDrop`, guard for guard and in its order, with
	 * two documented departures:
	 *
	 *  - **The open-arity guard is a name check rather than a resolve.** The web refuses a source whose
	 *    shape is still OPEN -- an unwired reroute, select or switch -- so that dropping one onto a
	 *    bound receptacle locks the routing node to bundle mode instead of silently splicing a feeder
	 *    into the user's routing wiring. It decides that with `effectivePinShape`, which walks the
	 *    reroute chain to see whether a neighbour has already committed the arity. That resolver is not
	 *    ported (see the regression list), so this refuses on the pin's own declaration instead: a
	 *    scalar `any` pin has committed nothing. The two differ only for a routing node that IS wired
	 *    upstream, where the web resolves to scalar and splices and this declines and leaves the arity
	 *    rule to refuse the wire. **Zero of the corpus's 203 edges into bound receptacles come from an
	 *    open-arity source**, so the gap is real and currently unexercised.
	 *
	 *  - **A full family GROWS rather than refusing, up to the cap.** The web never has to grow here: its
	 *    reconciler keeps one trailing empty member below cap, so a drop always finds a free one, and
	 *    "no free member" means "at cap" and is a refusal. Slate deliberately has no reconciler --
	 *    compacting a family RENAMES member pins, and a member pin's name is cache identity, so a
	 *    rename would re-key and re-charge every paid generation downstream of it. So the two arrive at
	 *    the same place from opposite directions: this appends `<stem><sep><max+1>` when there is no
	 *    free member and ResolveMemberCap allows it, refuses when it does not, and maintains the same
	 *    one-trailing-empty invariant on the way out (see FScalarDropPlan::AppendPins). Growth is
	 *    strictly additive -- no existing pin is renamed, removed or reordered -- which is what makes it
	 *    safe against a document the web is also editing.
	 *
	 * On the CREATE path the minted feeder's member and output pins are stamped with the source's
	 * element type instead of the `any` the factory mints. That is not this module inventing a rule: it
	 * is the value the web's own type-lock (`resolveBundleElementType`, members first) computes for
	 * exactly this shape and writes into the document, so stamping it makes the file after the gesture
	 * identical to the file after the same gesture in the web, rather than one reconcile behind it. The
	 * corpus agrees -- 139 of 142 feeders carry a concrete element type, the 3 exceptions being
	 * unwired. `params._bundleCap` is the one thing not stamped, because it cannot be computed here;
	 * the web writes it on the next open, and absent already means "unbounded" to both clients.
	 *
	 * `EffectiveSourceType` is the source pin's element type as the caller sees it, so a caller that
	 * does resolve reroute chains can pass a resolved one without this changing.
	 */
	UNREALCANVASCLIENT_API FScalarDropPlan PlanScalarDrop(
		const FUnrealCanvasBoardDoc& Doc,
		const FUnrealCanvasNodeKindManifest& Manifest,
		const FUnrealCanvasEdgeEnd& Source,
		const FUnrealCanvasEdgeEnd& Target,
		FName EffectiveSourceType,
		int32 FeederX,
		int32 FeederY);

	/**
	 * Would PlanScalarDrop produce a plan? For a schema deciding whether to ADVERTISE the splice, before
	 * the user has committed to anything.
	 *
	 * Implemented as PlanScalarDrop with the plan thrown away, which is the point rather than laziness. A
	 * cheaper second copy of the same guards is exactly how a connection gets offered and then refused --
	 * and "offered, then silently does nothing" is the worst of the available failures, because the user
	 * has no way to tell it from a bug. What the discard costs is one node mint per hover-change on the
	 * create path: a JSON clone of a two-pin default surface, and a guid nothing writes down.
	 */
	UNREALCANVASCLIENT_API bool CanScalarDrop(
		const FUnrealCanvasBoardDoc& Doc,
		const FUnrealCanvasNodeKindManifest& Manifest,
		const FUnrealCanvasEdgeEnd& Source,
		const FUnrealCanvasEdgeEnd& Target,
		FName EffectiveSourceType);
}
