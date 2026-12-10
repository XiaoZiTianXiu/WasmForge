// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

/**
 * The node-kind manifest: every Unreal Canvas node kind with its label, category, colours, default pin
 * surface and default params, plus the pin data types and how they may be wired together.
 *
 * This exists so no part of this editor ever names an Unreal Canvas node kind. The manifest is generated
 * from the TypeScript sources that already own those facts (`src/lib/nodes/nodeKindManifest.ts` in
 * the Unreal Canvas git repo, via `npm run gen:node-kinds`), checked in, and served by the server at
 * GET /api/meta/node-kinds. A hand-written C++ kind table would rot the day someone adds a node
 * kind on the other side, silently and without a build error -- which is exactly the failure mode
 * every git<->P4 contract in this product has already produced at least once.
 *
 * Parsing is separated from fetching on purpose: this class takes a string, so it is testable with
 * no server, no editor and no network.
 */

/** One pin on a kind's default surface. */
struct FUnrealCanvasManifestPin
{
	/** Engine key: edges, input maps and bundle lookups all match on this. Never the display string. */
	FString Name;

	/**
	 * The pin's id, but ONLY when the web factory fixes one; empty for the majority, whose ids are
	 * minted per node.
	 *
	 * Empty is therefore an instruction, not missing data: mint a fresh guid. Non-empty is also an
	 * instruction, and a stricter one -- the app looks those few ids up by literal value ("annotated",
	 * the reroute "in"/"out", the typed constants' "value"), so a node minted with a guid there is a
	 * document the web UI misreads rather than one it merely renders differently. See
	 * FUnrealCanvasNodeMint::MakeNode, which is the only thing that should ever read this.
	 */
	FString Id;

	/** Display string for semantic ports ("start_frame" -> "Start frame"). Empty means "render Name". */
	FString Label;

	/** Wire type. A name, not an enum: new data types arrive from the manifest, not from a recompile. */
	FName DataType;

	bool bOutput = false;
	bool bPromoted = false;
	bool bHidden = false;

	/** Collects an ordered set of same-typed sources into one array value. DataType stays the ELEMENT type. */
	bool bBundle = false;

	/** Resolves at edit time, not run time -- its value determines the node's pin surface. */
	bool bStructural = false;

	/** Owned by a node-level reconciler; must not be hand-removed. */
	bool bSystemManaged = false;

	/** Marks a child canvas's primary output for surfacing on the parent container node. */
	bool bPrimary = false;

	/** UE class ancestry for objectRef pins, leaf first. */
	TArray<FString> RefClassChain;

	/** Factory default for value-carrying pins (the typed constants). Null when the pin has none. */
	TSharedPtr<FJsonValue> DefaultValue;

	const FString& GetDisplayName() const { return Label.IsEmpty() ? Name : Label; }
};

/** One node kind. */
struct FUnrealCanvasNodeKind
{
	FName Kind;
	FString Label;
	FName Category;

	FLinearColor Color = FLinearColor::White;

	/** Dark chrome colour. Only meaningful when bHasHeaderColor -- not every kind declares one. */
	FLinearColor HeaderColor = FLinearColor::Black;
	bool bHasHeaderColor = false;

	/** Hidden from creation surfaces. A placed node of this kind still renders and runs normally. */
	bool bHidden = false;

	/**
	 * The web UI computes `hidden` for this kind from a live setting, so bHidden above is its state
	 * under default settings rather than a fixed fact. Surfaced so a creation palette can decide
	 * whether to trust it rather than guessing.
	 */
	bool bHiddenSettingGated = false;

	/** Non-empty when only a human can configure a working instance; the string is the reason. */
	FString ManualCreationOnly;

	/**
	 * Non-empty when the web's own factory could not build this kind standalone -- it needs context
	 * the factory does not have. The string is the error it raised.
	 *
	 * Such a kind is legitimate and its nodes render and run normally; it simply publishes no default
	 * surface, so there is nothing for a palette to mint. Consulted by UnrealCanvasNodeMint::IsCreatable.
	 */
	FString FactoryError;

	/**
	 * The schema-registry category whose services populate this kind's model picker, and the param key
	 * holding the chosen model id. Both empty for a kind with no picker.
	 *
	 * ModelParamKey is NOT uniform across kinds -- image and mesh kinds store the id under `modelId`,
	 * video and audio under `model` -- so this is the one thing a details panel must not guess. The
	 * manifest carries it for the same reason it carries everything else: the web's picker reads the
	 * identical config, so the two cannot drift.
	 */
	FName ServiceCategory;
	FString ModelParamKey;

