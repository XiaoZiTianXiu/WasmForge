// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "HAL/PlatformTime.h"
#include "Misc/AutomationTest.h"
#include "PCGGraph.h"
#include "PCGNode.h"
#include "PCGSubgraph.h"
#include "ProceduralVegetation.h"
#include "ProceduralVegetationEditorSubsystem.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::ProceduralVegetationEditor::ExecutionTests
{
	constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
	constexpr double TimeoutSeconds = 120.0;
	const TCHAR* const GrowerTypeName = TEXT("ProceduralVegetationGrower");

	UProceduralVegetationEditorSubsystem* GetSubsystem()
	{
		return GEditor ? GEditor->GetEditorSubsystem<UProceduralVegetationEditorSubsystem>() : nullptr;
	}

	// Transient, so the tests never modify or save real assets.
	TStrongObjectPtr<UProceduralVegetation> CreateTransientAsset()
	{
		TStrongObjectPtr<UProceduralVegetation> Asset(NewObject<UProceduralVegetation>(GetTransientPackage(), NAME_None, RF_Transient));
		Asset->CreateGraph();
		return Asset;
	}

	// The first sample currently hits an ensure in the PVE bone builder (PVBoneTreeBuilder.cpp), so this uses the
	// second one. Switch back to the first sample once that's fixed.
	TStrongObjectPtr<UProceduralVegetation> CreateTransientCopyOfSecondSample(UProceduralVegetationEditorSubsystem& Subsystem)
	{
		const TArray<FString> SamplePaths = Subsystem.ListAssets(TEXT("/ProceduralVegetationEditor"));
		UProceduralVegetation* Sample = SamplePaths.Num() > 1 ? LoadObject<UProceduralVegetation>(nullptr, *SamplePaths[1]) : nullptr;
		return TStrongObjectPtr<UProceduralVegetation>(Sample ? DuplicateObject(Sample, GetTransientPackage()) : nullptr);
	}

	// These node classes are private to the ProceduralVegetation module, so they're found by path.
	UPCGNode* AddNodeByClassPath(UProceduralVegetation& Asset, const TCHAR* ClassPath, UPCGSettings*& OutSettings)
	{
		OutSettings = nullptr;
		UPCGGraph* Graph = Cast<UPCGGraph>(Asset.GetGraph());
		UClass* SettingsClass = UClass::TryFindTypeSlow<UClass>(ClassPath, EFindFirstObjectOptions::ExactClass);
		return Graph && SettingsClass ? Graph->AddNodeOfType(SettingsClass, OutSettings) : nullptr;
	}

	FString DescribeMessages(const FPVEExecutionResult& Value)
	{
		FString Description;
		for (const FPVEExecutionMessage& Message : Value.Messages)
		{
			Description += FString::Printf(TEXT("\n%s %s: %s"), *Message.Severity, *Message.NodeName, *Message.Message);
		}
		return Description;
	}

	// Executions finish on later frames, so each test's checks run in a latent command queued after this one. On timeout
	// the execution is cancelled, so the checks see a cancelled result and nothing stays kept for later tests.
	void AddWaitForCompletion(FAutomationTestBase& Test, const TStrongObjectPtr<UProceduralVegetation>& Asset, const TStrongObjectPtr<UPVEExecutionAsyncResult>& Result)
	{
		const double StartTime = FPlatformTime::Seconds();
		Test.AddCommand(new FFunctionLatentCommand([&Test, Asset, Result, StartTime]()
		{
			if (Result->bIsComplete)
			{
				return true;
			}
			if (FPlatformTime::Seconds() - StartTime > TimeoutSeconds)
			{
				Test.AddError(TEXT("The execution didn't finish in time, so it was cancelled."));
				GetSubsystem()->CancelExecution(Asset.Get());
				return true;
			}
			return false;
		}));
	}

	void TestNodeErrorReported(FAutomationTestBase& Test, const UPVEExecutionAsyncResult& Result, const FString& NodeName)
	{
		const FPVEExecutionResult& Value = Result.Value;
		Test.TestEqual(TEXT("Error"), Result.Error, FString());
		Test.TestFalse(TEXT("Not succeeded"), Value.bSucceeded);
		Test.TestTrue(FString::Printf(TEXT("An error reported by '%s'. Messages:%s"), *NodeName, *DescribeMessages(Value)),
			Value.Messages.ContainsByPredicate([&NodeName](const FPVEExecutionMessage& Message)
			{
				return Message.Severity == TEXT("Error") && Message.NodeName == NodeName;
			}));
	}

	// Node errors are logged as errors, which would fail the test. Suppressing them only changes the test's report:
	// PCG's message capture still receives them as errors.
	class FNodeErrorTestBase : public FAutomationTestBase
	{
	public:
		FNodeErrorTestBase(const FString& InName, const bool bInComplexTask)
			: FAutomationTestBase(InName, bInComplexTask)
		{
		}

		virtual bool SuppressLogErrors() override
		{
			return true;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPVEExecutionSampleCompletesTest, "PVE.EditorSubsystem.Execution.SampleCompletes", UE::ProceduralVegetationEditor::ExecutionTests::TestFlags)
bool FPVEExecutionSampleCompletesTest::RunTest(const FString& Parameters)
{
	using namespace UE::ProceduralVegetationEditor::ExecutionTests;

	UProceduralVegetationEditorSubsystem* Subsystem = GetSubsystem();
	UTEST_NOT_NULL("PVE editor subsystem", Subsystem);
	const TStrongObjectPtr<UProceduralVegetation> Asset = CreateTransientCopyOfSecondSample(*Subsystem);
	UTEST_NOT_NULL("Transient copy of the second shipped sample", Asset.Get());

	const TStrongObjectPtr<UPVEExecutionAsyncResult> Result(Subsystem->ExecuteGraph(Asset.Get()));
	AddWaitForCompletion(*this, Asset, Result);
	AddCommand(new FFunctionLatentCommand([this, Asset, Result]()
	{
		TestEqual(TEXT("Error"), Result->Error, FString());
		TestTrue(FString::Printf(TEXT("Succeeded. Messages:%s"), *DescribeMessages(Result->Value)), Result->Value.bSucceeded);
		const FPVEExecutionState State = GetSubsystem()->GetExecutionState(Asset.Get());
		TestTrue(TEXT("Kept, finished and up to date"), State.bHasResult && !State.bIsRunning && !State.bIsOutOfDate);
		return true;
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPVEExecutionEditDuringExecutionTest, "PVE.EditorSubsystem.Execution.EditDuringExecutionMarksOutOfDate", UE::ProceduralVegetationEditor::ExecutionTests::TestFlags)
bool FPVEExecutionEditDuringExecutionTest::RunTest(const FString& Parameters)
{
	using namespace UE::ProceduralVegetationEditor::ExecutionTests;

	UProceduralVegetationEditorSubsystem* Subsystem = GetSubsystem();
	UTEST_NOT_NULL("PVE editor subsystem", Subsystem);
	const TStrongObjectPtr<UProceduralVegetation> Asset = CreateTransientAsset();

	const TStrongObjectPtr<UPVEExecutionAsyncResult> Result(Subsystem->ExecuteGraph(Asset.Get()));
	// PCG runs the execution on later frames, so this edit always lands while it's in progress.
	Subsystem->AddNode(Asset.Get(), GrowerTypeName);

	AddWaitForCompletion(*this, Asset, Result);
	AddCommand(new FFunctionLatentCommand([this, Asset, Result]()
	{
		const FPVEExecutionResult& Value = Result->Value;
		TestEqual(TEXT("Error"), Result->Error, FString());
		TestTrue(TEXT("Out of date"), Value.bIsOutOfDate);
		TestFalse(TEXT("Not succeeded"), Value.bSucceeded);
		TestTrue(TEXT("Has the out-of-date warning"), Value.Messages.ContainsByPredicate([](const FPVEExecutionMessage& Message)
		{
			return Message.Message.Contains(TEXT("out of date"));
		}));
		const FPVEExecutionState State = GetSubsystem()->GetExecutionState(Asset.Get());
		TestTrue(TEXT("Kept but out of date"), State.bHasResult && State.bIsOutOfDate);
		return true;
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPVEExecutionSubgraphSourceEditTest, "PVE.EditorSubsystem.Execution.SubgraphSourceEditMarksParentOutOfDate", UE::ProceduralVegetationEditor::ExecutionTests::TestFlags)
bool FPVEExecutionSubgraphSourceEditTest::RunTest(const FString& Parameters)
{
	using namespace UE::ProceduralVegetationEditor::ExecutionTests;

	UProceduralVegetationEditorSubsystem* Subsystem = GetSubsystem();
	UTEST_NOT_NULL("PVE editor subsystem", Subsystem);
	const TStrongObjectPtr<UProceduralVegetation> Child = CreateTransientAsset();
	const TStrongObjectPtr<UProceduralVegetation> Parent = CreateTransientAsset();

	UPCGSettings* Settings = nullptr;
	AddNodeByClassPath(*Parent, TEXT("/Script/ProceduralVegetation.PVSubgraphSettings"), Settings);
	UPCGBaseSubgraphSettings* SubgraphSettings = Cast<UPCGBaseSubgraphSettings>(Settings);
	UTEST_NOT_NULL("Subgraph node in the parent graph", SubgraphSettings);
	SubgraphSettings->SetSubgraph(Child->GetGraph());

	const TStrongObjectPtr<UPVEExecutionAsyncResult> Result(Subsystem->ExecuteGraph(Parent.Get()));
	AddWaitForCompletion(*this, Parent, Result);
	AddCommand(new FFunctionLatentCommand([this, Child, Parent, Result]()
	{
		TestEqual(TEXT("Error"), Result->Error, FString());
		UProceduralVegetationEditorSubsystem* LatentSubsystem = GetSubsystem();
		TestFalse(TEXT("Up to date before the edit"), LatentSubsystem->GetExecutionState(Parent.Get()).bIsOutOfDate);
		LatentSubsystem->AddNode(Child.Get(), GrowerTypeName);
		TestTrue(TEXT("Editing the Subgraph's source marks the parent out of date"), LatentSubsystem->GetExecutionState(Parent.Get()).bIsOutOfDate);
		return true;
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPVEExecutionNodeWarningTest, "PVE.EditorSubsystem.Execution.NodeWarningIsReported", UE::ProceduralVegetationEditor::ExecutionTests::TestFlags)
bool FPVEExecutionNodeWarningTest::RunTest(const FString& Parameters)
{
	using namespace UE::ProceduralVegetationEditor::ExecutionTests;

	UProceduralVegetationEditorSubsystem* Subsystem = GetSubsystem();
	UTEST_NOT_NULL("PVE editor subsystem", Subsystem);
	const TStrongObjectPtr<UProceduralVegetation> Asset = CreateTransientAsset();

	// A Growth Data Loader with no asset always logs a warning. Warnings don't fail the test, so it needs no
	// AddExpectedError, which would downgrade the message to Verbose and hide it from PCG's message capture.
	UPCGSettings* Settings = nullptr;
	const UPCGNode* WarningNode = AddNodeByClassPath(*Asset, TEXT("/Script/ProceduralVegetation.PVGrowthDataLoaderSettings"), Settings);
	UTEST_NOT_NULL("Growth Data Loader node", WarningNode);
	const FString WarningNodeName = WarningNode->GetName();

	const TStrongObjectPtr<UPVEExecutionAsyncResult> Result(Subsystem->ExecuteGraph(Asset.Get()));
	AddWaitForCompletion(*this, Asset, Result);
	AddCommand(new FFunctionLatentCommand([this, Result, WarningNodeName]()
	{
		const FPVEExecutionResult& Value = Result->Value;
		TestEqual(TEXT("Error"), Result->Error, FString());
		TestTrue(FString::Printf(TEXT("Warnings don't fail the execution. Messages:%s"), *DescribeMessages(Value)), Value.bSucceeded);
		TestTrue(FString::Printf(TEXT("A warning reported by '%s'. Messages:%s"), *WarningNodeName, *DescribeMessages(Value)),
			Value.Messages.ContainsByPredicate([&WarningNodeName](const FPVEExecutionMessage& Message)
			{
				return Message.Severity == TEXT("Warning") && Message.NodeName == WarningNodeName
					&& Message.Message.Contains(TEXT("Growth asset is not set"));
			}));
		return true;
	}));
	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPVEExecutionNodeErrorTest, UE::ProceduralVegetationEditor::ExecutionTests::FNodeErrorTestBase, "PVE.EditorSubsystem.Execution.NodeErrorIsReported", UE::ProceduralVegetationEditor::ExecutionTests::TestFlags)
bool FPVEExecutionNodeErrorTest::RunTest(const FString& Parameters)
{
	using namespace UE::ProceduralVegetationEditor::ExecutionTests;

	UProceduralVegetationEditorSubsystem* Subsystem = GetSubsystem();
	UTEST_NOT_NULL("PVE editor subsystem", Subsystem);
	const TStrongObjectPtr<UProceduralVegetation> Asset = CreateTransientAsset();

	// The deprecated Importer node always reports an error on the graph, which makes it a reliable failing node.
	UPCGSettings* Settings = nullptr;
	const UPCGNode* ErrorNode = AddNodeByClassPath(*Asset, TEXT("/Script/ProceduralVegetation.PVImporterSettings"), Settings);
	UTEST_NOT_NULL("Importer node", ErrorNode);
	const FString ErrorNodeName = ErrorNode->GetName();

	const TStrongObjectPtr<UPVEExecutionAsyncResult> FirstResult(Subsystem->ExecuteGraph(Asset.Get()));
	AddWaitForCompletion(*this, Asset, FirstResult);
	AddCommand(new FFunctionLatentCommand([this, Asset, FirstResult, ErrorNodeName]()
	{
		TestNodeErrorReported(*this, *FirstResult, ErrorNodeName);

		// PCG doesn't cache a node that reported on the graph, so executing the unchanged graph again must report the
		// error again.
		const TStrongObjectPtr<UPVEExecutionAsyncResult> SecondResult(GetSubsystem()->ExecuteGraph(Asset.Get()));
		AddWaitForCompletion(*this, Asset, SecondResult);
		AddCommand(new FFunctionLatentCommand([this, SecondResult, ErrorNodeName]()
		{
			TestNodeErrorReported(*this, *SecondResult, ErrorNodeName);
			return true;
		}));
		return true;
	}));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
