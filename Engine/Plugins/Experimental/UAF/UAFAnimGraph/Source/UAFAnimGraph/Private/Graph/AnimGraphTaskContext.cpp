// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/AnimGraphTaskContext.h"
#include "Graph/AnimNextGraphInstance.h"

namespace UE::UAF
{

FAnimNextGraphInstance& FAnimGraphTaskContext::GetAnimGraphInstance() const
{
	return static_cast<FAnimNextGraphInstance&>(Instance);
}

FAnimGraphTaskContext::FAnimGraphTaskContext(FAnimNextGraphInstance& InGraphInstance)
	: FInstanceTaskContext(InGraphInstance)
{
}

}