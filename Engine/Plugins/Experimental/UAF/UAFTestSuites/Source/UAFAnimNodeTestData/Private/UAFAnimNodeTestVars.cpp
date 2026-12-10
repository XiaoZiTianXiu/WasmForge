// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFAnimNodeTestVars.h"

#include "UAF/AnimNodes/UAFNullPoseNode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFAnimNodeTestVars)

namespace UE::UAF
{
	FUAFAnimNodePtr FUAFTestAnimNodeData::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		// This description carries test variables and plays nothing. CreateInstance must always give a
		// valid node, and therefore it gives a node that makes an empty pose.
		return MakeAnimNode<FUAFNullPoseNode>(Context);
	}
}
