// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RigMapperAssetScriptTypes.h"
#include "RigMapperDefinitionScriptTypes.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "UObject/Object.h"

#include "RigMapperDefinitionService.generated.h"

#define UE_API RIGMAPPEREDITOR_API

class URigMapperDefinition;
class URigMapperLinkedDefinitions;
class USkeletalMesh;

/**
 * Read and inspect the current RigMapper definition document from Python and AI assistants.
 *
 * "Document" here means the effective authoring state: when an editor graph exists it is the
 * authority and inspection scratch-compiles its unsaved content; otherwise the saved definition.
 * All verbs are Read and never create a graph, dirty a package or open an editor.
 *
 * Typical flow: ListDefinitions to find assets, DescribeDefinition for a compact JSON summary,
 * ListNodes/GetDocument for structured state, ValidateDefinition / EvaluateDefinition for
 * diagnostics. Graph edits live on RigMapperGraphService; asset create/open/save/delete live on
 * RigMapperAssetService.
 */
UCLASS(MinimalAPI)
class URigMapperDefinitionService : public UObject, public IToolsetProvider
{
	GENERATED_BODY()

public:
	/**
	 * Compact JSON summary of the current authoring state (types, inputs, payload, unconnected ends).
	 *
	 * @param Definition The RigMapper definition to describe.
	 * @return A JSON string, or a JSON object with an "error" member describing the failure.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "RigMapperDefinition")
	static UE_API FString DescribeDefinition(URigMapperDefinition* Definition);

	/**
	 * Current document state: whether an editor graph holds unapplied changes, the editor is open,
	 * the package is dirty, and the graph's generation Guid.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "RigMapperDefinition")
	static UE_API FRigMapperScriptDocumentInfo GetDocument(URigMapperDefinition* Definition);

	/**
	 * Nodes of the current document: editor-graph nodes (with Guids, positions and links) when a
	 * graph exists, otherwise the definition entries (no Guids or positions).
	 *
	 * @param NameFilter Wildcard (*, ?) or substring, case-insensitive; empty matches everything.
	 * @param Offset     First index to return.
	 * @param Limit      Maximum nodes to return; 0 returns all remaining.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "RigMapperDefinition")
	static UE_API FRigMapperScriptNodeList ListNodes(URigMapperDefinition* Definition, const FString& NameFilter,
		int32 Offset = 0, int32 Limit = 0);

	/**
	 * Validate the current unsaved state. With an editor graph the scratch compilation of the graph
	 * is validated, so in-progress edits are diagnosed as they currently stand; without one the saved
	 * definition is validated. Never modifies the definition or graph.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "RigMapperDefinition")
	static UE_API FRigMapperScriptValidationReport ValidateDefinition(URigMapperDefinition* Definition);

	/**
	 * Evaluate named sample inputs against the current unsaved graph (or the saved definition).
	 * Does not dirty the package, create a graph or write outputs back. Missing inputs stay unset
	 * rather than zero; extra sample names are reported in Status. Non-finite values are rejected.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "RigMapperDefinition")
	static UE_API FRigMapperScriptEvaluateResult EvaluateDefinition(URigMapperDefinition* Definition,
		const TArray<FRigMapperScriptSample>& Inputs);

	/**
	 * Asset-registry listing of URigMapperDefinition assets (exact class, including subclasses).
	 * Never loads packages or creates graphs.
	 *
	 * @param PathFilter Optional Asset Registry package folder (`/Game/RigMapperDemo`); empty lists
	 *                   all. Matches that folder and its subfolders, not a string prefix.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "RigMapperDefinition")
	static UE_API FRigMapperScriptAssetList ListDefinitions(const FString& PathFilter);

	/**
	 * Full diagnostics for a linked definition chain: every source definition, each layer's outputs against
	 * the next layer's inputs, and the baked definition. Reads saved definitions; unapplied graph edits are
	 * not included. An empty baked definition fails until BakeDefinitions has run; Status says so.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "RigMapperDefinition")
	static UE_API FRigMapperScriptValidationReport ValidateLinkedDefinitions(URigMapperLinkedDefinitions* LinkedDefinitions);

	/**
	 * The channels a skeletal mesh exposes for Input and Output nodes, the same list the Populate
	 * Inputs/Outputs picker shows. Bones are never listed: a definition cannot drive them. Create nodes
	 * from the result with RigMapperGraphService.AddNode.
	 *
	 * @param Mesh       Skeletal mesh whose skeleton curves, mesh curves and default Control Rig to read.
	 * @param Sources    Channel kinds to include; empty includes every drivable kind. Bone is rejected.
	 * @param NameFilter Case-insensitive substring; empty matches all.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "RigMapperDefinition")
	static UE_API FRigMapperScriptRigChannelList ListRigChannels(USkeletalMesh* Mesh,
		const TArray<ERigMapperRigElementSource>& Sources, const FString& NameFilter);
};

#undef UE_API
