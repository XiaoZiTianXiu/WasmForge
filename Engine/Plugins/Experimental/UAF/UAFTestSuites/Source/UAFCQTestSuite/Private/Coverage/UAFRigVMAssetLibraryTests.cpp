// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// UAF coverage plan: script API on UUAFRigVMAssetLibrary.
// Pins controller creation and the script errors for invalid input.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFVariablesTestTypes.h"

#include "CQTest.h"
#include "AnimNextTest.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "Entries/AnimNextEventGraphEntry.h"
#include "IAnimNextRigVMGraphInterface.h"
#include "Module/RigUnit_AnimNextModuleEvents.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/RigVMFunctionLibrary.h"
#include "RigVMModel/RigVMGraph.h"
#include "RigVMModel/Nodes/RigVMLibraryNode.h"
#include "UAFTestBlueprintLibrary.h"
#include "UncookedOnlyUtils.h"

namespace UE::UAF::Coverage::VariablesSystems
{

TEST_CLASS(FUAFRigVMAssetLibraryTests, "Animation.UAF.Coverage.RigVMAssetLibrary")
{
	TArray<UObject*> Assets;

	AFTER_EACH()
	{
		DeleteAssets(Assets);
		UE::UAF::Tests::FUtils::CleanupAfterTests();
	}

	UUAFSystem* Track(UUAFSystem* InSystem)
	{
		Assets.Add(InSystem);
		return InSystem;
	}

	TEST_METHOD(GetOrCreateController_CreatesControllerForGraphWithoutOne)
	{
		UUAFSystem* System = Track(CreateSystem(TEXT("SYS_LibCreateController")));
		ASSERT_THAT(IsNotNull(System));

		// The RigVM client has never seen this graph, so it has no controller yet.
		URigVMGraph* Graph = NewObject<URigVMGraph>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System), NAME_None, RF_Transient);
		ASSERT_THAT(IsNull(UUAFRigVMAssetLibrary::GetController(System, Graph), TEXT("Precondition: the graph has no controller")));

