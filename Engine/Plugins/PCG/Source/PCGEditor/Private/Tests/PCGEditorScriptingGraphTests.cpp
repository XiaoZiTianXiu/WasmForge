// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EdGraphNode_Comment.h"
#include "EdGraphSchema_K2.h"
#include "IAssetTools.h"
#include "PCGEditor.h"
#include "PCGEditorGraph.h"
#include "PCGEditorSubsystem.h"
#include "PCGEditorUtils.h"
#include "PCGGraph.h"
#include "PCGNode.h"
#include "PCGPin.h"
#include "PCGSettings.h"
#include "PCGSubgraph.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EdGraph/EdGraphNode.h"
#include "Elements/PCGAttributeNoise.h"
#include "Helpers/PCGSubgraphHelpers.h"
#include "Metadata/PCGMetadataCommon.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "StructUtils/PropertyBag.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Templates/SharedPointer.h"
#include "Tests/PCGEditorScriptingTestFixture.h"
#include "ToolsetRegistry/ToolsetRegistry.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/TextProperty.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace PCGEditorScriptingTest
{
	// Asset-path tests need named packages, but no mounted directories or saved files.
	class FScopedGraphTestPackage
	{
	public:
		explicit FScopedGraphTestPackage(const TCHAR* InAssetName)
			: AssetName(InAssetName)
			, Package(CreatePackage(*((TEXT("/Game/PCGGraphTest_") + FGuid::NewGuid().ToString(EGuidFormats::Digits)) / AssetName)))
		{
		}

		~FScopedGraphTestPackage()
		{
			if (UPCGGraph* Graph = FindObject<UPCGGraph>(Package.Get(), *AssetName))
			{
				FAssetRegistryModule::AssetDeleted(Graph);
				Graph->ClearFlags(RF_Public | RF_Standalone);
				Graph->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
			}

			FAssetRegistryModule::GetRegistry().RemovePath(Folder());
			Package->SetDirtyFlag(false);
			Package->SetFlags(RF_Transient);
		}

		FString Folder() const { return FPackageName::GetLongPackagePath(Package->GetName()); }
		FSoftObjectPath ObjectPath() const { return FSoftObjectPath(Package->GetName() + TEXT(".") + AssetName); }

		UPCGGraph* CreateGraph()
		{
			UPCGGraph* Graph = NewObject<UPCGGraph>(Package.Get(), FName(*AssetName), RF_Public | RF_Standalone | RF_Transactional);
			FAssetRegistryModule::AssetCreated(Graph);
			return Graph;
		}

	private:
		FString AssetName;
		TStrongObjectPtr<UPackage> Package;
	};
}

BEGIN_DEFINE_SPEC(FPCGEditorScriptingGraphSpec, "Plugins.PCG.Editor.Scripting.Graph", PCGEditorScriptingTest::Flags)
	PCG_TEST_EXCEPTION_HELPERS()
END_DEFINE_SPEC(FPCGEditorScriptingGraphSpec)

