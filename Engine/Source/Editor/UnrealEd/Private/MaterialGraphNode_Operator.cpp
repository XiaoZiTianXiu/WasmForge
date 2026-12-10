// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MaterialGraph/MaterialGraphNode_Operator.h"
#include "MaterialEditor/MaterialNodes/SGraphNodeMaterialOperator.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MaterialGraphNode_Operator)

UMaterialGraphNode_Operator::UMaterialGraphNode_Operator(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

TSharedPtr<SGraphNode> UMaterialGraphNode_Operator::CreateVisualWidget()
{
	return SNew(SGraphNodeMaterialOperator, this);
}
