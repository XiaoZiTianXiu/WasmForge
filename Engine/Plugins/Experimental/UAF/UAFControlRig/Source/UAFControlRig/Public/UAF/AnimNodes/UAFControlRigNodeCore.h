// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ControlRigAssetReference.h"
#include "CoreMinimal.h"
#include "Rigs/RigHierarchyDefines.h"
#include "StructUtils/PropertyBag.h"
#include "Templates/NonNullPointer.h"
#include "Tools/ControlRigVariableMappings.h"
#include "UAF/AnimOps/UAFControlRigAnimOp.h"

#define UE_API UAFCONTROLRIG_API

class USkeletalMeshComponent;
class URigVMHost;
class UUAFScaledDeltaTimeDataSource;

namespace UE::UAF
{
	class FUAFAnimGraphUpdateContext;

	/**
	 * FUAFControlRigDescView
	 *
	 * The descriptor state that a Control Rig anim node reads.
	 *
	 * FUAFControlRigDesc and FUAFControlRigModifierDesc both carry this state, and neither can inherit
	 * it from the other: they derive from different anim node bases, and a USTRUCT has one base. Each
	 * declares the properties itself and hands them over through this view, so the node logic that reads
	 * them exists once.
	 *
	 * A view points into the descriptor that made it. The descriptor outlives every node built from it,
	 * but a refresh of the descriptor reallocates the arrays that the view points into. So make a new view
	 * for each call into FUAFControlRigNodeCore, and never keep one.
	 */
	struct FUAFControlRigDescView
	{
		TNonNullPtr<const FControlRigAssetStrongReference> ControlRigReference;
		TNonNullPtr<const FUAFControlRigSettings> Settings;
		TNonNullPtr<const FInstancedPropertyBag> InputBindings;
		TNonNullPtr<const FInstancedPropertyBag> InputDefaults;
		TConstArrayView<FName> ExposedPropertyVariableNames;
		TConstArrayView<FName> ExposedPropertyControlNames;
		TConstArrayView<ERigControlType> ExposedPropertyControlTypes;
	};

	/**
	 * FUAFControlRigNodeCore
	 *
	 * The UControlRig instance that a Control Rig anim node runs, and the state that keeps it in step
	 * with its descriptor. FUAFControlRig and FUAFControlRigModifier each hold one.
	 *
	 * Create and Update mirror the node's own construction and PreUpdate. Create returns the AnimOp to
	 * post, which the two nodes install differently: the modifier hands it to the overlay, which may
	 * wrap it in a pose blend.
	 */
	class FUAFControlRigNodeCore
	{
	public:
		UE_API FUAFControlRigNodeCore();
		UE_API ~FUAFControlRigNodeCore();

		FUAFControlRigNodeCore(const FUAFControlRigNodeCore&) = delete;
		FUAFControlRigNodeCore& operator=(const FUAFControlRigNodeCore&) = delete;

		/**
		 * Creates the rig and prepares the AnimOp that runs it.
		 *
		 * Returns the AnimOp for the caller to post, or null when no rig could be created. A null result
		 * is not an error: a descriptor with no rig assigned reports one.
		 */
		[[nodiscard]] UE_API FUAFAnimOp* Create(FUAFAnimGraphUpdateContext& Context, const FUAFControlRigDescView& Desc);

		// Advances the rig for this update. Call once per update, from the owning node's PreUpdate
		UE_API void Update(FUAFAnimGraphUpdateContext& Context, const FUAFControlRigDescView& Desc);

		// Collects the references the core owns. The owning node calls this from its own ARO
		UE_API void AddReferencedObjects(FReferenceCollector& Collector);

		// Returns the rig this core runs, or null when none was created
		[[nodiscard]] UControlRig* GetControlRig();

	private:
		UControlRig* CreateControlRig(UObject* AnimContext, USkeletalMeshComponent* BindableObject, const FControlRigAssetStrongReference& ControlRigAssetReference);
		void InitializeControlRig(UControlRig* ControlRig);
		void DestroyControlRig();

		static USkeletalMeshComponent* GetBindableObject(const FUAFAnimGraphUpdateContext& Context);
		static bool SetBindableObject(TNonNullPtr<UControlRig> ControlRig, UObject* AnimContext, USkeletalMeshComponent* BindableObject);

		void HandleOnInitialized_AnyThread(URigVMHost*, const FName&);

		void InitializeExposedVariables(const FUAFControlRigDescView& Desc);
		void InitializeExposedControls(const FUAFControlRigDescView& Desc);
		void MapUAFVariablesToControlRig(const FUAFAnimGraphUpdateContext& Context, const FUAFControlRigDescView& Desc);

		void EvaluateInputBindings(const FUAFAnimGraphUpdateContext& Context, const FUAFControlRigDescView& Desc);

		// Registers the scaled delta time data source with the rig when its VM calls the node that reads it, and drops it otherwise.
		// Call whenever the rig is created or initialized again, as a recompile can add or remove the node.
		void RefreshScaledDeltaTimeDataSource(TNonNullPtr<UControlRig> ControlRig);

		bool bIsFirstUpdate = true;

		// Only set for a rig whose VM reads the scaled delta time, so other rigs pay nothing for it
		// A TObjectPtr because FReferenceCollector needs one to report it while incremental GC runs.
		TObjectPtr<UUAFScaledDeltaTimeDataSource> ScaledDeltaTimeDataSource;

		FDelegateHandle OnInitializedHandle;

		FControlRigVariableMappings::FCustomPropertyMappings PropertyMappings;

		// Holds our cached state for our inputs (external variables/controls that are mapped)
		FInstancedPropertyBag CachedInputs;

		FUAFControlRigAnimOp AnimOp;

#if WITH_EDITOR
		void OnObjectsReinstanced(const TMap<UObject*, UObject*>& OldToNewInstanceMap);

		FDelegateHandle OnObjectsReinstancedHandle;
		bool bRefreshBindableObject = false;
		bool bReinitializeControlRig = false;
		bool bRegenerateVariableMappings = false;
#endif
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline UControlRig* FUAFControlRigNodeCore::GetControlRig()
	{
		return AnimOp.GetControlRig();
	}
}

#undef UE_API
