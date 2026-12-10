// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/GraphElement.h"
#include "Graph/Graph.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GraphElement)

UGraphElement::UGraphElement(EGraphElementType InElementType)
	: ElementType(InElementType)
{
}

UGraphElement::UGraphElement()
{
}

void UGraphElement::SetParentGraph(TObjectPtr<UGraph> InGraph)
{
	ParentGraph = InGraph;
}

TObjectPtr<UGraph> UGraphElement::GetGraph() const
{
	return ParentGraph.Get();
}
