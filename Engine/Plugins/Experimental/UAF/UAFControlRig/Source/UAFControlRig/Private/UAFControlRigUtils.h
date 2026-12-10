// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/MathFwd.h"

class UControlRig;
class USceneComponent;
class USkeleton;
struct FAnimNextModuleInstance;
struct FControlRigAssetStrongReference;

namespace UE::UAF
{
	class FUAFAnimGraphUpdateContext;
}

namespace UE::UAF::ControlRig::Utils
{
	// Whether every object the reference names has finished loading. A reference to nothing reports
	// true, because nothing is waiting on a load
	bool IsControlRigLoaded(const FControlRigAssetStrongReference& ControlRigAssetReference);

	// Whether a descriptor can rebuild its cached data now. The rebuild reads the rig, so it needs the
	// rig loaded, and it runs on the game thread
	bool CanRefresh(const FControlRigAssetStrongReference& ControlRigAssetReference);

	// The module instance that owns the graph being updated, or null when the context has no owner
	FAnimNextModuleInstance* GetModuleInstance(const FUAFAnimGraphUpdateContext& Context);

	// Verse-entity hosts have no USkeletalMeshComponent owner, so the legacy SetBindableObject paths
	// never register UControlRig::OwnerComponent and construction-event rig units (e.g.
	// FRigUnit_HierarchyImportFromSkeleton) see no source. These helpers register fallbacks from the
	// FUAFSystemOutputComponent's cached mesh skeleton and the module's world-transform data source.
	// Must be invoked before the path-specific Initialize call that fires the construction event.

	// PreferredSkeleton wins over FUAFSystemOutputComponent's mesh skeleton when non-null.
	bool TryRegisterFallbackOwnerSkeleton(UControlRig* ControlRig, FAnimNextModuleInstance* ModuleInstance, USkeleton* PreferredSkeleton);

	// Host pushes the transform into the data source each frame.
	bool TryRegisterOwnerWorldTransform(UControlRig* ControlRig, FAnimNextModuleInstance* ModuleInstance);

	// The world transform of the mesh that the rig drives, from the module's FUAFMeshTransformComponent.
	// Verse-entity hosts have no mesh component, and that component is their only source. A module without
	// it falls back to FallbackMeshComponent, or to identity when that is null too.
	FTransform GetMeshTransform(FAnimNextModuleInstance* ModuleInstance, const USceneComponent* FallbackMeshComponent);
}