void FPCGEditorScriptingGraphSpec::Define()
{
	BeforeEach([this]()
	{
		ExceptionHandler = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
	});

	AfterEach([this]()
	{
		if (ExceptionHandler.IsValid())
		{
			ExpectNoException();
		}
	});

	Describe(TEXT("GraphEdgeScripting"), [this]()
	{
		It(TEXT("preserves Blueprint signatures and exposes boolean subsystem operations"), [this]()
		{
			for (FName FunctionName : {FName("ValidateEdge"), FName("TryAddEdge")})
			{
				const UFunction* GraphFunction = UPCGGraph::StaticClass()->FindFunctionByName(FunctionName);
				const UFunction* ScriptFunction = UPCGEditorSubsystem::StaticClass()->FindFunctionByName(FunctionName);
				TestNotNull(TEXT("Graph function"), GraphFunction);
				TestNotNull(TEXT("Subsystem function"), ScriptFunction);
				if (GraphFunction == nullptr || ScriptFunction == nullptr)
				{
					return;
				}

				TestTrue(TEXT("Graph function remains Blueprint callable"), GraphFunction->HasAnyFunctionFlags(FUNC_BlueprintCallable));
				TestTrue(TEXT("Graph function is hidden from Python"), GraphFunction->HasMetaData("ScriptNoExport"));
				TestNotNull(TEXT("Graph function still returns an enum"), CastField<FEnumProperty>(GraphFunction->GetReturnProperty()));
				TestNotNull(TEXT("Graph function retains its reason output"), FindFProperty<FTextProperty>(GraphFunction, "OutReason"));
				TestTrue(TEXT("Subsystem function is Python callable"), ScriptFunction->HasMetaData("PythonCallable"));
				TestNotNull(TEXT("Subsystem function returns a bool"), CastField<FBoolProperty>(ScriptFunction->GetReturnProperty()));
				TestNull(TEXT("Subsystem function has no reason output"), FindFProperty<FProperty>(ScriptFunction, "OutReason"));
			}
		});

		It(TEXT("validates without mutation and adds an edge idempotently without a result check"), [this]()
		{
			UPCGGraph* Graph = PCGEditorScriptingTest::MakeTransientGraph();
			UPCGAttributeNoiseSettings* Settings = nullptr;
			UPCGNode* From = Graph->AddNodeOfType(Settings);
			UPCGNode* To = Graph->AddNodeOfType(Settings);
			TestNotNull(TEXT("Source node"), From);
			TestNotNull(TEXT("Destination node"), To);
			if (From == nullptr || To == nullptr)
			{
				return;
			}

			UPCGEditorSubsystem& Subsystem = PCGEditorScriptingTest::GetSubsystem();
			TestTrue(TEXT("Valid connection"), Subsystem.ValidateEdge(From, "Out", To, "In"));
			TestTrue(TEXT("Validation leaves the graph unchanged"), Graph->GetAllEdges().IsEmpty());

			ExceptionHandler->CaptureErrorsIn([this, &Subsystem, From, To]()
			{
				TestTrue(TEXT("Addition succeeds"), Subsystem.TryAddEdge(From, "Out", To, "In"));
				TestTrue(TEXT("Duplicate succeeds"), Subsystem.TryAddEdge(From, "Out", To, "In"));
			});

			ExpectNoException();
			TestEqual(TEXT("Exactly one edge"), Graph->GetAllEdges().Num(), 1);
			TestFalse(TEXT("Reverse edge would create a cycle"), Subsystem.ValidateEdge(To, "Out", From, "In"));
		});

		It(TEXT("raises the rejection reason and preserves existing edges"), [this]()
		{
			UPCGGraph* Graph = PCGEditorScriptingTest::MakeTransientGraph();
			UPCGAttributeNoiseSettings* Settings = nullptr;
			UPCGNode* From = Graph->AddNodeOfType(Settings);
			UPCGNode* To = Graph->AddNodeOfType(Settings);
			TestNotNull(TEXT("Source node"), From);
			TestNotNull(TEXT("Destination node"), To);
			if (From == nullptr || To == nullptr)
			{
				return;
			}

			UPCGEditorSubsystem& Subsystem = PCGEditorScriptingTest::GetSubsystem();
			TestTrue(TEXT("Initial edge succeeds"), Subsystem.TryAddEdge(From, "Out", To, "In"));
			const TArray<UPCGEdge*> OriginalEdges = Graph->GetAllEdges();
			ExceptionHandler->CaptureErrorsIn([this, &Subsystem, From, To]()
			{
				TestFalse(TEXT("Rejected addition"), Subsystem.TryAddEdge(From, "Missing", To, "In"));
			});

			ExpectExceptionContains(TEXT("Missing"));
			TestTrue(TEXT("Rejected connection preserves edges"), Graph->GetAllEdges() == OriginalEdges);
		});

		It(TEXT("raises for invalid validation arguments"), [this]()
		{
			UPCGEditorSubsystem& Subsystem = PCGEditorScriptingTest::GetSubsystem();
			ExceptionHandler->CaptureErrorsIn([this, &Subsystem]()
			{
				TestFalse(TEXT("Invalid source"), Subsystem.ValidateEdge(nullptr, "Out", nullptr, "In"));
			});

			ExpectExceptionContains(TEXT("source node"));
		});
	});

	Describe(TEXT("AutomaticRegeneration"), [this]()
	{
		It(TEXT("defers ordinary graph edits without an open graph editor and resumes once"), [this]()
		{
			UPCGEditorSubsystem& Subsystem = PCGEditorScriptingTest::GetSubsystem();
			TStrongObjectPtr<UPCGGraph> Graph(PCGEditorScriptingTest::MakeTransientGraph());
			int32 NotificationCount = 0;
			const FDelegateHandle Handle = Graph->OnGraphChangedDelegate.AddLambda(
				[&NotificationCount](UPCGGraphInterface*, EPCGChangeType)
				{
					++NotificationCount;
				});

			TestFalse(TEXT("Initially running"), Subsystem.IsGraphAutomaticRegenerationPaused(Graph.Get()));
			Subsystem.SetGraphAutomaticRegenerationPaused(Graph.Get(), true);
			Subsystem.SetGraphAutomaticRegenerationPaused(Graph.Get(), true);
			TestTrue(TEXT("Toolbar state is paused"), Graph->NotificationsForEditorArePausedByUser());

			UPCGSettings* Settings = nullptr;
			UPCGNode* Node = Graph->AddNodeOfType(UPCGAttributeNoiseSettings::StaticClass(), Settings);
			TestNotNull(TEXT("Added node while paused"), Node);
			if (Node == nullptr)
			{
				Graph->OnGraphChangedDelegate.Remove(Handle);
				Subsystem.SetGraphAutomaticRegenerationPaused(Graph.Get(), false);
				return;
			}

			Graph->RemoveNode(Node);
			TestEqual(TEXT("Edits are deferred"), NotificationCount, 0);
			TestTrue(TEXT("Edits preserve pause state"), Subsystem.IsGraphAutomaticRegenerationPaused(Graph.Get()));

			Subsystem.SetGraphAutomaticRegenerationPaused(Graph.Get(), false);
			TestFalse(TEXT("Toolbar state is resumed"), Graph->NotificationsForEditorArePausedByUser());
			TestFalse(TEXT("Notifications are enabled"), Graph->AreNotificationsForEditorDisabled());
			TestEqual(TEXT("One accumulated notification"), NotificationCount, 1);

			Subsystem.SetGraphAutomaticRegenerationPaused(Graph.Get(), false);
			TestEqual(TEXT("Repeated resume has no effect"), NotificationCount, 1);

			Subsystem.SetGraphAutomaticRegenerationPaused(Graph.Get(), true);
			Graph->ForceNotificationForEditor(EPCGChangeType::ExternalModification);
			TestEqual(TEXT("Explicit force still broadcasts while paused"), NotificationCount, 2);
			TestTrue(TEXT("Explicit force preserves pause state"), Subsystem.IsGraphAutomaticRegenerationPaused(Graph.Get()));
			Subsystem.SetGraphAutomaticRegenerationPaused(Graph.Get(), false);
			Graph->OnGraphChangedDelegate.Remove(Handle);
		});

		It(TEXT("preserves other notification suppression and shares toolbar changes"), [this]()
		{
			UPCGEditorSubsystem& Subsystem = PCGEditorScriptingTest::GetSubsystem();
			TStrongObjectPtr<UPCGGraph> Graph(PCGEditorScriptingTest::MakeTransientGraph());
			Graph->DisableNotificationsForEditor();
			TestFalse(TEXT("Temporary suppression is not user pause"), Subsystem.IsGraphAutomaticRegenerationPaused(Graph.Get()));
			Subsystem.SetGraphAutomaticRegenerationPaused(Graph.Get(), false);
			TestTrue(TEXT("Resume preserves existing suppression"), Graph->AreNotificationsForEditorDisabled());

			Subsystem.SetGraphAutomaticRegenerationPaused(Graph.Get(), true);
			Subsystem.SetGraphAutomaticRegenerationPaused(Graph.Get(), false);
			TestTrue(TEXT("Pause and resume preserve existing suppression"), Graph->AreNotificationsForEditorDisabled());
			Graph->EnableNotificationsForEditor();
			TestFalse(TEXT("Suppression remains balanced"), Graph->AreNotificationsForEditorDisabled());

			Graph->ToggleUserPausedNotificationsForEditor();
			TestTrue(TEXT("Query sees toolbar pause"), Subsystem.IsGraphAutomaticRegenerationPaused(Graph.Get()));
			Subsystem.SetGraphAutomaticRegenerationPaused(Graph.Get(), false);
			TestFalse(TEXT("Scripting resumes toolbar pause"), Graph->NotificationsForEditorArePausedByUser());
		});

		It(TEXT("rejects a null graph when setting pause"), [this]()
		{
			ExceptionHandler->CaptureErrorsIn([]()
			{
				PCGEditorScriptingTest::GetSubsystem().SetGraphAutomaticRegenerationPaused(nullptr, true);
			});

			ExpectExceptionContains(TEXT("Graph not found"));
		});

		It(TEXT("rejects a null graph when querying pause"), [this]()
		{
			ExceptionHandler->CaptureErrorsIn([this]()
			{
				TestFalse(TEXT("Invalid graph returns false"), PCGEditorScriptingTest::GetSubsystem().IsGraphAutomaticRegenerationPaused(nullptr));
			});

			ExpectExceptionContains(TEXT("Graph not found"));
		});
	});

	Describe(TEXT("SubsystemIntegration"), [this]()
	{
		It(TEXT("resolves the live subsystem and executes registered tools"), [this]()
		{
			UPCGEditorSubsystem& Subsystem = PCGEditorScriptingTest::GetSubsystem();
			TestTrue(TEXT("Uses instance dispatch"), Subsystem.UsesInstanceDispatch());
			TestEqual(TEXT("Dispatch target"), Subsystem.ResolveToolDispatchTarget(), static_cast<UObject*>(&Subsystem));

			UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
			TestNotNull(TEXT("Registry"), Registry);
			if (Registry == nullptr)
			{
				return;
			}

			TFuture<TValueOrError<FString, FString>> Result = Registry->ExecuteTool(
				UE::ToolsetRegistry::FToolDescriptor{TEXT("PCGEditor.PCGEditorSubsystem"), TEXT("ListNativeNodes")}, TEXT("{}"));
			TestTrue(TEXT("Read operation completes synchronously"), Result.IsReady());
			if (!Result.IsReady())
			{
				return;
			}

			TValueOrError<FString, FString> Value = Result.Get();
			TestTrue(TEXT("Registry dispatch succeeds"), Value.HasValue());
			if (Value.HasValue())
			{
				TestTrue(TEXT("Returns node catalogue"), Value.GetValue().Contains(TEXT("Attribute Noise")));
			}
		});


		It(TEXT("preserves legacy MCP dispatch when the adapter plugin is loaded"), [this]()
		{
			if (!FModuleManager::Get().IsModuleLoaded(TEXT("PCGToolset")))
			{
				AddInfo(TEXT("PCGToolset is not loaded; canonical subsystem tests run independently."));
				return;
			}

			UClass* AdapterClass = FindObject<UClass>(nullptr, TEXT("/Script/PCGToolset.PCGToolset"));
			TestNotNull(TEXT("Adapter class"), AdapterClass);
			if (AdapterClass == nullptr)
			{
				return;
			}

			UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
			TestNotNull(TEXT("Registry"), Registry);
			if (Registry == nullptr)
			{
				return;
			}

			TFuture<TValueOrError<FString, FString>> Result = Registry->ExecuteTool(
				UE::ToolsetRegistry::FToolDescriptor{TEXT("PCGToolset.PCGToolset"), TEXT("ListNativeNodes")}, TEXT("{}"));
			TestTrue(TEXT("Adapter call completes"), Result.IsReady());
			if (!Result.IsReady())
			{
				return;
			}

			TValueOrError<FString, FString> Value = Result.Get();
			TestTrue(TEXT("Adapter dispatch succeeds"), Value.HasValue());
			if (Value.HasValue())
			{
				TestTrue(TEXT("Adapter returns node catalogue"), Value.GetValue().Contains(TEXT("Attribute Noise")));
			}

			const UFunction* Function = AdapterClass->FindFunctionByName(TEXT("ListNativeNodes"));
			TestNotNull(TEXT("Adapter function"), Function);
			if (Function == nullptr)
			{
				return;
			}

			TestFalse(TEXT("Adapter is not exposed to Python"), Function->HasMetaData(TEXT("PythonCallable")));
			TestTrue(TEXT("Adapter remains an MCP tool"), Function->HasMetaData(TEXT("AICallable")));
		});

		It(TEXT("keeps execution messages internal to Blueprint while retaining async Value"), [this]()
		{
			UScriptStruct* MessageType = FPCGNodeExecutionMessage::StaticStruct();
			TestFalse(TEXT("Hidden from Blueprint variable selection"), UEdGraphSchema_K2::IsAllowableBlueprintVariableType(MessageType, false));
			TestTrue(TEXT("Allowed for internal Blueprint use"), UEdGraphSchema_K2::IsAllowableBlueprintVariableType(MessageType, true));
		});
	});

	Describe(TEXT("CollapseNodesToSubgraph"), [this]()
	{
		It(TEXT("deduplicates nodes in first-encountered order"), [this]()
		{
			UPCGGraph* Graph = PCGEditorScriptingTest::MakeTransientGraph();
			UPCGAttributeNoiseSettings* Settings = nullptr;
			UPCGNode* A = Graph->AddNodeOfType(Settings);
			UPCGNode* B = Graph->AddNodeOfType(Settings);
			UPCGNode* C = Graph->AddNodeOfType(Settings);
			TestNotNull(TEXT("Node A"), A);
			TestNotNull(TEXT("Node B"), B);
			TestNotNull(TEXT("Node C"), C);
			if (A == nullptr || B == nullptr || C == nullptr)
			{
				return;
			}

			A->NodeTitle = FName("A");
			B->NodeTitle = FName("B");
			C->NodeTitle = FName("C");
			Graph->AddEdge(A, FName("Out"), B, FName("In"));
			Graph->AddEdge(B, FName("Out"), C, FName("In"));
			UPCGGraph* Collapsed = PCGEditorScriptingTest::GetSubsystem().CollapseNodesToSubgraph(Graph, {C, A, C, B, A, B}, TEXT("Deduplicated"));
			TestNotNull(TEXT("Collapsed graph"), Collapsed);
			if (Collapsed == nullptr)
			{
				return;
			}

			TestEqual(TEXT("Each node copied once"), Collapsed->GetNodes().Num(), 3);
			TestEqual(TEXT("Internal connections retained"), Collapsed->GetAllEdges().Num(), 2);
			const TArray<FString> ExpectedOrder = {TEXT("C"), TEXT("A"), TEXT("B")};
			for (int32 Index = 0; Index < FMath::Min(Collapsed->GetNodes().Num(), ExpectedOrder.Num()); ++Index)
			{
				const UPCGNode* Node = Collapsed->GetNodes()[Index];
				TestNotNull(TEXT("Collapsed node"), Node);
				if (Node == nullptr)
				{
					continue;
				}

				TestEqual(TEXT("First-encountered node order preserved"), Node->NodeTitle.ToString(), ExpectedOrder[Index]);
			}
		});

		It(TEXT("requires two distinct nodes after deduplication"), [this]()
		{
			UPCGGraph* Graph = PCGEditorScriptingTest::MakeTransientGraph();
			UPCGAttributeNoiseSettings* Settings = nullptr;
			UPCGNode* A = Graph->AddNodeOfType(Settings);
			TestNotNull(TEXT("Node A"), A);
			if (A == nullptr)
			{
				return;
			}

			ExceptionHandler->CaptureErrorsIn([this, Graph, A]()
			{
				TestNull(TEXT("One repeated node rejected"), PCGEditorScriptingTest::GetSubsystem().CollapseNodesToSubgraph(Graph, {A, A}, TEXT("Invalid")));
			});
			ExpectExceptionContains(TEXT("at least two"));
			TestEqual(TEXT("Source node retained"), Graph->GetNodes().Num(), 1);
			TestTrue(TEXT("No embedded graph created"), Graph->GetEmbeddedSubgraphs().IsEmpty());
		});

		It(TEXT("collapses connected nodes into an embedded graph and preserves the external connections"), [this]()
		{
			UPCGEditorSubsystem& Subsystem = PCGEditorScriptingTest::GetSubsystem();
			UPCGGraph* Graph = PCGEditorScriptingTest::MakeTransientGraph();
			UPCGAttributeNoiseSettings* SettingsA = nullptr;
			UPCGAttributeNoiseSettings* SettingsB = nullptr;
			UPCGNode* A = Graph->AddNodeOfType(SettingsA);
			UPCGNode* B = Graph->AddNodeOfType(SettingsB);
			TestNotNull(TEXT("Node A"), A);
			TestNotNull(TEXT("Node B"), B);
			if (A == nullptr || B == nullptr)
			{
				return;
			}

			Graph->AddEdge(Graph->GetInputNode(), FName("In"), A, FName("In"));
			Graph->AddEdge(A, FName("Out"), B, FName("In"));
			Graph->AddEdge(B, FName("Out"), Graph->GetOutputNode(), FName("Out"));
			A->SetNodePosition(1000, 0);
			B->SetNodePosition(1400, 0);
			Subsystem.AddCommentBox(Graph, {A, B}, TEXT("Move with these nodes"), FLinearColor::Red);
			TestEqual(TEXT("Source comment created"), Graph->GetCommentNodes().Num(), 1);
			if (Graph->GetCommentNodes().Num() != 1)
			{
				return;
			}

			const FPCGGraphCommentNodeData OriginalComment = Graph->GetCommentNodes()[0];
			UPCGGraph* Collapsed = Subsystem.CollapseNodesToSubgraph(Graph, {A, B}, TEXT("Collapsed"));
			TestNotNull(TEXT("Collapsed graph"), Collapsed);
			if (Collapsed == nullptr)
			{
				return;
			}

			TestEqual(TEXT("One parent subgraph node"), Graph->GetNodes().Num(), 1);
			TestEqual(TEXT("Both nodes moved into subgraph"), Collapsed->GetNodes().Num(), 2);
			TestEqual(TEXT("Both external edges retained"), Graph->GetAllEdges().Num(), 2);
			TestEqual(TEXT("Embedded owner"), Collapsed->GetEmbeddedParentGraph(), Graph);
			TestTrue(TEXT("Contained comment removed from source"), Graph->GetCommentNodes().IsEmpty());
			TestEqual(TEXT("Contained comment moved"), Collapsed->GetCommentNodes().Num(), 1);
			if (Collapsed->GetCommentNodes().Num() == 1)
			{
				const FPCGGraphCommentNodeData& MovedComment = Collapsed->GetCommentNodes()[0];
				TestEqual(TEXT("Comment identity preserved"), MovedComment.GUID, OriginalComment.GUID);
				TestEqual(TEXT("Comment text preserved"), MovedComment.NodeComment, OriginalComment.NodeComment);
				TestEqual(TEXT("Comment color preserved"), MovedComment.CommentColor, OriginalComment.CommentColor);
				TestEqual(TEXT("Comment X preserved"), MovedComment.NodePosX, OriginalComment.NodePosX);
				TestEqual(TEXT("Comment Y preserved"), MovedComment.NodePosY, OriginalComment.NodePosY);
				TestEqual(TEXT("Comment width preserved"), MovedComment.NodeWidth, OriginalComment.NodeWidth);
				TestEqual(TEXT("Comment height preserved"), MovedComment.NodeHeight, OriginalComment.NodeHeight);
			}
		});

		It(TEXT("moves nested and overlapping comments while retaining mixed and empty comments"), [this]()
		{
			UPCGGraph* Graph = PCGEditorScriptingTest::MakeTransientGraph();
			UPCGAttributeNoiseSettings* SettingsA = nullptr;
			UPCGAttributeNoiseSettings* SettingsB = nullptr;
			UPCGAttributeNoiseSettings* SettingsC = nullptr;
			UPCGNode* A = Graph->AddNodeOfType(SettingsA);
			UPCGNode* B = Graph->AddNodeOfType(SettingsB);
			UPCGNode* C = Graph->AddNodeOfType(SettingsC);
			TestNotNull(TEXT("Node A"), A);
			TestNotNull(TEXT("Node B"), B);
			TestNotNull(TEXT("Node C"), C);
			if (A == nullptr || B == nullptr || C == nullptr)
			{
				return;
			}

			A->SetNodePosition(1000, 0);
			B->SetNodePosition(1400, 0);
			C->SetNodePosition(1800, 0);
			const auto MakeComment = [](int32 MinX, int32 Width)
			{
				FPCGGraphCommentNodeData Comment;
				Comment.GUID = FGuid::NewGuid();
				Comment.NodePosX = MinX;
				Comment.NodePosY = -50;
				Comment.NodeWidth = Width;
				Comment.NodeHeight = 200;
				return Comment;
			};
			const FPCGGraphCommentNodeData Inner = MakeComment(950, 300);
			const FPCGGraphCommentNodeData Outer = MakeComment(900, 800);
			const FPCGGraphCommentNodeData Overlapping = MakeComment(1300, 450);
			const FPCGGraphCommentNodeData Mixed = MakeComment(1300, 800);
			const FPCGGraphCommentNodeData Empty = MakeComment(2500, 400);
			const FPCGGraphCommentNodeData IncludesInputOutput = MakeComment(-50, 1700);
			Graph->SetCommentNodes({Inner, Outer, Overlapping, Mixed, Empty, IncludesInputOutput});

			UPCGGraph* Collapsed = PCGEditorScriptingTest::GetSubsystem().CollapseNodesToSubgraph(Graph, {A, B}, TEXT("Comments"));
			TestNotNull(TEXT("Collapsed graph"), Collapsed);
			if (Collapsed == nullptr)
			{
				return;
			}

			TestEqual(TEXT("Three contained comments moved"), Collapsed->GetCommentNodes().Num(), 3);
			TestEqual(TEXT("Three comments retained"), Graph->GetCommentNodes().Num(), 3);
			for (const FPCGGraphCommentNodeData& Comment : Collapsed->GetCommentNodes())
			{
				TestTrue(TEXT("Only comments around selected nodes moved"), Comment.GUID == Inner.GUID || Comment.GUID == Outer.GUID || Comment.GUID == Overlapping.GUID);
			}

			for (const FPCGGraphCommentNodeData& Comment : Graph->GetCommentNodes())
			{
				TestTrue(TEXT("Mixed and empty comments retained"), Comment.GUID == Mixed.GUID || Comment.GUID == Empty.GUID || Comment.GUID == IncludesInputOutput.GUID);
			}
		});

		It(TEXT("uses current editor comments and moves selected extras without leaving source copies"), [this]()
		{
			UPCGGraph* Graph = PCGEditorScriptingTest::MakeTransientGraph();
			UPCGAttributeNoiseSettings* SettingsA = nullptr;
			UPCGAttributeNoiseSettings* SettingsB = nullptr;
			UPCGNode* A = Graph->AddNodeOfType(SettingsA);
			UPCGNode* B = Graph->AddNodeOfType(SettingsB);
			TestNotNull(TEXT("Node A"), A);
			TestNotNull(TEXT("Node B"), B);
			if (A == nullptr || B == nullptr)
			{
				return;
			}

			A->SetNodePosition(1000, 0);
			B->SetNodePosition(1400, 0);
			UAssetEditorSubsystem* AssetEditors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
			TestNotNull(TEXT("Asset editor subsystem"), AssetEditors);
			if (AssetEditors == nullptr)
			{
				return;
			}

			TSharedRef<FPCGEditor> Editor = MakeShared<FPCGEditor>();
			AssetEditors->NotifyAssetOpened(Graph, &Editor.Get());
			UPCGEditorGraph* EditorGraph = Editor->GetOrCreatePCGEditorGraph(Graph);
			TestNotNull(TEXT("Editor graph"), EditorGraph);
			if (EditorGraph == nullptr)
			{
				return;
			}

			UEdGraphNode* SelectedExtra = NewObject<UEdGraphNode>(EditorGraph);
			SelectedExtra->CreateNewGuid();
			SelectedExtra->NodeComment = TEXT("Selected extra");
			EditorGraph->AddNode(SelectedExtra);
			UEdGraphNode* RetainedExtra = NewObject<UEdGraphNode>(EditorGraph);
			RetainedExtra->CreateNewGuid();
			RetainedExtra->NodeComment = TEXT("Retained extra");
			EditorGraph->AddNode(RetainedExtra);

			UEdGraphNode_Comment* RetainedComment = NewObject<UEdGraphNode_Comment>(EditorGraph);
			RetainedComment->CreateNewGuid();
			RetainedComment->NodePosX = 3000;
			RetainedComment->NodeWidth = 300;
			RetainedComment->NodeHeight = 200;
			RetainedComment->NodeComment = TEXT("Stored comment text");
			EditorGraph->AddNode(RetainedComment);
			EditorGraph->ReplicateExtraNodes();
			SelectedExtra->NodeComment = TEXT("Selected extra with live edits");
			RetainedExtra->NodeComment = TEXT("Retained extra with live edits");
			RetainedComment->NodeComment = TEXT("Live comment text");
			RetainedComment->NodePosX = 3100;
			const FGuid RetainedCommentId = RetainedComment->NodeGuid;

			UEdGraphNode_Comment* NewRetainedComment = DuplicateObject(RetainedComment, EditorGraph);
			NewRetainedComment->CreateNewGuid();
			NewRetainedComment->NodePosX = 4000;
			NewRetainedComment->NodeComment = TEXT("New unsaved retained comment");
			EditorGraph->AddNode(NewRetainedComment);
			const FGuid NewRetainedCommentId = NewRetainedComment->NodeGuid;

			UEdGraphNode_Comment* Comment = NewObject<UEdGraphNode_Comment>(EditorGraph);
			Comment->CreateNewGuid();
			Comment->NodePosX = 950;
			Comment->NodePosY = -50;
			Comment->NodeWidth = 800;
			Comment->NodeHeight = 200;
			Comment->NodeComment = TEXT("Unsaved editor comment");
			EditorGraph->AddNode(Comment);
			const FGuid CommentId = Comment->NodeGuid;
			UEdGraphNode_Comment* AutomaticComment = DuplicateObject(Comment, EditorGraph);
			AutomaticComment->CreateNewGuid();
			EditorGraph->AddNode(AutomaticComment);
			const FGuid AutomaticCommentId = AutomaticComment->NodeGuid;
			TestEqual(TEXT("Only the original retained comment is stored"), Graph->GetCommentNodes().Num(), 1);
			FText FailReason;
			UPCGGraph* Collapsed = PCGEditorUtils::CollapseNodesToSubgraph(Graph, {A, B}, {Comment, SelectedExtra}, FailReason);
			TestNotNull(TEXT("Collapsed graph"), Collapsed);
			if (Collapsed == nullptr)
			{
				return;
			}

			TestEqual(TEXT("Explicit and automatic comments each moved once"), Collapsed->GetCommentNodes().Num(), 2);
			if (Collapsed->GetCommentNodes().Num() == 2)
			{
				TestEqual(TEXT("Current comment text retained"), Collapsed->GetCommentNodes()[0].NodeComment, FString(TEXT("Unsaved editor comment")));
				TestEqual(TEXT("Comment identity retained"), Collapsed->GetCommentNodes()[0].GUID, CommentId);
				TestEqual(TEXT("Automatic comment text retained"), Collapsed->GetCommentNodes()[1].NodeComment, FString(TEXT("Unsaved editor comment")));
				TestEqual(TEXT("Automatic comment identity retained"), Collapsed->GetCommentNodes()[1].GUID, AutomaticCommentId);
			}

			TestEqual(TEXT("Only the unselected extra remains in source data"), Graph->GetExtraEditorNodes().Num(), 1);
			TestEqual(TEXT("Selected extra copied once to destination"), Collapsed->GetExtraEditorNodes().Num(), 1);
			if (Collapsed->GetExtraEditorNodes().Num() == 1)
			{
				const UEdGraphNode* MovedExtra = Cast<UEdGraphNode>(Collapsed->GetExtraEditorNodes()[0]);
				TestNotNull(TEXT("Moved editor extra"), MovedExtra);
				if (MovedExtra == nullptr)
				{
					return;
				}

				TestEqual(TEXT("Selected extra keeps live edits"), MovedExtra->NodeComment, FString(TEXT("Selected extra with live edits")));
			}

			TestEqual(TEXT("Both retained comments saved to source data"), Graph->GetCommentNodes().Num(), 2);
			int32 RetainedCommentCount = 0;
			int32 RetainedExtraCount = 0;
			for (const UEdGraphNode* EditorNode : EditorGraph->Nodes)
			{
				const UEdGraphNode_Comment* RebuiltComment = Cast<UEdGraphNode_Comment>(EditorNode);
				if (RebuiltComment == nullptr)
				{
					if (EditorNode->GetClass() == UEdGraphNode::StaticClass())
					{
						++RetainedExtraCount;
						TestEqual(TEXT("Only the unselected extra is reconstructed with live edits"), EditorNode->NodeComment, FString(TEXT("Retained extra with live edits")));
					}

					continue;
				}

				++RetainedCommentCount;
				if (RebuiltComment->NodeGuid == RetainedCommentId)
				{
					TestEqual(TEXT("Retained comment keeps live text"), RebuiltComment->NodeComment, FString(TEXT("Live comment text")));
					TestEqual(TEXT("Retained comment keeps live position"), RebuiltComment->NodePosX, 3100);
				}
				else
				{
					TestEqual(TEXT("New retained comment keeps its identity"), RebuiltComment->NodeGuid, NewRetainedCommentId);
					TestEqual(TEXT("New retained comment keeps its text"), RebuiltComment->NodeComment, FString(TEXT("New unsaved retained comment")));
				}
			}

			TestEqual(TEXT("Both retained comments survive reconstruction"), RetainedCommentCount, 2);
			TestEqual(TEXT("Only the unselected extra survives reconstruction"), RetainedExtraCount, 1);
		});

		It(TEXT("rejects a cyclic collapse without leaving an embedded graph or changing edges"), [this]()
		{
			UPCGEditorSubsystem& Subsystem = PCGEditorScriptingTest::GetSubsystem();
			UPCGGraph* Graph = PCGEditorScriptingTest::MakeTransientGraph();
			UPCGAttributeNoiseSettings* SettingsA = nullptr;
			UPCGAttributeNoiseSettings* SettingsB = nullptr;
			UPCGAttributeNoiseSettings* SettingsC = nullptr;
			UPCGNode* A = Graph->AddNodeOfType(SettingsA);
			UPCGNode* B = Graph->AddNodeOfType(SettingsB);
			UPCGNode* C = Graph->AddNodeOfType(SettingsC);
			TestNotNull(TEXT("Node A"), A);
			TestNotNull(TEXT("Node B"), B);
			TestNotNull(TEXT("Node C"), C);
			if (A == nullptr || B == nullptr || C == nullptr)
			{
				return;
			}

			Graph->AddEdge(A, FName("Out"), B, FName("In"));
			Graph->AddEdge(B, FName("Out"), C, FName("In"));
			A->SetNodePosition(1000, 0);
			B->SetNodePosition(1400, 0);
			C->SetNodePosition(1800, 0);
			Subsystem.AddCommentBox(Graph, {A}, TEXT("Keep after rejected collapse"));
			ExceptionHandler->CaptureErrorsIn([this, &Subsystem, Graph, A, C]()
			{
				TestNull(TEXT("Cyclic collapse rejected"), Subsystem.CollapseNodesToSubgraph(Graph, {A, C}, TEXT("Invalid")));
			});
			ExpectExceptionContains(TEXT("cycle"));
			TestEqual(TEXT("All nodes retained"), Graph->GetNodes().Num(), 3);
			TestEqual(TEXT("All edges retained"), Graph->GetAllEdges().Num(), 2);
			TestTrue(TEXT("No orphaned embedded graph"), Graph->GetEmbeddedSubgraphs().IsEmpty());
			TestEqual(TEXT("Comment retained after failure"), Graph->GetCommentNodes().Num(), 1);
		});

		It(TEXT("returns native failure details without raising a script error and discards the new asset"), [this]()
		{
			PCGEditorScriptingTest::FScopedGraphTestPackage Destination(TEXT("RejectedCollapse"));
			UPCGGraph* Graph = PCGEditorScriptingTest::MakeTransientGraph();
			UPCGAttributeNoiseSettings* SettingsA = nullptr;
			UPCGAttributeNoiseSettings* SettingsB = nullptr;
			UPCGAttributeNoiseSettings* SettingsC = nullptr;
			UPCGNode* A = Graph->AddNodeOfType(SettingsA);
			UPCGNode* B = Graph->AddNodeOfType(SettingsB);
			UPCGNode* C = Graph->AddNodeOfType(SettingsC);
			TestNotNull(TEXT("Node A"), A);
			TestNotNull(TEXT("Node B"), B);
			TestNotNull(TEXT("Node C"), C);
			if (A == nullptr || B == nullptr || C == nullptr)
			{
				return;
			}

			Graph->AddEdge(A, FName("Out"), B, FName("In"));
			Graph->AddEdge(B, FName("Out"), C, FName("In"));
			const FSoftObjectPath AssetPath = Destination.ObjectPath();
			FText FailReason;
			ExceptionHandler->CaptureErrorsIn([this, Graph, A, C, &AssetPath, &FailReason]()
			{
				TestNull(TEXT("Native collapse rejected"), PCGEditorUtils::CollapseNodesToSubgraph(Graph, {A, C}, {}, FailReason, AssetPath.ToString()));
			});

			ExpectNoException();
			TestTrue(TEXT("Native caller receives reason"), FailReason.ToString().Contains(TEXT("cycle")));
			TestEqual(TEXT("All nodes retained"), Graph->GetNodes().Num(), 3);
			TestEqual(TEXT("All edges retained"), Graph->GetAllEdges().Num(), 2);
			TestNull(TEXT("Failed asset discarded"), AssetPath.ResolveObject());
			TestFalse(TEXT("Failed asset removed from registry"), FAssetRegistryModule::GetRegistry().GetAssetByObjectPath(AssetPath).IsValid());
		});

		It(TEXT("rejects collapse from a read-only folder without an open editor"), [this]()
		{
			PCGEditorScriptingTest::FScopedGraphTestPackage Source(TEXT("Source"));
			PCGEditorScriptingTest::FScopedGraphTestPackage Destination(TEXT("Rejected"));
			UPCGEditorSubsystem& Subsystem = PCGEditorScriptingTest::GetSubsystem();
			UPCGGraph* Graph = Source.CreateGraph();
			TestNotNull(TEXT("Source graph"), Graph);
			if (Graph == nullptr)
			{
				return;
			}

			UPCGAttributeNoiseSettings* Settings = nullptr;
			UPCGNode* A = Graph->AddNodeOfType(Settings);
			UPCGNode* B = Graph->AddNodeOfType(Settings);
			TestNotNull(TEXT("Node A"), A);
			TestNotNull(TEXT("Node B"), B);
			if (A == nullptr || B == nullptr)
			{
				return;
			}

			Graph->AddEdge(A, FName("Out"), B, FName("In"));
			TestNull(TEXT("No editor graph is open"), Graph->GetEditorGraph());
			const FName PermissionOwner("PCGCollapseReadOnlyTest");
			TSharedRef<FPathPermissionList> WritableFolders = IAssetTools::Get().GetWritableFolderPermissionList();
			WritableFolders->AddDenyListItem(PermissionOwner, Source.Folder());
			ON_SCOPE_EXIT { WritableFolders->UnregisterOwner(PermissionOwner); };

			for (const FString& AssetPath : {FString(), Destination.Folder()})
			{
				ExceptionHandler = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
				ExceptionHandler->CaptureErrorsIn([this, &Subsystem, Graph, A, B, &AssetPath]()
				{
					TestNull(TEXT("Read-only collapse rejected"), Subsystem.CollapseNodesToSubgraph(Graph, {A, B}, TEXT("Rejected"), AssetPath));
				});
				ExpectExceptionContains(TEXT("read-only"));
				TestEqual(TEXT("Source nodes retained"), Graph->GetNodes().Num(), 2);
				TestEqual(TEXT("Source edge retained"), Graph->GetAllEdges().Num(), 1);
				TestTrue(TEXT("No embedded destination created"), Graph->GetEmbeddedSubgraphs().IsEmpty());
			}

			const FSoftObjectPath DestinationPath = Destination.ObjectPath();
			TestNull(TEXT("No destination asset created"), DestinationPath.ResolveObject());
			TestFalse(TEXT("No destination registered"), FAssetRegistryModule::GetRegistry().GetAssetByObjectPath(DestinationPath).IsValid());
		});

		It(TEXT("rejects an existing destination asset without changing either graph"), [this]()
		{
			PCGEditorScriptingTest::FScopedGraphTestPackage Destination(TEXT("Existing"));
			UPCGGraph* Graph = PCGEditorScriptingTest::MakeTransientGraph();
			UPCGAttributeNoiseSettings* SettingsA = nullptr;
			UPCGAttributeNoiseSettings* SettingsB = nullptr;
			UPCGNode* A = Graph->AddNodeOfType(SettingsA);
			UPCGNode* B = Graph->AddNodeOfType(SettingsB);
			UPCGGraph* ExistingAsset = Destination.CreateGraph();
			TestNotNull(TEXT("Node A"), A);
			TestNotNull(TEXT("Node B"), B);
			TestNotNull(TEXT("Existing asset"), ExistingAsset);
			if (A == nullptr || B == nullptr || ExistingAsset == nullptr)
			{
				return;
			}

			Graph->AddEdge(A, FName("Out"), B, FName("In"));
			const FSoftObjectPath AssetPath(ExistingAsset);
			FText FailReason;
			TestNull(TEXT("Existing destination rejected"), PCGEditorUtils::CollapseNodesToSubgraph(Graph, {A, B}, {}, FailReason, AssetPath.ToString()));
			TestFalse(TEXT("Failure reason supplied"), FailReason.IsEmpty());
			TestEqual(TEXT("Source nodes retained"), Graph->GetNodes().Num(), 2);
			TestEqual(TEXT("Source edge retained"), Graph->GetAllEdges().Num(), 1);
			TestEqual(TEXT("Existing asset retained"), AssetPath.ResolveObject(), static_cast<UObject*>(ExistingAsset));
			TestTrue(TEXT("Existing asset remains empty"), ExistingAsset->GetNodes().IsEmpty());
			TestTrue(TEXT("Existing asset remains registered"), FAssetRegistryModule::GetRegistry().GetAssetByObjectPath(AssetPath).IsValid());
		});

		It(TEXT("preserves explicit comment selection even when comments include unselected nodes"), [this]()
		{
			UPCGGraph* Graph = PCGEditorScriptingTest::MakeTransientGraph();
			UPCGAttributeNoiseSettings* SettingsA = nullptr;
			UPCGAttributeNoiseSettings* SettingsB = nullptr;
			UPCGNode* A = Graph->AddNodeOfType(SettingsA);
			UPCGNode* B = Graph->AddNodeOfType(SettingsB);
			TestNotNull(TEXT("Node A"), A);
			TestNotNull(TEXT("Node B"), B);
			if (A == nullptr || B == nullptr)
			{
				return;
			}

			UEdGraphNode_Comment* SelectedComment = NewObject<UEdGraphNode_Comment>();
			SelectedComment->CreateNewGuid();
			SelectedComment->NodeComment = TEXT("Selected comment");
			FPCGGraphCommentNodeData SelectedData;
			SelectedData.InitializeFromCommentNode(*SelectedComment);
			FPCGGraphCommentNodeData UnselectedData = SelectedData;
			UnselectedData.GUID = FGuid::NewGuid();
			Graph->SetCommentNodes({SelectedData, UnselectedData});

			FText FailReason;
			UPCGGraph* Collapsed = PCGEditorUtils::CollapseNodesToSubgraph(Graph, {A, B}, {SelectedComment}, FailReason);
			TestNotNull(TEXT("Collapsed graph"), Collapsed);
			if (Collapsed == nullptr)
			{
				AddError(FailReason.ToString());
				return;
			}

			TestEqual(TEXT("One source comment remains"), Graph->GetCommentNodes().Num(), 1);
			TestEqual(TEXT("One comment moved"), Collapsed->GetCommentNodes().Num(), 1);
			if (Graph->GetCommentNodes().Num() == 1 && Collapsed->GetCommentNodes().Num() == 1)
			{
				TestEqual(TEXT("Unselected comment retained"), Graph->GetCommentNodes()[0].GUID, UnselectedData.GUID);
				TestEqual(TEXT("Selected comment moved"), Collapsed->GetCommentNodes()[0].GUID, SelectedData.GUID);
			}
		});

		It(TEXT("copies embedded dependencies when collapsing into a separate transient graph"), [this]()
		{
			UPCGGraph* Root = PCGEditorScriptingTest::MakeTransientGraph();
			UPCGGraph* Source = Root->AddNewEmbeddedSubgraph();
			UPCGGraph* Dependency = Root->AddNewEmbeddedSubgraph();
			TestNotNull(TEXT("Source"), Source);
			TestNotNull(TEXT("Dependency"), Dependency);
			if (Source == nullptr || Dependency == nullptr)
			{
				return;
			}

			UPCGSubgraphSettings* SubgraphSettings = nullptr;
			UPCGAttributeNoiseSettings* NoiseSettings = nullptr;
			UPCGNode* Caller = Source->AddNodeOfType(SubgraphSettings);
			UPCGNode* Noise = Source->AddNodeOfType(NoiseSettings);
			TestNotNull(TEXT("Caller"), Caller);
			TestNotNull(TEXT("Noise"), Noise);
			TestNotNull(TEXT("Subgraph settings"), SubgraphSettings);
			if (Caller == nullptr || Noise == nullptr || SubgraphSettings == nullptr)
			{
				return;
			}

			SubgraphSettings->SetSubgraph(Dependency);
			UPCGGraph* Destination = PCGEditorScriptingTest::MakeTransientGraph();
			FText FailReason;
			UPCGGraph* Collapsed = FPCGSubgraphHelpers::CollapseIntoSubgraphWithReason(Source, {Caller, Noise}, {}, FailReason, Destination);
			TestTrue(TEXT("Collapse succeeds without an error"), FailReason.IsEmpty());
			TestNotNull(TEXT("Collapsed graph"), Collapsed);
			if (Collapsed == nullptr)
			{
				return;
			}

			TestEqual(TEXT("Uses supplied destination"), Collapsed, Destination);
			TestEqual(TEXT("Destination stays in memory"), Collapsed->GetPackage(), GetTransientPackage());
			TestFalse(TEXT("Separate root graph"), Collapsed->IsEmbeddedSubgraph());
			TestEqual(TEXT("One dependency copied"), Collapsed->GetEmbeddedSubgraphs().Num(), 1);
			bool bFoundCopiedDependency = false;
			for (const UPCGNode* Node : Collapsed->GetNodes())
			{
				if (const UPCGBaseSubgraphSettings* Settings = Cast<UPCGBaseSubgraphSettings>(Node->GetSettings()))
				{
					const UPCGGraph* CopiedDependency = Settings->GetSubgraph();
					TestNotNull(TEXT("Copied dependency"), CopiedDependency);
					if (CopiedDependency == nullptr)
					{
						continue;
					}

					TestNotEqual(TEXT("Dependency is independent of original"), CopiedDependency, static_cast<const UPCGGraph*>(Dependency));
					TestEqual(TEXT("Dependency owned by new graph"), CopiedDependency->GetEmbeddedParentGraph(), Collapsed);
					bFoundCopiedDependency = true;
				}
			}

			TestTrue(TEXT("Copied caller uses embedded dependency"), bFoundCopiedDependency);
		});

		It(TEXT("keeps sibling references when collapsing inside an embedded graph"), [this]()
		{
			UPCGEditorSubsystem& Subsystem = PCGEditorScriptingTest::GetSubsystem();
			UPCGGraph* Root = PCGEditorScriptingTest::MakeTransientGraph();
			UPCGGraph* Source = Root->AddNewEmbeddedSubgraph();
			UPCGGraph* Dependency = Root->AddNewEmbeddedSubgraph();
			TestNotNull(TEXT("Source"), Source);
			TestNotNull(TEXT("Dependency"), Dependency);
			if (Source == nullptr || Dependency == nullptr)
			{
				return;
			}

			UPCGSubgraphSettings* SubgraphSettings = nullptr;
			UPCGAttributeNoiseSettings* NoiseSettings = nullptr;
			UPCGNode* Caller = Source->AddNodeOfType(SubgraphSettings);
			UPCGNode* Noise = Source->AddNodeOfType(NoiseSettings);
			TestNotNull(TEXT("Caller"), Caller);
			TestNotNull(TEXT("Noise"), Noise);
			TestNotNull(TEXT("Subgraph settings"), SubgraphSettings);
			if (Caller == nullptr || Noise == nullptr || SubgraphSettings == nullptr)
			{
				return;
			}

			SubgraphSettings->SetSubgraph(Dependency);
			UPCGGraph* Collapsed = Subsystem.CollapseNodesToSubgraph(Source, {Caller, Noise}, TEXT("Collapsed"));
			TestNotNull(TEXT("Collapsed"), Collapsed);
			if (Collapsed == nullptr)
			{
				return;
			}

			TestEqual(TEXT("New graph is a sibling"), Collapsed->GetEmbeddedParentGraph(), Root);
			TestTrue(TEXT("No nested embedded graphs"), Collapsed->GetEmbeddedSubgraphs().IsEmpty());
			bool bFoundDependency = false;
			for (const UPCGNode* Node : Collapsed->GetNodes())
			{
				if (const UPCGBaseSubgraphSettings* Settings = Cast<UPCGBaseSubgraphSettings>(Node->GetSettings()))
				{
					bFoundDependency |= Settings->GetSubgraph() == Dependency;
				}
			}

			TestTrue(TEXT("Shared dependency retained"), bFoundDependency);
		});
	});

	Describe(TEXT("CreateGraph"), [this]()
	{
		It(TEXT("creates an unsaved asset at the requested path"), [this]()
		{
			PCGEditorScriptingTest::FScopedGraphTestPackage Destination(TEXT("AutoTestCreate"));
			UPCGGraph* Graph = nullptr;
			ExceptionHandler->CaptureErrorsIn([&Graph, &Destination]()
			{
				Graph = PCGEditorScriptingTest::GetSubsystem().CreateGraph(TEXT("AutoTestCreate"), Destination.Folder());
			});
			TestNotNull(TEXT("Graph created"), Graph);
			if (Graph == nullptr)
			{
				return;
			}

			TestEqual(TEXT("Asset name"), Graph->GetName(), TEXT("AutoTestCreate"));
			TestEqual(TEXT("Requested object path"), FSoftObjectPath(Graph), Destination.ObjectPath());
			TestTrue(TEXT("Asset registered"), FAssetRegistryModule::GetRegistry().GetAssetByObjectPath(Destination.ObjectPath()).IsValid());
			TestFalse(TEXT("Package remains unsaved"), FPackageName::DoesPackageExist(Graph->GetPackage()->GetName()));
		});
	});

	Describe(TEXT("EmbeddedSubgraphs"), [this]()
	{
		It(TEXT("lists unused graphs and siblings and exposes the operations to scripting"), [this]()
		{
			UPCGEditorSubsystem& Subsystem = PCGEditorScriptingTest::GetSubsystem();
			UPCGGraph* Root = PCGEditorScriptingTest::MakeTransientGraph();
			TestTrue(TEXT("Initially empty"), Subsystem.ListEmbeddedSubgraphs(Root).IsEmpty());
			UPCGGraph* First = Root->AddNewEmbeddedSubgraph();
			UPCGGraph* Second = Root->AddNewEmbeddedSubgraph();
			const TArray<UPCGGraph*> Expected = {First, Second};
			TestTrue(TEXT("Unused graphs included in order"), Subsystem.ListEmbeddedSubgraphs(Root) == Expected);
			TestTrue(TEXT("Embedded input lists siblings"), Subsystem.ListEmbeddedSubgraphs(First) == Expected);

			for (const FName FunctionName : {FName("ListEmbeddedSubgraphs"), FName("RenameEmbeddedSubgraph"), FName("DeleteEmbeddedSubgraph")})
			{
				const UFunction* Function = Subsystem.GetClass()->FindFunctionByName(FunctionName);
				TestNotNull(TEXT("Scripting function"), Function);
				if (Function == nullptr)
				{
					continue;
				}

				TestTrue(TEXT("Agent callable"), Function->HasMetaData("AICallable"));
				TestTrue(TEXT("Python callable"), Function->HasMetaData("PythonCallable"));
			}
		});

		It(TEXT("renames the display title without changing object identity or references"), [this]()
		{
			UPCGEditorSubsystem& Subsystem = PCGEditorScriptingTest::GetSubsystem();
			UPCGGraph* Root = PCGEditorScriptingTest::MakeTransientGraph();
			UPCGGraph* Embedded = Root->AddNewEmbeddedSubgraph();
			const FString OriginalPath = Embedded->GetPathName();
			UPCGSubgraphSettings* Settings = nullptr;
			Root->AddNodeOfType(Settings);
			TestNotNull(TEXT("Subgraph settings"), Settings);
			if (Settings == nullptr)
			{
				return;
			}

			Settings->SetSubgraph(Embedded);
			TestTrue(TEXT("Rename succeeds"), Subsystem.RenameEmbeddedSubgraph(Embedded, TEXT("Scatter Trees")));
			TestEqual(TEXT("Display title"), Embedded->Title.ToString(), FString(TEXT("Scatter Trees")));
			TestEqual(TEXT("Object path unchanged"), Embedded->GetPathName(), OriginalPath);
			TestEqual(TEXT("Reference unchanged"), Settings->GetSubgraph(), Embedded);

			UPCGAttributeNoiseSettings* NodeSettings = nullptr;
			UPCGNode* Node = Embedded->AddNodeOfType(NodeSettings);
			TestNotNull(TEXT("Embedded node"), Node);
			if (Node == nullptr)
			{
				return;
			}

			Subsystem.RemoveNode(Embedded, Node);
			TestTrue(TEXT("Existing editing API works on embedded contents"), Embedded->GetNodes().IsEmpty());
		});

		It(TEXT("rejects blank and duplicate names without changing the title"), [this]()
		{
			UPCGEditorSubsystem& Subsystem = PCGEditorScriptingTest::GetSubsystem();
			UPCGGraph* Root = PCGEditorScriptingTest::MakeTransientGraph();
			UPCGGraph* First = Root->AddNewEmbeddedSubgraph();
			UPCGGraph* Second = Root->AddNewEmbeddedSubgraph();
			First->Title = INVTEXT("Trees");
			const FText OriginalTitle = Second->Title;
			for (const FString& Name : {FString(), FString(TEXT("  ")), FString(TEXT("tREES"))})
			{
				FText FailReason;
				TestFalse(TEXT("UI validation rejects name"), PCGEditorUtils::CanRenameEmbeddedSubgraph(Second, FText::AsCultureInvariant(Name), FailReason));
				ExceptionHandler = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
				ExceptionHandler->CaptureErrorsIn([this, &Subsystem, Second, &Name]()
				{
					TestFalse(TEXT("Script rename rejected"), Subsystem.RenameEmbeddedSubgraph(Second, Name));
				});
				ExpectException();
				TestTrue(TEXT("Title retained"), Second->Title.EqualTo(OriginalTitle));
			}
		});

		It(TEXT("rejects null and nonembedded mutation targets"), [this]()
		{
			UPCGEditorSubsystem& Subsystem = PCGEditorScriptingTest::GetSubsystem();
			UPCGGraph* Root = PCGEditorScriptingTest::MakeTransientGraph();
			for (UPCGGraph* Graph : {static_cast<UPCGGraph*>(nullptr), Root})
			{
				ExceptionHandler = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
				ExceptionHandler->CaptureErrorsIn([this, &Subsystem, Graph]()
				{
					TestFalse(TEXT("Rename rejected"), Subsystem.RenameEmbeddedSubgraph(Graph, TEXT("Invalid")));
					TestFalse(TEXT("Delete rejected"), Subsystem.DeleteEmbeddedSubgraph(Graph));
				});
				ExpectException();
			}

			ExceptionHandler = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
			ExceptionHandler->CaptureErrorsIn([this, &Subsystem]()
			{
				TestTrue(TEXT("Null list is empty"), Subsystem.ListEmbeddedSubgraphs(nullptr).IsEmpty());
			});
			ExpectExceptionContains(TEXT("valid PCG graph"));
		});

		It(TEXT("deletes unused graphs and rejects repeated deletion"), [this]()
		{
			UPCGEditorSubsystem& Subsystem = PCGEditorScriptingTest::GetSubsystem();
			UPCGGraph* Root = PCGEditorScriptingTest::MakeTransientGraph();
			UPCGGraph* Deleted = Root->AddNewEmbeddedSubgraph();
			UPCGGraph* Retained = Root->AddNewEmbeddedSubgraph();
			TestTrue(TEXT("Delete succeeds"), Subsystem.DeleteEmbeddedSubgraph(Deleted));
			TestTrue(TEXT("Sibling retained"), Subsystem.ListEmbeddedSubgraphs(Root) == TArray<UPCGGraph*>({Retained}));
			TestFalse(TEXT("Deleted graph invalidated"), IsValid(Deleted));
			ExceptionHandler->CaptureErrorsIn([this, &Subsystem, Deleted]()
			{
				TestFalse(TEXT("Repeated deletion rejected"), Subsystem.DeleteEmbeddedSubgraph(Deleted));
			});
			ExpectException();
		});

		It(TEXT("preserves referenced graphs until deletion is explicitly allowed"), [this]()
		{
			UPCGEditorSubsystem& Subsystem = PCGEditorScriptingTest::GetSubsystem();
			UPCGGraph* Root = PCGEditorScriptingTest::MakeTransientGraph();
			UPCGGraph* Embedded = Root->AddNewEmbeddedSubgraph();
			UPCGGraph* Sibling = Root->AddNewEmbeddedSubgraph();
			TArray<UPCGSubgraphSettings*> References;
			for (UPCGGraph* Graph : {Root, Sibling})
			{
				UPCGSubgraphSettings* Settings = nullptr;
				Graph->AddNodeOfType(Settings);
				TestNotNull(TEXT("Subgraph settings"), Settings);
				if (Settings == nullptr)
				{
					return;
				}

				Settings->SetSubgraph(Embedded);
				References.Add(Settings);
			}

			ExceptionHandler->CaptureErrorsIn([this, &Subsystem, Embedded]()
			{
				TestFalse(TEXT("Referenced deletion rejected"), Subsystem.DeleteEmbeddedSubgraph(Embedded));
			});
			ExpectExceptionContains(TEXT("still referenced"));
			TestTrue(TEXT("Graph still owned"), Root->ContainsEmbeddedSubgraph(Embedded));
			for (UPCGSubgraphSettings* Settings : References)
			{
				TestEqual(TEXT("Reference retained"), Settings->GetSubgraph(), Embedded);
			}

			TestTrue(TEXT("Explicit deletion succeeds"), Subsystem.DeleteEmbeddedSubgraph(Embedded, true));
			for (UPCGSubgraphSettings* Settings : References)
			{
				TestNull(TEXT("Reference cleared"), Settings->GetSubgraph());
			}

			TestEqual(TEXT("Root node retained"), Root->GetNodes().Num(), 1);
			TestEqual(TEXT("Sibling node retained"), Sibling->GetNodes().Num(), 1);
		});

		It(TEXT("rejects mutations in nonwritable folders without an editor"), [this]()
		{
			PCGEditorScriptingTest::FScopedGraphTestPackage Source(TEXT("Source"));
			UPCGEditorSubsystem& Subsystem = PCGEditorScriptingTest::GetSubsystem();
			UPCGGraph* Root = Source.CreateGraph();
			TestNotNull(TEXT("Root graph"), Root);
			if (Root == nullptr)
			{
				return;
			}

			UPCGGraph* Embedded = Root->AddNewEmbeddedSubgraph();
			TestNotNull(TEXT("Embedded graph"), Embedded);
			if (Embedded == nullptr)
			{
				return;
			}

			const FText OriginalTitle = Embedded->Title;
			const FName PermissionOwner("PCGEmbeddedReadOnlyTest");
			TSharedRef<FPathPermissionList> WritableFolders = IAssetTools::Get().GetWritableFolderPermissionList();
			WritableFolders->AddDenyListItem(PermissionOwner, Source.Folder());
			ON_SCOPE_EXIT { WritableFolders->UnregisterOwner(PermissionOwner); };
			ExceptionHandler->CaptureErrorsIn([this, &Subsystem, Embedded]()
			{
				TestFalse(TEXT("Rename rejected"), Subsystem.RenameEmbeddedSubgraph(Embedded, TEXT("Rejected")));
				TestFalse(TEXT("Deletion rejected"), Subsystem.DeleteEmbeddedSubgraph(Embedded, true));
			});
			ExpectExceptionContains(TEXT("read-only"));
			TestTrue(TEXT("Title retained"), Embedded->Title.EqualTo(OriginalTitle));
			TestTrue(TEXT("Read-only listing works"), Subsystem.ListEmbeddedSubgraphs(Root) == TArray<UPCGGraph*>({Embedded}));
		});

		It(TEXT("supports undo and redo of rename and referenced deletion"), [this]()
		{
			UPCGEditorSubsystem& Subsystem = PCGEditorScriptingTest::GetSubsystem();
			UPCGGraph* Root = NewObject<UPCGGraph>(GetTransientPackage(), NAME_None, RF_Transactional);
			TestNotNull(TEXT("Root graph"), Root);
			if (Root == nullptr)
			{
				return;
			}

			UPCGGraph* Embedded = Root->AddNewEmbeddedSubgraph();
			TestNotNull(TEXT("Embedded graph"), Embedded);
			if (Embedded == nullptr)
			{
				return;
			}

			const FText OriginalTitle = Embedded->Title;
			UPCGSubgraphSettings* Settings = nullptr;
			Root->AddNodeOfType(Settings);
			TestNotNull(TEXT("Subgraph settings"), Settings);
			if (Settings == nullptr)
			{
				return;
			}

			Settings->SetSubgraph(Embedded);
			TestTrue(TEXT("Rename succeeds"), Subsystem.RenameEmbeddedSubgraph(Embedded, TEXT("Renamed")));
			TestTrue(TEXT("Undo rename"), GEditor->UndoTransaction());
			TestTrue(TEXT("Original title restored"), Embedded->Title.EqualTo(OriginalTitle));
			TestTrue(TEXT("Redo rename"), GEditor->RedoTransaction());
			TestEqual(TEXT("New title restored"), Embedded->Title.ToString(), FString(TEXT("Renamed")));

			TestTrue(TEXT("Delete succeeds"), Subsystem.DeleteEmbeddedSubgraph(Embedded, true));
			TestTrue(TEXT("Undo deletion"), GEditor->UndoTransaction());
			TestTrue(TEXT("Graph valid after undo"), IsValid(Embedded));
			if (!IsValid(Embedded))
			{
				return;
			}

			TestTrue(TEXT("Ownership restored"), Root->ContainsEmbeddedSubgraph(Embedded));
			TestEqual(TEXT("Parent restored"), Embedded->GetEmbeddedParentGraph(), Root);
			TestEqual(TEXT("Reference restored"), Settings->GetSubgraph(), Embedded);
			TestTrue(TEXT("Redo deletion"), GEditor->RedoTransaction());
			TestFalse(TEXT("Ownership removed again"), Root->ContainsEmbeddedSubgraph(Embedded));
			TestNull(TEXT("Reference cleared again"), Settings->GetSubgraph());
		});
	});

	Describe(TEXT("GetGraphStructure"), [this]()
	{
		It(TEXT("reflects nodes and edges added through the PCG graph API"), [this]()
		{
			const FName GraphName = MakeUniqueObjectName(GetTransientPackage(), UPCGGraph::StaticClass(), FName("StructureGraph"));
			UPCGGraph* Graph = PCGEditorScriptingTest::MakeTransientGraph(GraphName);
			Graph->Description = FText::FromString(TEXT("test desc"));

			UPCGSettings* IgnoredA = nullptr;
			UPCGSettings* IgnoredB = nullptr;
			UPCGNode* NodeA = Graph->AddNodeOfType(UPCGAttributeNoiseSettings::StaticClass(), IgnoredA);
			UPCGNode* NodeB = Graph->AddNodeOfType(UPCGAttributeNoiseSettings::StaticClass(), IgnoredB);
			TestNotNull(TEXT("NodeA added"), NodeA);
			if (NodeA == nullptr)
			{
				return;
			}

			TestNotNull(TEXT("NodeB added"), NodeB);
			if (NodeA == nullptr || NodeB == nullptr)
			{
				return;
			}
			NodeA->Rename(TEXT("NodeA"));
			NodeB->Rename(TEXT("NodeB"));

			const TArray<FPCGPinProperties> Outputs = NodeA->OutputPinProperties();
			const TArray<FPCGPinProperties> Inputs = NodeB->InputPinProperties();
			if (!TestTrue(TEXT("NodeA has output pins"), Outputs.Num() > 0) ||
				!TestTrue(TEXT("NodeB has input pins"), Inputs.Num() > 0))
			{
				return;
			}
			const FName OutLabel = Outputs[0].Label;
			const FName InLabel = Inputs[0].Label;
			/* AddLabeledEdge's bool return reports "broke incompatible edges", not success â€”
			 * verify by inspecting the destination pin instead.
			 */
			Graph->AddLabeledEdge(NodeA, OutLabel, NodeB, InLabel);
			const UPCGPin* DestPin = NodeB->GetInputPin(InLabel);
			if (!TestTrue(TEXT("Destination pin connected"), DestPin && DestPin->IsConnected()))
			{
				return;
			}

			FPCGGraphStructure Structure;
			ExceptionHandler->CaptureErrorsIn([&]()
			{
				Structure = PCGEditorScriptingTest::GetSubsystem().GetGraphStructure(Graph);
			});

			TestEqual(TEXT("Name"), Structure.Name, GraphName.ToString());
			TestEqual(TEXT("Description"), Structure.Description, TEXT("test desc"));

			// Two user nodes plus the synthetic Input/Output nodes.
			TestEqual(TEXT("Nodes count"), Structure.Nodes.Num(), 4);
			const auto HasNode = [&](const FString& Name)
			{
				return Structure.Nodes.ContainsByPredicate(
					[&](const FPCGNodeInfo& Info) { return Info.Name == Name; });
			};
			TestTrue(TEXT("NodeA reported"), HasNode(TEXT("NodeA")));
			TestTrue(TEXT("NodeB reported"), HasNode(TEXT("NodeB")));

			TestEqual(TEXT("Edge count"), Structure.Edges.Num(), 1);
			if (Structure.Edges.Num() == 1)
			{
				const FPCGEdgeInfo& Edge = Structure.Edges[0];
				TestEqual(TEXT("Edge.SrcNode"), Edge.SrcNode, TEXT("NodeA"));
				TestEqual(TEXT("Edge.DestNode"), Edge.DestNode, TEXT("NodeB"));
				TestEqual(TEXT("Edge.SrcPin"), Edge.SrcPin, OutLabel.ToString());
				TestEqual(TEXT("Edge.DestPin"), Edge.DestPin, InLabel.ToString());
			}
		});
	});

	Describe(TEXT("SetGraphParams"), [this]()
	{
		It(TEXT("adds a parameter to the graph's user-parameters bag"), [this]()
		{
			UPCGGraph* Graph = PCGEditorScriptingTest::MakeTransientGraph();

			FPCGParamDefinition Density;
			Density.Name = TEXT("Density");
			Density.Type = EPCGMetadataTypes::Float;
			Density.Description = TEXT("density factor");

			ExceptionHandler->CaptureErrorsIn([&]()
			{
				PCGEditorScriptingTest::GetSubsystem().SetGraphParams(Graph, {Density});
			});

			const FInstancedPropertyBag* Bag = Graph->GetUserParametersStruct();
			TestNotNull(TEXT("Graph has a user-parameters bag"), Bag);
			if (Bag == nullptr)
			{
				return;
			}

			{
				TestNotNull(TEXT("Density param exists in bag"),
					Bag->FindPropertyDescByName(FName(TEXT("Density"))));
			}
		});

	});

	Describe(TEXT("SetGraphParams serialization"), [this]()
	{
		It(TEXT("preserves the property bag type and values across serialization"), [this]()
		{
			UPCGGraph* Graph = PCGEditorScriptingTest::MakeTransientGraph();

			FPCGParamDefinition Actors;
			Actors.Name = "Actor";
			Actors.Type = EPCGMetadataTypes::SoftObjectPath;
			Actors.ContainerType = EPropertyBagContainerType::Array;

			FPCGParamDefinition ScalarControl;
			ScalarControl.Name = "ScalarControl";
			ScalarControl.Type = EPCGMetadataTypes::Double;
			ScalarControl.DefaultValueJson = TEXT("1.0");

			ExceptionHandler->CaptureErrorsIn([Graph, &Actors, &ScalarControl]()
			{
				PCGEditorScriptingTest::GetSubsystem().SetGraphParams(Graph, {Actors, ScalarControl});
			});
			if (!ExceptionHandler->GetException().IsEmpty())
			{
				return;
			}

			FInstancedPropertyBag SourceBag = *Graph->GetUserParametersStruct();
			TArray<uint8> Bytes;
			FObjectWriter Writer(Bytes);
			SourceBag.Serialize(Writer);

			FObjectReader Reader(Bytes);
			Reader.SetCustomVersions(Writer.GetCustomVersions());
			FInstancedPropertyBag RestoredBag;
			RestoredBag.Serialize(Reader);

			TestTrue(TEXT("Property bag type survives serialization"), RestoredBag.GetPropertyBagStruct() == SourceBag.GetPropertyBagStruct());
			TestTrue(TEXT("Parameter values survive serialization"), RestoredBag.Identical(&SourceBag, 0));
		});
	});

	Describe(TEXT("RemoveGraphParams"), [this]()
	{
		It(TEXT("removes a parameter from the graph's user-parameters bag"), [this]()
		{
			UPCGGraph* Graph = PCGEditorScriptingTest::MakeTransientGraph();

			FPCGParamDefinition Density;
			Density.Name = TEXT("Density");
			Density.Type = EPCGMetadataTypes::Float;
			ExceptionHandler->CaptureErrorsIn([&]()
			{
				PCGEditorScriptingTest::GetSubsystem().SetGraphParams(Graph, {Density});
			});

			ExceptionHandler->CaptureErrorsIn([&]()
			{
				PCGEditorScriptingTest::GetSubsystem().RemoveGraphParams(Graph, {FName(TEXT("Density"))});
			});

			const FInstancedPropertyBag* Bag = Graph->GetUserParametersStruct();
			TestNotNull(TEXT("Graph has a user-parameters bag"), Bag);
			if (Bag == nullptr)
			{
				return;
			}

			{
				TestNull(TEXT("Density param removed from bag"),
					Bag->FindPropertyDescByName(FName(TEXT("Density"))));
			}
		});

	});

	Describe(TEXT("GetGraphSchema"), [this]()
	{
		It(TEXT("reports authored parameter defaults using their toolset JSON representations"), [this]()
		{
			UPCGGraph* Graph = PCGEditorScriptingTest::MakeTransientGraph();
			TArray<FPCGParamDefinition> Params;
			const auto AddParam = [&Params](FName Name, EPCGMetadataTypes Type, const FString& DefaultValueJson)
			{
				FPCGParamDefinition& Param = Params.AddDefaulted_GetRef();
				Param.Name = Name;
				Param.Type = Type;
				Param.Description = TEXT("Authored parameter");
				Param.DefaultValueJson = DefaultValueJson;
			};
			AddParam("Width", EPCGMetadataTypes::Integer32, TEXT("10"));
			AddParam("Density", EPCGMetadataTypes::Double, TEXT("8.5"));
			AddParam("Enabled", EPCGMetadataTypes::Boolean, TEXT("true"));
			AddParam("Label", EPCGMetadataTypes::String, TEXT("\"House\""));
			AddParam("Offset", EPCGMetadataTypes::Vector, TEXT("{\"x\":10,\"y\":8,\"z\":5}"));
			AddParam("Weights", EPCGMetadataTypes::Double, TEXT("[1.5,2.5]"));
			Params.Last().ContainerType = EPropertyBagContainerType::Array;

			FPCGGraphSchema Schema;
			ExceptionHandler->CaptureErrorsIn([Graph, &Params, &Schema]()
			{
				PCGEditorScriptingTest::GetSubsystem().SetGraphParams(Graph, Params);
				Schema = PCGEditorScriptingTest::GetSubsystem().GetGraphSchema(Graph);
			});

			TSharedPtr<FJsonObject> Properties;
			FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Schema.GraphParamsSchema), Properties);
			TestNotNull(TEXT("Parameter schema is valid JSON"), Properties.Get());
			if (Properties == nullptr)
			{
				return;
			}

			for (const FPCGParamDefinition& Param : Params)
			{
				const TSharedPtr<FJsonObject>* PropertySchema = nullptr;
				Properties->TryGetObjectField(Param.Name.ToString(), PropertySchema);
				TestNotNull(*Param.Name.ToString(), PropertySchema);
				if (PropertySchema == nullptr || *PropertySchema == nullptr)
				{
					continue;
				}

				TestEqual(TEXT("Description preserved"), (*PropertySchema)->GetStringField(TEXT("description")), Param.Description);
				TArray<TSharedPtr<FJsonValue>> ExpectedValues;
				FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(TEXT("[") + Param.DefaultValueJson + TEXT("]")), ExpectedValues);
				const TSharedPtr<FJsonValue> Expected = ExpectedValues.Num() == 1 ? ExpectedValues[0] : nullptr;
				const TSharedPtr<FJsonValue> Actual = (*PropertySchema)->TryGetField(TEXT("default"));
				TestNotNull(TEXT("Expected default"), Expected.Get());
				TestNotNull(TEXT("Reported default"), Actual.Get());
				if (Expected == nullptr || Actual == nullptr)
				{
					continue;
				}

				TestTrue(*FString::Printf(TEXT("%s default matches its authored value"), *Param.Name.ToString()), FJsonValue::CompareEqual(*Actual, *Expected));
			}
		});

		It(TEXT("reads current values independently for graphs sharing a parameter bag type"), [this]()
		{
			UPCGGraph* Graph = PCGEditorScriptingTest::MakeTransientGraph();
			UPCGGraph* OtherGraph = PCGEditorScriptingTest::MakeTransientGraph();
			FInstancedPropertyBag* Bag = Graph->GetMutableUserParametersStruct_Unsafe();
			FInstancedPropertyBag* OtherBag = OtherGraph->GetMutableUserParametersStruct_Unsafe();
			TestNotNull(TEXT("Graph parameters"), Bag);
			TestNotNull(TEXT("Other graph parameters"), OtherBag);
			if (Bag == nullptr || OtherBag == nullptr)
			{
				return;
			}

			Bag->AddProperty("Width", EPropertyBagPropertyType::Int32);
			Bag->SetValueInt32("Width", 10);
			*OtherBag = *Bag;
			OtherBag->SetValueInt32("Width", 25);
			TestTrue(TEXT("Graphs share their parameter bag type"), Bag->GetPropertyBagStruct() == OtherBag->GetPropertyBagStruct());

			const auto CheckWidth = [this](const UPCGGraph* TargetGraph, double ExpectedWidth)
			{
				FPCGGraphSchema Schema;
				ExceptionHandler->CaptureErrorsIn([TargetGraph, &Schema]()
				{
					Schema = PCGEditorScriptingTest::GetSubsystem().GetGraphSchema(TargetGraph);
				});

				TSharedPtr<FJsonObject> Properties;
				FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Schema.GraphParamsSchema), Properties);
				TestNotNull(TEXT("Parameter schema"), Properties.Get());
				if (Properties == nullptr)
				{
					return;
				}

				const TSharedPtr<FJsonObject>* WidthSchema = nullptr;
				Properties->TryGetObjectField(TEXT("Width"), WidthSchema);
				TestNotNull(TEXT("Width schema"), WidthSchema);
				if (WidthSchema == nullptr || *WidthSchema == nullptr)
				{
					return;
				}

				double Width = 0.0;
				TestTrue(TEXT("Numeric default exists"), (*WidthSchema)->TryGetNumberField(TEXT("default"), Width));
				TestEqual(TEXT("Current graph value"), Width, ExpectedWidth);
			};
			CheckWidth(Graph, 10.0);
			CheckWidth(OtherGraph, 25.0);
			Bag->SetValueInt32("Width", 42);
			CheckWidth(Graph, 42.0);
			CheckWidth(OtherGraph, 25.0);
		});

		It(TEXT("returns the graph name"), [this]()
		{
			const FName GraphName = MakeUniqueObjectName(GetTransientPackage(), UPCGGraph::StaticClass(), FName("SchemaGraph"));
			UPCGGraph* Graph = PCGEditorScriptingTest::MakeTransientGraph(GraphName);

			FPCGGraphSchema Schema;
			ExceptionHandler->CaptureErrorsIn([&]()
			{
				Schema = PCGEditorScriptingTest::GetSubsystem().GetGraphSchema(Graph);
			});
			TestEqual(TEXT("Name"), Schema.Name, GraphName.ToString());
		});
	});

	Describe(TEXT("GetGraphDescription"), [this]()
	{
		It(TEXT("returns the graph's description"), [this]()
		{
			UPCGGraph* Graph = PCGEditorScriptingTest::MakeTransientGraph();
			Graph->Description = FText::FromString(TEXT("hello-desc"));

			FString Description;
			ExceptionHandler->CaptureErrorsIn([&]()
			{
				Description = PCGEditorScriptingTest::GetSubsystem().GetGraphDescription(Graph);
			});
			TestEqual(TEXT("Description"), Description, TEXT("hello-desc"));
		});
	});

	Describe(TEXT("SetGraphDescription"), [this]()
	{
		It(TEXT("updates the graph description"), [this]()
		{
			UPCGGraph* Graph = PCGEditorScriptingTest::MakeTransientGraph();

			ExceptionHandler->CaptureErrorsIn([&]()
			{
				PCGEditorScriptingTest::GetSubsystem().SetGraphDescription(Graph, TEXT("hello"));
			});

			TestEqual(TEXT("Description applied"), Graph->Description.ToString(), TEXT("hello"));
		});
	});

	Describe(TEXT("ListAvailableSubgraphs"), [this]()
	{
		It(TEXT("does not list unsaved graph assets"), [this]()
		{
			PCGEditorScriptingTest::FScopedGraphTestPackage Unsaved(TEXT("Unsaved"));
			Unsaved.CreateGraph();
			TestTrue(TEXT("Unsaved graph is registered"), FAssetRegistryModule::GetRegistry().GetAssetByObjectPath(Unsaved.ObjectPath()).IsValid());

			TArray<FString> Subgraphs;
			ExceptionHandler->CaptureErrorsIn([&Subgraphs, &Unsaved]()
			{
				Subgraphs = PCGEditorScriptingTest::GetSubsystem().ListAvailableSubgraphs({FName(*Unsaved.Folder())});
			});

			TestTrue(TEXT("Only saved assets are available as subgraphs"), Subgraphs.IsEmpty());
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
