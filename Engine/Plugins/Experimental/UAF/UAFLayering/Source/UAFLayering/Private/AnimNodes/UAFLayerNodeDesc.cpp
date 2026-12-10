// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNodes/UAFLayerNodeDesc.h"
#include "UAF/AnimNodes/UAFNullPoseNode.h"

namespace UE::UAF::Layering
{
	FUAFAnimNodePtr FUAFLayerNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		ensureMsgf(false, TEXT("Layer Node CreateInstance Unimplemented!!"));
		return MakeAnimNode<FUAFNullPoseNode>(Context);
	}
}
