// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Nodes/MutableProjectorParameterNode.h"

#include "Dataflow/DataflowObject.h"


FMutableProjectorParameterNode::FMutableProjectorParameterNode(const UE::Dataflow::FNodeParameters& InParam, FGuid InGuid)
	: Super(InParam, InGuid)
{
	RegisterInputConnection(&Projector);

	RegisterOutputConnection(&ProjectorParameter);
}


void FMutableProjectorParameterNode::Evaluate(UE::Dataflow::FContext& Context, const FDataflowOutput* Out) const
{
	if (Out->IsA(&ProjectorParameter))
	{
		FMutableProjectorParameter Output;
		Output.Name = GetParameterName(Context);
		Output.Projector = GetValue(Context, &Projector);
	
		SetValue(Context, Output, &ProjectorParameter);
	}
}