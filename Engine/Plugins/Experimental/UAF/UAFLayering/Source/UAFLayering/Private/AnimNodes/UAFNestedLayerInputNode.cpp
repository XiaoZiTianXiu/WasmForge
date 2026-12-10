// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNodes/UAFNestedLayerInputNode.h"

#include "AnimNodes/IUAFLayerNode.h"
#include "AnimNodes/UAFLayerStackAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"

namespace UE::UAF::Layering
{
	FUAFAnimNodePtr FUAFNestedLayerInputNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		return MakeAnimNode<FUAFNestedLayerInputNode>(Context);
	}

	FUAFNestedLayerInputNode::FUAFNestedLayerInputNode(FUAFAnimGraphUpdateContext& Context)
		: FUAFAnimNode(Context)
	{
		InitializeAs<FUAFNestedLayerInputNode>(Context);

		DuplicateOp.SetDebugOwner(this);
		SetPostAnimOp(&DuplicateOp);
	}

#if UAF_TRACE_ENABLED
	FString FUAFNestedLayerInputNode::GetDebugName() const
	{
		return TEXT("Nested Layer Input");
	}

	UStruct* FUAFNestedLayerInputNode::GetDebugStruct() const
	{
		return FUAFNestedLayerInputNodeDesc::StaticStruct();
	}
#endif
}
