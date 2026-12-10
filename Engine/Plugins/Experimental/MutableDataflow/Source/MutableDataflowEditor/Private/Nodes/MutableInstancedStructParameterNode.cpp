// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Nodes/MutableInstancedStructParameterNode.h"

#include "Dataflow/DataflowEngineUtil.h"
#include "Dataflow/DataflowObject.h"
#include "Dataflow/DataflowAnyType.h"


FMutableInstancedStructParameterNode::FMutableInstancedStructParameterNode(const UE::Dataflow::FNodeParameters& InParam, FGuid InGuid)
	: Super(InParam, InGuid)
{
	RegisterInputConnection(&InputStruct);
	
	RegisterOutputConnection(&InstancedStructParameter);
}


void FMutableInstancedStructParameterNode::Evaluate(UE::Dataflow::FContext& Context, const FDataflowOutput* Out) const
{
	if (Out->IsA(&InstancedStructParameter))
	{
		FMutableInstancedStructParameter Output;
		Output.Name = GetParameterName(Context);
		Output.InstancedStruct = GetValue(Context, &InputStruct).GetConstStructView();
	
		SetValue(Context, Output, &InstancedStructParameter);
	}
}
