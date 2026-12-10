// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class URigMapperDefinition;
class URigMapperDefinitionEditorGraph;
class FRigMapperDefinitionEditorToolkit;

/**
 * Shared editor-graph access for the definition toolkit, the authoring subsystem and scripting.
 * Previously this setup lived in FRigMapperDefinitionEditorToolkit::Initialize; every other caller
 * that duplicated it (authoring sessions, mesh population) must agree on initialization, node-map
 * rebuild and definition sync, or headless edits and editor opens diverge.
 */
namespace UE::RigMapper::EditorGraph
{
	/**
	 * The definition's existing editor graph, initialized for this definition; never creates one. A graph
	 * without unapplied edits or a sync conflict first adopts external definition changes through the hash-gated sync.
	 */
	URigMapperDefinitionEditorGraph* FindInitializedGraph(URigMapperDefinition* InDefinition);

	/**
	 * The definition's editor graph, creating one when absent.
	 *
	 * Creating a graph marks the definition package dirty unless bMarkPackageDirtyOnCreate is false
	 * (the graph edit service passes false so a rejected edit leaves the package clean; its committed
	 * edits dirty it through Modify). Callers behind Read-mode toolset verbs must use FindInitializedGraph
	 * instead. An existing graph is re-initialized when the definition changed, its lookup maps are rebuilt,
	 * and definition changes made while no editor was open (bake, JSON import) are synced in via
	 * SyncGraphFromDefinition - hash-gated, so a graph that is ahead of its definition is never discarded
	 * by this call.
	 */
	URigMapperDefinitionEditorGraph* GetOrCreateInitializedGraph(URigMapperDefinition* InDefinition, bool bMarkPackageDirtyOnCreate = true);

	/**
	 * Whether SetPreviewMeshes would be allowed to store these meshes: the user can edit the definition, and can see and
	 * reference each mesh that differs from the one the definition holds. True if neither differs. For a caller that must
	 * know before it changes its own state.
	 */
	bool CanSetPreviewMeshes(const URigMapperDefinition& InDefinition, const FSoftObjectPath& SourceMesh, const FSoftObjectPath& TargetMesh, FString& OutError);

	/** Persist both preview mesh selections in one undoable editor transaction. False if nothing changed or CanSetPreviewMeshes refused. */
	bool SetPreviewMeshes(URigMapperDefinition* InDefinition, const FSoftObjectPath& SourceMesh, const FSoftObjectPath& TargetMesh);

	/** Whether a RigMapper definition asset editor is currently open for the definition. */
	bool IsDefinitionEditorOpen(URigMapperDefinition* InDefinition);

	/**
	 * The open definition editor toolkit for the definition, or null when none is open (or a
	 * different editor type owns the asset). IAssetEditorInstance has no RTTI, so GetEditorName()
	 * is checked before casting.
	 */
	FRigMapperDefinitionEditorToolkit* FindDefinitionToolkit(URigMapperDefinition* InDefinition);
}
