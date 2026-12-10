// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMModel/Nodes/RigVMFunctionEntryNode.h"
#include "RigVMModel/RigVMFunctionLibrary.h"
#include "RigVMModel/Nodes/RigVMCollapseNode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigVMFunctionEntryNode)

bool URigVMFunctionEntryNode::IsWithinLoop() const
{
	if(const URigVMCollapseNode* CollapseNode = Cast<URigVMCollapseNode>(GetGraph()->GetOuter()))
	{
		return CollapseNode->IsWithinLoop();
	}
	return Super::IsWithinLoop();
}

FString URigVMFunctionEntryNode::GetNodeTitle() const
{
	return TEXT("Entry");
}
