// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieGraphEditorTestUtilities.h"

#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphNode.h"
#include "Graph/MovieGraphPin.h"
#include "Graph/Nodes/MovieGraphCollectionNode.h"
#include "Graph/Nodes/MovieGraphModifierNode.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::MovieGraph::Private::Tests
{
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphAddLabeledEdgeTest, "VirtualProduction.MovieGraph.AddLabeledEdge", (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter));
	bool FMovieGraphAddLabeledEdgeTest::RunTest(const FString& Parameters)
	{
		UMovieGraphConfig* GraphConfig = CreateNewMovieGraphConfig("AddLabeledEdgeTest");
		UMovieGraphCollectionNode* CollectionNode = GraphConfig->ConstructRuntimeNode<UMovieGraphCollectionNode>();
		UMovieGraphModifierNode* ModifierNode = GraphConfig->ConstructRuntimeNode<UMovieGraphModifierNode>();
		if (!TestNotNull(TEXT("Collection node is created"), CollectionNode) || !TestNotNull(TEXT("Modifier node is created"), ModifierNode))
		{
			return false;
		}

		UMovieGraphPin* OutputPin = CollectionNode->GetOutputPin(NAME_None);
		UMovieGraphPin* InputPin = ModifierNode->GetInputPin(NAME_None);
		if (!TestNotNull(TEXT("Unlabeled output pin"), OutputPin) || !TestNotNull(TEXT("Unlabeled input pin"), InputPin))
		{
			return false;
		}

		// The first call for a pin pair used to return false because nothing was disconnected.
		TestTrue(TEXT("The first call for a pin pair returns true"), GraphConfig->AddLabeledEdge(CollectionNode, NAME_None, ModifierNode, NAME_None));
		TestTrue(TEXT("The first call connects the pins"), OutputPin->GetAllConnectedPins().Contains(InputPin));

		TestTrue(TEXT("Repeating the call returns true"), GraphConfig->AddLabeledEdge(CollectionNode, NAME_None, ModifierNode, NAME_None));
		TestEqual(TEXT("Repeating the call leaves one edge on the output pin"), OutputPin->EdgeCount(), 1);
		TestEqual(TEXT("Repeating the call leaves one edge on the input pin"), InputPin->EdgeCount(), 1);

		// Python passes '' for an unlabeled pin as an empty FName.
		TestTrue(TEXT("An empty label finds the unlabeled pins"), GraphConfig->AddLabeledEdge(CollectionNode, FName(TEXT("")), ModifierNode, FName(TEXT(""))));
		TestTrue(TEXT("The pins stay connected"), OutputPin->GetAllConnectedPins().Contains(InputPin));

		AddExpectedError(TEXT("does not have a pin with the label"), EAutomationExpectedErrorFlags::Contains, 1);
		// Native errors can also emit a separate empty script stack, depending on the build settings.
		AddExpectedErrorPlain(TEXT("[Empty] (FFrame::GetScriptCallstack() called from native code)"), EAutomationExpectedErrorFlags::Contains, -1);
		TestFalse(TEXT("A missing pin label returns false"), GraphConfig->AddLabeledEdge(CollectionNode, NAME_None, ModifierNode, TEXT("NoSuchPin")));
		TestEqual(TEXT("A missing pin label adds no edge"), OutputPin->EdgeCount(), 1);

		return true;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
