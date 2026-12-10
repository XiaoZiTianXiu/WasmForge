// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "CrossRig/RigMapperPoseAuthoringTypes.h"

namespace UE::RigMapper::PoseAuthoring
{
	/** Authoring assets attached to a mesh: default animating rig, post-process AnimBlueprint and attached PoseAsset. */
	struct FRigMapperAuthoringMeshDefaults
	{
		FSoftObjectPath ControlRig;
		FSoftObjectPath PostProcessAnimBlueprint;
		FSoftObjectPath PoseAsset;
		int32 AttachedPoseAssetCount = 0;
	};

	FRigMapperAuthoringMeshDefaults DiscoverMeshDefaults(const FSoftObjectPath& InMeshPath);

	/** Drops one cached mesh entry. */
	void InvalidateMeshDefaults(const FSoftObjectPath& InMeshPath);

	/** Removes the editor delegate bindings and clears the cache. Call from module shutdown. */
	void ShutdownMeshDefaultsInvalidation();

	/**
	 * Call when the user picks a mesh (also when re-picking the same one, which re-applies its
	 * defaults). Drops values that still match the previous mesh's defaults, then fills empty fields
	 * from the current mesh: ControlRig only for Control Curves (other providers keep it empty so a
	 * hidden picker cannot make Initialize load a rig the user never chose); the mesh post-process
	 * AnimBlueprint when no PoseAsset is selected; PoseAsset only when the provider supports it, no
	 * post-process is selected and exactly one compatible PoseAsset is attached. A field the user
	 * clears afterwards stays cleared until the next mesh pick; the driver runs exactly what the
	 * post-process field holds, so empty means no post-process.
	 */
	void RefreshInheritedAssets(FRigMapperAuthoringRigSettings& InOutSettings, const FSoftObjectPath& InPreviousMesh);

	enum class ERigMapperPostProcessMigration : uint8
	{
		/** Nothing to do: no mesh, a value already set, or the mesh has no post-process. */
		Unchanged,
		Filled,
		/** The path could not be loaded as a skeletal mesh (missing, or another asset type), so whether it has a post-process is unknown. */
		MeshNotInspectable
	};

	/**
	 * Schema-1 sessions ran the mesh's post-process implicitly when the field was empty. Fills the
	 * field with the mesh's AnimBlueprint when neither post-process nor PoseAsset is set, so such a
	 * session keeps its deformation after the empty-means-none change.
	 */
	ERigMapperPostProcessMigration MigrateImplicitPostProcess(FRigMapperAuthoringRigSettings& InOutSettings);

	struct FRigMapperSessionMigration
	{
		bool bWasOlder = false;
		int32 FilledCount = 0;
		/** Mesh paths that could not be loaded as skeletal meshes. When non-empty, the session was not modified. */
		TArray<FString> UninspectableMeshes;
	};

	/**
	 * Upgrades every rig setting in a session read with an older schema (both sides and all example
	 * replays) and marks it current. All or nothing: if any mesh that needs migrating cannot be
	 * inspected, the session is left unchanged at its old version and the caller must not edit it,
	 * because one version number cannot describe a mix of migrated and unmigrated fields. Every loader
	 * must call this before using or re-saving a deserialized session.
	 */
	FRigMapperSessionMigration MigrateSessionToCurrentSchema(FRigMapperPoseAuthoringSession& InOutSession);

	/** Provider/deformation prerequisites. Does not replace Initialize. */
	bool PreflightProvider(const FRigMapperAuthoringRigSettings& InSettings, FString& OutError);

	FString DescribeDeformationSetup(const FRigMapperAuthoringRigSettings& InSettings);
}
