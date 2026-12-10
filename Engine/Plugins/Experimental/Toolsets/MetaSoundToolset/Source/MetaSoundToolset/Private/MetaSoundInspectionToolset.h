// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetaSoundToolsetTypes.h"
#include "ToolsetRegistry/ToolsetDefinition.h"

#include "MetaSoundInspectionToolset.generated.h"

/**
 * What is on a MetaSound builder right now. Read-only.
 *
 * Topology, node ids, variables and graph-input defaults are per page. Tools reading them take a
 * Page, empty for the targeted one; reads never move the builder. Graph outputs and interfaces are
 * document-wide.
 */
UCLASS(BlueprintType, MinimalAPI)
class UMetaSoundInspectionToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	//~ Begin UToolsetDefinition interface
	virtual bool IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End UToolsetDefinition interface

	/**
	 * The whole document in one call: interfaces, graph I/O with defaults, variables, nodes with
	 * their pins and authored values, positions, and edges. The detailed read -- creating or
	 * attaching a builder reports the same document with its nodes named but not detailed.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MetaSoundInspectionToolset")
	static UE::MetaSoundToolset::FMetaSoundToolsetDocumentDetails DescribeGraph(const FString& BuilderName,
		const FString& Page = TEXT(""));

	/**
	 * Every node on Page, interface and graph-I/O nodes included.
	 *
	 * Read DisplayName and AssetPath to tell what a node is: a nested patch or source registers its
	 * class name off the asset's GUID, so ClassName alone does not name it.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MetaSoundInspectionToolset")
	static TArray<UE::MetaSoundToolset::FMetaSoundToolsetNode> FindAllNodes(const FString& BuilderName,
		const FString& Page = TEXT(""));

	/**
	 * Every edge on Page, addressed by node ref.
	 * Edges whose pin names do not resolve against the document are dropped, not reported.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MetaSoundInspectionToolset")
	static TArray<UE::MetaSoundToolset::FMetaSoundToolsetConnection> FindAllConnections(const FString& BuilderName,
		const FString& Page = TEXT(""));

	/**
	 * One node with its pins and the values authored onto them -- the record a document read reports.
	 * Errors when the ref names no node; a node that resolves but declares no pins reads back empty.
	 *
	 * A pin's ValueType is None when the node authored nothing, so the class default applies;
	 * DescribeNodeClass reports it. A connected pin uses neither -- the edge feeding it wins.
	 * Re-read refs per page: a duplicated page keeps the ids it was copied from.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MetaSoundInspectionToolset")
	static UE::MetaSoundToolset::FMetaSoundToolsetNodeInstance DescribeNode(const FString& BuilderName,
		const FString& Node, const FString& Page = TEXT(""));

	/** Graph inputs as Name / DataType, with the default set on Page. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MetaSoundInspectionToolset")
	static TArray<UE::MetaSoundToolset::FMetaSoundToolsetGraphMember> FindGraphInputs(const FString& BuilderName,
		const FString& Page = TEXT(""));

	/** Graph outputs as Name / DataType. Outputs carry no default, so Default is empty. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MetaSoundInspectionToolset")
	static TArray<UE::MetaSoundToolset::FMetaSoundToolsetGraphMember> FindGraphOutputs(const FString& BuilderName);

	/**
	 * Graph variables on Page as Name / DataType / Default.
	 *
	 * Their Set and Get nodes are in the node listing, named "Variable.Get.<Name>_<id>". Declaring a
	 * variable also adds a "Variable.<Name>_<id>" node holding its value, which performs no access.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MetaSoundInspectionToolset")
	static TArray<UE::MetaSoundToolset::FMetaSoundToolsetGraphMember> FindGraphVariables(
		const FString& BuilderName, const FString& Page = TEXT(""));

	/** Interfaces declared on this builder. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MetaSoundInspectionToolset")
	static TArray<FMetasoundFrontendVersion> FindBuilderInterfaces(const FString& BuilderName);

	/** Ids of the input nodes an interface contributes on the build page; empty when undeclared. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MetaSoundInspectionToolset")
	static TArray<FGuid> FindInterfaceInputNodes(const FString& BuilderName, const FString& InterfaceName);

	/** Ids of the output nodes an interface contributes on the build page; empty when undeclared. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MetaSoundInspectionToolset")
	static TArray<FGuid> FindInterfaceOutputNodes(const FString& BuilderName, const FString& InterfaceName);

	// ---------- Pages ----------

	/**
	 * Pages this asset carries, naming which one mutations target.
	 * For the wider set a page can be added from, call FindRegisteredPages.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MetaSoundInspectionToolset")
	static TArray<UE::MetaSoundToolset::FMetaSoundToolsetPageInfo> FindGraphPages(const FString& BuilderName);

	/** Graph-input defaults on Page. Inputs with no default there are omitted. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MetaSoundInspectionToolset")
	static TArray<UE::MetaSoundToolset::FMetaSoundToolsetDefaultInfo> FindGraphInputDefaults(
		const FString& BuilderName, const FString& Page = TEXT(""));

	/**
	 * Compares two pages across topology and paged input defaults. Every array empty means they match.
	 *
	 * Matches by class, not id, so independently built pages compare usefully. Counts are significant:
	 * ten wave players against four reports six extras -- how many differ, not which.
	 */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "MetaSoundInspectionToolset")
	static UE::MetaSoundToolset::FMetaSoundToolsetPageDiff DiffPages(const FString& BuilderName,
		const FString& PageA, const FString& PageB);
};