	/** Default node title as the web factory mints it. */
	FString DefaultName;

	/** 0 when the kind declares no default. */
	float DefaultWidth = 0.f;
	float DefaultHeight = 0.f;

	bool bCompact = false;

	/** Default pin surface, in render order. Empty is legitimate -- container and signature-driven
	 *  kinds derive their pins from something this manifest cannot know. */
	TArray<FUnrealCanvasManifestPin> Pins;

	/** Default params, verbatim, so a node created here writes what a node created in the web writes. */
	TSharedPtr<FJsonObject> DefaultParams;

	/**
	 * Params the web factory MINTS per node, as a template: the value it writes with each minted guid
	 * replaced by a `$1`, `$2`, ... marker. Null for the great majority of kinds.
	 *
	 * A template rather than a list of key names because the names alone lose the two things a minting
	 * client needs. The SHAPE: a container writes `subgraphId` as a string and `subgraphVersions` as a
	 * one-element array. And the CORRELATION: both hold the SAME id, so substituting one guid per
	 * distinct marker is what stops this editor creating a container that points at a canvas its own
	 * version list does not name. FUnrealCanvasNodeMint::MakeNode does the substitution.
	 */
	TSharedPtr<FJsonObject> GeneratedParams;

	/**
	 * Static display-eligibility traits this kind declares -- "should a node of this kind get a tile
	 * at all". Today: hasChildCanvas, isCanvasPort, isConstant, noExecution, staticValueSource.
	 *
	 * Names, not bools, and deliberately so: the set is an allow-list on the web side that is
	 * expected to grow, and a `bool bNoExecution` per trait would mean a C++ parser change (and a
	 * mirror CL) for every addition. Ask through HasTrait; an unknown name simply answers false,
	 * which is what lets an older editor read a newer manifest.
	 *
	 * These cannot be recovered from a node's document, which is why they are transported at all. On
	 * the reference corpus, filtering container summary tiles on CONTENT alone instead admits 122
	 * nodes (119 `bundle`, 3 `appendBundles`) that hold results but are collections, not artifacts.
	 */
	TSet<FName> Traits;

	/**
	 * For a container kind (one declaring hasChildCanvas), which surface type its child canvas is --
	 * the single fact deciding how that canvas's interior is presented. None for every other kind.
	 *
	 * A string where Traits is a name set, and that is why it could not ride along in Traits: the
	 * web's trait allow-list is boolean-valued. Without it this editor cannot tell a workflow graph's
	 * interior from a subcanvas's, so it cannot pick the backdrop the web UI picks -- and it must not
	 * find out by naming kinds, which is the tripwire this whole class exists to hold.
	 */
	FName ChildSurface;

	bool HasTrait(FName Trait) const { return Traits.Contains(Trait); }
};

/** What one surface type is painted with. The pair is tuned together; move it together. */
struct FUnrealCanvasSurfaceStyle
{
	/** Fill behind the dot grid. */
	FLinearColor Background = FLinearColor::Black;

	/** Snap-grid dot colour. */
	FLinearColor DotColor = FLinearColor::Black;
};

/**
 * The canvas-vs-graph backdrop rulebook, as the web UI publishes it.
 *
 * Colours are FACTORY DEFAULTS: the web lets a user override the two fills in its settings, which
 * this client cannot see, so it paints the shipped look. Absence is legitimate -- a server
 * predating this block serves a manifest without it -- and the answer to absence is to leave the
 * Engine's own graph backdrop alone, NOT to fall back on hexes typed into C++. Re-typing them here
 * is precisely the drift the manifest exists to prevent, so bValid is a real branch, not a guard.
 */
struct FUnrealCanvasSurfaces
{
	/** True only when the manifest actually published a surfaces block. */
	bool bValid = false;

	/** Keyed exactly as FUnrealCanvasNodeKind::ChildSurface is. */
	TMap<FName, FUnrealCanvasSurfaceStyle> Backgrounds;

	/** Dot spacing and radius, in graph units -- both scale with zoom at paint time. The manifest
	 *  also carries a tile stride; it is a DOM-size choice for the web's SVG pattern and has no
	 *  analogue here, where the whole grid is one tiled draw element, so it is deliberately unread. */
	float DotGap = 8.f;
	float DotRadius = 1.f;

