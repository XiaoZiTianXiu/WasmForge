// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodeCore/UAFAnimNodeDescContainer.h"

#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"

namespace UE::UAF
{
	FUAFAnimNodeDescContainer::FUAFAnimNodeDescContainer(FUAFAnimGraphUpdateContext& Context, FInstancedStruct&& InDesc)
		: FUAFAnimNodeDescContainer(Context, MoveTemp(InDesc), [](FUAFAnimGraphUpdateContext& UpdateContext, const FInstancedStruct& OwnedDesc)
		{
			const FUAFAnimNodeDesc* NodeDesc = OwnedDesc.GetPtr<FUAFAnimNodeDesc>();
			ensureMsgf(NodeDesc != nullptr, TEXT("A desc container received no anim node desc. It holds the null pose instead."));
			return NodeDesc != nullptr ? NodeDesc->CreateInstance(UpdateContext) : FUAFAnimNodePtr();
		})
	{
	}

	FUAFAnimNodeDescContainer::FUAFAnimNodeDescContainer(FUAFAnimGraphUpdateContext& Context, FInstancedStruct&& InDesc,
		TFunctionRef<FUAFAnimNodePtr(FUAFAnimGraphUpdateContext&, const FInstancedStruct&)> MakeNodeCallback)
		: FUAFModifierAnimNode(Context)
		, Desc(MoveTemp(InDesc))
	{
		InitializeAs<FUAFAnimNodeDescContainer>(Context);

		// The child is made from the desc that the container owns, which lives as long as the container.
		// A null node leaves the null pose node in the child slot.
		InitializeModifier(Context, MakeNodeCallback(Context, Desc));
	}

	void FUAFAnimNodeDescContainer::AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector)
	{
		static_cast<FUAFAnimNodeDescContainer*>(This)->Desc.AddStructReferencedObjects(Collector);
		FUAFModifierAnimNode::AddReferencedObjects(This, Collector);
	}

#if UAF_TRACE_ENABLED
	FString FUAFAnimNodeDescContainer::GetDebugName() const
	{
		return FString::Printf(TEXT("Desc Container (%ls)"), *GetNameSafe(Desc.GetScriptStruct()));
	}
#endif
}
