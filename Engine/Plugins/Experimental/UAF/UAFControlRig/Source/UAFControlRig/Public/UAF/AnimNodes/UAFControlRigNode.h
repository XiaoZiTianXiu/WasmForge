// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ControlRigAssetReference.h"
#include "ControlRigTask.h"
#include "StructUtils/PropertyBag.h"
#include "Templates/NonNullPointer.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasAsset.h"
#include "UAF/AnimNodes/UAFControlRigDeferredRefresh.h"
#include "UAF/AnimNodes/UAFControlRigNodeCore.h"
#include "UAF/AnimOps/UAFControlRigAnimOp.h"

#include "UAFControlRigNode.generated.h"

#define UE_API UAFCONTROLRIG_API

namespace UE::UAF::Editor
{
	class FControlRigDescCustomization;
}

namespace UE::UAF
{
	/**
	 * FUAFControlRigDesc
	 *
	 * Anim node to run a Control Rig asset that produces a full pose.
	 *
	 * This node has no input pin. A rig that modifies an incoming pose belongs in
	 * FUAFControlRigModifierDesc instead. UE::UAF::ControlRig::GetControlRigKind guesses which kind a rig is,
	 * and UAF.ControlRig.EnforceRigKind enforces it.
	 *
	 * CRITICAL NOTE: To handle a ControlRig asset that isn't yet loaded in the editor, we defer the refresh (see below).
	 *                It means that while this type can be safely copied and moved, it cannot be trivially relocated via
	 *                memcpy. DO NOT USE THIS TYPE INSIDE A TArray OR TMap OR A SIMILAR UE CONTAINER!
	 *                Instead, wrap the type with TInstancedStruct<FUAFControlRigDesc>.
	 */
	USTRUCT(DisplayName = "Control Rig")
	struct FUAFControlRigDesc : public FUAFAnimNodeDesc
#if CPP
		, public IUAFAnimNodeDescHasAsset
#endif
	{
		GENERATED_BODY()

	private:
#if WITH_EDITORONLY_DATA
		/**
		 * The input pose this node used to wrap, kept only so old content can be converted.
		 *
		 * A stored tree keeps its children on the descriptor, so this is where the old subtree lands when
		 * such a tree loads. An authored graph node keeps its children as pin links instead, so this stays
		 * empty there and Upgrade reads the link. Deprecated, so the child entry scan does not give it a pin.
		 *
		 * Delete this and Upgrade together once every asset has been resaved.
		 */
		UPROPERTY()
		FUAFAnimNodeDescEx Input_DEPRECATED;
#endif

		UPROPERTY(EditAnywhere, Category = Properties, DisplayName = "Control Rig", meta = (DisallowCreateNew))
		FControlRigAssetStrongReference ControlRigReference;

#if WITH_EDITORONLY_DATA
		// Skeleton to use as source to extract the Rig Controls. If null, the system will use the preview skeleton that was used to create the rig.
		UPROPERTY(EditAnywhere, Category = Properties)
		TObjectPtr<USkeleton> Skeleton;
#endif

	public:
		UPROPERTY(EditAnywhere, Category = Properties)
		FUAFControlRigSettings Settings;

		// Returns the ControlRig reference
		const FControlRigAssetStrongReference& GetControlRigReference() const;

		// Sets the ControlRig reference
		void SetControlRigReference(const FControlRigAssetStrongReference& Reference);

		// Returns the state FUAFControlRigNodeCore reads. Make a new view for each call into the core and do
		// not keep it: a refresh reallocates the arrays that the view points into
		FUAFControlRigDescView GetDescView() const;

#if WITH_EDITORONLY_DATA
		// Returns the skeleton used to source Rig Controls
		USkeleton* GetSkeleton() const;

		// Sets the skeleton used to source Rig Controls
		void SetSkeleton(USkeleton* InSkeleton);
#endif

#if WITH_EDITORONLY_DATA
		// Returns the preview skeleton. Without the editor, only an explicit Skeleton can provide one
		UE_API USkeleton* GetPreviewSkeleton() const;
#endif

		// FUAFAnimNodeData impl
		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
		UE_API virtual void* GetInterface(FUAFAnimNodeDescInterfaceId Id, FUAFAnimNodeDescVisitorStack& VisitorStack) override;

		// IAnimNodeDataHasAsset impl
		UE_API virtual UObject* GetAsset() const override;
		UE_API virtual FName GetAssetPropertyName() const override;

#if WITH_EDITORONLY_DATA
		// FUAFAnimNodeDesc impl
		UE_API virtual TInstancedStruct<FUAFAnimNodeDesc> Upgrade(TConstArrayView<FName> ConnectedInputNames) const override;
		UE_API virtual void Validate(IUAFAnimNodeDescValidationSink& Sink) const override;
		UE_API virtual void PostAssetReplaced() override;

		// The pin this node declared before it lost its input, which an authored graph node still holds a
		// link on. Upgrade reads it by name, because the pin outlives the entry that created it
		static UE_API const FName OldInputPinName;

		// Rebuilds our cached data if an earlier refresh had to be deferred because the ControlRig asset
		// wasn't loaded yet. Game thread only, and safe to call when nothing is pending.
		UE_API void ConditionalRefresh();

		// Rebuilds the property bindings for external variables and exposed controls, arming a deferred
		// retry if the rebuild cannot run yet.
		// The setters above call this, so only a caller that writes a property directly needs it. The
		// details panel is the one that does, because an edit there reaches the property rather than the setter
		UE_API void Refresh();

		// StructOps API
		UE_API void PostSerialize(const FArchive& Ar);
		UE_API bool ImportTextItem(const TCHAR*& Buffer, int32 PortFlags, UObject* Parent, FOutputDevice* ErrorText);
#endif

	private:
#if WITH_EDITORONLY_DATA
		// Rebuilds now if the ControlRig asset is loaded, and reports whether it did. The deferred
		// refresh calls this every game thread tick until it succeeds
		UE_API bool TryRefreshNow();
#endif

		//////////////////////////////////////////////////////////////////////////
		// Properties below are generated from the selected ControlRigReference

		UPROPERTY()
		TArray<FName> ExposedPropertyVariableNames;

		UPROPERTY()
		TArray<FName> ExposedPropertyControlNames;

		UPROPERTY()
		TArray<ERigControlType> ExposedPropertyControlTypes;

		// Holds our exposed bindings and their default values (e.g. FBindableBool)
		UPROPERTY(EditAnywhere, Category = Properties, meta = (FixedLayout, ShowOnNode))
		FInstancedPropertyBag InputBindings;

		// Holds our default binding values
		UPROPERTY()
		FInstancedPropertyBag InputDefaults;

#if WITH_EDITORONLY_DATA
		// If we load this struct before the ControlRig asset, we cannot refresh our properties. When that
		// happens, this retries on the game thread until it can, and having a refresh pending is our single
		// source of truth for "our cached data is stale".
		ControlRig::TDeferredRefresh<FUAFControlRigDesc> DeferredRefresh;

		friend ControlRig::TDeferredRefresh<FUAFControlRigDesc>;
#endif

		friend class FUAFControlRig;
		friend Editor::FControlRigDescCustomization;
	};