	/** Surface type of a canvas that no container owns -- a root tab. */
	FName Unowned;

	/** Surface type for a child canvas whose container kind declares none. */
	FName FallbackChild;

	const FUnrealCanvasSurfaceStyle* Find(FName SurfaceType) const { return Backgrounds.Find(SurfaceType); }
};

/** The trait names this build acts on. Not exhaustive -- the manifest may carry more. */
namespace UnrealCanvasKindTraits
{
	/** Manages a child canvas. Note this is the KIND's claim; whether a given node HAS one is a fact
	 *  about its document (`UnrealCanvasChildCanvas::ResolveLiveId`), and display must follow the document. */
	UNREALCANVASCLIENT_API extern const FName HasChildCanvas;

	/** A canvas I/O port (canvasInput / canvasOutput): passes values across a canvas boundary. */
	UNREALCANVASCLIENT_API extern const FName IsCanvasPort;

	/** A pure constant -- carries a value, produces no artifact. */
	UNREALCANVASCLIENT_API extern const FName IsConstant;

	/** No DAG execution path at all (collections, task nodes, the spatial subcanvas). */
	UNREALCANVASCLIENT_API extern const FName NoExecution;

	/** Output is fully determined by params at edit time; may feed structural pins. */
	UNREALCANVASCLIENT_API extern const FName StaticValueSource;
}

/** Pin data types this build's WIRING RULES name. Not a list of the types that exist -- those come
 *  from the manifest and this editor never enumerates them. These two appear because the rules the
 *  manifest names are *about* them, exactly as `objectRefCovariance` is about `objectRef`: a rule has
 *  to be implemented somewhere, and a rule with a type in its definition cannot be implemented
 *  without naming that type. Distinct from a node-KIND literal, which is the tripwire. */
namespace UnrealCanvasPinTypes
{
	/** The wildcard. An unresolved pin -- a fresh Bundle node's output, an Append Bundles member
	 *  before its type locks, a reroute with nothing on either side -- and it attaches to anything. */
	UNREALCANVASCLIENT_API extern const FName Any;

	/** A UObject path. Covariant rather than exact; see FUnrealCanvasNodeKindManifest::CanConnectObjectRef. */
	UNREALCANVASCLIENT_API extern const FName ObjectRef;
}

/** A wire data type and the colour every client draws it in. */
struct FUnrealCanvasPinDataType
{
	FName Name;
	FLinearColor Color = FLinearColor::White;
};

/** What a duplicate does with one field of the node record it was copied from. */
enum class EUnrealCanvasDuplicationVerb : uint8
{
	/** Carry the original's value across unchanged. */
	Copy,

	/** Drop it. These are opinions ABOUT the original -- a rating, a review status -- and an opinion
	 *  does not transfer to a copy nobody has looked at yet. */
	Clear,

	/**
	 * Re-mint it from the duplicating client's own identity.
	 *
	 * This editor has no Unreal Canvas user identity to mint from, so it DROPS these instead of copying.
	 * Dropping is the safe half of the instruction: a node with no `identity` block is ordinary (1229
	 * of the 2900 reference-corpus nodes have none) and the web fills one in, where a copied block
	 * would have the duplicate claiming the original's author and creation time forever.
	 */
	Regenerate,
};

class UNREALCANVASCLIENT_API FUnrealCanvasNodeKindManifest
{
public:
	/**
	 * The schema version this build understands. Paired with NODE_KIND_MANIFEST_SCHEMA_VERSION in
	 * `src/lib/nodes/nodeKindManifest.ts`; the two move together. Parsing REJECTS any other version
	 * rather than guessing, because a silently half-understood manifest is worse than no manifest.
	 */
	static constexpr int32 SupportedSchemaVersion = 2;

	/** Parse a manifest document. Returns false and fills OutError on any failure. */
	bool ParseFromJson(const FString& Json, FText& OutError);

	bool IsValid() const { return SchemaVersion == SupportedSchemaVersion && Kinds.Num() > 0; }
	int32 GetSchemaVersion() const { return SchemaVersion; }

