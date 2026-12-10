// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetasoundEditorNodeClassTypes.h"
#include "MetasoundFrontendDocument.h"
#include "MetasoundFrontendLiteral.h"

#include "MetaSoundToolsetTypes.generated.h"

/**
 * The records a MetaSound graph is described and authored in, crossing the tool boundary both ways.
 *
 * Two conventions run through all of it. Values cross as strings interpreted against the pin's
 * declared data type: the tool schema has no union type, and FMetasoundFrontendLiteral is a tagged
 * union over five typed arrays. Nodes are addressed by ref, a readable handle like "WavePlayer_3f2a";
 * a raw GUID or a graph input/output name works anywhere a ref does.
 */

namespace UE::MetaSoundToolset
{

/** Which side of a node a pin sits on. */
UENUM()
enum class EMetaSoundToolsetPinDirection : uint8
{
	Input,
	Output
};

/** Which accessor a variable node performs. */
UENUM()
enum class EMetaSoundToolsetVariableNodeKind : uint8
{
	Set,
	Get,

	/** Reads the value written one block earlier. */
	GetDelayed
};

// ---------- Pins ----------

/**
 * One pin on a node, carrying what that node authored rather than what its class declares.
 * DescribeNodeClass reports the description and class default.
 */
USTRUCT()
struct FMetaSoundToolsetInstancePin
{
	GENERATED_BODY()

	UPROPERTY()
	FName Name;

	/** MetaSound data type, e.g. "Audio", "Float". None when the type resolves on connection. */
	UPROPERTY()
	FName TypeName;

	/** Value for a pin read once at construction, Reference for one read every block. */
	UPROPERTY()
	EMetasoundFrontendVertexAccessType AccessType = EMetasoundFrontendVertexAccessType::Unset;

	/** The value authored onto this pin, empty when the node authored none. */
	UPROPERTY()
	FString Value;

	/** How Value is encoded. None means nothing was authored, so the class default applies. */
	UPROPERTY()
	EMetasoundFrontendLiteralType ValueType = EMetasoundFrontendLiteralType::None;

	/** An edge drives this pin, so no authored value reaches the graph -- the connection wins. */
	UPROPERTY()
	bool bIsConnected = false;
};

// ---------- Discovery ----------

/** A MetaSound asset in content. */
USTRUCT()
struct FMetaSoundToolsetAssetInfo
{
	GENERATED_BODY()

	/** The path the preset creators and AttachBuilderToAsset take. */
	UPROPERTY()
	FString AssetPath;

	/** A MetaSoundPatch, parented by CreatePatchPresetBuilder. Otherwise a MetaSoundSource, parented by
	 *  CreateSourcePresetBuilder. */
	UPROPERTY()
	bool bIsPatch = false;

	UPROPERTY()
	bool bIsPreset = false;

	/** Cannot be edited in place. Make a preset of it instead. */
	UPROPERTY()
	bool bIsReadOnly = false;
};

/** One slice of an asset search, and how many assets the query matched in total. */
USTRUCT()
struct FMetaSoundToolsetAssetSearchResult
{
	GENERATED_BODY()

	/** Matching assets before narrowing. More remain when FirstResult + Results is short of it. */
	UPROPERTY()
	int32 TotalMatches = 0;

	/** Where this slice starts, clamped to TotalMatches when the request overshot the end. */
	UPROPERTY()
	int32 FirstResult = 0;

	/** This slice, ordered by path. */
	UPROPERTY()
	TArray<FMetaSoundToolsetAssetInfo> Results;
};

// ---------- Graph records ----------

/**
 * A node to add, identified by its registered class.
 *
 * No version: the highest registered is resolved, which is the one the class listing reports and the
 * one to add. The version it resolved to comes back on the node record.
 */
USTRUCT()
struct FMetaSoundToolsetNodeSpec
{
	GENERATED_BODY()

	/** Namespace, name and variant, e.g. UE / WavePlayer / Mono. Variant is None when there is none. */
	UPROPERTY()
	FMetasoundFrontendClassName ClassName;
};

/** A node as it exists on the graph. */
USTRUCT()
struct FMetaSoundToolsetNode
{
	GENERATED_BODY()

	/** Readable stable handle, e.g. "WavePlayer_3f2a". Address the node by this. */
	UPROPERTY()
	FString Ref;

	/** Underlying id. Accepted anywhere Ref is. */
	UPROPERTY()
	FGuid NodeId;

	/** Zeroed when the node's ClassID does not resolve against the document. */
	UPROPERTY()
	FMetasoundFrontendClassName ClassName;

	UPROPERTY()
	FMetasoundFrontendVersionNumber Version;

	/**
	 * Carries the label for a natively defined class and is empty otherwise
	 */
	UPROPERTY()
	FString DisplayName;

