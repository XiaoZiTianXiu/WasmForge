// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieGraphEditorTestUtilities.h"

#include "Graph/MovieGraphBlueprintLibrary.h"
#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphFilenameResolveParams.h"
#include "Graph/MovieGraphNode.h"
#include "Graph/MovieGraphPin.h"
#include "Graph/MovieGraphRenderDataIdentifier.h"
#include "Graph/MovieGraphRenderLayerSubsystem.h"
#include "Graph/MovieGraphTraversalContext.h"
#include "Graph/MovieGraphValueView.h"
#include "Graph/Nodes/MovieGraphApplyCVarPresetNode.h"
#include "Graph/Nodes/MovieGraphBranchNode.h"
#include "Graph/Nodes/MovieGraphCollectionNode.h"
#include "Graph/Nodes/MovieGraphDeferredPanoramicPassNode.h"
#include "Graph/Nodes/MovieGraphDeferredPassNode.h"
#include "Graph/Nodes/MovieGraphGlobalOutputSettingNode.h"
#include "Graph/Nodes/MovieGraphInputNode.h"
#include "Graph/Nodes/MovieGraphModifierNode.h"
#include "Graph/Nodes/MovieGraphOutputNode.h"
#include "Graph/Nodes/MovieGraphPathTracerPassNode.h"
#include "Graph/Nodes/MovieGraphSelectNode.h"
#include "Graph/Nodes/MovieGraphSetCVarValueNode.h"
#include "Graph/Nodes/MovieGraphSubgraphNode.h"
#include "Graph/Nodes/MovieGraphVariableNode.h"
#include "Graph/Nodes/MovieGraphWarmUpSettingNode.h"

#include "Algo/AllOf.h"
#include "Algo/RemoveIf.h"
#include "Editor.h"
#include "Misc/AutomationTest.h"
#include "MoviePipelineUtils.h"
#include "ScopedTransaction.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"

namespace UE::MovieGraph::Private::Tests
{
	void FilterOutUndesirableClasses(TArray<UClass*>& InClassArray)
	{
		static const TSet<UClass*> UndesirableClasses = {
			UMovieGraphVariableNode::StaticClass(),	// Will be tested separately in this test
			UMovieGraphInputNode::StaticClass(),	// Should not be able to be added via API
			UMovieGraphOutputNode::StaticClass(),	// Should not be able to be added via API
			UMovieGraphSubgraphNode::StaticClass()	// Will be tested separately in another test
		};

		InClassArray.SetNum(Algo::StableRemoveIf(InClassArray,
			[&](const UClass* Class)
			{
				return UndesirableClasses.Contains(Class);
			}));
	}

	void OpenGraphConfigInEditorIfDesired(UMovieGraphConfig* InGraphConfig)
	{
		/**
		* A static switch which governs whether the graph config is opened
		* useful for test development
		* just remember to set it to false when done
		*/
		static bool bIsDesired = false;

		if (bIsDesired)
		{
			OpenGraphConfigInEditor(InGraphConfig);
		}
	}

	void RemoveAllEdgesFromAllNodes(UMovieGraphConfig* GraphConfig)
	{
		TArray<UMovieGraphNode*> Nodes = GraphConfig->GetNodes();
		Nodes.Add(GraphConfig->GetInputNode());
		Nodes.Add(GraphConfig->GetOutputNode());
		
		for (UMovieGraphNode* Node : Nodes)
		{
			GraphConfig->RemoveAllInboundEdges(Node);
			GraphConfig->RemoveAllOutboundEdges(Node);
		}
	}

	void AddVerifyAndRemoveVariableNode(
		FAutomationTestBase* InTestBase,
		UMovieGraphConfig* GraphConfig)
	{
		// Test adding and removing a variable member and variable node
		UMovieGraphVariable* Variable = GraphConfig->AddVariable(TEXT("A_Cool_Variable"));
		InTestBase->TestTrue(TEXT("Variable member added"), Variable != nullptr && GraphConfig->GetVariables().Contains(Variable));
		if (!Variable)
		{
			return;
		}
		
		UMovieGraphVariableNode* VariableNode = GraphConfig->ConstructRuntimeNode<UMovieGraphVariableNode>(UMovieGraphVariableNode::StaticClass());
		InTestBase->TestTrue(TEXT("Variable node type added"), VariableNode != nullptr && GraphConfig->GetNodes().Contains(VariableNode));
		if (!VariableNode)
		{
			return;
		}
		
		VariableNode->SetVariable(Variable);
		InTestBase->TestTrue(TEXT("Variable node variable member set"), VariableNode->GetVariable() == Variable);
		
		VariableNode->SetVariable(nullptr);
		InTestBase->TestTrue(TEXT("Calling SetVariable with nullptr should do nothing"), VariableNode->GetVariable() == Variable);
		
		GraphConfig->RemoveNode(VariableNode);
		InTestBase->TestTrue(TEXT("Variable node removed"), GraphConfig->GetNodes().Num() == 1);
		
		GraphConfig->DeleteMember(Variable);
		InTestBase->TestTrue(TEXT("Variable member removed"), !GraphConfig->GetVariables().Contains(Variable));
	}

	void SeparateNodesIntoInputAndOutputTypes(
		FAutomationTestBase* InTestBase,
		const UMovieGraphConfig* GraphConfig,
		TArray<TObjectPtr<UMovieGraphNode>>& OutNodesWithOutputs, 
		TArray<TObjectPtr<UMovieGraphNode>>& OutNodesWithInputs)
	{
		for (const TObjectPtr<UMovieGraphNode>& Node : GraphConfig->GetNodes())
		{
			if (!Node->GetInputPins().IsEmpty())
			{
				OutNodesWithInputs.Add(Node);
			}

			if (!Node->GetOutputPins().IsEmpty())
			{
				OutNodesWithOutputs.Add(Node);
			}

			const bool bHasNoInputsOrOutputs = Node->GetInputPins().Num() == 0 && Node->GetOutputPins().Num() == 0;
			
			InTestBase->TestTrue(*FString::Printf(TEXT("Node %s has inputs or outputs"), *Node.GetName()), !bHasNoInputsOrOutputs);
		}
	};

	void ConnectAndTestEdges_ExpectedSuccess(
		FAutomationTestBase* InTestBase,
		UMovieGraphConfig* GraphConfig,
		UMovieGraphNode* NodeFrom, UMovieGraphNode* NodeTo,
		UMovieGraphPin* OutputPin, UMovieGraphPin* InputPin)
	{
		GraphConfig->AddLabeledEdge(
			NodeFrom, OutputPin->Properties.Label,
			NodeTo, InputPin->Properties.Label);

		InTestBase->TestTrue(
			*FString::Printf(TEXT("Edge added between %s and %s"), *NodeFrom->GetName(), *NodeTo->GetName()),
			OutputPin->GetAllConnectedPins().Contains(InputPin));
	}
	
	void ConnectAndTestEdges_ExpectedFailure(
		FAutomationTestBase* InTestBase,
		UMovieGraphConfig* GraphConfig,
		UMovieGraphNode* NodeFrom, UMovieGraphNode* NodeTo,
		UMovieGraphPin* OutputPin, UMovieGraphPin* InputPin)
	{
		GraphConfig->AddLabeledEdge(
			NodeFrom, OutputPin->Properties.Label,
			NodeTo, InputPin->Properties.Label);

		if (OutputPin->GetAllConnectedPins().Contains(InputPin))
		{
			InTestBase->AddError(
				*FString::Printf(TEXT("Edge added between %s and %s, but edge connection was expected to fail."),
					*NodeFrom->GetName(), *NodeTo->GetName()));
		}
	}

	void RemoveEdgeAndVerify(
		FAutomationTestBase* InTestBase,
		UMovieGraphConfig* GraphConfig,
		UMovieGraphNode* NodeFrom, UMovieGraphNode* NodeTo,
		UMovieGraphPin* OutputPin, UMovieGraphPin* InputPin)
	{
		GraphConfig->RemoveLabeledEdge(NodeFrom, OutputPin->Properties.Label,
			NodeTo, InputPin->Properties.Label);

		InTestBase->TestTrue(
			*FString::Printf(
				TEXT("Edge removed between %s and %s"), *NodeFrom->GetName(), *NodeTo->GetName()),
			!OutputPin->GetAllConnectedPins().Contains(InputPin));
	}

	void ConnectAllEdgesToAllNodes(
		FAutomationTestBase* InTestBase, 
		UMovieGraphConfig* GraphConfig,
		const TArray<TObjectPtr<UMovieGraphNode>>& NodesWithOutputs, 
		const TArray<TObjectPtr<UMovieGraphNode>>& NodesWithInputs)
	{
		for (const TObjectPtr<UMovieGraphNode>& NodeFrom : NodesWithOutputs)
		{
			for (UMovieGraphPin* OutputPin : NodeFrom->GetOutputPins())
			{
				for (const TObjectPtr<UMovieGraphNode>& NodeTo : NodesWithInputs)
				{
					if (NodeFrom == NodeTo) // Don't try to self-connect
					{
						continue;
					}
					
					for (UMovieGraphPin* InputPin : NodeTo->GetInputPins())
					{
						if (OutputPin->CanCreateConnection(InputPin))
						{
							ConnectAndTestEdges_ExpectedSuccess(
								InTestBase, GraphConfig, NodeFrom, NodeTo, OutputPin, InputPin);
						}
					}
				}
			}
		}
	};

