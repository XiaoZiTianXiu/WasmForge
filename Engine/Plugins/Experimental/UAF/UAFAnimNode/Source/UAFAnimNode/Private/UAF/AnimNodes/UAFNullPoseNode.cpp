// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFNullPoseNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"

namespace UE::UAF
{
	FUAFNullPoseNode::FUAFNullPoseNode(FUAFAnimGraphUpdateContext& Context)
		: FUAFAnimNode(Context)
	{
		InitializeAs<FUAFNullPoseNode>(Context);
		SetPostAnimOp(FUAFNullAnimOp::Get());
	}

#if UAF_TRACE_ENABLED
	FString FUAFNullPoseNode::GetDebugName() const
	{
		return "Null AnimNode";
	}

	UStruct* FUAFNullPoseNode::GetDebugStruct() const
	{
		return FUAFAnimNodeDesc::StaticStruct();
	}
#endif
}
