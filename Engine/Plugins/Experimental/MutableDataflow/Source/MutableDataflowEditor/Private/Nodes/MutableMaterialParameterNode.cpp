// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Nodes/MutableMaterialParameterNode.h"
#include "Materials/MaterialInterface.h"

FMutableMaterialParameterNode::FMutableMaterialParameterNode(const UE::Dataflow::FNodeParameters& InParam, FGuid InGuid)
: Super(InParam, InGuid)
{
	RegisterInputConnection(&Material);

	RegisterOutputConnection(&MaterialParameter);
}


void FMutableMaterialParameterNode::Evaluate(UE::Dataflow::FContext& Context, const FDataflowOutput* Out) const
{
	if (Out->IsA(&MaterialParameter))
	{
		FMutableMaterialParameter Output;
		Output.Name = GetParameterName(Context);
		Output.Material = GetValue(Context, &Material);
	
		SetValue(Context, Output, &MaterialParameter);
	}
}
