// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RigMapperAssetScriptTypes.h"
#include "RigMapperAuthoringScriptTypes.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "UObject/Object.h"

#include "RigMapperAssetService.generated.h"

#define UE_API RIGMAPPEREDITOR_API

class URigMapperDefinition;

/**
 * RigMapper definition asset lifecycle for Python and AI assistants.
 *
 * Everything an asset editor can do to the ASSET, not the graph: create, open, close, save,
 * duplicate and delete. Graph edits live on RigMapperGraphService; inspection on
 * RigMapperDefinitionService.
 *
 * Access modes: create/open/close/duplicate are Write (in-memory state only; a created or edited
 * asset stays unsaved until SaveDefinition). Save and delete are Execute (they touch disk) and
 * refuse destructive cases unless explicitly consented: saving refuses a graph/definition sync
 * conflict, and delete refuses referenced assets or an open editor holding unapplied graph work.
 */
UCLASS(MinimalAPI)
class URigMapperAssetService : public UObject, public IToolsetProvider
{
	GENERATED_BODY()

public:
	/**
	 * Create a new RigMapper definition asset. The package is left dirty; call SaveDefinition to
	 * persist. Refuses to overwrite an existing or on-disk package - delete it first.
	 *
	 * @param AssetPath   Full object path (`/Game/RigMapperDemo/RM_Demo`) or package path. Must be
	 *                    under /Temp or a project content root (/Game, a project plugin, a UEFN
	 *                    project); engine and read-only roots are refused.
	 * @param bOpenEditor Open the definition editor on the new asset.
	 * @param bOpenPosePairs Also show the editor's Pose Pairs tab (implies bOpenEditor).
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAsset")
	static UE_API FRigMapperScriptAssetInfo CreateDefinition(const FString& AssetPath, bool bOpenEditor = false, bool bOpenPosePairs = false);

	/**
	 * Show the Pose Pairs tab of the definition editor, opening the editor first if needed. The tab
	 * shares its session with RigMapperAuthoringSubsystem, so SetRigDraft and posing calls appear in it.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAsset")
	static UE_API FRigMapperScriptAssetInfo OpenPosePairs(URigMapperDefinition* Definition);

	/**
	 * Assets currently selected in the Content Browser, so a request like "use the selected mesh as the
	 * source" can be resolved. Nothing is loaded. Empty when nothing is selected.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Read"), Category = "RigMapperAsset")
	static UE_API TArray<FRigMapperScriptSelectedAsset> GetContentBrowserSelection();

	/**
	 * Open (or focus) the definition editor for the asset. Creating the editor also creates the
	 * definition's editor graph, so later graph edits are immediately visible.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAsset")
	static UE_API FRigMapperScriptAssetInfo OpenDefinition(URigMapperDefinition* Definition);

	/**
	 * Load a definition from an object or package path and open its editor. Use this after
	 * ListDefinitions, which does not load packages. Soft-object paths (`/Game/Folder/Name.Name`)
	 * and package paths (`/Game/Folder/Name`) are accepted.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAsset")
	static UE_API FRigMapperScriptAssetInfo OpenDefinitionAtPath(const FString& AssetPath);

	/**
	 * Close the definition editor. Closing applies the graph to the in-memory definition (the native
	 * editor behavior), so the package stays dirty until SaveDefinition. Refused while a sync
	 * conflict exists; bDiscardUnapplied first discards the graph's unapplied edits. Closing when no
	 * editor is open succeeds as a no-op.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAsset")
	static UE_API FRigMapperScriptAssetInfo CloseDefinition(URigMapperDefinition* Definition, bool bDiscardUnapplied = false);

	/**
	 * Apply any unapplied editor graph and save the definition package to disk. Restricted to /Temp
	 * and project content roots. Refused while the definition changed outside the graph and the graph holds unapplied
	 * edits (resolve the conflict first), and refused for transient definitions that were never created
	 * as assets. An unvalidated definition is validated first, as the editor's save does.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Execute"), Category = "RigMapperAsset")
	static UE_API FRigMapperScriptAssetInfo SaveDefinition(URigMapperDefinition* Definition);

	/**
	 * Resolve a sync conflict (GetDocument reports it): the definition changed outside the graph (bake, JSON
	 * import) while the graph holds unapplied edits. Not undoable, like applying on save; the package is left
	 * dirty and unsaved. Works with or without an open editor and leaves any Pose Pairs session untouched.
	 * Refused when there is no conflict.
	 *
	 * @param Resolution KeepGraph writes the graph over the external change and leaves the definition
	 *                   unvalidated, so anim nodes using it rebuild, until SaveDefinition validates it;
	 *                   KeepDefinition rebuilds the graph from the definition, discarding the graph's
	 *                   unapplied edits.
	 * @param ExpectedConflictStamp GetDocument's ConflictStamp the decision was based on, or -1 to skip the
	 *                   check. Refused when either side changed since, so neither side's newer content is
	 *                   discarded unseen.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAsset")
	static UE_API FRigMapperScriptAssetInfo ResolveSyncConflict(URigMapperDefinition* Definition,
		ERigMapperScriptConflictResolution Resolution, int64 ExpectedConflictStamp = -1);

	/**
	 * Copy the asset to a new, unsaved package. The copy includes the editor graph; any unapplied
	 * graph edits travel with the copy as unapplied edits. Refuses an existing destination.
	 *
	 * @param NewAssetPath Destination object path (`/Game/RigMapperDemo/RM_Demo_Copy`). /Temp or
	 *                     a project content root only.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Write"), Category = "RigMapperAsset")
	static UE_API FRigMapperScriptAssetInfo DuplicateDefinition(URigMapperDefinition* Definition, const FString& NewAssetPath);

	/**
	 * Delete the definition asset and its package. Restricted to /Temp and project content roots. Refused while
	 * other assets reference it (the referencers are reported) unless bForce, and refused while the
	 * graph or a Pose Pairs session holds unapplied work unless bDiscardUnapplied.
	 */
	UFUNCTION(meta = (AICallable, PythonCallable, AIAccessMode = "Execute"), Category = "RigMapperAsset")
	static UE_API FRigMapperScriptAssetInfo DeleteDefinition(URigMapperDefinition* Definition, bool bForce = false, bool bDiscardUnapplied = false);
};

#undef UE_API
