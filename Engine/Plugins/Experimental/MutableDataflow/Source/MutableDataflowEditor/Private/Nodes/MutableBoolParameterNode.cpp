// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Nodes/MutableBoolParameterNode.h"

#include "Dataflow/DataflowObject.h"


FMutableBoolParameterNode::FMutableBoolParameterNode(const UE::Dataflow::FNodeParameters& InParam, FGuid InGuid)
	: Super(InParam, InGuid)
{
	RegisterInputConnection(&Bool);

	RegisterOutputConnection(&BoolParameter);
}


void FMutableBoolParameterNode::Evaluate(UE::Dataflow::FContext& Context, const FDataflowOutput* Out) const
{
	if (Out->IsA(&BoolParameter))
	{
		FMutableBoolParameter Output;
		Output.Name = GetParameterName(Context);
		Output.Bool = GetValue(Context, &Bool);
	
		SetValue(Context, Output, &BoolParameter);
	}
}