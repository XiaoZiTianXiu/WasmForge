// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "Nodes/MakeMutableTransformParametersArrayNode.h"


FMakeMutableTransformParametersArrayNode::FMakeMutableTransformParametersArrayNode(const UE::Dataflow::FNodeParameters& InParam, FGuid InGuid)
	: Super(InParam, InGuid)
{
	RegisterOutputConnection(&GroupedParameters);

	// Create as many inputs as the node requires to have by default
	AddDefaultInputs(InputTransformParameters);
}


void FMakeMutableTransformParametersArrayNode::Evaluate(UE::Dataflow::FContext& Context, const FDataflowOutput* Out) const
{
	EvaluateParameterNode(InputTransformParameters, GroupedParameters, Context, Out);
}


TArray<UE::Dataflow::FPin> FMakeMutableTransformParametersArrayNode::AddPins()
{
	return AddParameterPin(InputTransformParameters);
}


bool FMakeMutableTransformParametersArrayNode::CanRemovePin() const
{
	return CanRemoveParameterPin(InputTransformParameters);
}


TArray<UE::Dataflow::FPin> FMakeMutableTransformParametersArrayNode::GetPinsToRemove() const
{
	return GetParameterPinsToRemove(InputTransformParameters);
}


void FMakeMutableTransformParametersArrayNode::OnPinRemoved(const UE::Dataflow::FPin& Pin)
{
	OnParameterPinRemoved(InputTransformParameters, Pin);
}


void FMakeMutableTransformParametersArrayNode::PostSerialize(const FArchive& Ar)
{
	PostNodeSerialize(InputTransformParameters, Ar);
}
