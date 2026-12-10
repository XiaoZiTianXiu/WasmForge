// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFBlendSpaceParameterOverrideNode.h"

#include "UAF/AnimNodeCore/UAFAnimNodeSerialization.h"
#include "UAF/AnimNodeCore/UAFAnimNodeTrace.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFNetArchive.h"
#include "UAFAssetInstance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFBlendSpaceParameterOverrideNode)

UAF_IMPLEMENT_ANIMNODE_CLONE(UE::UAF::FUAFBlendSpaceParameterOverrideNode);

namespace UE::UAF
{
	FUAFBlendSpaceParameterOverrideNode::FUAFBlendSpaceParameterOverrideNode(FUAFAnimGraphUpdateContext& Context, const FUAFBlendSpaceParameterOverrideNodeDesc& InData, const FUAFAnimNodePtr& Child)
		: FUAFModifierAnimNode(Context)
		, Data(&InData)
	{
		InitializeAs<FUAFBlendSpaceParameterOverrideNode>(Context);

		// A player the Input desc makes starts at the override rather than at its own inputs
		ReadInputs(Context);
		TUAFScopedTypeGuard<FUAFBlendSpaceParametersScope> ScopeGuard(Context, &Scope);
		InitializeModifier(Context, InData, Child);
	}

	void FUAFBlendSpaceParameterOverrideNode::NetSerialize(FUAFNetArchive& NetAr)
	{
		FUAFModifierAnimNode::NetSerialize(NetAr);

		// The scope is rebuilt from the desc on the next update, so the desc is all a clone needs
		NetAr.SerializeDescriptor(Data);
	}

	void FUAFBlendSpaceParameterOverrideNode::NetCollectDescriptors(FUAFNetArchive& NetAr) const
	{
		FUAFModifierAnimNode::NetCollectDescriptors(NetAr);

		if (Data.IsInitialized())
		{
			NetAr.CollectDescriptor(*Data);
		}
	}

	void FUAFBlendSpaceParameterOverrideNode::PostNetSerialize(FUAFAnimGraphUpdateContext& Context)
	{
		FUAFModifierAnimNode::PostNetSerialize(Context);

		// The EForceInit constructor skips this, and clusters only run a node's PostUpdate, where the pushed
		// scope is popped, when InitializeAs has recorded that it has one
		InitializeAs<FUAFBlendSpaceParameterOverrideNode>(Context);
	}

	void FUAFBlendSpaceParameterOverrideNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		ReadInputs(Context);

		UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "X", static_cast<float>(Scope.BlendParameters.X));
		UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "Y", static_cast<float>(Scope.BlendParameters.Y));

		Context.PushScoped(&Scope);
	}

	void FUAFBlendSpaceParameterOverrideNode::PostUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		Context.PopScoped(&Scope);
	}

	void FUAFBlendSpaceParameterOverrideNode::ReadInputs(FUAFAnimGraphUpdateContext& Context)
	{
		FUAFAssetInstance* VariablesOwner = Context.GetVariablesOwner();
		Scope.BlendParameters = FVector(Data->XAxisSamplePoint.GetValue(VariablesOwner), Data->YAxisSamplePoint.GetValue(VariablesOwner), 0.0);
	}

#if UAF_TRACE_ENABLED
	FString FUAFBlendSpaceParameterOverrideNode::GetDebugName() const
	{
		static FString Name(TEXT("Blend Space Parameter Override"));
		return Name;
	}

	UStruct* FUAFBlendSpaceParameterOverrideNode::GetDebugStruct() const
	{
		return FUAFBlendSpaceParameterOverrideNodeDesc::StaticStruct();
	}
#endif

	FUAFAnimNodePtr FUAFBlendSpaceParameterOverrideNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		return MakeAnimNode<FUAFBlendSpaceParameterOverrideNode>(Context, *this);
	}
}