		URigVMController* Controller = UUAFRigVMAssetLibrary::GetOrCreateController(System, Graph);
		ASSERT_THAT(IsNotNull(Controller));
		ASSERT_THAT(IsTrue(Controller->GetGraph() == Graph));
		ASSERT_THAT(IsTrue(UUAFRigVMAssetLibrary::GetController(System, Graph) == Controller, TEXT("GetController finds the created controller")));
	}

	TEST_METHOD(GetOrCreateController_GraphFromAnotherAsset_ReportsError)
	{
		UUAFSystem* SystemA = Track(CreateSystem(TEXT("SYS_LibForeignGraphA")));
		UUAFSystem* SystemB = Track(CreateSystem(TEXT("SYS_LibForeignGraphB")));
		ASSERT_THAT(IsNotNull(SystemA));
		ASSERT_THAT(IsNotNull(SystemB));

		URigVMGraph* GraphB = UUAFRigVMAssetLibrary::GetDefaultModel(SystemB);
		ASSERT_THAT(IsNotNull(GraphB));

		TestRunner->AddExpectedError(TEXT("UUAFRigVMAssetLibrary::GetOrCreateController: Graph"), EAutomationExpectedErrorFlags::Contains, 1);
		ASSERT_THAT(IsNull(UUAFRigVMAssetLibrary::GetOrCreateController(SystemA, GraphB)));
		ASSERT_THAT(IsNull(UUAFRigVMAssetLibrary::GetController(SystemA, GraphB), TEXT("No controller for the foreign graph is registered in SystemA")));
	}

	TEST_METHOD(GetControllerByEntryName_FindsEventGraph)
	{
		UUAFSystem* System = Track(CreateSystem(TEXT("SYS_LibControllerByEntryName")));
		ASSERT_THAT(IsNotNull(System));

		UAnimNextEventGraphEntry* Entry = UUAFRigVMAssetLibrary::AddEventGraph(System, TEXT("OnUpdate"), FRigUnit_AnimNextPrePhysicsEvent::StaticStruct(), false, false);
		ASSERT_THAT(IsNotNull(Entry));
		const IUAFRigVMGraphInterface* GraphInterface = Entry;
		URigVMGraph* Graph = GraphInterface->GetRigVMGraph();
		ASSERT_THAT(IsNotNull(Graph));
		ASSERT_THAT(IsTrue(Graph->GetName() != TEXT("OnUpdate") && Graph->GetGraphName() != TEXT("OnUpdate"), TEXT("Precondition: the RigVM model name differs from the entry name")));

		URigVMController* Controller = UUAFRigVMAssetLibrary::GetControllerByEntryName(System, TEXT("OnUpdate"));
		ASSERT_THAT(IsNotNull(Controller, TEXT("An event graph is found by its entry name")));
		ASSERT_THAT(IsTrue(Controller->GetGraph() == Graph));
		ASSERT_THAT(IsNull(UUAFRigVMAssetLibrary::GetControllerByEntryName(System, TEXT("NoSuchEntry"))));
	}

	TEST_METHOD(GetControllerByEntryName_EntryWithoutGraph_ReturnsNull)
	{
		UUAFSystem* System = Track(CreateSystem(TEXT("SYS_LibControllerGraphlessEntry")));
		ASSERT_THAT(IsNotNull(System));

		UAnimNextEventGraphEntry* Entry = UUAFRigVMAssetLibrary::AddEventGraph(System, TEXT("OnUpdate"), FRigUnit_AnimNextPrePhysicsEvent::StaticStruct(), false, false);
		ASSERT_THAT(IsNotNull(Entry));
		const IUAFRigVMGraphInterface* GraphInterface = Entry;
		ASSERT_THAT(IsTrue(UUAFTestBlueprintLibrary::RemoveGraphKeepingEntry(System, GraphInterface->GetRigVMGraph()), TEXT("Precondition: the entry is kept without a graph")));

		ASSERT_THAT(IsNull(UUAFRigVMAssetLibrary::GetControllerByEntryName(System, TEXT("OnUpdate"))));
	}

	TEST_METHOD(GetControllerByEntryName_FunctionWithSameName_EachLookupFindsItsOwnGraph)
	{
		UUAFSystem* System = Track(CreateSystem(TEXT("SYS_LibControllerNameClash")));
		ASSERT_THAT(IsNotNull(System));

		UAnimNextEventGraphEntry* Entry = UUAFRigVMAssetLibrary::AddEventGraph(System, TEXT("Shared"), FRigUnit_AnimNextPrePhysicsEvent::StaticStruct(), false, false);
		ASSERT_THAT(IsNotNull(Entry));
		const IUAFRigVMGraphInterface* GraphInterface = Entry;
		URigVMGraph* EventGraph = GraphInterface->GetRigVMGraph();
		ASSERT_THAT(IsNotNull(EventGraph));

		URigVMLibraryNode* Function = UUAFRigVMAssetLibrary::AddFunction(System, TEXT("Shared"), true, false, false);
		ASSERT_THAT(IsNotNull(Function));
		URigVMGraph* FunctionGraph = Function->GetContainedGraph();
		ASSERT_THAT(IsNotNull(FunctionGraph));

		URigVMController* EventController = UUAFRigVMAssetLibrary::GetControllerByEntryName(System, TEXT("Shared"));
		ASSERT_THAT(IsNotNull(EventController));
		ASSERT_THAT(IsTrue(EventController->GetGraph() == EventGraph, TEXT("The entry lookup finds the event graph")));

		URigVMController* FunctionController = UUAFRigVMAssetLibrary::GetControllerByName(System, TEXT("Shared"));
		ASSERT_THAT(IsNotNull(FunctionController));
		ASSERT_THAT(IsTrue(FunctionController->GetGraph() == FunctionGraph, TEXT("The graph name lookup finds the function graph")));
	}

	TEST_METHOD(NullAsset_ReportsErrorAndReturnsEmpty)
	{
		const TCHAR* FunctionNames[] =
		{
			TEXT("GetDefaultModel"),
			TEXT("GetAllModels"),
			TEXT("GetLocalFunctionLibrary"),
			TEXT("GetOrCreateLocalFunctionLibrary"),
			TEXT("GetController"),
			TEXT("GetControllerByName"),
			TEXT("GetControllerByEntryName"),
			TEXT("GetOrCreateController"),
			TEXT("RecompileVM"),
			TEXT("GetCompilationState"),
		};
		for (const TCHAR* FunctionName : FunctionNames)
		{
			TestRunner->AddExpectedError(FString::Printf(TEXT("UUAFRigVMAssetLibrary::%s: Invalid asset supplied."), FunctionName), EAutomationExpectedErrorFlags::Contains, 1);
		}

		ASSERT_THAT(IsNull(UUAFRigVMAssetLibrary::GetDefaultModel(nullptr)));
		ASSERT_THAT(AreEqual(0, UUAFRigVMAssetLibrary::GetAllModels(nullptr).Num()));
		ASSERT_THAT(IsNull(UUAFRigVMAssetLibrary::GetLocalFunctionLibrary(nullptr)));
		ASSERT_THAT(IsNull(UUAFRigVMAssetLibrary::GetOrCreateLocalFunctionLibrary(nullptr)));
		ASSERT_THAT(IsNull(UUAFRigVMAssetLibrary::GetController(nullptr)));
		ASSERT_THAT(IsNull(UUAFRigVMAssetLibrary::GetControllerByName(nullptr, TEXT("RigVMGraph"))));
		ASSERT_THAT(IsNull(UUAFRigVMAssetLibrary::GetControllerByEntryName(nullptr, TEXT("OnUpdate"))));
		ASSERT_THAT(IsNull(UUAFRigVMAssetLibrary::GetOrCreateController(nullptr)));
		UUAFRigVMAssetLibrary::RecompileVM(nullptr);
		ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::Invalid, UUAFRigVMAssetLibrary::GetCompilationState(nullptr)));
	}
};

} // namespace UE::UAF::Coverage::VariablesSystems

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