	/**
	* 1) Add a null node, verify that NumNodes == 0
	* 2) Add an unsupported node, verify that NumNodes == 0
	* 3) Add a supported node, Verify that NumNodes == NumSupportedNodes
	* 4) Add a variable and variable node, verify the variable node exists includes the variable member
	*/
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAddGraphNodeTest, "VirtualProduction.MovieGraph.AddGraphNodeTest", (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));
	bool FAddGraphNodeTest::RunTest(const FString& Parameters)
	{
		SetupTest(this);
		
		// Create Config
		UMovieGraphConfig* GraphConfig = CreateNewMovieGraphConfig("AddGraphNodeTest");
		TestTrue(TEXT("MovieGraphConfig successfully created"), GraphConfig != nullptr);
		if (!GraphConfig)
		{
			return false;
		}

		GraphConfig->ConstructRuntimeNode<UMovieGraphNode>(nullptr);
		TestTrue(TEXT("Null Node not added"), GraphConfig->GetNodes().IsEmpty());

		// Ensure input and output nodes can't be added via the API
		const UMovieGraphInputNode* TestInputRuntimeNode = GraphConfig->ConstructRuntimeNode<UMovieGraphInputNode>(
			UMovieGraphInputNode::StaticClass());
		if(TestInputRuntimeNode && GraphConfig->GetNodes().Contains(TestInputRuntimeNode))
		{
			AddError(
				*FString::Printf(
					TEXT("Graph allowed user construction of %s"), *TestInputRuntimeNode->GetClass()->GetName()));
		}
		const UMovieGraphOutputNode* TestOutputRuntimeNode = GraphConfig->ConstructRuntimeNode<UMovieGraphOutputNode>(
			UMovieGraphOutputNode::StaticClass());
		if(TestOutputRuntimeNode && GraphConfig->GetNodes().Contains(TestOutputRuntimeNode))
		{
			AddError(
				*FString::Printf(
					TEXT("Graph allowed user construction of %s"), *TestOutputRuntimeNode->GetClass()->GetName()));
		}
		
		// Add one node of each type, excepting variables, inputs and outputs
		TArray<UClass*> AllNodeClasses = GetAllDerivedClasses(UMovieGraphNode::StaticClass(), true);
		FilterOutUndesirableClasses(AllNodeClasses);
		for (UClass* Class : AllNodeClasses)
		{
			GraphConfig->ConstructRuntimeNode<UMovieGraphNode>(Class);
		}
		TestTrue(
			TEXT("All supported nodes types added"), GraphConfig->GetNodes().Num() == AllNodeClasses.Num());

		// Test adding a variable node
		UMovieGraphVariable* Variable = GraphConfig->AddVariable(TEXT("A_Cool_Variable"));
		TestTrue(
			TEXT("Variable member added"),
			Variable != nullptr && GraphConfig->GetVariables().Contains(Variable));
		if (!Variable)
		{
			return false;
		}
		UMovieGraphVariableNode* VariableNode = GraphConfig->ConstructRuntimeNode<UMovieGraphVariableNode>(
			UMovieGraphVariableNode::StaticClass());
		TestTrue(
			TEXT("Variable node type added"),
			VariableNode != nullptr && GraphConfig->GetNodes().Contains(VariableNode));
		if (!VariableNode)
		{
			return false;
		}
		VariableNode->SetVariable(Variable);
		TestTrue(TEXT("Variable node variable member set"), VariableNode->GetVariable() == Variable);

		OpenGraphConfigInEditorIfDesired(GraphConfig);

		return true;
	}

	/**
	* 1) Add two nodes to the graph
	* 2) Remove one node, verify NumNodes == 1
	* 3) Try to remove a nullptr, verify NumNodes == 1
	* 4) Try to remove a node that doesn't exist in the graph, verify NumNodes == 1
	* 5) Remove a variable, variable node, and verify it's not in GetNodes()
	*/
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRemoveGraphNodeTest, "VirtualProduction.MovieGraph.RemoveGraphNodeTest", (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));
	bool FRemoveGraphNodeTest::RunTest(const FString& Parameters)
	{
		SetupTest(this);
		
		// Create Config
		UMovieGraphConfig* GraphConfig = CreateNewMovieGraphConfig("RemoveGraphNodeTest");
		TestTrue(TEXT("MovieGraphConfig successfully created"), GraphConfig != nullptr);
		if (!GraphConfig)
		{
			return false;
		}
		
		// Add two nodes
		TArray<UClass*> AllNodeClasses = GetAllDerivedClasses(UMovieGraphNode::StaticClass(), true);
		FilterOutUndesirableClasses(AllNodeClasses);
		UMovieGraphNode* NodeOne = GraphConfig->ConstructRuntimeNode<UMovieGraphNode>(AllNodeClasses[0]);
		UMovieGraphNode* NodeTwo = GraphConfig->ConstructRuntimeNode<UMovieGraphNode>(AllNodeClasses[1]);
		if (!NodeOne || !NodeTwo)
		{
			AddError(TEXT("Unable to create two nodes."));
			return false;
		}
		TestTrue(
			FString::Printf(
				TEXT("Node types added: %s and %s"), *AllNodeClasses[0]->GetName(), *AllNodeClasses[1]->GetName()),
			GraphConfig->GetNodes().Num() == 2);

		// Test removing one node
		GraphConfig->RemoveNode(NodeOne);
		TestTrue(TEXT("Node removed"), GraphConfig->GetNodes().Num() == 1);

		// Test removing a nullptr
		GraphConfig->RemoveNode(nullptr);
		TestTrue(
			TEXT("Calling RemoveNode with nullptr should do nothing"), GraphConfig->GetNodes().Num() == 1);

		// Test removing a node which doesn't exist in the graph
		GraphConfig->RemoveNode(NodeOne);
		TestTrue(
			TEXT("Attempting to remove node which does not exist in the graph should do nothing"),
			GraphConfig->GetNodes().Num() == 1);

		// Test adding and removing a variable member and variable node
		AddVerifyAndRemoveVariableNode(this, GraphConfig);

		OpenGraphConfigInEditorIfDesired(GraphConfig);

		return true;
	}
	
	/**
	* 1) Add nodes to the graph, verify that NumNodes == AllNodeClasses
	* 2) Connect nodes together
	* 3) Use the Pin API to verify that the connection is between the correct nodes
	*/
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGraphNodeAddEdgeTest, "VirtualProduction.MovieGraph.GraphNodeAddEdgeTest", (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));
	bool FGraphNodeAddEdgeTest::RunTest(const FString& Parameters)
	{
		SetupTest(this);
		
		// Create Config
		UMovieGraphConfig* GraphConfig = CreateNewMovieGraphConfig("GraphNodeAddEdgeTest");
		TestTrue(TEXT("MovieGraphConfig successfully created"), GraphConfig != nullptr);
		if (!GraphConfig)
		{
			return false;
		}

		// Add all nodes excepting variables, inputs and outputs
		TArray<UClass*> AllNodeClasses = GetAllDerivedClasses(UMovieGraphNode::StaticClass(), true);
		FilterOutUndesirableClasses(AllNodeClasses);
		for (UClass* Class : AllNodeClasses)
		{
			GraphConfig->ConstructRuntimeNode<UMovieGraphNode>(Class);
		}
		TestTrue(
			TEXT("All supported nodes types added"), GraphConfig->GetNodes().Num() == AllNodeClasses.Num());

		// Connect all edges		
		// Some nodes will be duplicated in between these arrays
		
		TArray<TObjectPtr<UMovieGraphNode>> NodesWithOutputs = {GraphConfig->GetInputNode()};
		TArray<TObjectPtr<UMovieGraphNode>> NodesWithInputs = {GraphConfig->GetOutputNode()};
		
		SeparateNodesIntoInputAndOutputTypes(this, GraphConfig, NodesWithOutputs, NodesWithInputs);
		ConnectAllEdgesToAllNodes(this, GraphConfig, NodesWithOutputs, NodesWithInputs);
		
		OpenGraphConfigInEditorIfDesired(GraphConfig);
		
		return true;
	}
	
	/**
	* 1) Add a node, connect it with default input and output nodes
	* 2) Remove an edge
	* 3) Use the Pin API to verify no more connection
	*/
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGraphNodeRemoveEdgeTest, "VirtualProduction.MovieGraph.GraphNodeRemoveEdgeTest", (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));
	bool FGraphNodeRemoveEdgeTest::RunTest(const FString& Parameters)
	{
		SetupTest(this);
		
		// Create Config
		UMovieGraphConfig* GraphConfig = CreateNewMovieGraphConfig("GraphNodeRemoveEdgeTest");
		TestTrue(TEXT("MovieGraphConfig successfully created"), GraphConfig != nullptr);
		if (!GraphConfig)
		{
			return false;
		}

		// Add a node with an input and output for connection
		UMovieGraphNode* MiddleNode =
			GraphConfig->ConstructRuntimeNode<UMovieGraphBranchNode>(UMovieGraphBranchNode::StaticClass());
		TestTrue(TEXT("MiddleNode successfully added"), GraphConfig->GetNodes().Contains(MiddleNode));
		if (!MiddleNode)
		{
			return false;
		}

		UMovieGraphNode* InputNode = GraphConfig->GetInputNode();
		UMovieGraphNode* OutputNode = GraphConfig->GetOutputNode();
		if (!InputNode || !OutputNode)
		{
			AddError(TEXT("Unable to find Input and Output nodes."));
			return false;
		}

		const TObjectPtr<UMovieGraphPin> InputNodeOutputPin = InputNode->GetOutputPins()[0];
		const TObjectPtr<UMovieGraphPin> MiddleNodeInputPin = MiddleNode->GetInputPins()[0];
		const TObjectPtr<UMovieGraphPin> MiddleNodeOutputPin = MiddleNode->GetOutputPins()[0];
		const TObjectPtr<UMovieGraphPin> OutputNodeInputPin = OutputNode->GetInputPins()[0];

		if (!InputNodeOutputPin || !MiddleNodeInputPin || !MiddleNodeOutputPin || !OutputNodeInputPin)
		{
			AddError(TEXT("Unable to find all Pins for Input, Middle and Output Nodes."));
			return false;
		}

		// Add first edge
		ConnectAndTestEdges_ExpectedSuccess(
			this, GraphConfig, InputNode, MiddleNode, InputNodeOutputPin, MiddleNodeInputPin);

		// Remove edge
		RemoveEdgeAndVerify(
			this, GraphConfig, InputNode, MiddleNode,
			InputNodeOutputPin, MiddleNodeInputPin);

		// Add second edge
		ConnectAndTestEdges_ExpectedSuccess(
			this, GraphConfig, MiddleNode, OutputNode, MiddleNodeOutputPin, OutputNodeInputPin);

		// Remove edge
		RemoveEdgeAndVerify(
			this, GraphConfig, MiddleNode, OutputNode,
			MiddleNodeOutputPin, OutputNodeInputPin);

		OpenGraphConfigInEditorIfDesired(GraphConfig);
		
		return true;
	}

	/**
	* Tests Node to Node Branch Connection without connection to input or output:
	* Any-> Any, Any->Global, Any->Render Layer,  (all expected to work),
	* Globals-> Globals (should work), Globals-> Any (should work), Globals-> RenderLayer (should fail),
	* RenderLayer-> RenderLayer (should work), RenderLayer-> Any (should work), RenderLayer-> Globals (should fail)
	*/
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGraphNodeBranchRestrictionIndividualNodeTest, "VirtualProduction.MovieGraph.GraphNodeBranchRestrictionIndividualNodeTest", (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));
	bool FGraphNodeBranchRestrictionIndividualNodeTest::RunTest(const FString& Parameters)
	{
		SetupTest(this);
		
		// Globals: UMovieGraphSetCVarValueNode, UMovieGraphApplyCVarPresetNode, UMovieGraphSamplingMethodNode,
		// UMovieGraphAudioOutputNode, UMovieGraphWarmUpSettingNode
		// RenderLayer: UDummyRenderLayerOnlyNode
		// Any: All other node types as of October 6, 2023
		
		// Create Config
		UMovieGraphConfig* GraphConfig = CreateNewMovieGraphConfig("GraphNodeRemoveEdgeTest");
		TestTrue(TEXT("MovieGraphConfig successfully created"), GraphConfig != nullptr);
		if (!GraphConfig)
		{
			return false;
		}

		// Add middle nodes of BranchRestriction type 'Any'
		UMovieGraphNode* AnyNodeA =
			GraphConfig->ConstructRuntimeNode<UMovieGraphBranchNode>(
				UMovieGraphBranchNode::StaticClass());
		TestTrue(
			TEXT("AnyNodeA successfully added"), GraphConfig->GetNodes().Contains(AnyNodeA));
		if (!AnyNodeA)
		{
			return false;
		}
		UMovieGraphNode* AnyNodeB =
			GraphConfig->ConstructRuntimeNode<UMovieGraphDeferredRenderPassNode>(
				UMovieGraphDeferredRenderPassNode::StaticClass());
		TestTrue(
			TEXT("AnyNodeB successfully added"), GraphConfig->GetNodes().Contains(AnyNodeB));
		if (!AnyNodeB)
		{
			return false;
		}

		// Add middle nodes of BranchRestriction type 'Globals'
		UMovieGraphNode* GlobalsNodeA =
			GraphConfig->ConstructRuntimeNode<UMovieGraphSetCVarValueNode>(
				UMovieGraphSetCVarValueNode::StaticClass());
		TestTrue(
			TEXT("GlobalsNodeA successfully added"), GraphConfig->GetNodes().Contains(GlobalsNodeA));
		if (!GlobalsNodeA)
		{
			return false;
		}
		UMovieGraphNode* GlobalsNodeB =
			GraphConfig->ConstructRuntimeNode<UMovieGraphApplyCVarPresetNode>(
				UMovieGraphApplyCVarPresetNode::StaticClass());
		TestTrue(
			TEXT("GlobalsNodeB successfully added"), GraphConfig->GetNodes().Contains(GlobalsNodeB));
		if (!GlobalsNodeB)
		{
			return false;
		}

		// Add middle nodes of BranchRestriction type 'RenderLayer'
		// Ideally we'd want two different types but only one exists at present
		UMovieGraphNode* RenderLayerNodeA =
			GraphConfig->ConstructRuntimeNode<UDEPRECATED_DummyRenderLayerOnlyNode>(
				UDEPRECATED_DummyRenderLayerOnlyNode::StaticClass());
		TestTrue(
			TEXT("RenderLayerNodeA successfully added"), GraphConfig->GetNodes().Contains(RenderLayerNodeA));
		if (!RenderLayerNodeA)
		{
			return false;
		}
		UMovieGraphNode* RenderLayerNodeB =
			GraphConfig->ConstructRuntimeNode<UDEPRECATED_DummyRenderLayerOnlyNode>(
				UDEPRECATED_DummyRenderLayerOnlyNode::StaticClass());
		TestTrue(
			TEXT("RenderLayerNodeB successfully added"), GraphConfig->GetNodes().Contains(RenderLayerNodeB));
		if (!RenderLayerNodeB)
		{
			return false;
		}

		// Identify Pins
		// Need two nodes of each Type
		const TObjectPtr<UMovieGraphPin> AnyNodeInputPinA = AnyNodeA->GetInputPins()[0];
		const TObjectPtr<UMovieGraphPin> AnyNodeOutputPinA = AnyNodeA->GetOutputPins()[0];
		
		const TObjectPtr<UMovieGraphPin> AnyNodeInputPinB = AnyNodeB->GetInputPins()[0];
		const TObjectPtr<UMovieGraphPin> AnyNodeOutputPinB = AnyNodeB->GetOutputPins()[0];

		const TObjectPtr<UMovieGraphPin> GlobalsNodeInputPinA = GlobalsNodeA->GetInputPins()[0];
		const TObjectPtr<UMovieGraphPin> GlobalsNodeOutputPinA = GlobalsNodeA->GetOutputPins()[0];
		
		const TObjectPtr<UMovieGraphPin> GlobalsNodeInputPinB = GlobalsNodeB->GetInputPins()[0];
		const TObjectPtr<UMovieGraphPin> GlobalsNodeOutputPinB = GlobalsNodeB->GetOutputPins()[0];

		const TObjectPtr<UMovieGraphPin> RenderLayerNodeInputPinA = RenderLayerNodeA->GetInputPins()[0];
		const TObjectPtr<UMovieGraphPin> RenderLayerNodeOutputPinA = RenderLayerNodeA->GetOutputPins()[0];
		
		const TObjectPtr<UMovieGraphPin> RenderLayerNodeInputPinB = RenderLayerNodeB->GetInputPins()[0];
		const TObjectPtr<UMovieGraphPin> RenderLayerNodeOutputPinB = RenderLayerNodeB->GetOutputPins()[0];

		if (!AnyNodeInputPinA || !AnyNodeOutputPinA ||
			!AnyNodeInputPinB || !AnyNodeOutputPinB ||
			!GlobalsNodeInputPinA || !GlobalsNodeOutputPinA ||
			!GlobalsNodeInputPinB || !GlobalsNodeOutputPinB ||
			!RenderLayerNodeInputPinA || !RenderLayerNodeOutputPinA ||
			!RenderLayerNodeInputPinB || !RenderLayerNodeOutputPinB)
		{
			AddError(TEXT("Unable to find all Pins for each Node."));
			return false;
		}

		// Any-> Any, Any-> Global, Any-> RenderLayer,  (all expected to work),
		// This connects AnyNodeA to AnyNodeB, GlobalsNodeA, and RenderLayerNodeA simultaneously

		// Any-> Any
		ConnectAndTestEdges_ExpectedSuccess(
			this, GraphConfig, AnyNodeA, AnyNodeB,
			AnyNodeOutputPinA, AnyNodeInputPinB);

		// Any-> Global
		ConnectAndTestEdges_ExpectedSuccess(
			this, GraphConfig, AnyNodeA, GlobalsNodeA,
			AnyNodeOutputPinA, GlobalsNodeInputPinA);

		// Any-> RenderLayer
		ConnectAndTestEdges_ExpectedSuccess(
			this, GraphConfig, AnyNodeA, RenderLayerNodeA,
			AnyNodeOutputPinA, RenderLayerNodeInputPinA);

		// Globals-> Globals (should work), Globals-> Any (should work), Globals-> RenderLayer (should fail)
		// This connects GlobalsNodeA to GlobalsNodeB and AnyNodeB simultaneously.
		// It attempts a connection to RenderLayerNodeA but fails.
		// AnyNodeB's connection to AnyNodeA will be severed.
		
		// Globals-> Globals
		ConnectAndTestEdges_ExpectedSuccess(
			this, GraphConfig, GlobalsNodeA, GlobalsNodeB,
			GlobalsNodeOutputPinA, GlobalsNodeInputPinB);

		// Globals-> Any
		ConnectAndTestEdges_ExpectedSuccess(
			this, GraphConfig, GlobalsNodeA, AnyNodeB,
			GlobalsNodeOutputPinA, AnyNodeInputPinB);

		// Globals-> RenderLayer
		ConnectAndTestEdges_ExpectedFailure(
			this, GraphConfig, GlobalsNodeA, RenderLayerNodeA,
			GlobalsNodeOutputPinA, RenderLayerNodeInputPinA);
		
		// RenderLayer-> RenderLayer (should work), RenderLayer-> Any (should work), RenderLayer-> Globals (should fail)
		// This connects RenderLayerNodeA to RenderLayerNodeB and AnyNodeB simultaneously.
		// It attempts a connection to GlobalsNodeB but fails.
		// AnyNodeB's connection to GlobalsNodeA will be severed.
		
		// RenderLayer-> RenderLayer
		ConnectAndTestEdges_ExpectedSuccess(
			this, GraphConfig, RenderLayerNodeA, RenderLayerNodeB,
			RenderLayerNodeOutputPinA, RenderLayerNodeInputPinB);

		// RenderLayer-> Any
		ConnectAndTestEdges_ExpectedSuccess(
			this, GraphConfig, RenderLayerNodeA, AnyNodeB,
			RenderLayerNodeOutputPinA, AnyNodeInputPinB);

		// RenderLayer-> Globals
		ConnectAndTestEdges_ExpectedFailure(
			this, GraphConfig, RenderLayerNodeA, GlobalsNodeB,
			RenderLayerNodeOutputPinA, GlobalsNodeInputPinB);

		OpenGraphConfigInEditorIfDesired(GraphConfig);
		
		return true;
	}

	/**
	* Tests Node to Chain Branch Connection:
	* Input Globals-> Globals Node-> Any Node-> Output Globals (should work),
	* Input Globals-> Globals Node-> Any Node-> Output RenderLayer (should fail),
	* Input Globals-> Globals Node-> Any Node-> RenderLayer Node (should fail),
	* Input Globals-> RenderLayer Node (should fail),
	* Unconnected Globals Node-> Output Globals (should work),
	* Unconnected Globals Node-> Output RenderLayer (should fail),
	* Input RenderLayer-> RenderLayer Node-> Any Node-> Output RenderLayer (should work),
	* Input RenderLayer-> RenderLayer Node-> Any Node-> Output Globals (should fail),
	* Input RenderLayer-> RenderLayer Node-> Any Node-> Globals Node (should fail),
	* Input RenderLayer-> Globals Node (should fail),
	* Unconnected RenderLayer Node-> Output Globals (should fail),
	* Unconnected RenderLayer Node-> Output RenderLayer (should work)
	*/
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGraphNodeBranchRestrictionUpstreamAndDownstreamTest, "VirtualProduction.MovieGraph.GraphNodeBranchRestrictionUpstreamAndDownstreamTest", (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));
	bool FGraphNodeBranchRestrictionUpstreamAndDownstreamTest::RunTest(const FString& Parameters)
	{
		SetupTest(this);
		
		// Globals: UMovieGraphSetCVarValueNode, UMovieGraphApplyCVarPresetNode, UMovieGraphSamplingMethodNode,
		// UMovieGraphAudioOutputNode, UMovieGraphWarmUpSettingNode
		// RenderLayer: UDummyRenderLayerOnlyNode
		// Any: All other node types as of October 5, 2023
		
		// Create Config
		UMovieGraphConfig* GraphConfig = CreateNewMovieGraphConfig("GraphNodeRemoveEdgeTest");
		TestTrue(TEXT("MovieGraphConfig successfully created"), GraphConfig != nullptr);
		if (!GraphConfig)
		{
			return false;
		}

		// Add inputs and outputs for a render layer
		const UMovieGraphInput* NewInput = GraphConfig->AddInput();
		const UMovieGraphOutput* NewOutput = GraphConfig->AddOutput();
		if (!NewInput || !NewOutput)
		{
			AddError(TEXT("Unable to create new Input and Output."));
			return false;
		}

		UMovieGraphNode* InputNode = GraphConfig->GetInputNode();
		UMovieGraphNode* OutputNode = GraphConfig->GetOutputNode();
		if (!InputNode || !OutputNode)
		{
			AddError(TEXT("Unable to find Input and Output nodes."));
			return false;
		}

		// Add middle nodes with an input and output for connection
		UMovieGraphNode* AnyNode =
			GraphConfig->ConstructRuntimeNode<UMovieGraphBranchNode>(UMovieGraphBranchNode::StaticClass());
		TestTrue(TEXT("AnyNode successfully added"), GraphConfig->GetNodes().Contains(AnyNode));
		if (!AnyNode)
		{
			return false;
		}

		UMovieGraphNode* GlobalsNode =
			GraphConfig->ConstructRuntimeNode<UMovieGraphSetCVarValueNode>(UMovieGraphSetCVarValueNode::StaticClass());
		TestTrue(TEXT("GlobalsNode successfully added"), GraphConfig->GetNodes().Contains(GlobalsNode));
		if (!GlobalsNode)
		{
			return false;
		}

		UMovieGraphNode* RenderLayerNode =
			GraphConfig->ConstructRuntimeNode<UDEPRECATED_DummyRenderLayerOnlyNode>(
				UDEPRECATED_DummyRenderLayerOnlyNode::StaticClass());
		TestTrue(
			TEXT("RenderLayerNode successfully added"), GraphConfig->GetNodes().Contains(RenderLayerNode));
		if (!RenderLayerNode)
		{
			return false;
		}

		// Identify Pins
		const TObjectPtr<UMovieGraphPin> InputNodeGlobalsOutputPin = InputNode->GetOutputPins()[0];
		const TObjectPtr<UMovieGraphPin> InputNodeRenderLayerOutputPin = InputNode->GetOutputPins()[1];
		
		const TObjectPtr<UMovieGraphPin> AnyNodeInputPin = AnyNode->GetInputPins()[0];
		const TObjectPtr<UMovieGraphPin> AnyNodeOutputPin = AnyNode->GetOutputPins()[0];

		const TObjectPtr<UMovieGraphPin> GlobalsNodeInputPin = GlobalsNode->GetInputPins()[0];
		const TObjectPtr<UMovieGraphPin> GlobalsNodeOutputPin = GlobalsNode->GetOutputPins()[0];

		const TObjectPtr<UMovieGraphPin> RenderLayerNodeInputPin = RenderLayerNode->GetInputPins()[0];
		const TObjectPtr<UMovieGraphPin> RenderLayerNodeOutputPin = RenderLayerNode->GetOutputPins()[0];
		
		const TObjectPtr<UMovieGraphPin> OutputNodeGlobalsInputPin = OutputNode->GetInputPins()[0];
		const TObjectPtr<UMovieGraphPin> OutputNodeRenderLayerInputPin = OutputNode->GetInputPins()[1];

		if (!InputNodeGlobalsOutputPin || !InputNodeRenderLayerOutputPin ||!AnyNodeInputPin ||
			!AnyNodeOutputPin || !GlobalsNodeInputPin || !GlobalsNodeOutputPin ||
			!RenderLayerNodeInputPin || !RenderLayerNodeOutputPin ||
			!OutputNodeGlobalsInputPin || !OutputNodeRenderLayerInputPin)
		{
			AddError(TEXT("Unable to find all Pins for Input, Output and other Nodes."));
			return false;
		}

		/**
		* Input Globals-> Globals Node-> Any Node-> Output Globals (should work),
		* 
		* Input Globals-> Globals Node-> Any Node-> Output RenderLayer (should fail),
		* Input Globals-> Globals Node-> Any Node-> RenderLayer Node (should fail),
		* 
		* Input Globals-> RenderLayer Node (should fail)
		*/
		ConnectAndTestEdges_ExpectedSuccess(
			this, GraphConfig, InputNode, GlobalsNode,
			InputNodeGlobalsOutputPin, GlobalsNodeInputPin);
		ConnectAndTestEdges_ExpectedSuccess(
			this, GraphConfig, GlobalsNode, AnyNode,
			GlobalsNodeOutputPin, AnyNodeInputPin);
		ConnectAndTestEdges_ExpectedSuccess(
			this, GraphConfig, AnyNode, OutputNode,
			AnyNodeOutputPin, OutputNodeGlobalsInputPin);
		
		ConnectAndTestEdges_ExpectedFailure(
			this, GraphConfig, AnyNode, OutputNode,
			AnyNodeOutputPin, OutputNodeRenderLayerInputPin);
		ConnectAndTestEdges_ExpectedFailure(
			this, GraphConfig, AnyNode, RenderLayerNode,
			AnyNodeOutputPin, RenderLayerNodeInputPin);

		RemoveAllEdgesFromAllNodes(GraphConfig);
		
		ConnectAndTestEdges_ExpectedFailure(
			this, GraphConfig, InputNode, RenderLayerNode,
			InputNodeGlobalsOutputPin, RenderLayerNodeInputPin);

		RemoveAllEdgesFromAllNodes(GraphConfig);

		/**
		* Unconnected Globals Node-> Output Globals (should work),
		* Unconnected Globals Node-> Output RenderLayer (should fail)
		*/
		ConnectAndTestEdges_ExpectedSuccess(
			this, GraphConfig, GlobalsNode, OutputNode,
			GlobalsNodeOutputPin, OutputNodeGlobalsInputPin);
		
		RemoveAllEdgesFromAllNodes(GraphConfig);
		
		ConnectAndTestEdges_ExpectedFailure(
			this, GraphConfig, GlobalsNode, OutputNode,
			GlobalsNodeOutputPin, OutputNodeRenderLayerInputPin);

		/**
		* Input RenderLayer-> RenderLayer Node-> Any Node-> Output RenderLayer (should work),
		* 
		* Input RenderLayer-> RenderLayer Node-> Any Node-> Output Globals (should fail),
		* Input RenderLayer-> RenderLayer Node-> Any Node-> Globals Node (should fail),
		* 
		* Input RenderLayer-> Globals Node (should fail)
		*/
		ConnectAndTestEdges_ExpectedSuccess(
			this, GraphConfig, InputNode, RenderLayerNode,
			InputNodeRenderLayerOutputPin, RenderLayerNodeInputPin);
		ConnectAndTestEdges_ExpectedSuccess(
			this, GraphConfig, RenderLayerNode, AnyNode,
			RenderLayerNodeOutputPin, AnyNodeInputPin);
		ConnectAndTestEdges_ExpectedSuccess(
			this, GraphConfig, AnyNode, OutputNode,
			AnyNodeOutputPin, OutputNodeRenderLayerInputPin);
		
		ConnectAndTestEdges_ExpectedFailure(
			this, GraphConfig, AnyNode, OutputNode,
			AnyNodeOutputPin, OutputNodeGlobalsInputPin);
		ConnectAndTestEdges_ExpectedFailure(
			this, GraphConfig, AnyNode, GlobalsNode,
			AnyNodeOutputPin, GlobalsNodeInputPin);

		RemoveAllEdgesFromAllNodes(GraphConfig);
		
		ConnectAndTestEdges_ExpectedFailure(
			this, GraphConfig, InputNode, GlobalsNode,
			InputNodeRenderLayerOutputPin, GlobalsNodeInputPin);

		RemoveAllEdgesFromAllNodes(GraphConfig);

		/**
		* Unconnected RenderLayer Node-> Output Globals (should fail),
		* Unconnected RenderLayer Node-> Output RenderLayer (should work)
		*/
		ConnectAndTestEdges_ExpectedFailure(
			this, GraphConfig, RenderLayerNode, OutputNode,
			RenderLayerNodeOutputPin, OutputNodeGlobalsInputPin);
		
		RemoveAllEdgesFromAllNodes(GraphConfig);
		
		ConnectAndTestEdges_ExpectedSuccess(
			this, GraphConfig, RenderLayerNode, OutputNode,
			RenderLayerNodeOutputPin, OutputNodeRenderLayerInputPin);

		OpenGraphConfigInEditorIfDesired(GraphConfig);
		
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSetCVarValueNodeTest, "VirtualProduction.MovieGraph.SetCVarValueNode",
		(EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));

	bool FSetCVarValueNodeTest::RunTest(const FString& Parameters)
	{
		UMovieGraphConfig* GraphConfig = NewObject<UMovieGraphConfig>();
		UMovieGraphSetCVarValueNode* Node = GraphConfig->ConstructRuntimeNode<UMovieGraphSetCVarValueNode>();
		UMovieGraphSetCVarValueNode* OtherNode = GraphConfig->ConstructRuntimeNode<UMovieGraphSetCVarValueNode>();
		TestNotEqual(TEXT("Each Set CVar node has a distinct flattening identity"), Node->GetNodeInstanceName(), OtherNode->GetNodeInstanceName());
		TestTrue(TEXT("Internal Set CVar identity is hidden from display labels"), Node->GetNodeInstanceNameForDisplay().IsEmpty());

		TestEqual(TEXT("Empty descriptive title"), Node->GetNodeTitle(true).ToString(), FString(TEXT("Set Console Variable")));

		// Deprecated source API remains functional so existing external MRG integrations can migrate without breaking.
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		OtherNode->Name = TEXT("r.Test.LegacyAPI");
		OtherNode->Value = 7.f;
		TestTrue(TEXT("Deprecated name remains inactive while its override is disabled"), OtherNode->GetConsoleVariableValues().IsEmpty());
		OtherNode->bOverride_Name = true;
		TArray<TPair<FString, float>> LegacyValues = OtherNode->GetConsoleVariableValues();
		TestEqual(TEXT("Disabled deprecated value override produces one value"), LegacyValues.Num(), 1);
		if (LegacyValues.Num() == 1)
		{
			TestEqual(TEXT("Disabled deprecated value override contributes the legacy default"), LegacyValues[0].Value, 0.f);
		}
		OtherNode->bOverride_Value = true;
		LegacyValues = OtherNode->GetConsoleVariableValues();
		TestEqual(TEXT("Deprecated single-CVar API produces one value"), LegacyValues.Num(), 1);
		if (LegacyValues.Num() == 1)
		{
			TestEqual(TEXT("Deprecated single-CVar API preserves the name"), LegacyValues[0].Key, FString(TEXT("r.Test.LegacyAPI")));
			TestEqual(TEXT("Deprecated single-CVar API preserves the value"), LegacyValues[0].Value, 7.f);
		}
		UMovieGraphSetCVarValueNode* FlattenedLegacyNode = NewObject<UMovieGraphSetCVarValueNode>();
		FlattenedLegacyNode->PrepareForFlattening(OtherNode);
		const TArray<TPair<FString, float>> FlattenedLegacyValues = FlattenedLegacyNode->GetConsoleVariableValues();
		TestEqual(TEXT("Deprecated single-CVar API survives flattening"), FlattenedLegacyValues.Num(), 1);
		if (FlattenedLegacyValues.Num() == 1)
		{
			TestEqual(TEXT("Flattened deprecated API value"), FlattenedLegacyValues[0].Value, 7.f);
		}
		OtherNode->ConsoleVariables.Emplace(TEXT("r.Test.LegacyAPI"), 2.f, true);
		LegacyValues = OtherNode->GetConsoleVariableValues();
		TestEqual(TEXT("Deprecated API coexists with array entries"), LegacyValues.Num(), 1);
		if (LegacyValues.Num() == 1)
		{
			TestEqual(TEXT("Deprecated API has final duplicate precedence"), LegacyValues[0].Value, 7.f);
		}
		TestEqual(TEXT("Deprecated single-CVar display name remains readable"), OtherNode->GetNodeInstanceNameForDisplay(), FString(TEXT("r.Test.LegacyAPI")));
		PRAGMA_ENABLE_DEPRECATION_WARNINGS

		const FName RoundTripCVarName(TEXT("r.Test_Name.With_Underscores"));
		const FName RoundTripStorageName = Node->GetDynamicPropertyStorageName(RoundTripCVarName);
		TestEqual(TEXT("CVar property storage names round-trip without collisions"),
			Node->GetDynamicPropertyExposedName(RoundTripStorageName), RoundTripCVarName);
		TestTrue(TEXT("CVar property storage names use compact IDs"), RoundTripStorageName.ToString().StartsWith(TEXT("CVarId_")));
		TestTrue(TEXT("Compact CVar property storage names remain short"), RoundTripStorageName.ToString().Len() < 32);

		Node->ConsoleVariables.Emplace(TEXT("r.Test.First"), 1.f, true);
		Node->ConsoleVariables.Emplace(TEXT("r.Test.First"), 2.f, false);
		Node->ConsoleVariables.Emplace(TEXT("r.Test.First"), 3.f, true);
		Node->ConsoleVariables.Emplace(TEXT("r.Test.Disabled"), 4.f, false);
		Node->ConsoleVariables.Emplace(TEXT("r.Test.Second"), 5.f, true);
		Node->ConsoleVariables.Emplace(TEXT("  "), 6.f, true);
		Node->UpdateDynamicProperties();
		Node->UpdatePins();
		TestEqual(TEXT("CVar values join the two deprecated native overrideable properties"),
			Node->GetAllOverrideableProperties().Num(), 5);

		const TArray<FPropertyBagPropertyDesc> DynamicProperties = Node->GetDynamicPropertyDescriptions();
		TestEqual(TEXT("Unique non-empty names create one value and one override property each"), DynamicProperties.Num(), 6);
		TestTrue(TEXT("Disabled names remain exposable"), DynamicProperties.ContainsByPredicate([](const FPropertyBagPropertyDesc& Desc)
		{
			return Desc.Name == TEXT("r.Test.Disabled") && Desc.ValueType == EPropertyBagPropertyType::Float;
		}));

		UMovieGraphMutableValueView* DynamicPropertiesView = Node->GetDynamicPropertiesView();
		const FName FirstStorageName = Node->GetDynamicPropertyStorageName(TEXT("r.Test.First"));
		const FName FirstOverrideStorageName(FString(TEXT("bOverride_")) + FirstStorageName.ToString());
		const TArray<FName> StorageDynamicPropertyNames = DynamicPropertiesView->GetPropertyNames();
		TestTrue(TEXT("Dynamic value view enumerates compact storage names"), StorageDynamicPropertyNames.Contains(FirstStorageName));
		TestTrue(TEXT("Dynamic value view enumerates compact override storage names"), StorageDynamicPropertyNames.Contains(FirstOverrideStorageName));
		TestFalse(TEXT("Dynamic value view does not expose CVar names"), StorageDynamicPropertyNames.Contains(TEXT("r.Test.First")));
		TestTrue(TEXT("Dynamic value view finds compact storage names"), DynamicPropertiesView->HasProperty(FirstStorageName));
		TestTrue(TEXT("Dynamic value view sets values through compact storage names"), DynamicPropertiesView->SetValueFloat(FirstStorageName, 8.f));
		float ViewValue = 0.f;
		TestTrue(TEXT("Dynamic value view gets values through compact storage names"), DynamicPropertiesView->GetValueFloat(FirstStorageName, ViewValue));
		TestEqual(TEXT("Dynamic value view round-trips compact values"), ViewValue, 8.f);
		TestTrue(TEXT("Compact value remains available through the unsafe property bag"),
			Node->GetMutableDynamicProperties_Unsafe()->FindPropertyDescByName(FirstStorageName) != nullptr);

		TArray<TPair<FString, float>> Values = Node->GetConsoleVariableValues();
		TestEqual(TEXT("Enabled unique CVar count"), Values.Num(), 2);
		const TPair<FString, float>* FirstValue = Values.FindByPredicate([](const TPair<FString, float>& Pair)
		{
			return Pair.Key == TEXT("r.Test.First");
		});
		TestTrue(TEXT("Duplicate CVar was resolved"), FirstValue != nullptr);
		if (FirstValue)
		{
			TestEqual(TEXT("Last enabled duplicate wins"), FirstValue->Value, 3.f);
		}

		TestTrue(TEXT("Dynamic value can be set"), Node->SetDynamicPropertyValue(TEXT("r.Test.First"), LexToString(9.f)));
		Node->SetDynamicPropertyOverridden(TEXT("r.Test.First"), true);
		TestTrue(TEXT("Dynamic value is marked overridden"), Node->IsDynamicPropertyOverridden(TEXT("r.Test.First")));
		bool bViewOverride = false;
		TestTrue(TEXT("Dynamic value view resolves encoded override storage names"),
			DynamicPropertiesView->GetValueBool(FirstOverrideStorageName, bViewOverride));
		TestTrue(TEXT("Dynamic value view reads override values"), bViewOverride);
		TestTrue(TEXT("Disabled dynamic value can be set"), Node->SetDynamicPropertyValue(TEXT("r.Test.Disabled"), LexToString(10.f)));
		Node->SetDynamicPropertyOverridden(TEXT("r.Test.Disabled"), true);
		Values = Node->GetConsoleVariableValues();
		FirstValue = Values.FindByPredicate([](const TPair<FString, float>& Pair) { return Pair.Key == TEXT("r.Test.First"); });
		TestTrue(TEXT("Connected value was resolved"), FirstValue != nullptr);
		if (FirstValue)
		{
			TestEqual(TEXT("Dynamic pin value overrides the row default"), FirstValue->Value, 9.f);
		}
		TestFalse(TEXT("A disabled row is ignored even with an overridden pin"), Values.ContainsByPredicate([](const TPair<FString, float>& Pair)
		{
			return Pair.Key == TEXT("r.Test.Disabled");
		}));

		TestEqual(TEXT("Title counts effective unique non-empty CVars"), Node->GetNodeTitle(true).ToString(), FString(TEXT("Set Console Variable\n2 CVARs")));
		TestEqual(TEXT("Multi-CVar display name uses the effective unique count"), Node->GetNodeInstanceNameForDisplay(), FString(TEXT("2 CVARs")));

		Node->ConsoleVariables.SetNum(1);
		Node->ConsoleVariables[0] = FMoviePipelineConsoleVariableEntry(TEXT("r.Test.First"), 1.25f, true);
		TestEqual(TEXT("Single CVar title"), Node->GetNodeTitle(true).ToString(), FString(TEXT("Set Console Variable\nr.Test.First (1.25)")));
		TestEqual(TEXT("Single-CVar display name uses the CVar name"), Node->GetNodeInstanceNameForDisplay(), FString(TEXT("r.Test.First")));

		FMoviePipelineConsoleVariableEntry LegacyEntry(TEXT("r.Test.LegacyFloat"), 2.5f, true);
		TestEqual(TEXT("Legacy entry constructor defaults to Float"), LegacyEntry.ValueType, EMoviePipelineConsoleVariableType::Float);

		UMovieGraphSetCVarValueNode* TypedNode = GraphConfig->ConstructRuntimeNode<UMovieGraphSetCVarValueNode>();
		TestTrue(TEXT("Float scripting helper succeeds"), TypedNode->SetConsoleVariableFloat(TEXT("r.Test.TypedFloat"), 1.5f));
		TestTrue(TEXT("Int scripting helper succeeds"), TypedNode->SetConsoleVariableInt(TEXT("r.Test.TypedInt"), MAX_int32));
		TestTrue(TEXT("Bool scripting helper succeeds"), TypedNode->SetConsoleVariableBool(TEXT("r.Test.TypedBool"), true));
		TestTrue(TEXT("String scripting helper succeeds"), TypedNode->SetConsoleVariableString(TEXT("r.Test.TypedString"), TEXT("value with spaces")));
		TestFalse(TEXT("Scripting helpers reject empty names"), TypedNode->SetConsoleVariableString(TEXT("  "), TEXT("ignored")));
		TestEqual(TEXT("Typed scripting helpers add four rows"), TypedNode->ConsoleVariables.Num(), 4);

		const TArray<FPropertyBagPropertyDesc> TypedDescriptions = TypedNode->GetDynamicPropertyDescriptions();
		TestTrue(TEXT("Typed float creates a Float property"), TypedDescriptions.ContainsByPredicate([](const FPropertyBagPropertyDesc& Desc)
		{
			return Desc.Name == TEXT("r.Test.TypedFloat") && Desc.ValueType == EPropertyBagPropertyType::Float;
		}));
		TestTrue(TEXT("Typed int creates an Int32 property"), TypedDescriptions.ContainsByPredicate([](const FPropertyBagPropertyDesc& Desc)
		{
			return Desc.Name == TEXT("r.Test.TypedInt") && Desc.ValueType == EPropertyBagPropertyType::Int32;
		}));
		TestTrue(TEXT("Typed bool creates a Bool property"), TypedDescriptions.ContainsByPredicate([](const FPropertyBagPropertyDesc& Desc)
		{
			return Desc.Name == TEXT("r.Test.TypedBool") && Desc.ValueType == EPropertyBagPropertyType::Bool;
		}));
		TestTrue(TEXT("Typed string creates a String property"), TypedDescriptions.ContainsByPredicate([](const FPropertyBagPropertyDesc& Desc)
		{
			return Desc.Name == TEXT("r.Test.TypedString") && Desc.ValueType == EPropertyBagPropertyType::String;
		}));

		UMovieGraphMutableValueView* TypedValuesView = TypedNode->GetDynamicPropertiesView();
		const FName TypedIntStorageName = TypedNode->GetDynamicPropertyStorageName(TEXT("r.Test.TypedInt"));
		const FName TypedBoolStorageName = TypedNode->GetDynamicPropertyStorageName(TEXT("r.Test.TypedBool"));
		const FName TypedStringStorageName = TypedNode->GetDynamicPropertyStorageName(TEXT("r.Test.TypedString"));
		TestTrue(TEXT("Typed int property accepts an exact int32"), TypedValuesView->SetValueInt32(TypedIntStorageName, MIN_int32));
		TestTrue(TEXT("Typed bool property accepts a bool"), TypedValuesView->SetValueBool(TypedBoolStorageName, false));
		TestTrue(TEXT("Typed string property accepts a string"), TypedValuesView->SetValueString(TypedStringStorageName, TEXT("pin value")));
		TypedNode->SetDynamicPropertyOverridden(TEXT("r.Test.TypedInt"), true);
		TypedNode->SetDynamicPropertyOverridden(TEXT("r.Test.TypedBool"), true);
		TypedNode->SetDynamicPropertyOverridden(TEXT("r.Test.TypedString"), true);

		const TArray<FMoviePipelineConsoleVariableEntry> TypedValues = TypedNode->GetResolvedConsoleVariables();
		const FMoviePipelineConsoleVariableEntry* TypedInt = TypedValues.FindByPredicate([](const FMoviePipelineConsoleVariableEntry& Entry)
		{
			return Entry.Name == TEXT("r.Test.TypedInt");
		});
		const FMoviePipelineConsoleVariableEntry* TypedBool = TypedValues.FindByPredicate([](const FMoviePipelineConsoleVariableEntry& Entry)
		{
			return Entry.Name == TEXT("r.Test.TypedBool");
		});
		const FMoviePipelineConsoleVariableEntry* TypedString = TypedValues.FindByPredicate([](const FMoviePipelineConsoleVariableEntry& Entry)
		{
			return Entry.Name == TEXT("r.Test.TypedString");
		});
		TestTrue(TEXT("Resolved typed int exists"), TypedInt != nullptr);
		TestTrue(TEXT("Resolved typed bool exists"), TypedBool != nullptr);
		TestTrue(TEXT("Resolved typed string exists"), TypedString != nullptr);
		if (TypedInt)
		{
			TestEqual(TEXT("Resolved int preserves full int32 precision"), TypedInt->IntValue, MIN_int32);
		}
		if (TypedBool)
		{
			TestFalse(TEXT("Resolved bool uses its promoted value"), TypedBool->bBoolValue);
		}
		if (TypedString)
		{
			TestEqual(TEXT("Resolved string uses its promoted value"), TypedString->StringValue, FString(TEXT("pin value")));
		}

		const TArray<TPair<FString, float>> LegacyNumericProjection = TypedNode->GetConsoleVariableValues();
		TestEqual(TEXT("Legacy numeric getter omits strings"), LegacyNumericProjection.Num(), 3);
		TestTrue(TEXT("Typed helper updates the last matching row"), TypedNode->SetConsoleVariableInt(TEXT("r.Test.TypedInt"), 42));
		TestEqual(TEXT("Updating a typed entry does not add a duplicate"), TypedNode->ConsoleVariables.Num(), 4);
		TestEqual(TEXT("Updated typed entry keeps its declared type"), TypedNode->ConsoleVariables[1].ValueType, EMoviePipelineConsoleVariableType::Int);
		TestEqual(TEXT("Updated typed entry stores the new value"), TypedNode->ConsoleVariables[1].IntValue, 42);

		UMovieGraphSetCVarValueNode* FlatteningRegressionNode = GraphConfig->ConstructRuntimeNode<UMovieGraphSetCVarValueNode>();
		TestTrue(TEXT("CVar from the reported flattening failure can be added"),
			FlatteningRegressionNode->SetConsoleVariableBool(TEXT("ControlRig.Sequencer.AutoGenerateTrack"), true));
		const TArray<const FProperty*> FlatteningProperties = FlatteningRegressionNode->GetAllOverrideableProperties();
		TestEqual(TEXT("Flattening enumeration includes one CVar and two deprecated native properties"),
			FlatteningProperties.Num(), 3);
		const FName FlatteningStorageName =
			FlatteningRegressionNode->GetDynamicPropertyStorageName(TEXT("ControlRig.Sequencer.AutoGenerateTrack"));
		const FName FlatteningOverrideName(FString(TEXT("bOverride_")) + FlatteningStorageName.ToString());
		TestFalse(TEXT("Flattening enumeration excludes the compact override descriptor"),
			FlatteningProperties.ContainsByPredicate([FlatteningOverrideName](const FProperty* Property)
				{ return Property->GetFName() == FlatteningOverrideName; }));

		UMovieGraphSetCVarValueNode* StorageLookingNameNode = GraphConfig->ConstructRuntimeNode<UMovieGraphSetCVarValueNode>();
		TestTrue(TEXT("Source CVar for storage-looking collision test can be added"),
			StorageLookingNameNode->SetConsoleVariableFloat(TEXT("r.Test.StorageSource"), 1.f));
		const FName SourceStorageName = StorageLookingNameNode->GetDynamicPropertyStorageName(TEXT("r.Test.StorageSource"));
		TestTrue(TEXT("A CVar whose exposed name looks like compact storage can be added"),
			StorageLookingNameNode->SetConsoleVariableInt(SourceStorageName.ToString(), 7));
		const FName StorageLookingNameStorage = StorageLookingNameNode->GetDynamicPropertyStorageName(SourceStorageName);
		TestNotEqual(TEXT("Storage-looking exposed names receive a distinct compact ID"),
			StorageLookingNameStorage, SourceStorageName);
		TestEqual(TEXT("Storage-looking exposed names round-trip without collisions"),
			StorageLookingNameNode->GetDynamicPropertyExposedName(StorageLookingNameStorage), SourceStorageName);
		TestEqual(TEXT("Both storage-looking CVar values remain overrideable"),
			StorageLookingNameNode->GetAllOverrideableProperties().Num(), 4);

		UMovieGraphSetCVarValueNode* LongNameNode = GraphConfig->ConstructRuntimeNode<UMovieGraphSetCVarValueNode>();
		const FString LongCVarName = FString(TEXT("r.")) + FString::ChrN(998, TEXT('x'));
		TestEqual(TEXT("Long test CVar has the intended length"), LongCVarName.Len(), 1000);
		TestTrue(TEXT("FName-compatible long CVar can be added"),
			LongNameNode->SetConsoleVariableString(LongCVarName, TEXT("long value")));
		const FName LongExposedName(LongCVarName);
		const FName LongStorageName = LongNameNode->GetDynamicPropertyStorageName(LongExposedName);
		TestTrue(TEXT("Long CVar uses a compact storage name"), LongStorageName.ToString().StartsWith(TEXT("CVarId_")));
		TestTrue(TEXT("Long CVar storage round-trips"),
			LongNameNode->GetDynamicPropertyExposedName(LongStorageName) == LongExposedName);
		TestEqual(TEXT("Long CVar remains overrideable alongside deprecated native properties"),
			LongNameNode->GetAllOverrideableProperties().Num(), 3);

		const FString OversizedCVarName = FString::ChrN(NAME_SIZE, TEXT('x'));
		TestFalse(TEXT("Scripting rejects CVar names that FName cannot represent"),
			LongNameNode->SetConsoleVariableFloat(OversizedCVarName, 1.f));
		UMovieGraphSetCVarValueNode* InvalidNameNode = GraphConfig->ConstructRuntimeNode<UMovieGraphSetCVarValueNode>();
		InvalidNameNode->ConsoleVariables.Emplace(OversizedCVarName, 1.f, true);
		TestTrue(TEXT("Directly-authored oversized names are omitted from dynamic properties"),
			InvalidNameNode->GetDynamicPropertyDescriptions().IsEmpty());
		TArray<FText> ValidationErrors;
		TestTrue(TEXT("Directly-authored oversized names produce validation errors"),
			InvalidNameNode->GetNodeValidationErrors(NAME_None, nullptr, ValidationErrors));
		TestEqual(TEXT("Oversized CVar produces one validation error"), ValidationErrors.Num(), 1);

		return true;
	}

	/**
	* 1) Build Collection -> Modifier -> SetCVarValue, plus a variable node
	* 2) Duplicate Collection and Modifier within the graph; verify the copies are independent, get new GUIDs and offset
	*    positions, are connected to each other, and that the source edges are untouched
	* 3) Duplicate a variable node within the graph
	* 4) Copy Collection and Modifier into another graph
	* 5) Verify that invalid input changes nothing
	*/
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDuplicateGraphNodesTest, "VirtualProduction.MovieGraph.DuplicateGraphNodesTest", (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));
	bool FDuplicateGraphNodesTest::RunTest(const FString& Parameters)
	{
		SetupTest(this);

		UMovieGraphConfig* GraphConfig = CreateNewMovieGraphConfig("DuplicateGraphNodesTest");
		UMovieGraphConfig* OtherGraphConfig = CreateNewMovieGraphConfig("DuplicateGraphNodesTest_Other");
		if (!GraphConfig || !OtherGraphConfig)
		{
			AddError(TEXT("Unable to create the graph configs."));
			return false;
		}

		UMovieGraphCollectionNode* CollectionNode = GraphConfig->ConstructRuntimeNode<UMovieGraphCollectionNode>();
		UMovieGraphModifierNode* ModifierNode = GraphConfig->ConstructRuntimeNode<UMovieGraphModifierNode>();
		UMovieGraphSetCVarValueNode* CVarNode = GraphConfig->ConstructRuntimeNode<UMovieGraphSetCVarValueNode>();
		if (!CollectionNode || !ModifierNode || !CVarNode)
		{
			AddError(TEXT("Unable to create the source nodes."));
			return false;
		}

		CollectionNode->Collection->SetCollectionName(TEXT("Original"));
		CollectionNode->SetNodePosX(100);
		CollectionNode->SetNodePosY(200);
		CollectionNode->SetNodeComment(TEXT("Original comment"));

		ModifierNode->AddCollection("Original");
		UMovieGraphRenderPropertyModifier* Modifier = Cast<UMovieGraphRenderPropertyModifier>(
			ModifierNode->GetModifier(UMovieGraphRenderPropertyModifier::StaticClass()));
		if (!Modifier)
		{
			AddError(TEXT("Modifier node is missing its default render property modifier."));
			return false;
		}
		Modifier->SetHidden(true);
		ModifierNode->SetDisabled(true);

		GraphConfig->AddLabeledEdge(CollectionNode, FName(), ModifierNode, FName());
		GraphConfig->AddLabeledEdge(ModifierNode, FName(), CVarNode, FName());

		// Duplicate within the same graph
		const TArray<UMovieGraphNode*> Copies = GraphConfig->DuplicateNodes({ CollectionNode, ModifierNode }, 50, 25);
		TestEqual(TEXT("Two copies returned"), Copies.Num(), 2);
		TestEqual(TEXT("Copies added to the graph"), GraphConfig->GetNodes().Num(), 5);
		if (Copies.Num() != 2)
		{
			return false;
		}

		UMovieGraphCollectionNode* CollectionCopy = Cast<UMovieGraphCollectionNode>(Copies[0]);
		UMovieGraphModifierNode* ModifierCopy = Cast<UMovieGraphModifierNode>(Copies[1]);
		if (!CollectionCopy || !ModifierCopy)
		{
			AddError(TEXT("Copies are not of the expected types, or are not in the expected order."));
			return false;
		}

		TestTrue(TEXT("Copy is a new object"), CollectionCopy != CollectionNode);
		TestTrue(TEXT("Copy has a new GUID"), CollectionCopy->GetGuid().IsValid() && CollectionCopy->GetGuid() != CollectionNode->GetGuid());
		TestTrue(TEXT("Copy's collection is its own object"),
			CollectionCopy->Collection != CollectionNode->Collection && CollectionCopy->Collection->IsIn(CollectionCopy));
		TestEqual(TEXT("Copy's collection keeps its settings"), CollectionCopy->Collection->GetCollectionName(), FString(TEXT("Original")));
		CollectionCopy->Collection->SetCollectionName(TEXT("Copy"));
		TestEqual(TEXT("Editing the copy's collection leaves the source alone"),
			CollectionNode->Collection->GetCollectionName(), FString(TEXT("Original")));
		TestEqual(TEXT("Copy's position is offset"), CollectionCopy->GetNodePosX(), 150);
		TestEqual(TEXT("Copy's position is offset"), CollectionCopy->GetNodePosY(), 225);
		TestEqual(TEXT("Copy keeps the node comment"), CollectionCopy->GetNodeComment(), FString(TEXT("Original comment")));

		UMovieGraphRenderPropertyModifier* ModifierInCopy = Cast<UMovieGraphRenderPropertyModifier>(
			ModifierCopy->GetModifier(UMovieGraphRenderPropertyModifier::StaticClass()));
		TestTrue(TEXT("Copy's modifier is its own object"), ModifierInCopy && ModifierInCopy != Modifier);
		TestTrue(TEXT("Copy keeps the modifier's collections"), ModifierCopy->GetAllCollections().Contains(FName("Original")));
		TestTrue(TEXT("Copy keeps the disabled state"), ModifierCopy->IsDisabled());
		if (ModifierInCopy)
		{
			TestTrue(TEXT("Copy's modifier keeps its settings"), ModifierInCopy->IsHidden());
			ModifierInCopy->SetHidden(false);
			TestTrue(TEXT("Editing the copy's modifier leaves the source alone"), Modifier->IsHidden());
		}

		const UMovieGraphPin* CollectionCopyOutput = CollectionCopy->GetOutputPin(FName());
		TestTrue(TEXT("Edge between the copies is recreated"),
			CollectionCopyOutput && CollectionCopyOutput->GetConnectedNodes() == TArray<UMovieGraphNode*>{ ModifierCopy });
		TestEqual(TEXT("Edge to a node outside the set is not copied"), ModifierCopy->GetOutputPin(FName())->EdgeCount(), 0);
		TestTrue(TEXT("Source edges are untouched"),
			CollectionNode->GetOutputPin(FName())->GetConnectedNodes() == TArray<UMovieGraphNode*>{ ModifierNode }
			&& ModifierNode->GetOutputPin(FName())->GetConnectedNodes() == TArray<UMovieGraphNode*>{ CVarNode }
			&& ModifierNode->GetInputPin(FName())->EdgeCount() == 1
			&& CVarNode->GetInputPin(FName())->EdgeCount() == 1);

		// Variable nodes keep their variable when duplicated within the same graph
		UMovieGraphVariable* Variable = GraphConfig->AddVariable("DuplicateTestVariable");
		UMovieGraphVariableNode* VariableNode = GraphConfig->ConstructRuntimeNode<UMovieGraphVariableNode>();
		if (!Variable || !VariableNode)
		{
			AddError(TEXT("Unable to create the variable or variable node."));
			return false;
		}
		VariableNode->SetVariable(Variable);
		const TArray<UMovieGraphNode*> VariableCopies = GraphConfig->DuplicateNodes({ VariableNode });
		const UMovieGraphVariableNode* VariableCopy = VariableCopies.Num() == 1 ? Cast<UMovieGraphVariableNode>(VariableCopies[0]) : nullptr;
		TestTrue(TEXT("Variable node copy keeps its variable"), VariableCopy && VariableCopy->GetVariable() == Variable);

		// Copy into another graph
		const TArray<UMovieGraphNode*> OtherGraphCopies = OtherGraphConfig->DuplicateNodes({ CollectionNode, ModifierNode });
		TestEqual(TEXT("Nodes copied into the other graph"), OtherGraphConfig->GetNodes().Num(), 2);
		if (OtherGraphCopies.Num() != 2)
		{
			return false;
		}
		TestTrue(TEXT("Copies belong to the other graph"),
			OtherGraphCopies[0]->GetOuter() == OtherGraphConfig && OtherGraphCopies[1]->GetOuter() == OtherGraphConfig);
		TestTrue(TEXT("Edge between the copies in the other graph is recreated"),
			OtherGraphCopies[0]->GetOutputPin(FName())->GetConnectedNodes() == TArray<UMovieGraphNode*>{ OtherGraphCopies[1] });
		TestEqual(TEXT("Copying to another graph leaves the source graph alone"), GraphConfig->GetNodes().Num(), 7);
		TestTrue(TEXT("GetAllNodes matches GetNodes"), OtherGraphConfig->GetAllNodes() == ObjectPtrDecay(OtherGraphConfig->GetNodes()));

		// Invalid input changes nothing. Outside of a script call RaiseScriptError is a no-op, so only the outcome is checked here.
		UMovieGraphSubgraphNode* SubgraphNode = OtherGraphConfig->ConstructRuntimeNode<UMovieGraphSubgraphNode>();
		SubgraphNode->SetSubGraphAsset(TSoftObjectPtr<UMovieGraphConfig>(GraphConfig));
		GraphConfig->RemoveNode(CVarNode);

		const int32 NumNodes = GraphConfig->GetNodes().Num();
		const int32 NumOtherNodes = OtherGraphConfig->GetNodes().Num();
		auto TestNothingDuplicated = [this, GraphConfig, OtherGraphConfig, NumNodes, NumOtherNodes](const TCHAR* InWhat, const TArray<UMovieGraphNode*>& InResult)
		{
			TestTrue(FString::Printf(TEXT("%s: nothing is duplicated"), InWhat),
				InResult.IsEmpty() && GraphConfig->GetNodes().Num() == NumNodes && OtherGraphConfig->GetNodes().Num() == NumOtherNodes);
		};
		TestNothingDuplicated(TEXT("Empty array"), GraphConfig->DuplicateNodes({}));
		TestNothingDuplicated(TEXT("Null node"), GraphConfig->DuplicateNodes({ CollectionNode, nullptr }));
		TestNothingDuplicated(TEXT("Node listed twice"), GraphConfig->DuplicateNodes({ CollectionNode, CollectionNode }));
		TestNothingDuplicated(TEXT("Inputs node"), GraphConfig->DuplicateNodes({ CollectionNode, GraphConfig->GetInputNode() }));
		TestNothingDuplicated(TEXT("Outputs node"), GraphConfig->DuplicateNodes({ GraphConfig->GetOutputNode() }));
		TestNothingDuplicated(TEXT("Nodes from two graphs"), GraphConfig->DuplicateNodes({ CollectionNode, OtherGraphCopies[0] }));
		TestNothingDuplicated(TEXT("Variable node into another graph"), OtherGraphConfig->DuplicateNodes({ CollectionNode, VariableNode }));
		TestNothingDuplicated(TEXT("Subgraph node into the graph it references"), GraphConfig->DuplicateNodes({ SubgraphNode }));
		TestNothingDuplicated(TEXT("Node removed from its graph"), OtherGraphConfig->DuplicateNodes({ CVarNode }));

		// The rules behind those rejections belong to the nodes, and the editor's paste consults the same ones
		FText CannotCopyReason;
		TestTrue(TEXT("Variable node can be copied within its graph"), VariableNode->CanBeCopiedToGraph(GraphConfig, GraphConfig, CannotCopyReason));
		TestFalse(TEXT("Variable node cannot be copied to another graph"), VariableNode->CanBeCopiedToGraph(GraphConfig, OtherGraphConfig, CannotCopyReason));
		TestFalse(TEXT("Rejection comes with a reason"), CannotCopyReason.IsEmpty());
		TestFalse(TEXT("Subgraph node cannot be copied into the graph it references"), SubgraphNode->CanBeCopiedToGraph(OtherGraphConfig, GraphConfig, CannotCopyReason));
		TestTrue(TEXT("Subgraph node can be copied within its graph"), SubgraphNode->CanBeCopiedToGraph(OtherGraphConfig, OtherGraphConfig, CannotCopyReason));

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionGroupDuplicateQueryObjectTest, "VirtualProduction.MovieGraph.ConditionGroupDuplicateQueryObjectTest", (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));
	bool FConditionGroupDuplicateQueryObjectTest::RunTest(const FString& Parameters)
	{
		SetupTest(this);

		UMovieGraphConfig* GraphConfig = CreateNewMovieGraphConfig("ConditionGroupDuplicateQueryObjectTest");
		UMovieGraphCollectionNode* CollectionNode = GraphConfig ? GraphConfig->ConstructRuntimeNode<UMovieGraphCollectionNode>() : nullptr;
		if (!CollectionNode)
		{
			AddError(TEXT("Unable to create the graph config or collection node."));
			return false;
		}

		UMovieGraphConditionGroup* ConditionGroup = CollectionNode->Collection->AddConditionGroup();
		UMovieGraphConditionGroup* OtherConditionGroup = CollectionNode->Collection->AddConditionGroup();
		UMovieGraphConditionGroupQuery_ActorName* SourceQuery = Cast<UMovieGraphConditionGroupQuery_ActorName>(
			ConditionGroup->AddQuery(UMovieGraphConditionGroupQuery_ActorName::StaticClass()));
		UMovieGraphConditionGroupQueryBase* OtherGroupQuery = OtherConditionGroup->AddQuery(UMovieGraphConditionGroupQuery_ActorName::StaticClass());
		if (!SourceQuery || !OtherGroupQuery)
		{
			AddError(TEXT("Unable to create the queries."));
			return false;
		}

		SourceQuery->WildcardSearch = TEXT("Foo*");
		SourceQuery->SetEnabled(false);

		UMovieGraphConditionGroupQuery_ActorName* Duplicate = Cast<UMovieGraphConditionGroupQuery_ActorName>(ConditionGroup->DuplicateQueryObject(SourceQuery));
		TestTrue(TEXT("Duplicate is a new query of the same class"), Duplicate && Duplicate != SourceQuery);
		if (!Duplicate)
		{
			return false;
		}

		TestTrue(TEXT("Duplicate is added to the end of the query list"),
			ConditionGroup->GetQueries() == TArray<UMovieGraphConditionGroupQueryBase*>{ SourceQuery, Duplicate });
		TestTrue(TEXT("Duplicate is owned by the condition group"), Duplicate->GetOuter() == ConditionGroup);
		TestEqual(TEXT("Duplicate keeps the source's properties"), Duplicate->WildcardSearch, FString(TEXT("Foo*")));
		TestFalse(TEXT("Duplicate keeps the source's enabled state"), Duplicate->IsEnabled());

		Duplicate->WildcardSearch = TEXT("Bar*");
		TestEqual(TEXT("Editing the duplicate leaves the source alone"), SourceQuery->WildcardSearch, FString(TEXT("Foo*")));

		// The index version shares the same implementation
		UMovieGraphConditionGroupQueryBase* IndexDuplicate = ConditionGroup->DuplicateQuery(0);
		TestTrue(TEXT("DuplicateQuery(index) adds a duplicate to the end"), IndexDuplicate && ConditionGroup->GetQueries().Last() == IndexDuplicate);

		// Invalid input changes nothing. Outside of a script call RaiseScriptError is a no-op, so only the outcome is checked here.
		const int32 NumQueries = ConditionGroup->GetQueries().Num();
		TestNull(TEXT("Null query is not duplicated"), ConditionGroup->DuplicateQueryObject(nullptr));
		TestNull(TEXT("Query from another condition group is not duplicated"), ConditionGroup->DuplicateQueryObject(OtherGroupQuery));
		TestEqual(TEXT("Invalid input adds no queries"), ConditionGroup->GetQueries().Num(), NumQueries);
		TestEqual(TEXT("Invalid input leaves the other condition group alone"), OtherConditionGroup->GetQueries().Num(), 1);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSetCollectionNameTest, "VirtualProduction.MovieGraph.SetCollectionNameTest", (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));
	bool FSetCollectionNameTest::RunTest(const FString& Parameters)
	{
		SetupTest(this);

		UMovieGraphConfig* GraphConfig = CreateNewMovieGraphConfig("SetCollectionNameTest");
		UMovieGraphCollectionNode* CollectionNode = GraphConfig ? GraphConfig->ConstructRuntimeNode<UMovieGraphCollectionNode>() : nullptr;
		if (!CollectionNode)
		{
			AddError(TEXT("Unable to create the graph config or collection node."));
			return false;
		}

		int32 NumNameChangedBroadcasts = 0;
		int32 NumNodeChangedBroadcasts = 0;
		const FDelegateHandle NameChangedHandle = CollectionNode->Collection->OnCollectionNameChangedDelegate.AddLambda(
			[&NumNameChangedBroadcasts](UMovieGraphCollection*) { ++NumNameChangedBroadcasts; });
		const FDelegateHandle NodeChangedHandle = CollectionNode->OnNodeChangedDelegate.AddLambda(
			[&NumNodeChangedBroadcasts](const UMovieGraphNode*) { ++NumNodeChangedBroadcasts; });

		CollectionNode->Collection->SetCollectionName(TEXT("Renamed"));

		CollectionNode->Collection->OnCollectionNameChangedDelegate.Remove(NameChangedHandle);
		CollectionNode->OnNodeChangedDelegate.Remove(NodeChangedHandle);

		TestEqual(TEXT("Collection is renamed"), CollectionNode->Collection->GetCollectionName(), FString(TEXT("Renamed")));
		TestEqual(TEXT("SetCollectionName broadcasts the name changed delegate"), NumNameChangedBroadcasts, 1);
		TestTrue(TEXT("Collection node reports the change, so an open graph editor refreshes its title"), NumNodeChangedBroadcasts > 0);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSelectNodeDataTypeTest, "VirtualProduction.MovieGraph.SelectNodeDataTypeTest", (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));
	bool FSelectNodeDataTypeTest::RunTest(const FString& Parameters)
	{
		SetupTest(this);

		UMovieGraphConfig* GraphConfig = CreateNewMovieGraphConfig("SelectNodeDataTypeTest");
		UMovieGraphSelectNode* SelectNode = GraphConfig ? GraphConfig->ConstructRuntimeNode<UMovieGraphSelectNode>() : nullptr;
		if (!SelectNode)
		{
			AddError(TEXT("Unable to create the graph config or select node."));
			return false;
		}

		static const FName SelectedOptionPinName("Selected Option");
		UEnum* ValueTypeEnum = StaticEnum<EMovieGraphValueType>();

		SelectNode->SetDataType(EMovieGraphValueType::Enum, ValueTypeEnum);
		TestEqual(TEXT("Data type is set"), SelectNode->GetValueType(), EMovieGraphValueType::Enum);
		TestTrue(TEXT("Value type object is set"), SelectNode->GetValueTypeObject() == ValueTypeEnum);

		const UMovieGraphPin* SelectedOptionPin = SelectNode->GetInputPin(SelectedOptionPinName);
		TestTrue(TEXT("Selected Option pin is updated to the new type"),
			SelectedOptionPin && SelectedOptionPin->Properties.Type == EMovieGraphValueType::Enum && SelectedOptionPin->Properties.TypeObject == ValueTypeEnum);

		SelectNode->SetDataType(EMovieGraphValueType::Int32);
		TestEqual(TEXT("Data type is changed"), SelectNode->GetValueType(), EMovieGraphValueType::Int32);
		TestNull(TEXT("Value type object is cleared"), SelectNode->GetValueTypeObject());

		// Types without pin generation/evaluation support, and mismatched value type objects, change nothing. Outside of a script call
		// RaiseScriptError is a no-op, so only the outcome is checked here.
		const TArray<TPair<EMovieGraphValueType, UObject*>> InvalidDataTypes = {
			{ EMovieGraphValueType::Float, nullptr },
			{ EMovieGraphValueType::Double, nullptr },
			{ EMovieGraphValueType::Struct, TBaseStructure<FVector>::Get() },
			{ EMovieGraphValueType::Object, UObject::StaticClass() },
			{ EMovieGraphValueType::Class, UObject::StaticClass() },
			{ EMovieGraphValueType::SoftClass, UObject::StaticClass() },
			{ EMovieGraphValueType::Enum, nullptr },
			{ EMovieGraphValueType::Int32, ValueTypeEnum }
		};
		for (const TPair<EMovieGraphValueType, UObject*>& InvalidDataType : InvalidDataTypes)
		{
			SelectNode->SetDataType(InvalidDataType.Key, InvalidDataType.Value);
			TestTrue(FString::Printf(TEXT("Invalid data type %s (value type object %s) changes nothing"),
					*ValueTypeEnum->GetNameStringByValue(static_cast<int64>(InvalidDataType.Key)), *GetNameSafe(InvalidDataType.Value)),
				SelectNode->GetValueType() == EMovieGraphValueType::Int32 && !SelectNode->GetValueTypeObject());
		}
		TestFalse(TEXT("Unsupported types are reported as unsupported"), UMovieGraphSelectNode::IsDataTypeSupported(EMovieGraphValueType::Float));
		TestTrue(TEXT("Supported types are reported as supported"), UMovieGraphSelectNode::IsDataTypeSupported(EMovieGraphValueType::Enum));

		// SetOptions() creates one branch pin per option without any other refresh
		auto HasOptionPins = [SelectNode](const TArray<FName>& InPinNames)
		{
			return Algo::AllOf(InPinNames, [SelectNode](const FName PinName) { return SelectNode->GetInputPin(PinName) != nullptr; });
		};

		using FOptions = TArray<FString>;

		SelectNode->SetOptions({ TEXT("1"), TEXT("-2"), TEXT("007") });
		TestTrue(TEXT("Int32 options create branch pins"), HasOptionPins({ FName("1"), FName("-2"), FName("7") }));
		TestTrue(TEXT("GetOptions returns the options in SetOptions format"), SelectNode->GetOptions() == FOptions{ TEXT("1"), TEXT("-2"), TEXT("7") });

		SelectNode->SetSelectedOption(TEXT("-2"));
		TestEqual(TEXT("SetSelectedOption sets the selected option"), SelectNode->GetSelectedOption(), FString(TEXT("-2")));
		SelectNode->SetSelectedOption(TEXT("abc"));
		TestEqual(TEXT("Invalid selected option changes nothing"), SelectNode->GetSelectedOption(), FString(TEXT("-2")));
		SelectNode->SetSelectedOption(TEXT("12"));
		TestEqual(TEXT("Selected option doesn't need to match an option (the Default branch is followed)"), SelectNode->GetSelectedOption(), FString(TEXT("12")));

		// Invalid options change nothing. Outside of a script call RaiseScriptError is a no-op, so only the outcome is checked here.
		for (const FString& InvalidOption : { FString(TEXT("abc")), FString(TEXT("1.5")), FString(TEXT("")), FString(TEXT("2147483648")), FString(TEXT("99999999999999999999")) })
		{
			SelectNode->SetOptions({ TEXT("4"), InvalidOption });
			TestTrue(FString::Printf(TEXT("Invalid Int32 option '%s' changes nothing"), *InvalidOption),
				HasOptionPins({ FName("1"), FName("-2"), FName("7") }) && !SelectNode->GetInputPin(FName("4")));
		}

		SelectNode->SetDataType(EMovieGraphValueType::Byte);
		SelectNode->SetOptions({ TEXT("256") });
		TestNull(TEXT("Byte options must be 0-255"), SelectNode->GetInputPin(FName("256")));

		SelectNode->SetDataType(EMovieGraphValueType::Enum, ValueTypeEnum);
		SelectNode->SetOptions({ TEXT("Int32"), TEXT("EMovieGraphValueType::Bool") });
		TestTrue(TEXT("Enum options accept enumerator names"),
			HasOptionPins({ FName(ValueTypeEnum->GetDisplayNameTextByValue(static_cast<int64>(EMovieGraphValueType::Int32)).ToString()),
				FName(ValueTypeEnum->GetDisplayNameTextByValue(static_cast<int64>(EMovieGraphValueType::Bool)).ToString()) }));
		SelectNode->SetOptions({ TEXT("NotAnEnumerator") });
		TestNull(TEXT("Invalid enum option changes nothing"), SelectNode->GetInputPin(FName("NotAnEnumerator")));
		TestTrue(TEXT("GetOptions returns enumerator names"), SelectNode->GetOptions() == FOptions{ TEXT("Int32"), TEXT("Bool") });
		SelectNode->SetSelectedOption(TEXT("EMovieGraphValueType::Int32"));
		TestEqual(TEXT("Enum selected option accepts and returns enumerator names"), SelectNode->GetSelectedOption(), FString(TEXT("Int32")));

		SelectNode->SetDataType(EMovieGraphValueType::Bool);
		SelectNode->SetOptions({ TEXT("TRUE"), TEXT("false") });
		SelectNode->SetSelectedOption(TEXT("True"));
		TestTrue(TEXT("Bool options and selected option are normalized"),
			SelectNode->GetOptions() == FOptions{ TEXT("true"), TEXT("false") } && SelectNode->GetSelectedOption() == TEXT("true"));
		SelectNode->SetOptions({ TEXT(" 08 "), TEXT("0") });
		SelectNode->SetSelectedOption(TEXT("010"));
		TestTrue(TEXT("Numeric Bool options are decimal whole numbers, so 08 and 010 are true"),
			SelectNode->GetOptions() == FOptions{ TEXT("true"), TEXT("false") } && SelectNode->GetSelectedOption() == TEXT("true"));
		SelectNode->SetSelectedOption(TEXT("0x0"));
		TestEqual(TEXT("A hexadecimal number isn't a Bool"), SelectNode->GetSelectedOption(), FString(TEXT("true")));

		SelectNode->SetDataType(EMovieGraphValueType::String);
		SelectNode->SetOptions({ TEXT("Beauty"), TEXT("Clay, matte") });
		TestTrue(TEXT("String options are used as-is"), HasOptionPins({ FName("Beauty"), FName("Clay, matte") }));
		TestTrue(TEXT("GetOptions returns string options as-is"), SelectNode->GetOptions() == FOptions{ TEXT("Beauty"), TEXT("Clay, matte") });

		// Undo restores the options and the pins together. Uses a transactional graph, since the test graph above is transient.
		UMovieGraphConfig* UndoGraphConfig = NewObject<UMovieGraphConfig>(GetTransientPackage(), NAME_None, RF_Transactional);
		UMovieGraphSelectNode* UndoSelectNode = UndoGraphConfig->ConstructRuntimeNode<UMovieGraphSelectNode>();
		UndoSelectNode->SetOptions({ TEXT("A"), TEXT("B") });
		{
			const FScopedTransaction Transaction(FText::FromString(TEXT("SelectNodeDataTypeTest")));
			UndoSelectNode->SetDataType(EMovieGraphValueType::Int32);
			UndoSelectNode->SetOptions({ TEXT("1") });
		}
		GEditor->UndoTransaction();

		TestTrue(TEXT("Undo restores the data type"), UndoSelectNode->GetValueType() == EMovieGraphValueType::String);
		TestTrue(TEXT("Undo restores the option pins"), UndoSelectNode->GetInputPin(FName("A")) && UndoSelectNode->GetInputPin(FName("B")) && !UndoSelectNode->GetInputPin(FName("1")));
		TestTrue(TEXT("Undo restores the option values"), UndoSelectNode->GetOptions() == FOptions{ TEXT("A"), TEXT("B") });

		// These are exposed to Python, and FMovieGraphPropertyInfo::ValueTypeObject is needed to promote enum/struct/object properties
		for (const FName FunctionName : { FName("SetDataType"), FName("GetValueType"), FName("GetValueTypeObject"), FName("IsDataTypeSupported"),
			FName("SetOptions"), FName("GetOptions"), FName("SetSelectedOption"), FName("GetSelectedOption") })
		{
			TestNotNull(FString::Printf(TEXT("%s is a UFUNCTION"), *FunctionName.ToString()), UMovieGraphSelectNode::StaticClass()->FindFunctionByName(FunctionName));
		}

		const FProperty* ValueTypeObjectProperty = FMovieGraphPropertyInfo::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FMovieGraphPropertyInfo, ValueTypeObject));
		TestTrue(TEXT("FMovieGraphPropertyInfo::ValueTypeObject is readable from scripts"),
			ValueTypeObjectProperty && ValueTypeObjectProperty->HasAllPropertyFlags(CPF_BlueprintVisible | CPF_BlueprintReadOnly));

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSelectNodeIntegerParsingTest, "VirtualProduction.MovieGraph.SelectNodeIntegerParsingTest", (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));
	bool FSelectNodeIntegerParsingTest::RunTest(const FString& Parameters)
	{
		UMovieGraphConfig* GraphConfig = CreateNewMovieGraphConfig("SelectNodeIntegerParsingTest");
		UMovieGraphSelectNode* SelectNode = GraphConfig->ConstructRuntimeNode<UMovieGraphSelectNode>();
		if (!TestNotNull(TEXT("Select node is created"), SelectNode))
		{
			return false;
		}

		struct FIntegerTypeCase
		{
			EMovieGraphValueType ValueType;
			FString Minimum;
			FString Maximum;
			FString Underflow;
			FString Overflow;
		};
		const FIntegerTypeCase TypeCases[] = {
			{ EMovieGraphValueType::Byte, TEXT("0"), TEXT("255"), TEXT("-1"), TEXT("256") },
			{ EMovieGraphValueType::Int32, TEXT("-2147483648"), TEXT("2147483647"), TEXT("-2147483649"), TEXT("2147483648") },
			{ EMovieGraphValueType::Int64, TEXT("-9223372036854775808"), TEXT("9223372036854775807"), TEXT("-9223372036854775809"), TEXT("9223372036854775808") }
		};
		FString EmbeddedNull(TEXT("12X3"));
		EmbeddedNull[2] = TEXT('\0');

		for (const FIntegerTypeCase& TypeCase : TypeCases)
		{
			SelectNode->SetDataType(TypeCase.ValueType);
			TArray<TPair<FString, FString>> ValidValues = {
				{ TypeCase.Minimum, TypeCase.Minimum },
				{ TypeCase.Maximum, TypeCase.Maximum },
				{ TEXT("0007"), TEXT("7") },
				{ TEXT("-0"), TEXT("0") },
				{ TEXT("+1"), TEXT("1") },
				{ FString::ChrN(128, TEXT('0')) + TEXT("7"), TEXT("7") }
			};
			if (TypeCase.ValueType != EMovieGraphValueType::Byte)
			{
				ValidValues.Emplace(TEXT("-0007"), TEXT("-7"));
			}
			for (const TPair<FString, FString>& Value : ValidValues)
			{
				SelectNode->SetOptions({ Value.Key });
				SelectNode->SetSelectedOption(Value.Key);
				TestTrue(TEXT("Valid integer options are normalized"), SelectNode->GetOptions() == TArray<FString>{ Value.Value });
				TestEqual(TEXT("Valid integer selections are normalized"), SelectNode->GetSelectedOption(), Value.Value);
			}

			SelectNode->SetOptions({ TEXT("2") });
			SelectNode->SetSelectedOption(TEXT("2"));
			const TArray<UMovieGraphPin*> OriginalPins = SelectNode->GetInputPins();
			const TArray<FString> InvalidValues = {
				TEXT(""), TEXT("-"), TEXT("+"), TEXT(" 1"), TEXT("\t1"), TEXT("1 "), TEXT("1.0"), TEXT("1e2"),
				TEXT("0x10"), TEXT("12abc"), TEXT("--1"), TEXT("-+1"), TEXT("- 1"), EmbeddedNull, TypeCase.Underflow, TypeCase.Overflow,
				TEXT("18446744073709551615"), TEXT("18446744073709551616"), TEXT("-18446744073709551615"), TEXT("-18446744073709551616"),
				TEXT("9999999999999999999999999999999999999999"), TEXT("-9999999999999999999999999999999999999999")
			};
			for (const FString& InvalidValue : InvalidValues)
			{
				SelectNode->SetOptions({ TEXT("3"), InvalidValue });
				SelectNode->SetSelectedOption(InvalidValue);
				TestTrue(TEXT("Invalid integers leave options unchanged"), SelectNode->GetOptions() == TArray<FString>{ TEXT("2") });
				TestTrue(TEXT("Invalid integers leave pins unchanged"), SelectNode->GetInputPins() == OriginalPins);
				TestEqual(TEXT("Invalid integers leave the selection unchanged"), SelectNode->GetSelectedOption(), FString(TEXT("2")));
			}
			SelectNode->SetSelectedOption(TEXT("7"));
			TestEqual(TEXT("A valid selection succeeds after an overflow"), SelectNode->GetSelectedOption(), FString(TEXT("7")));
		}
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGraphNodeNativeConnectionErrorTest, "VirtualProduction.MovieGraph.GraphNodeNativeConnectionErrorTest", (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));
	bool FGraphNodeNativeConnectionErrorTest::RunTest(const FString& Parameters)
	{
		UMovieGraphConfig* GraphConfig = CreateNewMovieGraphConfig("GraphNodeNativeConnectionErrorTest");
		UMovieGraphSetCVarValueNode* GlobalsNode = GraphConfig->ConstructRuntimeNode<UMovieGraphSetCVarValueNode>();
		UDEPRECATED_DummyRenderLayerOnlyNode* RenderLayerNode = GraphConfig->ConstructRuntimeNode<UDEPRECATED_DummyRenderLayerOnlyNode>();
		if (!GlobalsNode || !RenderLayerNode)
		{
			AddError(TEXT("Unable to create nodes for the native connection error test."));
			return false;
		}

		UMovieGraphPin* OutputPin = GlobalsNode->GetOutputPin(NAME_None);
		UMovieGraphPin* InputPin = RenderLayerNode->GetInputPin(NAME_None);
		if (!OutputPin || !InputPin)
		{
			AddError(TEXT("Unable to find pins for the native connection error test."));
			return false;
		}

		AddExpectedError(TEXT("cannot be connected to ToNode"), EAutomationExpectedErrorFlags::Contains, 1);
		// Native errors can also emit a separate empty script stack, depending on the build settings.
		AddExpectedErrorPlain(TEXT("[Empty] (FFrame::GetScriptCallstack() called from native code)"), EAutomationExpectedErrorFlags::Contains, -1);
		GraphConfig->AddLabeledEdge(GlobalsNode, NAME_None, RenderLayerNode, NAME_None);
		TestFalse(TEXT("A disallowed native connection leaves the output unconnected"), OutputPin->IsConnected());
		TestFalse(TEXT("A disallowed native connection leaves the input unconnected"), InputPin->IsConnected());
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSelectNodeSelectedNameValidationTest, "VirtualProduction.MovieGraph.SelectNodeSelectedNameValidationTest", (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));
	bool FSelectNodeSelectedNameValidationTest::RunTest(const FString& Parameters)
	{
		UMovieGraphConfig* GraphConfig = CreateNewMovieGraphConfig("SelectNodeSelectedNameValidationTest");
		UMovieGraphSelectNode* SelectNode = GraphConfig->ConstructRuntimeNode<UMovieGraphSelectNode>();
		if (!TestNotNull(TEXT("Select node is created"), SelectNode))
		{
			return false;
		}

		const FString LongestName = FString::ChrN(NAME_SIZE - 1, TEXT('X'));
		SelectNode->SetDataType(EMovieGraphValueType::Name);
		SelectNode->SetOptions({ LongestName });
		SelectNode->SetSelectedOption(LongestName);
		TestEqual(TEXT("The longest supported Name can be selected"), SelectNode->GetSelectedOption(), LongestName);
		const TArray<UMovieGraphPin*> OriginalPins = SelectNode->GetInputPins();

		const int32 InvalidLengths[] = { NAME_SIZE, NAME_SIZE + 1, NAME_SIZE * 2 };
		for (const int32 InvalidLength : InvalidLengths)
		{
			SelectNode->SetSelectedOption(FString::ChrN(InvalidLength, TEXT('Y')));
			TestEqual(TEXT("An overlong Name leaves the selection unchanged"), SelectNode->GetSelectedOption(), LongestName);
			TestTrue(TEXT("An overlong Name leaves options unchanged"), SelectNode->GetOptions() == TArray<FString>{ LongestName });
			TestTrue(TEXT("An overlong Name leaves pins unchanged"), SelectNode->GetInputPins() == OriginalPins);
		}

		const FString LongText = FString::ChrN(NAME_SIZE, TEXT('Z'));
		for (const EMovieGraphValueType ValueType : { EMovieGraphValueType::String, EMovieGraphValueType::Text })
		{
			SelectNode->SetDataType(ValueType);
			SelectNode->SetSelectedOption(LongText);
			TestEqual(TEXT("String and Text selections are not limited by FName length"), SelectNode->GetSelectedOption(), LongText);
		}
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSelectNodeOptionValidationTest, "VirtualProduction.MovieGraph.SelectNodeOptionValidationTest", (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));
	bool FSelectNodeOptionValidationTest::RunTest(const FString& Parameters)
	{
		UMovieGraphConfig* GraphConfig = CreateNewMovieGraphConfig("SelectNodeOptionValidationTest");
		UMovieGraphSelectNode* SelectNode = GraphConfig->ConstructRuntimeNode<UMovieGraphSelectNode>();
		if (!TestNotNull(TEXT("Select node is created"), SelectNode))
		{
			return false;
		}

		using FOptions = TArray<FString>;
		const FOptions OriginalOptions = { TEXT("Beauty"), TEXT("Clay") };
		const TArray<FOptions> InvalidOptions = {
			{ TEXT("New"), TEXT("Default") },
			{ TEXT("New"), TEXT("dEfAuLt") },
			{ TEXT("New"), TEXT("Selected Option") },
			{ TEXT("New"), TEXT("sElEcTeD oPtIoN") },
			{ TEXT("New"), TEXT("new") },
			{ TEXT("New"), FString::ChrN(NAME_SIZE, TEXT('X')) }
		};

		for (const EMovieGraphValueType ValueType : { EMovieGraphValueType::String, EMovieGraphValueType::Name, EMovieGraphValueType::Text })
		{
			SelectNode->SetDataType(ValueType);
			SelectNode->SetOptions(OriginalOptions);
			SelectNode->SetSelectedOption(TEXT("Unmatched"));
			const TArray<UMovieGraphPin*> OriginalPins = SelectNode->GetInputPins();
			UMovieGraphPin* DefaultPin = SelectNode->GetInputPin("Default", EMovieGraphPinQueryRequirement::BuiltIn);

			for (const FOptions& Options : InvalidOptions)
			{
				SelectNode->SetOptions(Options);
				TestTrue(TEXT("Invalid option names leave all values unchanged"), SelectNode->GetOptions() == OriginalOptions);
				TestTrue(TEXT("Invalid option names leave all pins unchanged"), SelectNode->GetInputPins() == OriginalPins);
				TestEqual(TEXT("Invalid option names leave the selection unchanged"), SelectNode->GetSelectedOption(), FString(TEXT("Unmatched")));
				TestTrue(TEXT("The selection input remains a built-in value pin"),
					SelectNode->GetInputPin("Selected Option", EMovieGraphPinQueryRequirement::BuiltIn) != nullptr);

				FMovieGraphEvaluationContext EvaluationContext;
				TestTrue(TEXT("An unmatched selection still follows the valid default pin"),
					DefaultPin && SelectNode->EvaluatePinsToFollow(EvaluationContext) == TArray<UMovieGraphPin*>{ DefaultPin });
			}
		}

		SelectNode->SetDataType(EMovieGraphValueType::Int32);
		SelectNode->SetOptions({ TEXT("2") });
		SelectNode->SetOptions({ TEXT("1"), TEXT("01") });
		TestTrue(TEXT("Option names are checked for duplicates after numeric normalization"), SelectNode->GetOptions() == FOptions{ TEXT("2") });

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSelectNodeOptionReorderTest, "VirtualProduction.MovieGraph.SelectNodeOptionReorderTest", (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));
	bool FSelectNodeOptionReorderTest::RunTest(const FString& Parameters)
	{
		UMovieGraphConfig* GraphConfig = NewObject<UMovieGraphConfig>(GetTransientPackage(), NAME_None, RF_Transactional);
		UMovieGraphSelectNode* SelectNode = GraphConfig->ConstructRuntimeNode<UMovieGraphSelectNode>();
		UMovieGraphCollectionNode* BranchA = GraphConfig->ConstructRuntimeNode<UMovieGraphCollectionNode>();
		UMovieGraphCollectionNode* BranchB = GraphConfig->ConstructRuntimeNode<UMovieGraphCollectionNode>();
		if (!SelectNode || !BranchA || !BranchB)
		{
			AddError(TEXT("Unable to create nodes for the connected Select test."));
			return false;
		}

		using FOptions = TArray<FString>;
		SelectNode->SetOptions({ TEXT("A"), TEXT("B") });
		SelectNode->SetSelectedOption(TEXT("A"));
		GraphConfig->AddLabeledEdge(BranchA, NAME_None, SelectNode, "A");
		GraphConfig->AddLabeledEdge(BranchB, NAME_None, SelectNode, "B");
		UMovieGraphPin* PinA = SelectNode->GetInputPin("A");
		UMovieGraphPin* PinB = SelectNode->GetInputPin("B");
		UMovieGraphPin* OutputPinA = BranchA->GetOutputPin(NAME_None);
		UMovieGraphPin* OutputPinB = BranchB->GetOutputPin(NAME_None);
		if (!PinA || !PinB || !OutputPinA || !OutputPinB)
		{
			AddError(TEXT("Unable to find pins for the connected Select test."));
			return false;
		}

		auto CheckConnectionsAndSelection = [this, SelectNode, PinA, PinB, OutputPinA, OutputPinB]()
		{
			TestTrue(TEXT("Option A keeps its pin and connection"), SelectNode->GetInputPin("A") == PinA && PinA->GetFirstConnectedPin() == OutputPinA);
			TestTrue(TEXT("Option B keeps its pin and connection"), SelectNode->GetInputPin("B") == PinB && PinB->GetFirstConnectedPin() == OutputPinB);
			FMovieGraphEvaluationContext EvaluationContext;
			TestTrue(TEXT("Selecting A follows branch A regardless of option order"),
				SelectNode->EvaluatePinsToFollow(EvaluationContext) == TArray<UMovieGraphPin*>{ PinA });
		};
		CheckConnectionsAndSelection();

		int32 NumNodeChangedBroadcasts = 0;
		const FDelegateHandle NodeChangedHandle = SelectNode->OnNodeChangedDelegate.AddLambda(
			[&NumNodeChangedBroadcasts](const UMovieGraphNode*)
			{
				++NumNodeChangedBroadcasts;
			});
		{
			const FScopedTransaction Transaction(FText::FromString(TEXT("Reorder Select options")));
			SelectNode->SetOptions({ TEXT("B"), TEXT("A") });
		}
		SelectNode->OnNodeChangedDelegate.Remove(NodeChangedHandle);
		TestTrue(TEXT("Reordering refreshes an open graph editor"), NumNodeChangedBroadcasts > 0);
		TestTrue(TEXT("Reordered option pins follow the values' order"), SelectNode->GetInputPins()[0] == PinB && SelectNode->GetInputPins()[1] == PinA);
		CheckConnectionsAndSelection();

		GEditor->UndoTransaction();
		TestTrue(TEXT("Undo restores the options' original order"), SelectNode->GetOptions() == FOptions{ TEXT("A"), TEXT("B") });
		TestTrue(TEXT("Undo restores the pins' original order"), SelectNode->GetInputPins()[0] == PinA && SelectNode->GetInputPins()[1] == PinB);
		CheckConnectionsAndSelection();

		GEditor->RedoTransaction();
		TestTrue(TEXT("Redo restores the new option order"), SelectNode->GetOptions() == FOptions{ TEXT("B"), TEXT("A") });
		CheckConnectionsAndSelection();

		SelectNode->SetOptions({ TEXT("A"), TEXT("C"), TEXT("B") });
		TestTrue(TEXT("Adding an option while reordering keeps pins aligned"),
			SelectNode->GetInputPins()[0] == PinA && SelectNode->GetInputPins()[2] == PinB);
		CheckConnectionsAndSelection();
		SelectNode->SetOptions({ TEXT("B"), TEXT("A") });
		TestNull(TEXT("Removed options lose their pins"), SelectNode->GetInputPin("C"));
		CheckConnectionsAndSelection();

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSelectNodeEnumValueValidationTest, "VirtualProduction.MovieGraph.SelectNodeEnumValueValidationTest", (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));
	bool FSelectNodeEnumValueValidationTest::RunTest(const FString& Parameters)
	{
		UMovieGraphConfig* GraphConfig = CreateNewMovieGraphConfig("SelectNodeEnumValueValidationTest");
		UMovieGraphSelectNode* SelectNode = GraphConfig->ConstructRuntimeNode<UMovieGraphSelectNode>();
		if (!TestNotNull(TEXT("Select node is created"), SelectNode))
		{
			return false;
		}

		UEnum* ValueTypeEnum = NewObject<UEnum>();
		const FString EnumPrefix = ValueTypeEnum->GetName() + TEXT("::");
		TArray<TPair<FName, int64>> EnumValues = {
			{ FName(EnumPrefix + TEXT("NegativeTwo")), -2 },
			{ FName(EnumPrefix + TEXT("NegativeOne")), -1 },
			{ FName(EnumPrefix + TEXT("Zero")), 0 },
			{ FName(EnumPrefix + TEXT("MaximumByte")), 255 },
			{ FName(EnumPrefix + TEXT("Overflow")), 256 },
			{ FName(EnumPrefix + TEXT("LargerOverflow")), 512 },
			{ FName(EnumPrefix + TEXT("ReservedDefault")), 1 },
			{ FName(EnumPrefix + TEXT("ReservedSelection")), 2 }
		};
		if (!TestTrue(TEXT("Test enum is initialized"), ValueTypeEnum->SetEnums(
			EnumValues, UEnum::ECppForm::EnumClass, UEnum::EUnderlyingType::int16, EEnumFlags::None, UEnum::EAddMaxKeyIfMissing::No)))
		{
			return false;
		}
		ValueTypeEnum->SetMetaData(TEXT("DisplayName"), TEXT("Above byte range"), ValueTypeEnum->GetIndexByNameString(TEXT("Overflow")));
		ValueTypeEnum->SetMetaData(TEXT("DisplayName"), TEXT("dEfAuLt"), ValueTypeEnum->GetIndexByNameString(TEXT("ReservedDefault")));
		ValueTypeEnum->SetMetaData(TEXT("DisplayName"), TEXT("Selected Option"), ValueTypeEnum->GetIndexByNameString(TEXT("ReservedSelection")));

		using FOptions = TArray<FString>;
		const FOptions OriginalOptions = { TEXT("Zero"), TEXT("MaximumByte") };
		SelectNode->SetDataType(EMovieGraphValueType::Enum, ValueTypeEnum);
		SelectNode->SetOptions(OriginalOptions);
		TestTrue(TEXT("Enum options accept both byte-range endpoints"), SelectNode->GetOptions() == OriginalOptions);
		SelectNode->SetSelectedOption(TEXT("Zero"));
		TestEqual(TEXT("Zero can be selected"), SelectNode->GetSelectedOption(), FString(TEXT("Zero")));
		SelectNode->SetSelectedOption(TEXT("MaximumByte"));
		TestEqual(TEXT("255 can be selected"), SelectNode->GetSelectedOption(), FString(TEXT("MaximumByte")));
		const TArray<UMovieGraphPin*> OriginalPins = SelectNode->GetInputPins();

		for (const FString& InvalidValue : { FString(TEXT("NegativeTwo")), FString(TEXT("NegativeOne")), FString(TEXT("Overflow")),
			FString(TEXT("LargerOverflow")), FString(TEXT("Above byte range")), EnumPrefix + TEXT("Overflow") })
		{
			SelectNode->SetOptions({ TEXT("Zero"), InvalidValue });
			TestTrue(TEXT("Out-of-range enum options leave all values unchanged"), SelectNode->GetOptions() == OriginalOptions);
			TestTrue(TEXT("Out-of-range enum options leave all pins unchanged"), SelectNode->GetInputPins() == OriginalPins);
			SelectNode->SetSelectedOption(InvalidValue);
			TestEqual(TEXT("Out-of-range enum selections leave the selected value unchanged"), SelectNode->GetSelectedOption(), FString(TEXT("MaximumByte")));
		}

		for (const FString& ReservedValue : { FString(TEXT("ReservedDefault")), FString(TEXT("ReservedSelection")) })
		{
			SelectNode->SetOptions({ TEXT("Zero"), ReservedValue });
			TestTrue(TEXT("Reserved enum display names leave all values unchanged"), SelectNode->GetOptions() == OriginalOptions);
			TestTrue(TEXT("Reserved enum display names leave all pins unchanged"), SelectNode->GetInputPins() == OriginalPins);
		}

		// Options are pin labels and are returned as enumerator names, so a combination of flags (which has no name) isn't a valid option
		UEnum* FlagsEnum = NewObject<UEnum>();
		const FString FlagsPrefix = FlagsEnum->GetName() + TEXT("::");
		TArray<TPair<FName, int64>> FlagValues = {
			{ FName(FlagsPrefix + TEXT("FlagA")), 1 },
			{ FName(FlagsPrefix + TEXT("FlagB")), 2 },
			{ FName(FlagsPrefix + TEXT("FlagC")), 4 }
		};
		if (!TestTrue(TEXT("Test flags enum is initialized"), FlagsEnum->SetEnums(
			FlagValues, UEnum::ECppForm::EnumClass, UEnum::EUnderlyingType::uint8, EEnumFlags::Flags, UEnum::EAddMaxKeyIfMissing::No)))
		{
			return false;
		}

		const FOptions OriginalFlagOptions = { TEXT("FlagA"), TEXT("FlagB") };
		SelectNode->SetDataType(EMovieGraphValueType::Enum, FlagsEnum);
		SelectNode->SetOptions({ TEXT("FlagA"), TEXT("2") });
		TestTrue(TEXT("A single flag is a valid option, by name or by value"), SelectNode->GetOptions() == OriginalFlagOptions);
		SelectNode->SetSelectedOption(TEXT("FlagB"));
		TestEqual(TEXT("A single flag can be selected"), SelectNode->GetSelectedOption(), FString(TEXT("FlagB")));
		const TArray<UMovieGraphPin*> OriginalFlagPins = SelectNode->GetInputPins();

		for (const FString& InvalidValue : { FString(TEXT("FlagA | FlagB")), FString(TEXT("3")), FString(), FString(TEXT("|")), FString(TEXT("FlagA |")) })
		{
			SelectNode->SetOptions({ TEXT("FlagA"), InvalidValue });
			TestTrue(TEXT("Combinations of flags leave all values unchanged"), SelectNode->GetOptions() == OriginalFlagOptions);
			TestTrue(TEXT("Combinations of flags leave all pins unchanged"), SelectNode->GetInputPins() == OriginalFlagPins);
			SelectNode->SetSelectedOption(InvalidValue);
			TestEqual(TEXT("Combinations of flags leave the selected value unchanged"), SelectNode->GetSelectedOption(), FString(TEXT("FlagB")));
		}

		return true;
	}

	/**
	* 1) Connect a Global Output Settings node to the Globals output, and leave a Warm Up node disconnected
	* 2) Verify the topology lists the graph, its branches, the Inputs and Outputs nodes, and both nodes
	* 3) Verify only the disconnected node is marked as disconnected, and the Globals pin lists its connection
	*/
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGraphTopologyTest, "VirtualProduction.MovieGraph.GraphTopologyTest", (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));
	bool FGraphTopologyTest::RunTest(const FString& Parameters)
	{
		SetupTest(this);

		UMovieGraphConfig* GraphConfig = CreateNewMovieGraphConfig("GraphTopologyTest");
		if (!GraphConfig)
		{
			AddError(TEXT("Unable to create the graph config."));
			return false;
		}

		UMovieGraphNode* ConnectedNode = GraphConfig->ConstructRuntimeNode<UMovieGraphGlobalOutputSettingNode>();
		UMovieGraphNode* DisconnectedNode = GraphConfig->ConstructRuntimeNode<UMovieGraphWarmUpSettingNode>();
		if (!ConnectedNode || !DisconnectedNode)
		{
			AddError(TEXT("Unable to create the nodes."));
			return false;
		}

		GraphConfig->AddLabeledEdge(ConnectedNode, FName(), GraphConfig->GetOutputNode(), "Globals");

		const FString Topology = GraphConfig->GetGraphTopology();
		TArray<FString> Lines;
		Topology.ParseIntoArrayLines(Lines, /*bCullEmpty=*/ false);

		const auto FindNodeLine = [&Lines](const UMovieGraphNode* InNode) -> const FString*
		{
			const FString ObjectNameToken = FString::Printf(TEXT("{%s}"), *InNode->GetName());
			return Lines.FindByPredicate([&ObjectNameToken](const FString& Line)
			{
				return Line.StartsWith(TEXT("[")) && Line.Contains(ObjectNameToken);
			});
		};

		TestTrue(TEXT("Topology starts with the graph path"), Topology.StartsWith(FString::Printf(TEXT("Graph: %s"), *GraphConfig->GetPathName())));
		TestTrue(TEXT("Topology lists the branches"), Lines.Contains(TEXT("Branches: Globals")));
		TestNotNull(TEXT("Topology lists the Inputs node"), FindNodeLine(GraphConfig->GetInputNode()));

		const FString* OutputNodeLine = FindNodeLine(GraphConfig->GetOutputNode());
		const FString* ConnectedNodeLine = FindNodeLine(ConnectedNode);
		const FString* DisconnectedNodeLine = FindNodeLine(DisconnectedNode);
		if (!OutputNodeLine || !ConnectedNodeLine || !DisconnectedNodeLine)
		{
			AddError(FString::Printf(TEXT("Topology is missing a node:\n%s"), *Topology));
			return false;
		}

		TestFalse(TEXT("Outputs node is not marked as disconnected"), OutputNodeLine->Contains(TEXT("[DISCONNECTED FROM OUTPUT]")));
		TestFalse(TEXT("Connected node is not marked as disconnected"), ConnectedNodeLine->Contains(TEXT("[DISCONNECTED FROM OUTPUT]")));
		TestTrue(TEXT("Disconnected node is marked as disconnected"), DisconnectedNodeLine->Contains(TEXT("[DISCONNECTED FROM OUTPUT]")));
		TestTrue(TEXT("Node line includes the node's class"), ConnectedNodeLine->Contains(UMovieGraphGlobalOutputSettingNode::StaticClass()->GetPathName()));

		const FString ExpectedGlobalsPinLine = FString::Printf(TEXT("    Globals <- [%s] {%s}.(default)"),
			*ConnectedNode->GetNodeTitle().ToString(), *ConnectedNode->GetName());
		TestTrue(TEXT("Globals pin lists its connection"), Lines.Contains(ExpectedGlobalsPinLine));

		FString ExpectedTopologyWithoutTitles = Topology;
		for (const UMovieGraphNode* Node : { GraphConfig->GetInputNode(), GraphConfig->GetOutputNode(), ConnectedNode, DisconnectedNode })
		{
			const FString TitlePrefix = FString::Printf(TEXT("[%s] "), *Node->GetNodeTitle().ToString());
			ExpectedTopologyWithoutTitles.ReplaceInline(*TitlePrefix, TEXT(""), ESearchCase::CaseSensitive);
		}
		TestEqual(TEXT("Omitting node titles preserves all other topology information"),
			GraphConfig->GetGraphTopology(/*bIncludeNodeTitles=*/ false), ExpectedTopologyWithoutTitles);

		return true;
	}

	/**
	* 1) Put a Deferred Renderer (4 spatial samples), a Path Tracer (64 spatial samples) and a Panoramic Renderer (2 spatial samples) in the
	*    same render layer branch
	* 2) Resolve the metadata and {ss_count} token for each renderer's layer
	* 3) Verify each layer gets its own renderer's values, no metadata from the other renderers (or from renderer CDOs), and that tokens only
	*    provided by another renderer still resolve
	*/
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FResolveRenderLayerMetadataTest, "VirtualProduction.MovieGraph.ResolveRenderLayerMetadataTest", (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));
	bool FResolveRenderLayerMetadataTest::RunTest(const FString& Parameters)
	{
		SetupTest(this);

		UMovieGraphConfig* GraphConfig = CreateNewMovieGraphConfig("ResolveRenderLayerMetadataTest");
		const UMovieGraphInput* LayerInput = GraphConfig ? GraphConfig->AddInput() : nullptr;
		const UMovieGraphOutput* LayerOutput = GraphConfig ? GraphConfig->AddOutput() : nullptr;
		UMovieGraphDeferredRenderPassNode* DeferredNode = GraphConfig ? GraphConfig->ConstructRuntimeNode<UMovieGraphDeferredRenderPassNode>() : nullptr;
		UMovieGraphPathTracerRenderPassNode* PathTracerNode = GraphConfig ? GraphConfig->ConstructRuntimeNode<UMovieGraphPathTracerRenderPassNode>() : nullptr;
		UMovieGraphDeferredPanoramicNode* PanoramicNode = GraphConfig ? GraphConfig->ConstructRuntimeNode<UMovieGraphDeferredPanoramicNode>() : nullptr;
		if (!LayerInput || !LayerOutput || !DeferredNode || !PathTracerNode || !PanoramicNode)
		{
			AddError(TEXT("Unable to create the graph config, its render layer branch, or the renderer nodes."));
			return false;
		}

		DeferredNode->bOverride_SpatialSampleCount = true;
		DeferredNode->SpatialSampleCount = 4;
		PathTracerNode->bOverride_SpatialSampleCount = true;
		PathTracerNode->SpatialSampleCount = 64;
		PanoramicNode->bOverride_SpatialSampleCount = true;
		PanoramicNode->SpatialSampleCount = 2;

		const FName LayerBranchName(LayerOutput->GetMemberName());
		GraphConfig->AddLabeledEdge(GraphConfig->GetInputNode(), FName(LayerInput->GetMemberName()), DeferredNode, FName());
		GraphConfig->AddLabeledEdge(DeferredNode, FName(), PathTracerNode, FName());
		GraphConfig->AddLabeledEdge(PathTracerNode, FName(), PanoramicNode, FName());
		GraphConfig->AddLabeledEdge(PanoramicNode, FName(), GraphConfig->GetOutputNode(), LayerBranchName);

		FMovieGraphTraversalContext TraversalContext;
		TraversalContext.RootGraph = GraphConfig;
		FString FlattenError;
		UMovieGraphEvaluatedConfig* EvaluatedConfig = GraphConfig->CreateFlattenedGraph(TraversalContext, FlattenError);
		if (!EvaluatedConfig)
		{
			AddError(FString::Printf(TEXT("Unable to flatten the graph: %s"), *FlattenError));
			return false;
		}

		const auto ResolveForRenderer = [this, EvaluatedConfig, &LayerBranchName](const UMovieGraphRenderPassNode* InRenderPassNode, const FString& InExpectedSampleCount,
			const FString& InForeignMetadataKey, const FString& InForeignToken)
		{
			FMovieGraphFilenameResolveParams ResolveParams;
			ResolveParams.EvaluatedConfig = EvaluatedConfig;
			ResolveParams.RenderDataIdentifier = FMovieGraphRenderDataIdentifier(LayerBranchName, TEXT("Layer"), InRenderPassNode->GetRendererName(), TEXT("beauty"), TEXT("Camera"));

			FMovieGraphResolveArgs ResolveArgs;
			const FString ResolvedSampleCount = UMovieGraphBlueprintLibrary::ResolveFormatArguments(TEXT("{ss_count}"), ResolveParams, ResolveArgs);
			const FString MetadataPrefix = UE::MoviePipeline::GetMetadataPrefixPath(ResolveParams.RenderDataIdentifier);
			const FString* SampleCountMetadata = ResolveArgs.FileMetadata.Find(MetadataPrefix + TEXT("/spatialSampleCount"));
			const FString SampleCountMetadataValue = SampleCountMetadata ? *SampleCountMetadata : FString();

			const FString& RendererName = ResolveParams.RenderDataIdentifier.RendererName;
			TestEqual(FString::Printf(TEXT("%s layer resolves {ss_count} from its own renderer"), *RendererName), ResolvedSampleCount, InExpectedSampleCount);
			TestEqual(FString::Printf(TEXT("%s layer writes spatialSampleCount from its own renderer"), *RendererName), SampleCountMetadataValue, InExpectedSampleCount);
			TestFalse(FString::Printf(TEXT("%s layer has no metadata from another renderer"), *RendererName), ResolveArgs.FileMetadata.Contains(MetadataPrefix + InForeignMetadataKey));

			FMovieGraphResolveArgs ForeignTokenResolveArgs;
			const FString ResolvedForeignToken = UMovieGraphBlueprintLibrary::ResolveFormatArguments(InForeignToken, ResolveParams, ForeignTokenResolveArgs);
			TestFalse(FString::Printf(TEXT("%s layer resolves %s, which only another renderer provides"), *RendererName, *InForeignToken), ResolvedForeignToken.Contains(TEXT("{")));
		};

		ResolveForRenderer(DeferredNode, TEXT("4"), TEXT("/seedOffset"), TEXT("{path_tracer_seed_offset}"));
		ResolveForRenderer(PathTracerNode, TEXT("64"), TEXT("/aaMethod"), TEXT("{aaMethod}"));
		ResolveForRenderer(PanoramicNode, TEXT("2"), TEXT("/seedOffset"), TEXT("{overlap_percentage}"));

		return true;
	}
}
