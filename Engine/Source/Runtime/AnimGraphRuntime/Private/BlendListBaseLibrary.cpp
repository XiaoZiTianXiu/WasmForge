// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlendListBaseLibrary.h"
#include "AnimNodes/AnimNode_BlendListBase.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(BlendListBaseLibrary)


FBlendListBaseReference UBlendListBaseLibrary::ConvertToBlendListBase(const FAnimNodeReference& Node,
	EAnimNodeReferenceConversionResult& Result)
{
	return FAnimNodeReference::ConvertToType<FBlendListBaseReference>(Node, Result);
}

void UBlendListBaseLibrary::ResetNode(const FBlendListBaseReference& BlendListBase)
{
	bool bResult = false;

	BlendListBase.CallAnimNodeFunction<FAnimNode_BlendListBase>(
		TEXT("ResetNode"),
		[](FAnimNode_BlendListBase& InBlendListBase)
	{
		InBlendListBase.Initialize();
	});
}
