// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNode/UAFAnimTreeEdGraph.h"
#include "AnimNode/UAFAnimTreeEdGraphNode.h"
#include "AnimNode/UAFAnimTreeEdGraphOutputNode.h"
#include "AnimNode/UAFAnimTreeEdGraphSchema.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UObject/Package.h"

namespace UE::UAF::AnimNode::Tests
{
	/** A transient anim tree and a transient graph that holds only the output node. */
	struct FTestAnimTree
	{
		UUAFAnimTree* Asset = nullptr;
		UUAFAnimTreeEdGraph* Graph = nullptr;

		FTestAnimTree()
		{
			Asset = NewObject<UUAFAnimTree>(GetTransientPackage(), NAME_None, RF_Transient);
			Graph = NewObject<UUAFAnimTreeEdGraph>(Asset, TEXT("TestGraph"), RF_Transient);
			Graph->Schema = UUAFAnimTreeEdGraphSchema::StaticClass();
			Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
		}

		/** Returns the input pin of the output node of Graph. */
		UEdGraphPin* GetOutputNodePin() const
		{
			return Graph->FindOutputNode()->GetInputPin();
		}
	};

	/**
	 * Adds a graph node carrying Desc to Graph.
	 *
	 * This lives in a shared header because the anim tree test files each used to declare their own
	 * copy. A unity build puts them in one translation unit, where unqualified lookup finds every
	 * copy and each call becomes ambiguous. Keep shared test helpers here rather than duplicating
	 * them per file.
	 *
	 * Name the descriptor type explicitly at the call site. TInstancedStruct<Base>::Make(Derived)
	 * has a variadic overload that would otherwise slice the argument down to Base.
	 */
	template<typename DescType>
	UUAFAnimTreeEdGraphNode* AddNode(UUAFAnimTreeEdGraph& Graph, const DescType& Desc)
	{
		FGraphNodeCreator<UUAFAnimTreeEdGraphNode> NodeCreator(Graph);
		UUAFAnimTreeEdGraphNode* Node = NodeCreator.CreateNode(/*bSelectNewNode*/ false);
		Node->NodeData = TInstancedStruct<FUAFAnimNodeDesc>::Make<DescType>(Desc);
		NodeCreator.Finalize();
		return Node;
	}

	/** Links the output pin of Child to ParentInputPin. */
	inline void Link(UUAFAnimTreeEdGraphNode& Child, UEdGraphPin* ParentInputPin)
	{
		ParentInputPin->MakeLinkTo(Child.GetOutputPin());
	}
}
