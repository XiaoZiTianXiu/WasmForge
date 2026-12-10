// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFTestsUtilities.h"
#include "CQTest.h"
#include "Editor.h"
#include "ScopedTransaction.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Graph/RigUnit_UAFWriteSystemOutput.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/RigVMFunctionLibrary.h"
#include "RigVMModel/Nodes/RigVMLibraryNode.h"
#include "RigVMModel/Nodes/RigVMCollapseNode.h"
#include "Math/Vector2D.h"

// These tests automate the manual QMetry cases for managing functions and categories within the
// Functions tab of a UAF System asset. The manual cases drive the Functions outliner UI; here we
// exercise the same underlying editor-data + RigVM controller APIs the outliner calls, which is the
// layer the CQTest framework can validate deterministically. All cases run against a UAF System.
//
// Covered QMetry cases:
//   UE-TC-22440  Rename Function and Category
//   UE-TC-22439  Duplicate Function
//   UE-TC-22438  Collapse to Function
//   UE-TC-22437  Hierarchy Bread Crumbs
//   UE-TC-22436  Drag & Drop into Category (automated as a function-move into a category)
//   UE-TC-22435  Set Function Access Specifier
//   UE-TC-22434  Set Function Category
TEST_CLASS(FUAFFunctionManagementTests, "Animation.UAF.Functional")
{
	// NOTE: CQTest .Do()/.Then()/.Until() lambdas are deferred latent commands that execute AFTER the
	// TEST_METHOD body returns. Anything captured by reference must therefore be a member (which lives
	// for the test object's lifetime), never a method-local — capturing a local by reference leaves a
	// dangling reference by the time the command runs. All shared state below is intentionally member scope.
	UUAFRigVMAsset* AnimNextAsset = nullptr;
	UAssetEditorSubsystem* AssetEditorSubsystem = nullptr;
	UUAFRigVMAssetEditorData* EditorData = nullptr;
	URigVMLibraryNode* LibraryNode = nullptr;
	URigVMGraph* ControllerGraph = nullptr;
	UEdGraph* ParentGraph = nullptr;

	const FString FunctionName = TEXT("NewFunction");
	const FString MyFunctionName = TEXT("MyFunction");
	const FString CategoryName = TEXT("NewCategory");
	const FString MyCategoryName = TEXT("MyCategory");
	const FString SecondFunctionName = TEXT("NewFunction_1");
	const FString ThirdFunctionName = TEXT("NewFunction_2");
	const FString FourthFunctionName = TEXT("NewFunction_3");
	// The collapsed function's name is dictated by the test — it is passed as the requested
	// collapse name into CollapseNodes(), so asserting against it is deterministic and does NOT
	// rely on auto-increment. Use a distinct literal (rather than reusing "NewFunction_1") to make
	// that intent obvious and avoid coincidental coupling with the auto-incremented names above.
	const FString CollapsedFunctionName = TEXT("CollapsedFunction");
	// The duplicate's name, by contrast, is auto-assigned by ImportNodesFromText and must NOT be
	// guessed — it is captured from the returned node at runtime in Duplicate_Function.
	FString DuplicateFunctionName;

	// Registry path for the Run Anim Node unit (lives in the UAFAnimNode module, which this test module
	// does not link, so we reference it by script-struct path). Use the v2 struct explicitly — the bare
	// "RigUnit_RunAnimNode" path resolves to the deprecated v1, whose Result pin is FAnimNextGraphLODPose
	// rather than the FUAFValueBundle that Write System Output's Value pin expects.
	const FString RunAnimNodeStructPath = TEXT("/Script/UAFAnimNode.RigUnit_RunAnimNode_v2");
	// Actual node names are captured from the created nodes at runtime (set in the creation step) so the
	// subsequent link/collapse calls never rely on a guessed auto-generated name.
	FString RunAnimNodeName;
	FString WriteSystemOutputName;

	BEFORE_EACH()
	{
		AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		ASSERT_THAT(IsNotNull(AssetEditorSubsystem));
	}

	// Defensive teardown: the assets we create live in transient (/Temp) packages and are never written
	// to disk, so there is no on-disk/Content-Browser/Perforce residue to clean up. We still close the
	// asset editor (which holds a reference for the lifetime of the test) and drop our own references so
	// the transient asset becomes unreferenced and is reclaimed by GC between cases — guarding against a
	// future regression that leaves an editor open or an object tied up across tests.
	AFTER_EACH()
	{
		if (AnimNextAsset && AssetEditorSubsystem)
		{
			AssetEditorSubsystem->CloseAllEditorsForAsset(AnimNextAsset);
		}

		AnimNextAsset = nullptr;
		LibraryNode = nullptr;
		EditorData = nullptr;
		ControllerGraph = nullptr;
		ParentGraph = nullptr;
	}

	// QMetry Test Case:  UE-TC-22434 - Set Function Category
	// Add a function, assign it a category, collapse/expand (verified via undo/redo of the category
	// assignment), then remove the function & category.
	TEST_METHOD(Set_Function_Category)
	{
		TestCommandBuilder
			.Do(TEXT("Create AnimNext System Asset"), [&]()
			{
				CreateAnimNextSystem();
			})
			.Then(TEXT("Add a Function"), [&]()
			{
				LibraryNode = UAFTestsUtilities::AddFunctionNode(AnimNextAsset);
				ASSERT_THAT(IsNotNull(LibraryNode));
				ASSERT_THAT(AreEqual(FunctionName, LibraryNode->GetNodeTitle()));
			})
			.Then(TEXT("Assign the function to a category"), [&]()
			{
				ASSERT_THAT(IsTrue(SetFunctionCategory(FunctionName, CategoryName)));
				ASSERT_THAT(AreEqual(CategoryName, GetFunctionCategory(FunctionName)));
			})
			.Until(TEXT("Execute Undo Set Category"), [&]()
			{
				return GEditor->UndoTransaction();
			})
			.Then(TEXT("Assert Undo removes the function from the category"), [&]()
			{
				ASSERT_THAT(IsTrue(GetFunctionCategory(FunctionName).IsEmpty()));
			})
			.Until(TEXT("Execute Redo Set Category"), [&]()
			{
				return GEditor->RedoTransaction();
			})
			.Then(TEXT("Assert Redo restores the category"), [&]()
			{
				ASSERT_THAT(AreEqual(CategoryName, GetFunctionCategory(FunctionName)));
			})
			.Then(TEXT("Delete the function"), [&]()
			{
				ASSERT_THAT(IsTrue(RemoveFunction(FunctionName)));
				ASSERT_THAT(IsNull(FindFunction(FunctionName)));
			});
	}

	// QMetry Test Case:  UE-TC-22435 - Set Function Access Specifier
	// New functions default to Private. Toggle Public<->Private and assert the access specifier each time.
	TEST_METHOD(Set_Function_Access_Specifier)
	{
		TestCommandBuilder
			.Do(TEXT("Create AnimNext System Asset"), [&]()
			{
				CreateAnimNextSystem();
			})
			.Then(TEXT("Add a Function"), [&]()
			{
				LibraryNode = UAFTestsUtilities::AddFunctionNode(AnimNextAsset);
				ASSERT_THAT(IsNotNull(LibraryNode));
			})
			.Then(TEXT("Assert default access specifier is Private"), [&]()
			{
				ASSERT_THAT(IsFalse(IsFunctionPublic(FunctionName)));
			})
			.Then(TEXT("Set access specifier to Public"), [&]()
			{
				SetFunctionPublic(FunctionName, true);
				ASSERT_THAT(IsTrue(IsFunctionPublic(FunctionName)));
			})
			.Then(TEXT("Set access specifier back to Private"), [&]()
			{
				SetFunctionPublic(FunctionName, false);
				ASSERT_THAT(IsFalse(IsFunctionPublic(FunctionName)));
			})
			.Then(TEXT("Expose as Public again"), [&]()
			{
				SetFunctionPublic(FunctionName, true);
				ASSERT_THAT(IsTrue(IsFunctionPublic(FunctionName)));
			})
			.Then(TEXT("Make Private again"), [&]()
			{
				SetFunctionPublic(FunctionName, false);
				ASSERT_THAT(IsFalse(IsFunctionPublic(FunctionName)));
			});
	}

	// QMetry Test Case:  UE-TC-22436 - Drag & Drop into Category
	// The manual case drags a function into a category in the Functions outliner. From automation we do
	// not perform a UI drag; we exercise the underlying move operation (SetNodeCategory) that the drag
	// gesture resolves to. The method is named for that move, not the UI gesture, to avoid implying we
	// drive the actual drag & drop widget.
	TEST_METHOD(Move_Function_Into_Category)
	{
		TestCommandBuilder
			.Do(TEXT("Create AnimNext System Asset"), [&]()
			{
				CreateAnimNextSystem();
			})
			.Then(TEXT("Add first Function and place it in a category"), [&]()
			{
				LibraryNode = UAFTestsUtilities::AddFunctionNode(AnimNextAsset, FunctionName);
				ASSERT_THAT(IsNotNull(LibraryNode));
				ASSERT_THAT(IsTrue(SetFunctionCategory(FunctionName, CategoryName)));
				ASSERT_THAT(AreEqual(CategoryName, GetFunctionCategory(FunctionName)));
			})
			.Then(TEXT("Add a second Function (uncategorized)"), [&]()
			{
				URigVMLibraryNode* SecondNode = UAFTestsUtilities::AddFunctionNode(AnimNextAsset, SecondFunctionName);
				ASSERT_THAT(IsNotNull(SecondNode));
				ASSERT_THAT(IsTrue(GetFunctionCategory(SecondFunctionName).IsEmpty()));
			})
			.Then(TEXT("Move the second function into the category"), [&]()
			{
				ASSERT_THAT(IsTrue(SetFunctionCategory(SecondFunctionName, CategoryName)));
				ASSERT_THAT(AreEqual(CategoryName, GetFunctionCategory(SecondFunctionName)));
			})
			.Then(TEXT("Add two more Functions (uncategorized)"), [&]()
			{
				URigVMLibraryNode* ThirdNode = UAFTestsUtilities::AddFunctionNode(AnimNextAsset, ThirdFunctionName);
				ASSERT_THAT(IsNotNull(ThirdNode));
				ASSERT_THAT(IsTrue(GetFunctionCategory(ThirdFunctionName).IsEmpty()));

				URigVMLibraryNode* FourthNode = UAFTestsUtilities::AddFunctionNode(AnimNextAsset, FourthFunctionName);
				ASSERT_THAT(IsNotNull(FourthNode));
				ASSERT_THAT(IsTrue(GetFunctionCategory(FourthFunctionName).IsEmpty()));
			})
			.Then(TEXT("Multi-select both functions and move them into the category in one go"), [&]()
			{
				const TArray<FString> FunctionsToMove = { ThirdFunctionName, FourthFunctionName };
				ASSERT_THAT(IsTrue(MoveFunctionsToCategory(FunctionsToMove, CategoryName)));
				ASSERT_THAT(AreEqual(CategoryName, GetFunctionCategory(ThirdFunctionName)));
				ASSERT_THAT(AreEqual(CategoryName, GetFunctionCategory(FourthFunctionName)));
			})
			.Until(TEXT("Execute Undo Batch Move"), [&]()
			{
				return GEditor->UndoTransaction();
			})
			.Then(TEXT("Assert a single Undo reverts the whole batch move"), [&]()
			{
				// Because the batch was wrapped in one undo bracket, a single undo restores both functions
				// to their uncategorized state at once.
				ASSERT_THAT(IsTrue(GetFunctionCategory(ThirdFunctionName).IsEmpty()));
				ASSERT_THAT(IsTrue(GetFunctionCategory(FourthFunctionName).IsEmpty()));
			});
	}

	// QMetry Test Case:  UE-TC-22437 - Hierarchy Bread Crumbs
	// Functions live in a nested graph reachable from the asset. Validate the function's contained graph
	// exists and that its node path reflects the nested hierarchy under the asset.
	TEST_METHOD(Hierarchy_Bread_Crumbs)
	{
		TestCommandBuilder
			.Do(TEXT("Create AnimNext System Asset"), [&]()
			{
				CreateAnimNextSystem();
			})
			.Then(TEXT("Add a Function"), [&]()
			{
				LibraryNode = UAFTestsUtilities::AddFunctionNode(AnimNextAsset);
				ASSERT_THAT(IsNotNull(LibraryNode));
			})
			.Then(TEXT("Assert the function opens a nested graph (bread crumb context)"), [&]()
			{
				EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(AnimNextAsset);
				ASSERT_THAT(IsNotNull(EditorData));

				// The function controller is keyed by the function name; its graph is the nested graph
				// the editor opens and to which the bread crumb trail points.
				URigVMController* FunctionController = CastChecked<IRigVMClientHost>(EditorData)->GetControllerByName(FunctionName);
				ASSERT_THAT(IsNotNull(FunctionController));
				ASSERT_THAT(IsNotNull(FunctionController->GetGraph()));

				// The contained graph's node path is rooted under the function, demonstrating the
				// hierarchical relationship surfaced by the bread crumbs.
				URigVMGraph* ContainedGraph = LibraryNode->GetContainedGraph();
				ASSERT_THAT(IsNotNull(ContainedGraph));
				ASSERT_THAT(IsTrue(ContainedGraph->GetNodePath().Contains(FunctionName)));
			});
	}

	// QMetry Test Case:  UE-TC-22438 - Collapse to Function
	// Build a minimal Run Anim Node -> Write System Output pipeline (matching the UAF Run-Anim-Node
	// boiler-plate), collapse the two execution-linked nodes into a function, and validate undo/redo.
	// A single unconnected node does not form a valid collapse; collapsing a connected pair does.
	TEST_METHOD(Collapse_To_Function)
	{
		TestCommandBuilder
			.Do(TEXT("Create AnimNext System Asset"), [&]()
			{
				CreateAnimNextSystem();
			})
			.Then(TEXT("Add Run Anim Node and Write System Output nodes"), [&]()
			{
				// Validate the editor data before resolving the host: GetClientHost() runs
				// CastChecked<IRigVMClientHost>(EditorData) internally, which would crash on a
				// null EditorData before any assertion below could report it. Fetch and check
				// first so the failure is a clean assertion rather than a CastChecked crash.
				EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(AnimNextAsset);
				ASSERT_THAT(IsNotNull(EditorData));
				IRigVMClientHost* Host = GetClientHost();

				URigVMController* Controller = Host->GetControllerByName(TEXT("RigVMGraph"));
				ASSERT_THAT(IsNotNull(Controller));
				ControllerGraph = Controller->GetGraph();
				ASSERT_THAT(IsNotNull(ControllerGraph));

				// Run Anim Node lives in a module this test does not link; add it by struct path (as the
				// Python boiler-plate does). Capture the actual node name the controller assigns.
				URigVMUnitNode* RunAnimNode = Controller->AddUnitNodeFromStructPath(RunAnimNodeStructPath, TEXT("Execute"), FVector2D(-170.0, 396.0));
				ASSERT_THAT(IsNotNull(RunAnimNode));
				RunAnimNodeName = RunAnimNode->GetFName().ToString();

				URigVMUnitNode* WriteOutputNode = Controller->AddUnitNode(FRigUnit_UAFWriteSystemOutput::StaticStruct(), TEXT("Execute"), FVector2D(684.0, 246.0));
				ASSERT_THAT(IsNotNull(WriteOutputNode));
				WriteSystemOutputName = WriteOutputNode->GetFName().ToString();

				ASSERT_THAT(IsNotNull(ControllerGraph->FindNodeByName(FName(RunAnimNodeName))));
				ASSERT_THAT(IsNotNull(ControllerGraph->FindNodeByName(FName(WriteSystemOutputName))));
			})
			.Then(TEXT("Link PrePhysics -> Run Anim Node execution pins"), [&]()
			{
				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(AnimNextAsset, TEXT("RigUnit_AnimNextPrePhysicsEvent.ExecuteContext"), RunAnimNodeName + TEXT(".ExecuteContext"))));
			})
			.Then(TEXT("Link Run Anim Node -> Write System Output execution pins"), [&]()
			{
				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(AnimNextAsset, RunAnimNodeName + TEXT(".ExecuteContext"), WriteSystemOutputName + TEXT(".ExecuteContext"))));
			})
			.Then(TEXT("Link Run Anim Node Result -> Write System Output Value"), [&]()
			{
				// Both pins are FUAFValueBundle on the v2 Run Anim Node, so this data link resolves.
				ASSERT_THAT(IsTrue(UAFTestsUtilities::AddLink(AnimNextAsset, RunAnimNodeName + TEXT(".Result"), WriteSystemOutputName + TEXT(".Value"))));
			})
			.Then(TEXT("Collapse the Run Anim Node and Write System Output nodes to a Function"), [&]()
			{
				TArray<FName> Nodes;
				Nodes.Add(FName(RunAnimNodeName));
				Nodes.Add(FName(WriteSystemOutputName));
				URigVMCollapseNode* CollapseNode = UAFTestsUtilities::CollapseNodes(AnimNextAsset, Nodes, CollapsedFunctionName, true);
				ASSERT_THAT(IsNotNull(CollapseNode));
				// The collapsed-to-function reference node now lives in the graph in place of the source nodes.
				ASSERT_THAT(IsNotNull(ControllerGraph->FindNodeByName(FName(CollapsedFunctionName))));
				ASSERT_THAT(IsNull(ControllerGraph->FindNodeByName(FName(RunAnimNodeName))));
				ASSERT_THAT(IsNull(ControllerGraph->FindNodeByName(FName(WriteSystemOutputName))));
			})
			.Until(TEXT("Execute Undo Collapse to Function"), [&]()
			{
				return GEditor->UndoTransaction();
			})
			.Then(TEXT("Assert Undo restores the source nodes and removes the function"), [&]()
			{
				ASSERT_THAT(IsNotNull(ControllerGraph->FindNodeByName(FName(RunAnimNodeName))));
				ASSERT_THAT(IsNotNull(ControllerGraph->FindNodeByName(FName(WriteSystemOutputName))));
				ASSERT_THAT(IsNull(ControllerGraph->FindNodeByName(FName(CollapsedFunctionName))));
			})
			.Until(TEXT("Execute Redo Collapse to Function"), [&]()
			{
				return GEditor->RedoTransaction();
			})
			.Then(TEXT("Assert Redo re-collapses to the function"), [&]()
			{
				ASSERT_THAT(IsNull(ControllerGraph->FindNodeByName(FName(RunAnimNodeName))));
				ASSERT_THAT(IsNull(ControllerGraph->FindNodeByName(FName(WriteSystemOutputName))));
				ASSERT_THAT(IsNotNull(ControllerGraph->FindNodeByName(FName(CollapsedFunctionName))));
			});
	}

	// QMetry Test Case:  UE-TC-22439 - Duplicate Function
	// Duplicate a function and validate the duplicate appears, then undo/redo the duplication.
	TEST_METHOD(Duplicate_Function)
	{
		TestCommandBuilder
			.Do(TEXT("Create AnimNext System Asset"), [&]()
			{
				CreateAnimNextSystem();
			})
			.Then(TEXT("Add a Function"), [&]()
			{
				LibraryNode = UAFTestsUtilities::AddFunctionNode(AnimNextAsset);
				ASSERT_THAT(IsNotNull(LibraryNode));
			})
			.Then(TEXT("Duplicate the Function"), [&]()
			{
				URigVMLibraryNode* DuplicateNode = DuplicateFunction(FunctionName);
				ASSERT_THAT(IsNotNull(DuplicateNode));
				// Capture the auto-assigned name from the node itself rather than guessing the
				// '_1' suffix ImportNodesFromText happens to produce; later undo/redo steps assert
				// against this captured name.
				DuplicateFunctionName = DuplicateNode->GetFName().ToString();
				ASSERT_THAT(IsNotNull(FindFunction(DuplicateFunctionName)));
			})
			.Until(TEXT("Execute Undo Duplicate"), [&]()
			{
				return GEditor->UndoTransaction();
			})
			.Then(TEXT("Assert Undo removes the duplicate"), [&]()
			{
				ASSERT_THAT(IsNull(FindFunction(DuplicateFunctionName)));
				ASSERT_THAT(IsNotNull(FindFunction(FunctionName)));
			})
			.Until(TEXT("Execute Redo Duplicate"), [&]()
			{
				return GEditor->RedoTransaction();
			})
			.Then(TEXT("Assert Redo restores the duplicate"), [&]()
			{
				ASSERT_THAT(IsNotNull(FindFunction(DuplicateFunctionName)));
			});
	}

	// QMetry Test Case:  UE-TC-22440 - Rename Function and Category
	// Rename a function, assign it a category, then rename the category.
	TEST_METHOD(Rename_Function_And_Category)
	{
		TestCommandBuilder
			.Do(TEXT("Create AnimNext System Asset"), [&]()
			{
				CreateAnimNextSystem();
			})
			.Then(TEXT("Add a Function"), [&]()
			{
				LibraryNode = UAFTestsUtilities::AddFunctionNode(AnimNextAsset);
				ASSERT_THAT(IsNotNull(LibraryNode));
				ASSERT_THAT(AreEqual(FunctionName, LibraryNode->GetNodeTitle()));
			})
			.Then(TEXT("Rename the function NewFunction -> MyFunction"), [&]()
			{
				ASSERT_THAT(IsTrue(RenameFunction(FunctionName, MyFunctionName)));
				ASSERT_THAT(IsNull(FindFunction(FunctionName)));
				ASSERT_THAT(IsNotNull(FindFunction(MyFunctionName)));
			})
			.Then(TEXT("Set the function's category to NewCategory"), [&]()
			{
				ASSERT_THAT(IsTrue(SetFunctionCategory(MyFunctionName, CategoryName)));
				ASSERT_THAT(AreEqual(CategoryName, GetFunctionCategory(MyFunctionName)));
			})
			.Then(TEXT("Rename the category NewCategory -> MyCategory"), [&]()
			{
				ASSERT_THAT(IsTrue(RenameFunctionCategory(MyFunctionName, MyCategoryName)));
				ASSERT_THAT(AreEqual(MyCategoryName, GetFunctionCategory(MyFunctionName)));
			});
	}