	// Runs a Control Rig that produces a full pose. It has no input pin, but it is not a leaf: its AnimOp consumes one
	// pose, so it keeps a null pose child to put one on the evaluation stack
	class FUAFControlRig : public FUAFAnimNode
	{
	public:
		UE_API explicit FUAFControlRig(FUAFAnimGraphUpdateContext& Context, const FUAFControlRigDesc& NodeDesc);

		// FUAFAnimNode impl
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		UE_API static void AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector);

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif

	private:
		const FUAFControlRigDesc& NodeDesc;

		FUAFControlRigNodeCore Core;
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline const FControlRigAssetStrongReference& FUAFControlRigDesc::GetControlRigReference() const
	{
		return ControlRigReference;
	}

	inline void FUAFControlRigDesc::SetControlRigReference(const FControlRigAssetStrongReference& Reference)
	{
		ControlRigReference = Reference;

#if WITH_EDITORONLY_DATA
		Refresh();
#endif
	}

	inline FUAFControlRigDescView FUAFControlRigDesc::GetDescView() const
	{
		return FUAFControlRigDescView
		{
			&ControlRigReference,
			&Settings,
			&InputBindings,
			&InputDefaults,
			ExposedPropertyVariableNames,
			ExposedPropertyControlNames,
			ExposedPropertyControlTypes,
		};
	}

#if WITH_EDITORONLY_DATA
	inline USkeleton* FUAFControlRigDesc::GetSkeleton() const
	{
		return Skeleton;
	}

	inline void FUAFControlRigDesc::SetSkeleton(USkeleton* InSkeleton)
	{
		Skeleton = InSkeleton;

		Refresh();
	}
#endif
}

#if WITH_EDITORONLY_DATA
template<>
struct TStructOpsTypeTraits<UE::UAF::FUAFControlRigDesc> : TStructOpsTypeTraitsBase2<UE::UAF::FUAFControlRigDesc>
{
	enum
	{
		WithPostSerialize = true,
		WithImportTextItem = true,
	};
};
#endif

#undef UE_API
