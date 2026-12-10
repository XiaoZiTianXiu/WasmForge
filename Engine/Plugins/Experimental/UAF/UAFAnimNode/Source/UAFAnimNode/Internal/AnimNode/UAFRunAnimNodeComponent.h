// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNode/RigUnit_RunAnimNode_v2.h"
#include "Script/UAFScriptComponent.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/UAFAssetData.h"
#include "UAF/ValueRuntime/ValueBundle.h"
#include "Variables/UAFInputVariableReference.h"
#include "Misc/Guid.h"
#include "UAFRunAnimNodeComponent.generated.h"

#define UE_API UAFANIMNODE_API

// Public-variable struct holding the anim node a system runs; read (cached) by FUAFRunAnimNodeComponent on bind.
USTRUCT()
struct FUAFRunAnimNodeData
{
	GENERATED_BODY()

	// The anim node to run.
	UPROPERTY()
	UE::UAF::FUAFAnimNodeDescEx Node;

	// The attribute set to evaluate with. 'None' includes everything.
	UPROPERTY()
	FName AttributeSet;

	// Input pose, bound by the modifier stack to the previous entry's output (or the ref pose for the base entry)
	// and read by an FUAFUseExternalPoseNodeDesc inside Node.
	UPROPERTY()
	FUAFValueBundle InputPose;

	// Canonical reference to InputPose; the binder and the reader must use the same reference.
	static UE_API FUAFInputVariableReference GetInputPoseVariableReference();

	// The pose InputPose is blended toward as Weight goes 0->1 (InputB of the host's two-way blend). The stack binds it
	// by reference to another system's output -- e.g. an eased-in uaf_system, sequence, or control rig.
	UPROPERTY()
	FUAFValueBundle BlendTargetPose;

	// Canonical reference to BlendTargetPose.
	static UE_API FUAFInputVariableReference GetBlendTargetPoseVariableReference();

	// Blend weight (0 = pose beneath shows through, 1 = this anim node), driven by the easing modifier. Defaults to 0
	// so an entry eases in rather than popping to full weight before the weight is first written.
	UPROPERTY()
	float Weight = 0.0f;

	// Canonical reference to Weight.
	static UE_API FAnimNextVariableReference GetWeightVariableReference();
};

// Script component that runs an anim node on PrePhysics and writes the result to the system output, letting a system
// be built on the fly (no authored asset). Modeled on FUAFSimplePrePhysicsGraphComponent.
USTRUCT()
struct FUAFRunAnimNodeComponent : public FUAFScriptComponent
{
	GENERATED_BODY()
	DECLARE_UAF_ASSET_INSTANCE_COMPONENT()

private:
	static void PrePhysics(TStructView<FUAFScriptComponent> InScriptComponent, TConstStructView<FUAFScriptContextData> InContextData);

	// FUAFScriptComponent interface
	UE_API virtual void CallEventByName(TConstStructView<FUAFScriptContextData> InContextData) override;
	UE_API virtual TConstArrayView<UE::UAF::FScriptEventInfo> GetScriptEvents() override;

	// FUAFAssetInstanceComponent interface
	UE_API virtual void OnBindToInstance() override;

	UPROPERTY(Transient)
	FUAFValueBundle Output;

	UPROPERTY(Transient)
	FRunAnimNodeWorkData_v2 WorkData;

	// Cached run-anim-node data held in variables (stable for the instance lifetime).
	UE::UAF::FUAFAnimNodeDescEx* Node = nullptr;
	FName AttributeSet;
};

// UAF system factory asset for a system that runs a single anim node.
USTRUCT()
struct FUAFSystemFactoryAsset_AnimNode : public FUAFSystemFactoryAsset
{
	GENERATED_BODY()

	FUAFSystemFactoryAsset_AnimNode() = default;
	explicit FUAFSystemFactoryAsset_AnimNode(const UE::UAF::FUAFAnimNodeDescEx& InNode, FName InAttributeSet = NAME_None)
		: Node(InNode)
		, AttributeSet(InAttributeSet)
	{}

	virtual bool Validate() const override { return Node.IsValid(); }

	// The anim node to run.
	UPROPERTY()
	UE::UAF::FUAFAnimNodeDescEx Node;

	// The attribute set to evaluate with.
	UPROPERTY()
	FName AttributeSet;
};

#undef UE_API