	/**
	 * The MetaSound asset this node is an instance of, empty for a natively defined class.
	 * The one identifier that reads for a patch or source node, whose class name is a GUID.
	 */
	UPROPERTY()
	FString AssetPath;
};

/**
 * A node on a graph, with its pins and the values authored onto them.
 *
 * What DescribeGraph and DescribeNode report. A write reports the identity alone, since the state
 * below is what makes a read replayable and a write already knows what it wrote.
 */
USTRUCT()
struct FMetaSoundToolsetNodeInstance : public FMetaSoundToolsetNode
{
	GENERATED_BODY()

	/** Editor position. Generated by LayoutGraph, not authored. */
	UPROPERTY()
	FVector2D Position = FVector2D::ZeroVector;

	/** False when the node has no stored position, which is why an added node can be invisible. */
	UPROPERTY()
	bool bHasPosition = false;

	UPROPERTY()
	TArray<FMetaSoundToolsetInstancePin> Inputs;

	UPROPERTY()
	TArray<FMetaSoundToolsetInstancePin> Outputs;
};

/** One edge. Read back in the same shape it is written, so a read can be replayed. */
USTRUCT()
struct FMetaSoundToolsetConnection
{
	GENERATED_BODY()

	/** Node ref, GUID, or graph input name. */
	UPROPERTY()
	FString FromNode;

	/** Output pin. None resolves to the only one. */
	UPROPERTY()
	FName FromPin;

	/** Node ref, GUID, or graph output name. */
	UPROPERTY()
	FString ToNode;

	/** Input pin. None resolves to the only one. */
	UPROPERTY()
	FName ToPin;
};

/** One pin on one node, for clearing whatever is wired to it. */
USTRUCT()
struct FMetaSoundToolsetPinRef
{
	GENERATED_BODY()

	/** A node ref, a GUID, or a graph input/output name. */
	UPROPERTY()
	FString Node;

	/** Pin name. None resolves to the node's only pin in the given direction. */
	UPROPERTY()
	FName Pin;

	/** Input clears the one edge feeding the pin; Output clears every edge leaving it. */
	UPROPERTY()
	EMetaSoundToolsetPinDirection Direction = EMetaSoundToolsetPinDirection::Input;
};

/** A graph input, output or variable: read back, or given to declare one. */
USTRUCT()
struct FMetaSoundToolsetGraphMember
{
	GENERATED_BODY()

	UPROPERTY()
	FName Name;

	/** MetaSound data type, e.g. "Audio", "Float". */
	UPROPERTY()
	FName DataType;

	/** Value; scalars bare, arrays as JSON. Empty leaves the type default. Always empty when an
	 *  output is read back, though one given here is applied when the output is declared. */
	UPROPERTY()
	FString Default;

	/** Set once at construction, not per-block. Not every type supports it (Audio does not). Ignored for variables. */
	UPROPERTY()
	bool bIsConstructor = false;
};

/** A default value to write. */
USTRUCT()
struct FMetaSoundToolsetDefault
{
	GENERATED_BODY()

	/** Node ref or GUID. Empty targets the graph input named by Pin. */
	UPROPERTY()
	FString Node;

	/** Pin name, or the graph input name when Node is empty. */
	UPROPERTY()
	FName Pin;

	/** Value, parsed against the pin's own data type. Empty clears the default. */
	UPROPERTY()
	FString Value;

	/** Page name; empty = build page. Ignored when Node is set -- node-pin defaults aren't paged. */
	UPROPERTY()
	FString Page;
};

/** A graph-input default as stored on one page. */
USTRUCT()
struct FMetaSoundToolsetDefaultInfo
{
	GENERATED_BODY()

	/** Graph input the default belongs to. */
	UPROPERTY()
	FName Pin;

	/** Value in the encoding a write takes, so a read can be replayed. */
	UPROPERTY()
	FString Value;

	/** How Value is encoded. */
	UPROPERTY()
	EMetasoundFrontendLiteralType ValueType = EMetasoundFrontendLiteralType::None;

	/** Page read from. None when the project does not declare it. */
	UPROPERTY()
	FName Page;
};

/** A Set / Get / Delayed-Get node for an already-declared graph variable. */
USTRUCT()
struct FMetaSoundToolsetVariableNodeSpec
{
	GENERATED_BODY()

	/** Name of an existing graph variable. */
	UPROPERTY()
	FName Variable;

	UPROPERTY()
	EMetaSoundToolsetVariableNodeKind Kind = EMetaSoundToolsetVariableNodeKind::Get;
};

/**
 * Everything a document holds except its nodes.
 *
 * A document, not a graph: pages carry the graphs, and this spans the asset -- Pages, Interfaces and
 * the graph interface are document-wide, while Connections and Variables are the one page that was
 * read. Nodes are on the two records below, which differ only in how much of each node they carry.
 */
USTRUCT()
struct FMetaSoundToolsetDocumentBase
{
	GENERATED_BODY()

