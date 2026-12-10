// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMModel/Nodes/RigVMArrayNode.h"
#include "RigVMModel/RigVMGraph.h"
#include "RigVMCore/RigVMStruct.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigVMArrayNode)

UDEPRECATED_RigVMArrayNode::UDEPRECATED_RigVMArrayNode()
: OpCode(ERigVMOpCode::Invalid)
{
}

ERigVMOpCode UDEPRECATED_RigVMArrayNode::GetOpCode() const
{
	return OpCode;
}

FString UDEPRECATED_RigVMArrayNode::GetCPPType() const
{
	const URigVMPin* ArrayPin = FindPin(TEXT("Array"));
	if (ArrayPin == nullptr)
	{
		return FString();
	}
	return RigVMTypeUtils::BaseTypeFromArrayType(ArrayPin->GetCPPType());
}

UObject* UDEPRECATED_RigVMArrayNode::GetCPPTypeObject() const
{
	const URigVMPin* ArrayPin = FindPin(TEXT("Array"));
	if (ArrayPin == nullptr)
	{
		return nullptr;
	}
	return ArrayPin->GetCPPTypeObject();
}
