// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Nodes/MutableEnumParameterNode.h"

#include "Dataflow/DataflowObject.h"

FMutableEnumParameterNode::FMutableEnumParameterNode(const UE::Dataflow::FNodeParameters& InParam, FGuid InGuid)
	: Super(InParam, InGuid)
{
	RegisterInputConnection(&EnumOption);

	RegisterOutputConnection(&EnumParameter);
}


void FMutableEnumParameterNode::Evaluate(UE::Dataflow::FContext& Context, const FDataflowOutput* Out) const
{
	if (Out->IsA(&EnumParameter))
	{
		FMutableEnumParameter Output;
		Output.Name = GetParameterName(Context);
		Output.OptionName = GetValue(Context, &EnumOption);
	
		SetValue(Context, Output, &EnumParameter);
	}
}