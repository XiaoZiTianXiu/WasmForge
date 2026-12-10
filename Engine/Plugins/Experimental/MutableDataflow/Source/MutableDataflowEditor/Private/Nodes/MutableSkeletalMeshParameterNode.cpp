// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Nodes/MutableSkeletalMeshParameterNode.h"

#include "Dataflow/DataflowObject.h"
#include "Engine/SkeletalMesh.h"

FMutableSkeletalMeshParameterNode::FMutableSkeletalMeshParameterNode(const UE::Dataflow::FNodeParameters& InParam, FGuid InGuid)
	: Super(InParam, InGuid)
{
	RegisterInputConnection(&SkeletalMesh);

	RegisterOutputConnection(&SkeletalMeshParameter);
}


void FMutableSkeletalMeshParameterNode::Evaluate(UE::Dataflow::FContext& Context, const FDataflowOutput* Out) const
{
	if (Out->IsA(&SkeletalMeshParameter))
	{
		FMutableSkeletalMeshParameter Output;
		Output.Name = GetParameterName(Context);
		Output.Mesh = GetValue(Context, &SkeletalMesh);
	
		SetValue(Context, Output, &SkeletalMeshParameter);
	}
}