	/** Palette display order. */
	const TArray<FName>& GetCategories() const { return Categories; }
	const TArray<FUnrealCanvasPinDataType>& GetDataTypes() const { return DataTypes; }
	const TArray<FUnrealCanvasNodeKind>& GetKinds() const { return Kinds; }

	const FUnrealCanvasNodeKind* FindKind(FName Kind) const;

	/** Kinds in a category, in manifest order. */
	TArray<const FUnrealCanvasNodeKind*> GetKindsInCategory(FName Category) const;

	/** White for an unknown type -- a missing colour must not be mistaken for a real one. */
	FLinearColor GetPinColor(FName DataType) const;

	/** Check bValid before painting: an older manifest carries no surfaces at all. */
	const FUnrealCanvasSurfaces& GetSurfaces() const { return Surfaces; }

	/**
	 * What a duplicated node keeps and what it sheds, keyed by dotted path into the node record
	 * ("identity.createdAt", "facets.rating"). Empty for a manifest that predates the block.
	 *
	 * Transported rather than decided here because it is a PRODUCT decision, not a derivable one:
	 * nothing about the shape of a node says that a copy keeps its tags and loses its rating. A
	 * hand-copied list in C++ would be correct today and wrong the first time someone adds a facet on
	 * the other side -- silently, since a path this build has never heard of is simply copied.
	 * Consulted only by UnrealCanvasNodeMint::Reminted.
	 */
	const TMap<FString, EUnrealCanvasDuplicationVerb>& GetDuplicationPolicy() const { return DuplicationPolicy; }

	/**
	 * Which surface type the child canvas of a node of ContainerKind is.
	 *
	 * Falls back to the manifest's own FallbackChild for a container kind this manifest does not
	 * describe (a newer web build's kind reaching an older editor), and that fallback is the WIRING
	 * surface on purpose -- a misclassified canvas stays fully editable rather than silently
	 * refusing connections. None when the manifest published no surfaces.
	 */
	FName ResolveChildSurface(FName ContainerKind) const;

	/**
	 * May a connection be made from an output pin of SourceType to an input pin of TargetType?
	 *
	 * The scalar half is table-driven straight from the manifest, so the rules cannot drift from the
	 * web UI's. The bundle half is the rule the manifest NAMES, implemented here; parsing rejects a
	 * manifest that names a rule this build does not implement, so a change on the other side
	 * surfaces as a load error instead of silently diverging. That mechanism did its job here and
	 * still let a divergence through, which is worth knowing about: the manifest's *name* for the
	 * bundle rule says "exact element type" and the web's *implementation* applies the `any` wildcard.
	 * A named rule is only as good as the accuracy of its name. See ExpectedBundleRules in the .cpp.
	 *
	 * Arity is absolute in both matrices: a bundle output never connects to a scalar input, whatever
	 * the types. What the user experiences as doing exactly that is UnrealCanvasBundlePorts::PlanScalarDrop
	 * splicing a feeder node in between and making two same-arity wires.
	 *
	 * bSuggestionSurface picks the narrower matrix used by connection palettes, which drops the
	 * objectRef<->text escape hatch so a text drag doesn't advertise every object-path consumer.
	 * objectRef->objectRef covariance needs both pins' class chains and is answered by
	 * CanConnectObjectRef; this function is permissive there, matching the web's behaviour when a
	 * caller only knows data types.
	 */
	bool CanConnect(
		FName SourceType,
		FName TargetType,
		bool bSourceBundle = false,
		bool bTargetBundle = false,
		bool bSuggestionSurface = false) const;

	/** objectRef covariance: the source connects iff the target's leaf class is in its ancestry.
	 *  Permissive when either chain is unknown -- same rule as the web. */
	static bool CanConnectObjectRef(const TArray<FString>& SourceChain, const TArray<FString>& TargetChain);

private:
	int32 SchemaVersion = 0;
	TArray<FName> Categories;
	TArray<FUnrealCanvasPinDataType> DataTypes;
	TArray<FUnrealCanvasNodeKind> Kinds;
	FUnrealCanvasSurfaces Surfaces;
	TMap<FString, EUnrealCanvasDuplicationVerb> DuplicationPolicy;

	/** Source type -> accepted target types, straight from the manifest. */
	TMap<FName, TSet<FName>> WiringMatrix;
	TMap<FName, TSet<FName>> SuggestionMatrix;

	TMap<FName, int32> KindIndex;
	TMap<FName, FLinearColor> PinColors;
};
