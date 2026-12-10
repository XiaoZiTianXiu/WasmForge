// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMModel/Nodes/RigVMInvokeEntryNode.h"

#include "RigVMModel/RigVMGraph.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigVMInvokeEntryNode)

URigVMInvokeEntryNode::URigVMInvokeEntryNode()
{
}

FString URigVMInvokeEntryNode::GetNodeTitle() const
{
	return FString::Printf(TEXT("Run %s"), *GetEntryName().ToString());
}

FName URigVMInvokeEntryNode::GetEntryName() const
{
	URigVMPin* EntryPin = GetEntryNamePin();
	if (EntryPin == nullptr)
	{
		return NAME_None;
	}
	return *EntryPin->GetDefaultValue();
}

URigVMPin* URigVMInvokeEntryNode::GetEntryNamePin() const
{
	return FindPin(EntryName);
}

