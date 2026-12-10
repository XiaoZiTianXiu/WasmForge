// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFRunAnimNodeComponent.h"

#include "Graph/RigUnit_UAFWriteSystemOutput.h"
#include "Module/AnimNextModuleInstance.h"
#include "Module/RigUnit_AnimNextModuleEvents.h"
#include "Module/UAFMeshTransformComponent.h"
#include "Script/UAFScriptContextData.h"
#include "Variables/RigUnit_CopyModuleProxyVariables.h"

FUAFInputVariableReference FUAFRunAnimNodeData::GetInputPoseVariableReference()
{
	static const FUAFInputVariableReference InputPoseReference(FAnimNextVariableReference::FromProperty(
		FUAFRunAnimNodeData::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FUAFRunAnimNodeData, InputPose)),
		FUAFRunAnimNodeData::StaticStruct()));
	return InputPoseReference;
}

FAnimNextVariableReference FUAFRunAnimNodeData::GetWeightVariableReference()
{
	static const FAnimNextVariableReference WeightReference = FAnimNextVariableReference::FromProperty(
		FUAFRunAnimNodeData::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FUAFRunAnimNodeData, Weight)),
		FUAFRunAnimNodeData::StaticStruct());
	return WeightReference;
}

FUAFInputVariableReference FUAFRunAnimNodeData::GetBlendTargetPoseVariableReference()
{
	static const FUAFInputVariableReference BlendTargetPoseReference(FAnimNextVariableReference::FromProperty(
		FUAFRunAnimNodeData::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FUAFRunAnimNodeData, BlendTargetPose)),
		FUAFRunAnimNodeData::StaticStruct()));
	return BlendTargetPoseReference;
}

TConstArrayView<UE::UAF::FScriptEventInfo> FUAFRunAnimNodeComponent::GetScriptEvents()
{
	static const UE::UAF::FScriptEventInfo Events[] =
	{
		{ .Event = UE::UAF::FScriptEvent(&FUAFRunAnimNodeComponent::PrePhysics, FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName) }
	};

	return Events;
}

void FUAFRunAnimNodeComponent::PrePhysics(TStructView<FUAFScriptComponent> InScriptComponent, TConstStructView<FUAFScriptContextData> InContextData)
{
	using namespace UE::UAF;

	FUAFRunAnimNodeComponent& This = InScriptComponent.Get<FUAFRunAnimNodeComponent>();
	if (This.Node == nullptr)
	{
		return;
	}

	const FAnimNextModuleContextData& ModuleContextData = InContextData.Get<FAnimNextModuleContextData>();
	FAnimNextModuleInstance& ModuleInstance = ModuleContextData.GetModuleInstance();

	FAnimNextExecuteContext Context;
	Context.SetDeltaTime(ModuleContextData.GetDeltaTime());
	Context.SetOwningObject(ModuleInstance.GetObject());
	if (const FUAFMeshTransformComponent* MeshTransformComponent = ModuleInstance.TryGetComponent<FUAFMeshTransformComponent>())
	{
		Context.SetToWorldSpaceTransform(MeshTransformComponent->GetMeshTransform());
	}

	FScopedExecuteContextData ScopedExecuteContextData(Context, InContextData);

	// Refresh module proxy variables so the anim node (e.g. an input-pose value) reads fresh data on the worker thread.
	FRigUnit_CopyModuleProxyVariables::StaticExecute(Context);

	FRigUnit_RunAnimNode_v2::StaticExecute(
		Context,
		*This.Node,
		This.AttributeSet,
		This.Output,
		This.WorkData);

	FRigUnit_UAFWriteSystemOutput::StaticExecute(
		Context,
		This.Output);
}

void FUAFRunAnimNodeComponent::CallEventByName(TConstStructView<FUAFScriptContextData> InContextData)
{
	if (InContextData.Get<FUAFScriptContextData>().GetEventName() == FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName)
	{
		PrePhysics(*this, InContextData);
	}
}

void FUAFRunAnimNodeComponent::OnBindToInstance()
{
	using namespace UE::UAF;

	// Variable access touches the instance's storage, so bind on the game thread.
	check(IsInGameThread());

	FAnimNextModuleInstance& SystemInstance = GetAssetInstance().As<FAnimNextModuleInstance>();
	SystemInstance.AccessVariablesStruct<FUAFRunAnimNodeData>([this](FUAFRunAnimNodeData& InData)
	{
		Node = &InData.Node;
		AttributeSet = InData.AttributeSet;
	});

	check(Node);
}
