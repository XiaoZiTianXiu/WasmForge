// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetaSoundToolsetLibrary.h"
#include "MetaSoundToolsetTypes.h"
#include "MetasoundBuilderBase.h"

class UMetaSoundBuilderBase;

namespace UE::MetaSoundToolset
{

/**
 * Resolves a ref, a raw node id or a graph member name into the id the engine wants.
 *
 * Built once per call, not per item: every resolution needs the node listing. Graph members use
 * their member name as their ref, e.g. "Audio:Left", not the generated Output class name.
 */
class FNodeIndex
{
public:
	/** PageId scopes which nodes are indexed: the same node carries a different id on each page. */
	FNodeIndex(UMetaSoundBuilderBase* Builder, const FGuid& PageId);

	/** Every node on the indexed page, each carrying the ref callers address it by. */
	const TArray<FMetaSoundToolsetNode>& GetNodes() const
	{
		return Nodes;
	}

	/** The indexed node with this id, null when the page does not carry it. */
	const FMetaSoundToolsetNode* FindNode(const FGuid& NodeId) const;

	/**
	 * The id for a ref, an id string, or a graph member name.
	 * Returns false and fills OutError with the known refs when the token names nothing.
	 */
	bool Resolve(const FString& Token, FGuid& OutNodeId, FString& OutError) const;

private:
	/**
	 * The ref for a node, assigned as the index is built.
	 *
	 * Private because naming a node created later means rebuilding the index: composing a ref from a
	 * class name alone cannot name a variable node, whose name lives on the graph's variable list.
	 */
	FString RefFor(const FMetaSoundToolsetNode& Node) const;

	UMetaSoundBuilderBase* Builder = nullptr;
	TArray<FMetaSoundToolsetNode> Nodes;
	TMap<FGuid, int32> NodeIndexById;
	TMap<FString, FGuid> ByRef;
	TMap<FGuid, FName> MemberById;
	TMap<FGuid, Library::FVariableNodeBinding> VariableById;
};

/**
 * Whether the MetaSound editor permits preset workflows only. The editor's flag, not the permission
 * provider's: a restricted host can still grant MetaSound authoring.
 */
bool IsRestrictedMode();

/** Looks up a registered builder, or raises a tool error naming the creators and returns null. */
UMetaSoundBuilderBase* FindBuilderOrRaise(const FString& BuilderName);

/**
 * Projects a live builder into the record every creator returns, naming its nodes but not detailing
 * them. The record's BuildPage names the mutation target, whichever page was read.
 */
FMetaSoundToolsetDocument BuildGraphRecord(UMetaSoundBuilderBase* Builder, FName BuilderName, const FGuid& PageId);

/** The same projection with each node's pins, authored values and position. What DescribeGraph reports. */
FMetaSoundToolsetDocumentDetails BuildGraphDetails(UMetaSoundBuilderBase* Builder, FName BuilderName,
	const FGuid& PageId);

// ---------- Pages ----------

/**
 * Resolves a page argument to a page the asset carries. Empty means the build page -- a shorthand a
 * raw FGuid could not offer, the nil GUID being Default's real id. A name matches project settings;
 * a GUID string is the only way to reach a page the project does not declare.
 *
 * False fills OutError with the pages actually on the asset.
 */
bool ResolvePageOnAsset(UMetaSoundBuilderBase* Builder, const FString& Page, FGuid& OutPageId,
	FString& OutError);

/**
 * Resolves against project settings, for tools adopting a page the asset lacks. Names only: an
 * unnamed page cannot be cooked or targeted. Empty errors -- no build page to fall back on.
 */
bool ResolveProjectPage(const FString& Page, FGuid& OutPageId, FString& OutError);

/**
 * Raises and returns false when Page is not the mutation target. Empty passes.
 *
 * Asserts rather than switches: the builder is the engine's per-asset singleton shared with the
 * editor, so a per-call switch would outlive the call.
 */
bool CheckPageIsBuildPage(UMetaSoundBuilderBase* Builder, const FString& BuilderName, const FString& Page);

/**
 * Finds a pin handle by name, or the node's only pin in that direction when the name is None.
 * Graph inputs, outputs and interface members carry exactly one pin, so omitting it is unambiguous.
 */
bool ResolveInputPin(UMetaSoundBuilderBase* Builder, const FGuid& NodeId, FName PinName,
	FMetaSoundBuilderNodeInputHandle& OutHandle, FName& OutPinName, FString& OutError);
bool ResolveOutputPin(UMetaSoundBuilderBase* Builder, const FGuid& NodeId, FName PinName,
	FMetaSoundBuilderNodeOutputHandle& OutHandle, FName& OutPinName, FString& OutError);

/** A pin's data type, or "unknown". Never fails -- callers are already on a failing path. */
FName PinTypeOnNode(UMetaSoundBuilderBase* Builder, const FGuid& NodeId, FName PinName, bool bIsOutput);

/** Raises and returns false when the builder is a preset, which has no editable topology. */
bool CheckNotPreset(UMetaSoundBuilderBase* Builder, const FString& BuilderName, const FString& Operation);

/**
 * Builds the report a tool hands back, and does the side effects a batch owes: any created nodes get
 * a position, and if anything applied the attached asset is dirtied and an open editor resynced.
 * bOk is Errors being empty, so an early-out default-constructs to not-ok with nothing to report.
 */
FMetaSoundToolsetBatchReport MakeBatchReport(UMetaSoundBuilderBase* Builder, FName BuilderName, int32 Applied,
	TArray<FString> Errors, TArray<FMetaSoundToolsetNode> Nodes = {});

} // namespace UE::MetaSoundToolset
