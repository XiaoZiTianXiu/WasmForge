// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PCGEditorScriptingLibrary.h"
#include "PCGEditorSubsystem.h"
#include "PCGGraph.h"
#include "PCGNode.h"
#include "PCGPin.h"
#include "PCGSettings.h"
#include "Elements/PCGAttributeNoise.h"
#include "Misc/AutomationTest.h"
#include "Tests/PCGEditorScriptingTestFixture.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace NodesTestHelpers
{
	// Node type used for tests that need a stable AICallable node and pin shape.
	const TCHAR* const TestNodeType = TEXT("Attribute Noise");
}

BEGIN_DEFINE_SPEC(FPCGEditorScriptingNodesSpec, "Plugins.PCG.Editor.Scripting.Nodes", PCGEditorScriptingTest::Flags)
	PCG_TEST_EXCEPTION_HELPERS()

	TStrongObjectPtr<UPCGGraph> Graph;
END_DEFINE_SPEC(FPCGEditorScriptingNodesSpec)

void FPCGEditorScriptingNodesSpec::Define()
{
	BeforeEach([this]()
	{
		ExceptionHandler = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
		Graph.Reset(PCGEditorScriptingTest::MakeTransientGraph());
	});

	AfterEach([this]()
	{
		Graph.Reset();
		if (ExceptionHandler.IsValid())
		{
			ExpectNoException();
		}
	});

	Describe(TEXT("AddNode"), [this]()
	{
		It(TEXT("adds a node of the requested native type and applies JsonParams"), [this]()
		{
			UPCGNode* Node = nullptr;
			ExceptionHandler->CaptureErrorsIn([&]()
			{
				Node = PCGEditorScriptingTest::GetSubsystem().AddNode(Graph.Get(), NodesTestHelpers::TestNodeType, TEXT("N1"),
					TEXT("{\"NoiseMin\": 0.25, \"NoiseMax\": 0.75}"));
			});
			TestNotNull(TEXT("Node added"), Node);
			if (Node == nullptr)
			{
				return;
			}
			TestTrue(TEXT("Graph contains node"), Graph->GetNodes().Contains(Node));

			const UPCGAttributeNoiseSettings* Settings =
				Cast<UPCGAttributeNoiseSettings>(Node->GetSettings());
			TestNotNull(TEXT("Attribute Noise settings"), Settings);
			if (Settings == nullptr)
			{
				return;
			}

			{
				TestEqual(TEXT("NoiseMin applied"), Settings->NoiseMin, 0.25f);
				TestEqual(TEXT("NoiseMax applied"), Settings->NoiseMax, 0.75f);
			}
		});

		It(TEXT("rejects an unknown native type"), [this]()
		{
			UPCGNode* Node = nullptr;
			ExceptionHandler->CaptureErrorsIn([&]()
			{
				Node = PCGEditorScriptingTest::GetSubsystem().AddNode(Graph.Get(), TEXT("NotARealNode"), TEXT("N1"));
			});
			TestNull(TEXT("Unknown type yields no node"), Node);
			ExpectExceptionContains(TEXT("does not exist"));
		});
	});

	Describe(TEXT("AddSubgraphNode"), [this]()
	{
		It(TEXT("wraps another UPCGGraph as a subgraph node"), [this]()
		{
			UPCGGraph* Sub = PCGEditorScriptingTest::MakeTransientGraph(TEXT("SubGraph"));
			UPCGNode* Node = nullptr;
			ExceptionHandler->CaptureErrorsIn([&]()
			{
				Node = PCGEditorScriptingTest::GetSubsystem().AddSubgraphNode(Graph.Get(), Sub, TEXT("S1"));
			});
			TestNotNull(TEXT("Subgraph node added"), Node);
			if (Node == nullptr)
			{
				return;
			}

			{
				TestTrue(TEXT("Graph contains subgraph node"), Graph->GetNodes().Contains(Node));
			}
		});
	});

	Describe(TEXT("UpdateNode"), [this]()
	{
		It(TEXT("updates the node title and applies JsonParams"), [this]()
		{
			UPCGSettings* IgnoredDefaults = nullptr;
			UPCGNode* Node = Graph->AddNodeOfType(UPCGAttributeNoiseSettings::StaticClass(), IgnoredDefaults);
			TestNotNull(TEXT("Seed node"), Node);
			if (Node == nullptr)
			{
				return;
			}

			ExceptionHandler->CaptureErrorsIn([&]()
			{
				PCGEditorScriptingTest::GetSubsystem().UpdateNode(Node,
					TEXT("{\"NoiseMin\": 0.1, \"bClampResult\": true}"), TEXT("New Title"));
			});

			TestEqual(TEXT("Title applied"), Node->NodeTitle, FName(TEXT("New Title")));

			const UPCGAttributeNoiseSettings* Settings =
				Cast<UPCGAttributeNoiseSettings>(Node->GetSettings());
			TestNotNull(TEXT("Attribute Noise settings"), Settings);
			if (Settings == nullptr)
			{
				return;
			}

			{
				TestEqual(TEXT("NoiseMin applied"), Settings->NoiseMin, 0.1f);
				TestTrue(TEXT("bClampResult applied"), Settings->bClampResult);
			}
		});

		It(TEXT("rejects malformed JsonParams"), [this]()
		{
			UPCGSettings* IgnoredDefaults = nullptr;
			UPCGNode* Node = Graph->AddNodeOfType(UPCGAttributeNoiseSettings::StaticClass(), IgnoredDefaults);
			TestNotNull(TEXT("Seed node"), Node);
			if (Node == nullptr)
			{
				return;
			}

			ExceptionHandler->CaptureErrorsIn([&]()
			{
				PCGEditorScriptingTest::GetSubsystem().UpdateNode(Node, TEXT("{not json"), TEXT(""));
			});

			TestTrue(TEXT("Reports the parse failure"), ExceptionHandler->GetException().Contains(TEXT("is not a JSON object")));
			ExpectExceptionContains(TEXT("Could not set params on node"));
		});

		It(TEXT("rejects valid JSON that names a non-existent setting"), [this]()
		{
			/* Two errors fire: SetObjectProperties raises naming the unknown key, then
			 * UpdateNode wraps with its own "Could not set params on node" message.
			 */
			UPCGSettings* IgnoredDefaults = nullptr;
			UPCGNode* Node = Graph->AddNodeOfType(UPCGAttributeNoiseSettings::StaticClass(), IgnoredDefaults);
			TestNotNull(TEXT("Seed node"), Node);
			if (Node == nullptr)
			{
				return;
			}

			ExceptionHandler->CaptureErrorsIn([&]()
			{
				PCGEditorScriptingTest::GetSubsystem().UpdateNode(Node,
					TEXT("{\"NotARealSetting\": 42}"), TEXT(""));
			});

			const FString Exception = ExceptionHandler->GetException();
			TestTrue(TEXT("Reports the rejected setting"), Exception.Contains(TEXT("could not be set")));
			TestTrue(TEXT("Reports the node update failure"), Exception.Contains(TEXT("Could not set params on node")));
			ExpectExceptionContains(TEXT("NotARealSetting"));
		});
	});

	Describe(TEXT("SetNodeComment"), [this]()
	{
		It(TEXT("sets the comment text on the node"), [this]()
		{
			UPCGSettings* IgnoredDefaults = nullptr;
			UPCGNode* Node = Graph->AddNodeOfType(UPCGAttributeNoiseSettings::StaticClass(), IgnoredDefaults);
			TestNotNull(TEXT("Seed node"), Node);
			if (Node == nullptr)
			{
				return;
			}

			ExceptionHandler->CaptureErrorsIn([&]()
			{
				PCGEditorScriptingTest::GetSubsystem().SetNodeComment(Node, TEXT("hi"));
			});

			TestEqual(TEXT("Comment applied"), Node->NodeComment, TEXT("hi"));
		});
	});

	Describe(TEXT("GetNodeInfo"), [this]()
	{
		It(TEXT("returns the node's name"), [this]()
		{
			UPCGSettings* IgnoredDefaults = nullptr;
			UPCGNode* Node = Graph->AddNodeOfType(UPCGAttributeNoiseSettings::StaticClass(), IgnoredDefaults);
			TestNotNull(TEXT("Seed node"), Node);
			if (Node == nullptr)
			{
				return;
			}
			Node->Rename(TEXT("N1"));

			FPCGNodeInfo Info;
			ExceptionHandler->CaptureErrorsIn([&]()
			{
				Info = PCGEditorScriptingTest::GetSubsystem().GetNodeInfo(Node);
			});
			TestEqual(TEXT("Node name"), Info.Name, TEXT("N1"));
		});
	});

	Describe(TEXT("RepositionNode"), [this]()
	{
		It(TEXT("updates the node position"), [this]()
		{
			UPCGSettings* IgnoredDefaults = nullptr;
			UPCGNode* Node = Graph->AddNodeOfType(UPCGAttributeNoiseSettings::StaticClass(), IgnoredDefaults);
			TestNotNull(TEXT("Seed node"), Node);
			if (Node == nullptr)
			{
				return;
			}

			ExceptionHandler->CaptureErrorsIn([&]()
			{
				PCGEditorScriptingTest::GetSubsystem().RepositionNode(Node, 7, 11);
			});

			int32 X = 0, Y = 0;
			Node->GetNodePosition(X, Y);
			TestEqual(TEXT("Position X"), X, 7);
			TestEqual(TEXT("Position Y"), Y, 11);
		});
	});

	Describe(TEXT("RemoveNode"), [this]()
	{
		It(TEXT("removes the node from the graph"), [this]()
		{
			UPCGSettings* IgnoredDefaults = nullptr;
			UPCGNode* Node = Graph->AddNodeOfType(UPCGAttributeNoiseSettings::StaticClass(), IgnoredDefaults);
			TestNotNull(TEXT("Seed node"), Node);
			if (Node == nullptr)
			{
				return;
			}

			ExceptionHandler->CaptureErrorsIn([&]()
			{
				PCGEditorScriptingTest::GetSubsystem().RemoveNode(Graph.Get(), Node);
			});

			TestFalse(TEXT("Graph no longer contains the node"), Graph->GetNodes().Contains(Node));
		});

		It(TEXT("rejects a node from a different graph"), [this]()
		{
			UPCGGraph* OtherGraph = PCGEditorScriptingTest::MakeTransientGraph();
			UPCGSettings* IgnoredDefaults = nullptr;
			UPCGNode* Foreign = OtherGraph->AddNodeOfType(UPCGAttributeNoiseSettings::StaticClass(), IgnoredDefaults);
			TestNotNull(TEXT("Foreign node added"), Foreign);
			if (Foreign == nullptr)
			{
				return;
			}

			ExceptionHandler->CaptureErrorsIn([&]()
			{
				PCGEditorScriptingTest::GetSubsystem().RemoveNode(Graph.Get(), Foreign);
			});

			ExpectExceptionContains(TEXT("should belong to the Graph"));
			TestTrue(TEXT("Foreign node still on its own graph"),
				OtherGraph->GetNodes().Contains(Foreign));
		});
	});

	Describe(TEXT("ConnectNodePins / DisconnectNodePins"), [this]()
	{
		It(TEXT("connects then disconnects a self-compatible node pair"), [this]()
		{
			UPCGSettings* IgnoredA = nullptr;
			UPCGSettings* IgnoredB = nullptr;
			UPCGNode* From = Graph->AddNodeOfType(UPCGAttributeNoiseSettings::StaticClass(), IgnoredA);
			UPCGNode* To = Graph->AddNodeOfType(UPCGAttributeNoiseSettings::StaticClass(), IgnoredB);
			TestNotNull(TEXT("From added"), From);
			if (From == nullptr)
			{
				return;
			}

			TestNotNull(TEXT("To added"), To);
			if (From == nullptr || To == nullptr)
			{
				return;
			}

			TArray<FPCGPinProperties> Outputs = From->OutputPinProperties();
			TArray<FPCGPinProperties> Inputs = To->InputPinProperties();
			if (!TestTrue(TEXT("From has output pins"), Outputs.Num() > 0) ||
				!TestTrue(TEXT("To has input pins"), Inputs.Num() > 0))
			{
				return;
			}
			const FString OutLabel = Outputs[0].Label.ToString();
			const FString InLabel = Inputs[0].Label.ToString();

			ExceptionHandler->CaptureErrorsIn([&]()
			{
				PCGEditorScriptingTest::GetSubsystem().ConnectNodePins(From, OutLabel, To, InLabel);
			});

			const UPCGPin* DestPin = To->GetInputPin(Inputs[0].Label);
			TestTrue(TEXT("Destination pin reports connected after Connect"),
				DestPin && DestPin->IsConnected());

			ExceptionHandler->CaptureErrorsIn([&]()
			{
				PCGEditorScriptingTest::GetSubsystem().DisconnectNodePins(From, OutLabel, To, InLabel);
			});

			TestFalse(TEXT("Destination pin no longer connected after Disconnect"),
				DestPin && DestPin->IsConnected());
		});

		It(TEXT("rejects connecting nodes that live on different graphs"), [this]()
		{
			UPCGGraph* OtherGraph = PCGEditorScriptingTest::MakeTransientGraph();
			UPCGSettings* IgnoredA = nullptr;
			UPCGSettings* IgnoredB = nullptr;
			UPCGNode* From = Graph->AddNodeOfType(UPCGAttributeNoiseSettings::StaticClass(), IgnoredA);
			UPCGNode* To = OtherGraph->AddNodeOfType(UPCGAttributeNoiseSettings::StaticClass(), IgnoredB);
			TestNotNull(TEXT("From added"), From);
			if (From == nullptr)
			{
				return;
			}

			TestNotNull(TEXT("To added"), To);
			if (From == nullptr || To == nullptr)
			{
				return;
			}

			TArray<UPCGNode*> Added;
			ExceptionHandler->CaptureErrorsIn([&]()
			{
				Added = PCGEditorScriptingTest::GetSubsystem().ConnectNodePins(From,
					From->OutputPinProperties()[0].Label.ToString(), To,
					To->InputPinProperties()[0].Label.ToString());
			});
			TestEqual(TEXT("ConnectNodePins returns no nodes"), Added.Num(), 0);
			ExpectExceptionContains(TEXT("should belong to the same graph"));
		});
	});

	Describe(TEXT("ListNativeNodes"), [this]()
	{
		It(TEXT("returns names that resolve to non-null PCG settings classes"), [this]()
		{
			TArray<FString> Nodes;
			ExceptionHandler->CaptureErrorsIn([&]()
			{
				Nodes = PCGEditorScriptingTest::GetSubsystem().ListNativeNodes();
			});

			const TMap<FName, UPCGSettings*>& Map =
				PCGEditorScripting::Graph::GetNodeNameToSettingsMap();
			TestEqual(TEXT("All-list size matches registry size"), Nodes.Num(), Map.Num());
			for (const FString& Name : Nodes)
			{
				UPCGSettings* const* Found = Map.Find(FName(*Name));
				TestNotNull(*FString::Printf(TEXT("'%s' present in node map"), *Name), Found);
				if (Found == nullptr)
				{
					return;
				}

				{
					TestNotNull(*FString::Printf(TEXT("'%s' settings non-null"), *Name), *Found);
				}
			}
		});
	});

	Describe(TEXT("GetNativeNodeSchema"), [this]()
	{
		It(TEXT("returns the requested node's name"), [this]()
		{
			FPCGNativeNodeSchema Schema;
			ExceptionHandler->CaptureErrorsIn([&]()
			{
				Schema = PCGEditorScriptingTest::GetSubsystem().GetNativeNodeSchema(NodesTestHelpers::TestNodeType);
			});
			TestEqual(TEXT("Schema name"), Schema.Name, FString(NodesTestHelpers::TestNodeType));
		});

		It(TEXT("rejects an unknown node type"), [this]()
		{
			FPCGNativeNodeSchema Schema;
			ExceptionHandler->CaptureErrorsIn([&]()
			{
				Schema = PCGEditorScriptingTest::GetSubsystem().GetNativeNodeSchema(TEXT("NotARealNode"));
			});
			TestEqual(TEXT("Unknown name yields empty schema"), Schema.Name, FString());
			ExpectExceptionContains(TEXT("not in available nodes"));
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