	/** Name the builder is registered under. */
	UPROPERTY()
	FName BuilderName;

	/** Presets are structurally read-only; only graph-input defaults can change. */
	UPROPERTY()
	bool bIsPreset = false;

	/** Page mutations target. Not necessarily the page read -- reads take their own Page. */
	UPROPERTY()
	FName BuildPage;

	/** Pages this asset carries. */
	UPROPERTY()
	TArray<FName> Pages;

	/** Declared interfaces, e.g. "UE.Source.OneShot". */
	UPROPERTY()
	TArray<FMetasoundFrontendVersion> Interfaces;

	UPROPERTY()
	TArray<FMetaSoundToolsetGraphMember> Inputs;

	UPROPERTY()
	TArray<FMetaSoundToolsetGraphMember> Outputs;

	/** Graph variables, which carry state across blocks. Declaring one adds a node holding its value. */
	UPROPERTY()
	TArray<FMetaSoundToolsetGraphMember> Variables;

	UPROPERTY()
	TArray<FMetaSoundToolsetConnection> Connections;
};

/**
 * A document with its nodes named but not detailed. What creating or attaching a builder reports.
 *
 * Attaching to an existing asset would otherwise return every pin on every node, which is the largest
 * response on this surface and mostly not what the caller asked for. DescribeGraph is the detailed read.
 */
USTRUCT()
struct FMetaSoundToolsetDocument : public FMetaSoundToolsetDocumentBase
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FMetaSoundToolsetNode> Nodes;
};

/** The same document with each node's pins and authored values. What DescribeGraph reports. */
USTRUCT()
struct FMetaSoundToolsetDocumentDetails : public FMetaSoundToolsetDocumentBase
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FMetaSoundToolsetNodeInstance> Nodes;
};

/**
 * What a batched call did.
 *
 * Validation runs over the whole batch before anything is applied, so a rejected item applies
 * nothing. An item the engine then refuses mid-apply stops the batch where it is and leaves the
 * items before it applied, so Applied can land between zero and every item.
 */
USTRUCT()
struct FMetaSoundToolsetBatchReport
{
	GENERATED_BODY()

	/** True only when every item validated and applied. */
	UPROPERTY()
	bool bOk = false;

	UPROPERTY()
	int32 Applied = 0;

	/** Page the applied items landed on. Empty when the call failed before reaching the graph. */
	UPROPERTY()
	FName BuildPage;

	/** One per rejected item. Empty with bOk false means the call itself failed. */
	UPROPERTY()
	TArray<FString> Errors;

	/** Nodes this call created. */
	UPROPERTY()
	TArray<FMetaSoundToolsetNode> Nodes;
};

// ---------- Pages ----------

/** One paged graph on an asset. A page name is project-scoped: it means the same page on every asset. */
USTRUCT()
struct FMetaSoundToolsetPageInfo
{
	GENERATED_BODY()

	/** e.g. "Default", "Mobile". None when the project does not declare it. */
	UPROPERTY()
	FName Page;

	/** Page mutations target. */
	UPROPERTY()
	bool bIsBuildPage = false;

	/** Set only when Page is None. Reads accept it in place of a name. */
	UPROPERTY()
	FString PageId;
};

/** One graph input whose default differs between the two pages being compared. */
USTRUCT()
struct FMetaSoundToolsetGraphInputPageDefaultPair
{
	GENERATED_BODY()

	UPROPERTY()
	FName InputName;

	UPROPERTY()
	FMetaSoundToolsetDefaultInfo DefaultOnPageA;

	UPROPERTY()
	FMetaSoundToolsetDefaultInfo DefaultOnPageB;
};

/** Result of comparing two paged graphs. Empty arrays throughout mean the pages match. */
USTRUCT()
struct FMetaSoundToolsetPageDiff
{
	GENERATED_BODY()

	UPROPERTY()
	FName PageA;

	UPROPERTY()
	FName PageB;

	UPROPERTY()
	TArray<FMetaSoundToolsetNode> NodesOnlyOnPageA;

	UPROPERTY()
	TArray<FMetaSoundToolsetNode> NodesOnlyOnPageB;

	UPROPERTY()
	TArray<FMetaSoundToolsetConnection> EdgesOnlyOnPageA;

	UPROPERTY()
	TArray<FMetaSoundToolsetConnection> EdgesOnlyOnPageB;

	/** Inputs with a default on that page and none on the other. */
	UPROPERTY()
	TArray<FMetaSoundToolsetDefaultInfo> InputDefaultsOnlyOnPageA;

	/** Inputs with a default on that page and none on the other. */
	UPROPERTY()
	TArray<FMetaSoundToolsetDefaultInfo> InputDefaultsOnlyOnPageB;

	UPROPERTY()
	TArray<FMetaSoundToolsetGraphInputPageDefaultPair> InputDefaultsDiffering;
};

} // namespace UE::MetaSoundToolset
