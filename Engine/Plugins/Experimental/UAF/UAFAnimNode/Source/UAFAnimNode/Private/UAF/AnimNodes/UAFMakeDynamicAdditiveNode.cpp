// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFMakeDynamicAdditiveNode.h"

#include "Logging/StructuredLog.h"
#include "UAF/AnimOps/UAFNullAnimOp.h"


namespace UE::UAF
{

	FUAFAnimNodePtr FUAFMakeDynamicAdditiveNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		return MakeAnimNode<FUAFMakeDynamicAdditiveNode>(Context, *this);
	}

#if WITH_EDITORONLY_DATA
	TInstancedStruct<FUAFAnimNodeDesc> FUAFMakeDynamicAdditiveNodeDesc::Upgrade(TConstArrayView<FName> ConnectedInputNames) const
	{
		// Unset means local space, which is what AdditiveSpace already defaults to.
		if (!bMeshSpaceAdditive_DEPRECATED)
		{
			return TInstancedStruct<FUAFAnimNodeDesc>();
		}

		FUAFMakeDynamicAdditiveNodeDesc Upgraded = *this;
		Upgraded.AdditiveSpace = EUAFAdditiveSpace::Mesh;
		Upgraded.bMeshSpaceAdditive_DEPRECATED = false;
		return TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFMakeDynamicAdditiveNodeDesc>(MoveTemp(Upgraded));
	}
#endif

	FUAFMakeDynamicAdditiveNode::FUAFMakeDynamicAdditiveNode(FUAFAnimGraphUpdateContext& Context, const FUAFMakeDynamicAdditiveNodeDesc& InData)
		: FUAFAnimNode(Context)
		, Data(InData)
	{
		InitializeAs<FUAFMakeDynamicAdditiveNode>(Context);

		// Create both child nodes up front,
		// Base and Source are both required.
		FUAFAnimNodePtr BaseChild;
		FUAFAnimNodePtr SourceChild;

		if (Data.BaseNode.IsValid())
		{
			BaseChild = Data.BaseNode.Get()->CreateInstance(Context);
		}

		if (Data.SourceNode.IsValid())
		{
			SourceChild = Data.SourceNode.Get()->CreateInstance(Context);
		}

		if (BaseChild && SourceChild)
		{
			AddChild(BaseChild);
			AddChild(SourceChild);

			MakeDynamicAdditiveAnimOp.SetAdditiveSpace(Data.AdditiveSpace);
			SetPostAnimOp(&MakeDynamicAdditiveAnimOp);
		}
		else
		{
			SetPostAnimOp(FUAFNullAnimOp::Get());
			UE_LOGFMT(LogAnimation, Error, "FUAFMakeDynamicAdditiveNode - Both Base and Source inputs are required. Host Object: [{0}]", GetNameSafe(Context.GetHostObject()));
		}
	}

	void* FUAFMakeDynamicAdditiveNode::GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack)
	{
		if (HasChildren())
		{
			VisitorStack.Add(GetChildAt(SourceChildIndex));
		}

		return nullptr;
	}

	void FUAFMakeDynamicAdditiveNode::AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector)
	{
		FUAFMakeDynamicAdditiveNode* ThisNode = static_cast<FUAFMakeDynamicAdditiveNode*>(This);
		Collector.AddPropertyReferencesWithStructARO(FUAFMakeDynamicAdditiveAnimOp::StaticStruct(), &ThisNode->MakeDynamicAdditiveAnimOp);
	}

#if UAF_TRACE_ENABLED
	FString FUAFMakeDynamicAdditiveNode::GetDebugName() const
	{
		static FString MakeDynamicAdditiveNodeName("Make Dynamic Additive");
		return MakeDynamicAdditiveNodeName;
	}

	UStruct* FUAFMakeDynamicAdditiveNode::GetDebugStruct() const
	{
		return FUAFMakeDynamicAdditiveNodeDesc::StaticStruct();
	}
#endif
}
