// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigMapperEditorGraphUtils.h"

#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "RigMapperAssetAccess.h"
#include "RigMapperDefinition.h"
#include "RigMapperEditorLog.h"
#include "RigMapperDefinitionEditorToolkit.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraph.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"

namespace UE::RigMapper::EditorGraph
{
	URigMapperDefinitionEditorGraph* FindInitializedGraph(URigMapperDefinition* InDefinition)
	{
		if (!InDefinition)
		{
			return nullptr;
		}
		URigMapperDefinitionEditorGraph* Graph = Cast<URigMapperDefinitionEditorGraph>(InDefinition->EditorGraph);
		if (!Graph)
		{
			return nullptr;
		}
		// WeakDefinition is runtime state (Initialize sets it). Load and StaticDuplicateObject leave
		// it unset even when the graph is this definition's EditorGraph subobject.
		if (Graph->GetDefinition() != InDefinition)
		{
			if (Graph->GetOuter() != InDefinition)
			{
				return nullptr;
			}
			Graph->Initialize(InDefinition);
			Graph->RebuildNodeMaps();
			Graph->NormalizeInputNodeOrder();
		}
		if (Graph->GetDefinition() != InDefinition)
		{
			return nullptr;
		}
		// With no editor open nothing adopts definition changes (bake, JSON import), so readers would see
		// a stale graph. A graph holding unapplied edits or in conflict is left alone: the sync would keep it
		// anyway, and skipping it avoids a conflict warning per read.
		// Nothing else clears that flag after a redo while no editor is open to sync the graph.
		Graph->ClearStaleRestoredDefinitionConflict();
		if (!Graph->IsDefinitionOutOfSync() && !Graph->HasSyncConflictWithDefinition())
		{
			// The rebuild's Modify calls dirty the package, but the graph is derived from the definition and
			// Read verbs must not dirty assets. A stale saved graph is simply resynced again after the next load.
			UPackage* Package = InDefinition->GetPackage();
			const bool bWasDirty = Package->IsDirty();
			Graph->SyncGraphFromDefinition();
			if (!bWasDirty && Package->IsDirty())
			{
				Package->SetDirtyFlag(false);
			}
		}
		return Graph;
	}

	URigMapperDefinitionEditorGraph* GetOrCreateInitializedGraph(URigMapperDefinition* InDefinition, bool bMarkPackageDirtyOnCreate)
	{
		if (!InDefinition)
		{
			return nullptr;
		}
		URigMapperDefinitionEditorGraph* Graph = Cast<URigMapperDefinitionEditorGraph>(InDefinition->EditorGraph);
		if (!Graph)
		{
			Graph = NewObject<URigMapperDefinitionEditorGraph>(InDefinition, NAME_None, RF_Transactional);
			InDefinition->EditorGraph = Graph;
			if (bMarkPackageDirtyOnCreate)
			{
				InDefinition->MarkPackageDirty();
			}
			Graph->Initialize(InDefinition);
			Graph->RebuildGraph();
			Graph->LayoutNodes();
			return Graph;
		}
		Graph->Initialize(InDefinition);
		Graph->RebuildNodeMaps();
		Graph->NormalizeInputNodeOrder();
		Graph->SyncGraphFromDefinition();
		return Graph;
	}

	bool CanSetPreviewMeshes(const URigMapperDefinition& InDefinition, const FSoftObjectPath& SourceMesh, const FSoftObjectPath& TargetMesh, FString& OutError)
	{
		const bool bSourceChanges = InDefinition.SourceSkeletalMesh.ToSoftObjectPath() != SourceMesh;
		const bool bTargetChanges = InDefinition.TargetSkeletalMesh.ToSoftObjectPath() != TargetMesh;
		if (!bSourceChanges && !bTargetChanges)
		{
			return true;
		}
		if (!UE::RigMapper::AssetAccess::CanEditAsset(InDefinition, OutError))
		{
			return false;
		}
		// Only a mesh that is changing is checked, so a definition that already holds a refused mesh can still have the other one set.
		return (!bSourceChanges || UE::RigMapper::AssetAccess::CanReferenceAsset(&InDefinition, SourceMesh, OutError))
			&& (!bTargetChanges || UE::RigMapper::AssetAccess::CanReferenceAsset(&InDefinition, TargetMesh, OutError));
	}

	bool SetPreviewMeshes(URigMapperDefinition* InDefinition, const FSoftObjectPath& SourceMesh, const FSoftObjectPath& TargetMesh)
	{
		if (!InDefinition)
		{
			return false;
		}

		if (InDefinition->SourceSkeletalMesh.ToSoftObjectPath() == SourceMesh
			&& InDefinition->TargetSkeletalMesh.ToSoftObjectPath() == TargetMesh)
		{
			return false;
		}

		FString AccessError;
		if (!CanSetPreviewMeshes(*InDefinition, SourceMesh, TargetMesh, AccessError))
		{
			UE_LOGF(LogRigMapperEditor, Warning, "Preview meshes were not set: %ls", *AccessError);
			return false;
		}

		const FScopedTransaction Transaction(FText::FromString(TEXT("Set Rig Mapper Preview Meshes")));
		InDefinition->Modify();
		InDefinition->SourceSkeletalMesh = TSoftObjectPtr<USkeletalMesh>(SourceMesh);
		InDefinition->TargetSkeletalMesh = TSoftObjectPtr<USkeletalMesh>(TargetMesh);
		InDefinition->MarkPackageDirty();
		InDefinition->OnPreviewMeshesChanged.Broadcast();
		return true;
	}

	bool IsDefinitionEditorOpen(URigMapperDefinition* InDefinition)
	{
		return FindDefinitionToolkit(InDefinition) != nullptr;
	}

	FRigMapperDefinitionEditorToolkit* FindDefinitionToolkit(URigMapperDefinition* InDefinition)
	{
		UAssetEditorSubsystem* AssetEditors = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
		if (!AssetEditors || !InDefinition)
		{
			return nullptr;
		}
		// bFocusIfOpen=false: callers are inspecting an already-open editor, not raising its window.
		IAssetEditorInstance* EditorInstance = AssetEditors->FindEditorForAsset(InDefinition, false);
		if (!EditorInstance || EditorInstance->GetEditorName() != FName(TEXT("RigMapperDefinitionEditor")))
		{
			return nullptr;
		}
		return static_cast<FRigMapperDefinitionEditorToolkit*>(EditorInstance);
	}
}