protected:
	void CreateAnimNextSystem()
	{
		const TSubclassOf<UUAFSystemFactory> SystemFactoryClass = UUAFSystemFactory::StaticClass();
		UObject* FactoryObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(GetTransientPackage(), SystemFactoryClass.Get()), UUAFSystem::StaticClass(), TEXT("NewAnimNextModule"));
		AnimNextAsset = CastChecked<UUAFSystem>(FactoryObject);
		ASSERT_THAT(IsNotNull(AnimNextAsset));
		ASSERT_THAT(IsTrue(AssetEditorSubsystem->OpenEditorForAsset(AnimNextAsset)));
	}

	IRigVMClientHost* GetClientHost()
	{
		EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(AnimNextAsset);
		return CastChecked<IRigVMClientHost>(EditorData);
	}

	// Finds a function (library node) by name in the asset's local function library.
	URigVMLibraryNode* FindFunction(const FString& InFunctionName)
	{
		URigVMFunctionLibrary* FunctionLibrary = GetClientHost()->GetLocalFunctionLibrary();
		if (!FunctionLibrary)
		{
			return nullptr;
		}
		return FunctionLibrary->FindFunction(FName(InFunctionName));
	}

	// Returns the function's category, or an empty string if uncategorized / not found.
	FString GetFunctionCategory(const FString& InFunctionName)
	{
		if (URigVMLibraryNode* Function = FindFunction(InFunctionName))
		{
			return Function->GetNodeCategory();
		}
		return FString();
	}

	// Sets (or clears, when InCategory is empty) the category of a function. Mirrors the editor's
	// SetNodeCategory call used by the Functions outliner drag & drop and Category field.
	bool SetFunctionCategory(const FString& InFunctionName, const FString& InCategory)
	{
		URigVMLibraryNode* Function = FindFunction(InFunctionName);
		if (URigVMCollapseNode* CollapseNode = Cast<URigVMCollapseNode>(Function))
		{
			if (URigVMController* Controller = GetClientHost()->GetController(CollapseNode->GetGraph()))
			{
				return Controller->SetNodeCategory(CollapseNode, InCategory);
			}
		}
		return false;
	}

	// Moves multiple functions into a category in a single operation, mirroring the editor's multi-select
	// drag & drop. All moves are wrapped in one undo bracket so the batch behaves as a single user action
	// (and a single undo). Returns true only if every function was moved successfully.
	bool MoveFunctionsToCategory(const TArray<FString>& InFunctionNames, const FString& InCategory)
	{
		IRigVMClientHost* Host = GetClientHost();

		// All functions in an asset share the local function library's controller; resolve it once.
		URigVMFunctionLibrary* FunctionLibrary = Host->GetLocalFunctionLibrary();
		if (!FunctionLibrary)
		{
			return false;
		}
		URigVMController* Controller = Host->GetController(FunctionLibrary);
		if (!Controller)
		{
			return false;
		}

		bool bAllMoved = true;
		Controller->OpenUndoBracket(TEXT("Move Functions To Category"));
		for (const FString& FunctionToMove : InFunctionNames)
		{
			URigVMCollapseNode* CollapseNode = Cast<URigVMCollapseNode>(FindFunction(FunctionToMove));
			if (!CollapseNode || !Controller->SetNodeCategory(CollapseNode, InCategory))
			{
				bAllMoved = false;
				break;
			}
		}

		if (bAllMoved)
		{
			Controller->CloseUndoBracket();
		}
		else
		{
			// Roll the partial batch back so a failure leaves no half-applied move behind.
			Controller->CancelUndoBracket();
		}
		return bAllMoved;
	}

	// Renames the category currently assigned to a function by reassigning the function to a new
	// category name. This is the function-side equivalent of the outliner's category rename.
	bool RenameFunctionCategory(const FString& InFunctionName, const FString& InNewCategory)
	{
		return SetFunctionCategory(InFunctionName, InNewCategory);
	}

	// Renames a function within the local function library (RenameFunction must be invoked on the
	// function library's own controller). The editor's outliner rename path wraps this in a
	// FRigVMControllerCompileBracketScope (see FunctionOutlinerEntry.cpp) so the modification
	// notifications are batched into a single recompile; without that bracket, renaming a function in an
	// open editor drives an auto-recompile-on-tick loop that never settles (manifested as a hang). We
	// mirror that bracket here to match the real editor behavior.
	bool RenameFunction(const FString& InOldName, const FString& InNewName)
	{
		IRigVMClientHost* Host = GetClientHost();
		URigVMFunctionLibrary* FunctionLibrary = Host->GetLocalFunctionLibrary();
		if (!FunctionLibrary)
		{
			return false;
		}
		if (URigVMController* LibraryController = Host->GetController(FunctionLibrary))
		{
			FRigVMControllerCompileBracketScope CompileScope(LibraryController);
			return LibraryController->RenameFunction(FName(InOldName), FName(InNewName));
		}
		return false;
	}

	bool IsFunctionPublic(const FString& InFunctionName)
	{
		return GetClientHost()->IsFunctionPublic(FName(InFunctionName));
	}

	void SetFunctionPublic(const FString& InFunctionName, bool bInIsPublic)
	{
		GetClientHost()->MarkFunctionPublic(FName(InFunctionName), bInIsPublic);
	}

	// Duplicates a function by exporting its node to text and re-importing it into the function
	// library, matching the editor's Functions outliner "Duplicate" action.
	URigVMLibraryNode* DuplicateFunction(const FString& InFunctionName)
	{
		IRigVMClientHost* Host = GetClientHost();
		URigVMLibraryNode* Function = FindFunction(InFunctionName);
		if (!Function)
		{
			return nullptr;
		}

		URigVMController* SourceController = Host->GetController(Function->GetGraph());
		if (!SourceController)
		{
			return nullptr;
		}

		TArray<FName> NodeNamesToExport;
		NodeNamesToExport.Add(Function->GetFName());
		const FString FunctionNodeText = SourceController->ExportNodesToText(NodeNamesToExport);

		URigVMController* LibraryController = Host->GetOrCreateController(Host->GetLocalFunctionLibrary());
		if (!LibraryController)
		{
			return nullptr;
		}

		const TArray<FName> ImportedNodeNames = LibraryController->ImportNodesFromText(FunctionNodeText, true, true);
		if (ImportedNodeNames.Num() == 0)
		{
			return nullptr;
		}

		return Host->GetLocalFunctionLibrary()->FindFunction(ImportedNodeNames[0]);
	}

	// Removes a function from the local function library, matching the editor's "Delete" action.
	bool RemoveFunction(const FString& InFunctionName)
	{
		IRigVMClientHost* Host = GetClientHost();
		URigVMLibraryNode* Function = FindFunction(InFunctionName);
		if (!Function)
		{
			return false;
		}
		if (URigVMController* Controller = Host->GetController(Function->GetGraph()))
		{
			return Controller->RemoveFunctionFromLibrary(Function->GetFName());
		}
		return false;
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
