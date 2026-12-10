// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFWritePoseToVariableNode.h"

#include "Logging/StructuredLog.h"
#include "UAF/ValueRuntime/ValueBundle.h"
#include "UAFAssetInstance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFWritePoseToVariableNode)

namespace UE::UAF
{
	FUAFAnimNodePtr FUAFWritePoseToVariableNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		return MakeAnimNode<FUAFWritePoseToVariableNode>(Context, *this);
	}

	FUAFWritePoseToVariableNode::FUAFWritePoseToVariableNode(FUAFAnimGraphUpdateContext& Context, const FUAFWritePoseToVariableNodeDesc& InDesc)
	: FUAFModifierAnimNode(Context)
	, NodeDesc(InDesc)
	{
		InitializeAs<FUAFWritePoseToVariableNode>(Context);
		InitializeModifier(Context, InDesc);

		SetPostAnimOp(&WritePoseToVariableOp);
	}

	void FUAFWritePoseToVariableNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		// Cleared every update - a target that fails to resolve must not leave the op writing through a stale pointer.
		WritePoseToVariableOp.SetOutputPose(nullptr);

		const FUAFAssetInstance* VariablesOwner = Context.GetVariablesOwner();
		if (VariablesOwner == nullptr || NodeDesc.OutputPose.IsNone())
		{
			return;
		}

		// Variable access is update-phase only, so the destination is resolved here and written to during evaluation.
		const EPropertyBagResult Result = VariablesOwner->AccessVariable<FUAFValueBundle>(NodeDesc.OutputPose, [this](FUAFValueBundle& OutputBundle)
			{
				WritePoseToVariableOp.SetOutputPose(&OutputBundle);
			});

		if (Result != EPropertyBagResult::Success)
		{
			UE_LOGFMT(LogAnimation, Error, "FUAFWritePoseToVariableNode - Could not resolve output pose variable [{Variable}], the pose will not be written. Host Object: [{HostObject}]",
				NodeDesc.OutputPose.GetName(), GetNameSafe(Context.GetHostObject()));
		}
	}

#if UAF_TRACE_ENABLED
	FString FUAFWritePoseToVariableNode::GetDebugName() const
	{
		static const FString Name("Write Pose To Variable");
		return Name;
	}

	UStruct* FUAFWritePoseToVariableNode::GetDebugStruct() const
	{
		return FUAFWritePoseToVariableNodeDesc::StaticStruct();
	}
#endif
}
