// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNode/UAFRunAnimNodeComponent.h"
#include "ControlRigAssetReference.h"
#include "CoreTypes.h"
#include "Templates/SubclassOf.h"
#include "UAF/UAFAssetData.h"

#include "UAFControlRigAssetData.generated.h"

class UControlRig;

USTRUCT(DisplayName="Control Rig Asset")
struct FUAFGraphFactoryAsset_ControlRig : public FUAFGraphFactoryAsset
{
	GENERATED_BODY()
	FUAFGraphFactoryAsset_ControlRig(const FControlRigAssetStrongReference& InControlRigReference) : ControlRigAssetReference(InControlRigReference) {}
	FUAFGraphFactoryAsset_ControlRig() = default;

	virtual bool Validate() const override;
	
	virtual void GetObjectReferences(TArray<const UObject*>& OutReferencedObjects) const override;

#if WITH_EDITORONLY_DATA
	/** The type of this animation ControlRig */
	UPROPERTY(meta=(DeprecatedProperty))
	TSubclassOf<UControlRig> ControlRigClass_DEPRECATED;
#endif
	
	/** The type of this animation ControlRig */
	UPROPERTY(EditAnywhere, Category = ControlRig)
	FControlRigAssetStrongReference ControlRigAssetReference;
	
#if WITH_EDITORONLY_DATA
	void PostSerialize(const FArchive& Ar);
#endif
};


#if WITH_EDITORONLY_DATA
template<>
struct TStructOpsTypeTraits<FUAFGraphFactoryAsset_ControlRig> : public TStructOpsTypeTraitsBase2<FUAFGraphFactoryAsset_ControlRig>
{
	enum
	{
		WithPostSerialize = true,
	};
};
#endif

// Like FUAFSystemFactoryAsset_AnimNode (it is one), but also exposes the referenced control rig's RigVM variables as
// public system variables so they can be set at runtime (e.g. from Verse).
USTRUCT()
struct FUAFSystemFactoryAsset_ControlRig : public FUAFSystemFactoryAsset_AnimNode
{
	GENERATED_BODY()

	FUAFSystemFactoryAsset_ControlRig() = default;
	FUAFSystemFactoryAsset_ControlRig(const UE::UAF::FUAFAnimNodeDescEx& InNode, const FControlRigAssetStrongReference& InControlRigReference)
		: FUAFSystemFactoryAsset_AnimNode(InNode)
		, ControlRigReference(InControlRigReference)
	{}

	// The control rig whose public RigVM variables this system exposes.
	UPROPERTY()
	FControlRigAssetStrongReference ControlRigReference;
};