// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/RigMapperGraphPatchService.h"

#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "RigMapperDefinition.h"
#include "RigMapperProcessor.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraph.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraphNode.h"
#include "RigMapperGraph/RigMapperGraphEditService.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::RigMapper::CrossRig::PatchServiceTests
{
	// Use the engine's transbuffer initialization, but never reset or consume the user's undo history.
	class FScopedTestTransactor
	{
	public:
		FScopedTestTransactor()
		{
			if (GEditor && GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting)
			{
				Original.Reset(GEditor->Trans.Get());
				Buffer.Reset(NewObject<UTransBuffer>(GetTransientPackage()));
				Buffer->Initialize(8 * 1024 * 1024);
				GEditor->Trans = Buffer.Get();
			}
		}

		~FScopedTestTransactor()
		{
			if (Buffer.IsValid())
			{
				GEditor->Trans = Original.Get();
			}
		}

		UTransBuffer* Get() const
		{
			return Buffer.Get();
		}

	private:
		TStrongObjectPtr<UTransactor> Original;
		TStrongObjectPtr<UTransBuffer> Buffer;
	};

	struct FNotificationCounts
	{
		explicit FNotificationCounts(URigMapperDefinition* InDefinition, URigMapperDefinitionEditorGraph* InGraph = nullptr)
			: Graph(InGraph)
		{
			DefinitionHandle = FRigMapperGraphPatchService::OnDefinitionPatched().AddLambda(
				[this, InDefinition](URigMapperDefinition* InPatched)
				{
					if (InPatched == InDefinition)
					{
						++DefinitionPatched;
					}
				});
			if (Graph)
			{
				GraphHandle = Graph->AddOnGraphChangedHandler(FOnGraphChanged::FDelegate::CreateLambda(
					[this](const FEdGraphEditAction&)
					{
						++GraphChanged;
					}));
				StructureHandle = Graph->OnGraphStructureUpdated.AddLambda([this]()
				{
					++StructureUpdated;
				});
				DirtyHandle = Graph->OnDefinitionDirtyStateChanged.AddLambda([this]()
				{
					++DirtyChanged;
				});
			}
		}

		~FNotificationCounts()
		{
			FRigMapperGraphPatchService::OnDefinitionPatched().Remove(DefinitionHandle);
			if (Graph)
			{
				Graph->RemoveOnGraphChangedHandler(GraphHandle);
				Graph->OnGraphStructureUpdated.Remove(StructureHandle);
				Graph->OnDefinitionDirtyStateChanged.Remove(DirtyHandle);
			}
		}

		int32 DefinitionPatched = 0;
		int32 GraphChanged = 0;
		int32 StructureUpdated = 0;
		int32 DirtyChanged = 0;
		URigMapperDefinitionEditorGraph* Graph = nullptr;
		FDelegateHandle DefinitionHandle;
		FDelegateHandle GraphHandle;
		FDelegateHandle StructureHandle;
		FDelegateHandle DirtyHandle;
	};

	static URigMapperDefinition* MakeDefinition()
	{
		URigMapperDefinition* Definition = NewObject<URigMapperDefinition>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional);
		Definition->Inputs.Add(TEXT("SourceA"));
		Definition->Inputs.Add(TEXT("SourceB"));
		return Definition;
	}

	static FRigMapperGraphPatch MakeAddWeightedSum(const FString& InName, const FString& InInput, double InWeight)
	{
		FRigMapperGraphPatch Patch;
		Patch.Op = ERigMapperGraphPatchOp::AddNode;
		Patch.NodeName = InName;
		Patch.NodeType = ERigMapperFeatureType::WeightedSum;
		Patch.InputWeights.Add(InInput, InWeight);
		return Patch;
	}

	static bool HasErrorContaining(const FRigMapperGraphPatchResult& InResult, const TCHAR* InText)
	{
		return InResult.Validation.Messages.ContainsByPredicate([InText](const FRigMapperValidationMessage& Message)
		{
			return Message.Severity == ERigMapperValidationSeverity::Error && Message.Message.Contains(InText);
		});
	}

	static void CheckRejectedConnectionBatch(
		FAutomationTestBase& InTest, URigMapperDefinition* InDefinition, UTransBuffer* InTransactions,
		const FRigMapperGraphPatch& InRejectedPatch)
	{
		const uint32 BeforeHash = InDefinition->ComputeContentHash();
		const int32 BeforeUndoCount = InTransactions->GetQueueLength();
		FNotificationCounts Notifications(InDefinition);
		for (bool bStop : { true, false })
		{
			FRigMapperGraphPatchBatch Batch;
			Batch.bStopOnFirstFailure = bStop;
			Batch.Patches.Add(MakeAddWeightedSum(TEXT("StagedBefore"), TEXT("SourceA"), 0.75));
			Batch.Patches.Add(InRejectedPatch);
			Batch.Patches.Add(MakeAddWeightedSum(TEXT("StagedAfter"), TEXT("SourceB"), 0.25));
			const FRigMapperGraphPatchBatchResult Result = FRigMapperGraphPatchService::ApplyPatchBatch(InDefinition, Batch);
			InTest.TestFalse(TEXT("An invalid connection rejects the entire batch"), Result.bSucceeded);
			InTest.TestEqual(TEXT("Connection rejection respects the diagnostic stop flag"), Result.Results.Num(), bStop ? 2 : 3);
			for (const FRigMapperGraphPatchResult& Operation : Result.Results)
			{
				InTest.TestFalse(TEXT("No operation in the rejected connection batch claims success"), Operation.bSucceeded);
			}
			InTest.TestEqual(TEXT("Neither preceding nor following staged edits leak"), InDefinition->ComputeContentHash(), BeforeHash);
			InTest.TestEqual(TEXT("Rejected connections emit no definition events"), Notifications.DefinitionPatched, 0);
			InTest.TestEqual(TEXT("Rejected connections create no undo units"), InTransactions->GetQueueLength(), BeforeUndoCount);
		}
	}

	static FRigMapperGraphPatch MakeWeightPatch(const FString& InInput, double InWeight)
	{
		FRigMapperGraphPatch Patch;
		Patch.Op = ERigMapperGraphPatchOp::SetNodeWeight;
		Patch.NodeName = TEXT("WsA");
		Patch.InputWeights.Add(InInput, InWeight);
		return Patch;
	}

	static URigMapperDefinitionEditorGraph* MakeGraph(URigMapperDefinition* InDefinition)
	{
		FRigMapperWsFeature Feature(TEXT("WsA"));
		Feature.Inputs.Add(TEXT("SourceA"), 0.5);
		Feature.Inputs.Add(TEXT("SourceB"), 0.25);
		InDefinition->Features.WeightedSums.Add(Feature);
		FRigMapperWsFeature Other(TEXT("WsOther"));
		Other.Inputs.Add(TEXT("SourceB"), 0.4);
		InDefinition->Features.WeightedSums.Add(Other);
		FRigMapperSdkFeature Sdk(TEXT("SdkA"));
		Sdk.Input = TEXT("WsA");
		FRigMapperSdkKey Key;
		Sdk.Keys.Add(Key);
		Key.In = 1.0;
		Key.Out = 1.0;
		Sdk.Keys.Add(Key);
		InDefinition->Features.SDKs.Add(Sdk);
		InDefinition->Outputs.Add(TEXT("TargetA"), TEXT("SdkA"));

		URigMapperDefinitionEditorGraph* Graph = NewObject<URigMapperDefinitionEditorGraph>(
			InDefinition, NAME_None, RF_Transient | RF_Transactional);
		InDefinition->EditorGraph = Graph;
		Graph->Initialize(InDefinition);
		Graph->RebuildGraph();
		Graph->RequestRefreshLayout(false);
		return Graph;
	}

	static bool TryGetDescribedWeight(
		const TSharedPtr<FJsonObject>& InDescription, const FString& InFeatureName, const FString& InInputName, double& OutWeight)
	{
		const TArray<TSharedPtr<FJsonValue>>* Features = nullptr;
		if (!InDescription.IsValid() || !InDescription->TryGetArrayField(TEXT("features"), Features))
		{
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Value : *Features)
		{
			const TSharedPtr<FJsonObject>* Feature = nullptr;
			FString Name;
			if (Value.IsValid() && Value->TryGetObject(Feature) && (*Feature)->TryGetStringField(TEXT("name"), Name)
				&& Name.Equals(InFeatureName, ESearchCase::CaseSensitive))
			{
				const TSharedPtr<FJsonObject>* Weights = nullptr;
				return (*Feature)->TryGetObjectField(TEXT("weights"), Weights)
					&& (*Weights)->TryGetNumberField(InInputName, OutWeight);
			}
		}
		return false;
	}

	static FRigMapperGraphPatchBatch MakeParameterBatch()
	{
		FRigMapperGraphPatchBatch Batch;
		Batch.Patches.Add(MakeWeightPatch(TEXT("SourceA"), 0.9));
		FRigMapperGraphPatch Range;
		Range.Op = ERigMapperGraphPatchOp::SetNodeRange;
		Range.NodeName = TEXT("WsA");
		Range.Range.bHasLowerBound = true;
		Range.Range.LowerBound = -0.5;
		Range.Range.bHasUpperBound = true;
		Range.Range.UpperBound = 1.5;
		Batch.Patches.Add(Range);
		FRigMapperGraphPatch Keys;
		Keys.Op = ERigMapperGraphPatchOp::SetSdkKeys;
		Keys.NodeName = TEXT("SdkA");
		FRigMapperSdkKey Key;
		Key.In = 1.0;
		Key.Out = 0.8;
		Keys.SdkKeys.Add(Key);
		Key.In = 0.0;
		Key.Out = 0.2;
		Keys.SdkKeys.Add(Key);
		Batch.Patches.Add(Keys);
		return Batch;
	}

	struct FPinSnapshot
	{
		UEdGraphPin* Pin = nullptr;
		FGuid Id;
		TArray<UEdGraphPin*> Links;
	};

	struct FNodeSnapshot
	{
		UEdGraphNode* Node = nullptr;
		FGuid Id;
		int32 X = 0;
		int32 Y = 0;
		TArray<FPinSnapshot> Pins;
	};

	struct FGraphSnapshot
	{
		explicit FGraphSnapshot(URigMapperDefinitionEditorGraph* InGraph)
		{
			for (UEdGraphNode* Node : InGraph->Nodes)
			{
				FNodeSnapshot& Snapshot = Nodes.AddDefaulted_GetRef();
				Snapshot.Node = Node;
				Snapshot.Id = Node->NodeGuid;
				Snapshot.X = Node->NodePosX;
				Snapshot.Y = Node->NodePosY;
				for (UEdGraphPin* Pin : Node->Pins)
				{
					FPinSnapshot& PinSnapshot = Snapshot.Pins.AddDefaulted_GetRef();
					PinSnapshot.Pin = Pin;
					PinSnapshot.Id = Pin->PinId;
					PinSnapshot.Links = Pin->LinkedTo;
				}
			}
		}

		bool Matches(URigMapperDefinitionEditorGraph* InGraph) const
		{
			if (InGraph->Nodes.Num() != Nodes.Num())
			{
				return false;
			}
			for (int32 Index = 0; Index < Nodes.Num(); ++Index)
			{
				const FNodeSnapshot& Snapshot = Nodes[Index];
				const UEdGraphNode* Node = InGraph->Nodes[Index];
				if (Node != Snapshot.Node || Node->NodeGuid != Snapshot.Id || Node->NodePosX != Snapshot.X
					|| Node->NodePosY != Snapshot.Y || Node->Pins.Num() != Snapshot.Pins.Num())
				{
					return false;
				}
				for (int32 PinIndex = 0; PinIndex < Snapshot.Pins.Num(); ++PinIndex)
				{
					const FPinSnapshot& PinSnapshot = Snapshot.Pins[PinIndex];
					const UEdGraphPin* Pin = Node->Pins[PinIndex];
					if (Pin != PinSnapshot.Pin || Pin->PinId != PinSnapshot.Id || Pin->LinkedTo != PinSnapshot.Links)
					{
						return false;
					}
				}
			}
			return true;
		}

		TArray<FNodeSnapshot> Nodes;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperGraphPatchServiceTest,
	"RigMapper.CrossRig.GraphPatchService",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperGraphPatchServiceTest::RunTest(const FString& InParameters)
{
	using namespace UE::RigMapper::CrossRig::PatchServiceTests;

	FScopedTestTransactor Transactions;
	if (!Transactions.Get())
	{
		AddError(TEXT("Requires an idle editor transactor; no user undo history was touched."));
		return false;
	}

	// A node can be added, and its payload lands.
	{
		URigMapperDefinition* Definition = MakeDefinition();

		const FRigMapperGraphPatchResult Result =
			FRigMapperGraphPatchService::ApplyPatch(Definition, MakeAddWeightedSum(TEXT("WsA"), TEXT("SourceA"), 0.5));

		TestTrue(TEXT("Adding a weighted sum succeeds"), Result.bSucceeded);
		TestEqual(TEXT("The weighted sum exists"), Definition->Features.WeightedSums.Num(), 1);

		if (Definition->Features.WeightedSums.Num() == 1)
		{
			const double* Weight = Definition->Features.WeightedSums[0].Inputs.Find(TEXT("SourceA"));
			TestNotNull(TEXT("The input weight was written"), Weight);
			if (Weight)
			{
				TestEqual(TEXT("The input weight has the patched value"), *Weight, 0.5);
			}
		}
	}

	// A name already used by an Input is refused rather than silently uniquified - a batch that referred
	// to the node by name would otherwise wire its later ops to a differently named node.
	{
		URigMapperDefinition* Definition = MakeDefinition();

		const FRigMapperGraphPatchResult Result =
			FRigMapperGraphPatchService::ApplyPatch(Definition, MakeAddWeightedSum(TEXT("SourceA"), TEXT("SourceB"), 1.0));

		TestFalse(TEXT("A feature cannot take an input's name"), Result.bSucceeded);
		TestEqual(TEXT("Nothing was added"), Definition->Features.WeightedSums.Num(), 0);

		// The runtime keys names ignoring case, so a case variant would take over every reference to the input.
		const FRigMapperGraphPatchResult CaseVariant =
			FRigMapperGraphPatchService::ApplyPatch(Definition, MakeAddWeightedSum(TEXT("sourceb"), TEXT("SourceA"), 1.0));
		TestFalse(TEXT("A feature cannot take a case variant of an input's name"), CaseVariant.bSucceeded);
		TestEqual(TEXT("No case variant was added"), Definition->Features.WeightedSums.Num(), 0);
	}

	// Removing a node also unwires it. Without this the survivor fails validation with an error naming
	// the WRONG feature, which is what makes a dangling reference so hard to trace.
	{
		URigMapperDefinition* Definition = MakeDefinition();

		FRigMapperGraphPatchService::ApplyPatch(Definition, MakeAddWeightedSum(TEXT("WsA"), TEXT("SourceA"), 1.0));
		FRigMapperGraphPatchService::ApplyPatch(Definition, MakeAddWeightedSum(TEXT("WsB"), TEXT("WsA"), 1.0));
		Definition->Outputs.Add(TEXT("TargetA"), TEXT("WsA"));

		FRigMapperGraphPatch Remove;
		Remove.Op = ERigMapperGraphPatchOp::RemoveNode;
		Remove.NodeName = TEXT("WsA");

		const FRigMapperGraphPatchResult Result = FRigMapperGraphPatchService::ApplyPatch(Definition, Remove);

		TestTrue(TEXT("Removing a node succeeds"), Result.bSucceeded);
		TestEqual(TEXT("Only the other weighted sum survives"), Definition->Features.WeightedSums.Num(), 1);

		if (Definition->Features.WeightedSums.Num() == 1)
		{
			TestFalse(TEXT("The dangling reference is gone from the survivor"), Definition->Features.WeightedSums[0].Inputs.Contains(TEXT("WsA")));
		}

		TestFalse(TEXT("The orphaned Output no longer claims a driver"), Definition->Outputs.Contains(TEXT("TargetA")));
		TestTrue(TEXT("The orphaned Output was demoted to a NullOutput"), Definition->NullOutputs.Contains(TEXT("TargetA")));
	}

	// The runtime resolves references ignoring case, so a reference spelled differently is unwired too, unless an
	// input shares the name: such a reference resolves to the input once the feature is gone.
	{
		URigMapperDefinition* Definition = MakeDefinition();
		TestTrue(TEXT("Fixture adds WsA"),
			FRigMapperGraphPatchService::ApplyPatch(Definition, MakeAddWeightedSum(TEXT("WsA"), TEXT("SourceA"), 1.0)).bSucceeded);
		TestTrue(TEXT("Fixture adds WsB"),
			FRigMapperGraphPatchService::ApplyPatch(Definition, MakeAddWeightedSum(TEXT("WsB"), TEXT("SourceA"), 1.0)).bSucceeded);
		if (!TestEqual(TEXT("Fixture has both weighted sums"), Definition->Features.WeightedSums.Num(), 2))
		{
			return false;
		}
		Definition->Outputs.Add(TEXT("TargetA"), TEXT("wsa"));
		Definition->Features.WeightedSums.Last().Inputs.Add(TEXT("WSA"), 1.0);
		FRigMapperGraphPatch Remove;
		Remove.Op = ERigMapperGraphPatchOp::RemoveNode;
		Remove.NodeName = TEXT("WsA");
		TestTrue(TEXT("Removing a node referenced in another case succeeds"), FRigMapperGraphPatchService::ApplyPatch(Definition, Remove).bSucceeded);
		TestFalse(TEXT("An Output referencing it in another case is unwired"), Definition->Outputs.Contains(TEXT("TargetA")));
		TestTrue(TEXT("That Output is demoted to a NullOutput"), Definition->NullOutputs.Contains(TEXT("TargetA")));
		if (TestEqual(TEXT("Only WsB survives"), Definition->Features.WeightedSums.Num(), 1))
		{
			TestFalse(TEXT("A survivor's input in another case is unwired"), Definition->Features.WeightedSums[0].Inputs.Contains(TEXT("WSA")));
		}

		// Validation rejects a feature named as a case variant of an input, and so does AddNode, but a definition edited
		// directly can hold one.
		FRigMapperWsFeature CaseVariant(TEXT("sourceb"));
		CaseVariant.Inputs.Add(TEXT("SourceA"), 1.0);
		Definition->Features.WeightedSums.Add(CaseVariant);
		Definition->Outputs.Add(TEXT("TargetB"), TEXT("SourceB"));
		Definition->Outputs.Add(TEXT("TargetC"), TEXT("sourceb"));
		Remove.NodeName = TEXT("sourceb");
		TestTrue(TEXT("Removing a feature sharing an input's name succeeds"), FRigMapperGraphPatchService::ApplyPatch(Definition, Remove).bSucceeded);
		TestEqual(TEXT("A reference spelled as the input keeps resolving to it"), Definition->Outputs.FindRef(TEXT("TargetB")), FString(TEXT("SourceB")));
		TestEqual(TEXT("A reference spelled as the feature now resolves to the input"), Definition->Outputs.FindRef(TEXT("TargetC")), FString(TEXT("sourceb")));
	}

	/**
	 * The atomic contract: a batch with bStopOnFirstFailure must leave NOTHING behind.
	 *
	 * This is the assertion that matters most for programmatic authoring - a half-applied structural
	 * edit produces a graph that validates differently from either endpoint, and a caller that only
	 * checks the final bSucceeded would never find out which ops survived.
	 */
	{
		URigMapperDefinition* Definition = MakeDefinition();

		FRigMapperGraphPatchBatch Batch;
		Batch.bStopOnFirstFailure = true;
		Batch.Patches.Add(MakeAddWeightedSum(TEXT("WsGood"), TEXT("SourceA"), 1.0));
		// Collides with an Input, so it fails - and must take the preceding op down with it.
		Batch.Patches.Add(MakeAddWeightedSum(TEXT("SourceB"), TEXT("SourceA"), 1.0));

		const FRigMapperGraphPatchBatchResult Result = FRigMapperGraphPatchService::ApplyPatchBatch(Definition, Batch);

		TestFalse(TEXT("The batch reports failure"), Result.bSucceeded);
		TestEqual(TEXT("A failed atomic batch leaves no features behind"), Definition->Features.WeightedSums.Num(), 0);
	}

	// Continuing after failure collects diagnostics, but never commits a subset of the batch.
	{
		URigMapperDefinition* Definition = MakeDefinition();

		FRigMapperGraphPatchBatch Batch;
		Batch.bStopOnFirstFailure = false;
		Batch.Patches.Add(MakeAddWeightedSum(TEXT("SourceB"), TEXT("SourceA"), 1.0));
		Batch.Patches.Add(MakeAddWeightedSum(TEXT("WsGood"), TEXT("SourceA"), 1.0));

		const FRigMapperGraphPatchBatchResult Result = FRigMapperGraphPatchService::ApplyPatchBatch(Definition, Batch);

		TestFalse(TEXT("The batch still reports overall failure"), Result.bSucceeded);
		TestEqual(TEXT("Both ops are reported individually"), Result.Results.Num(), 2);
		TestEqual(TEXT("No op survives a rejected batch"), Definition->Features.WeightedSums.Num(), 0);
	}

	// Retune replaces the payload rather than merging into it.
	{
		URigMapperDefinition* Definition = MakeDefinition();
		FRigMapperGraphPatchService::ApplyPatch(Definition, MakeAddWeightedSum(TEXT("WsA"), TEXT("SourceA"), 1.0));

		FRigMapperGraphPatch Retune;
		Retune.Op = ERigMapperGraphPatchOp::RetuneNode;
		Retune.NodeName = TEXT("WsA");
		Retune.InputWeights.Add(TEXT("SourceB"), 0.25);

		const FRigMapperGraphPatchResult Result = FRigMapperGraphPatchService::ApplyPatch(Definition, Retune);

		TestTrue(TEXT("Retune succeeds"), Result.bSucceeded);
		if (Definition->Features.WeightedSums.Num() == 1)
		{
			TestFalse(TEXT("The old input is gone"), Definition->Features.WeightedSums[0].Inputs.Contains(TEXT("SourceA")));
			TestTrue(TEXT("The new input is present"), Definition->Features.WeightedSums[0].Inputs.Contains(TEXT("SourceB")));
		}
	}

	// Connecting an input preserves existing weights and adds the new input at unit weight.
	// The new contribution can change the node's result.
	{
		URigMapperDefinition* Definition = MakeDefinition();
		FRigMapperGraphPatchService::ApplyPatch(Definition, MakeAddWeightedSum(TEXT("WsA"), TEXT("SourceA"), 0.5));

		FRigMapperGraphPatch Connect;
		Connect.Op = ERigMapperGraphPatchOp::ConnectPins;
		Connect.NodeName = TEXT("WsA");
		Connect.InputNames.Add(TEXT("SourceB"));

		TestTrue(TEXT("Connect succeeds"), FRigMapperGraphPatchService::ApplyPatch(Definition, Connect).bSucceeded);

		if (Definition->Features.WeightedSums.Num() == 1)
		{
			const FRigMapperWsFeature& Feature = Definition->Features.WeightedSums[0];
			const double* Existing = Feature.Inputs.Find(TEXT("SourceA"));
			const double* Added = Feature.Inputs.Find(TEXT("SourceB"));

			TestNotNull(TEXT("The existing input survives a connect"), Existing);
			TestNotNull(TEXT("The connected input was added"), Added);
			if (Existing)
			{
				TestEqual(TEXT("Connecting does not disturb an existing weight"), *Existing, 0.5);
			}
			if (Added)
			{
				TestEqual(TEXT("A newly connected input defaults to unit weight"), *Added, 1.0);
			}
		}
	}

	// DescribeDefinition must report what an author needs to DECIDE something, not just round-trip state.
	{
		URigMapperDefinition* Definition = MakeDefinition();
		FRigMapperGraphPatchService::ApplyPatch(Definition, MakeAddWeightedSum(TEXT("WsA"), TEXT("SourceA"), 1.0));

		for (bool bDirectOutput : { false, true })
		{
			if (bDirectOutput)
			{
				Definition->Outputs.Add(TEXT("DirectTarget"), TEXT("SourceB"));
			}
			const FString Description = FRigMapperGraphPatchService::DescribeDefinition(Definition);
			TSharedPtr<FJsonObject> DescriptionObject;
			if (TestTrue(TEXT("Consumption description is valid JSON"),
				FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Description), DescriptionObject)) && DescriptionObject.IsValid())
			{
				TArray<FString> Unconsumed;
				TestTrue(TEXT("Description contains the unconsumed inputs array"),
					DescriptionObject->TryGetStringArrayField(TEXT("unconsumed_inputs"), Unconsumed));
				TestFalse(TEXT("A feature-consumed input is not unconsumed"), Unconsumed.Contains(TEXT("SourceA")));
				TestEqual(TEXT("SourceB is unconsumed only until it directly drives an output"),
					Unconsumed.Contains(TEXT("SourceB")), !bDirectOutput);
				TestEqual(TEXT("All input consumers are accounted for"), Unconsumed.Num(), bDirectOutput ? 0 : 1);
			}
		}
	}

	// A null definition must be reported, not crashed on - MCP and solver callers pass whatever they have.
	{
		const FRigMapperGraphPatch Patch = MakeWeightPatch(TEXT("SourceA"), 1.0);
		const FRigMapperGraphPatchResult Result = FRigMapperGraphPatchService::ApplyPatch(nullptr, Patch);
		TestFalse(TEXT("A null definition fails cleanly"), Result.bSucceeded);
		TestTrue(TEXT("A pre-operation failure preserves the requested operation"), Result.Op == Patch.Op);
		TestTrue(TEXT("A pre-operation failure preserves the requested node name"),
			Result.NodeName.Equals(Patch.NodeName, ESearchCase::CaseSensitive));
		TestTrue(TEXT("A null definition retains the generic pre-operation diagnostic"),
			HasErrorContaining(Result, TEXT("rejected before it could be applied")));
		TestTrue(TEXT("A null definition retains the underlying batch diagnostic"),
			HasErrorContaining(Result, TEXT("No definition supplied")));
		TestEqual(TEXT("A null definition still describes as empty JSON"),
			FRigMapperGraphPatchService::DescribeDefinition(nullptr), FString(TEXT("{}")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperGraphPatchPreservationTest,
	"RigMapper.CrossRig.GraphPatchPreservation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperGraphPatchPreservationTest::RunTest(const FString& InParameters)
{
	using namespace UE::RigMapper::CrossRig::PatchServiceTests;
	FScopedTestTransactor Transactions;
	if (!Transactions.Get())
	{
		AddError(TEXT("Requires an idle editor transactor; no user undo history was touched."));
		return false;
	}

	URigMapperDefinition* Definition = MakeDefinition();
	URigMapperDefinitionEditorGraph* Graph = MakeGraph(Definition);
	URigMapperDefinitionEditorGraphNode_WeightedSum* Ws =
		Cast<URigMapperDefinitionEditorGraphNode_WeightedSum>(Graph->FindFeatureNodeByName(TEXT("WsA")));
	URigMapperDefinitionEditorGraphNode_WeightedSum* Other =
		Cast<URigMapperDefinitionEditorGraphNode_WeightedSum>(Graph->FindFeatureNodeByName(TEXT("WsOther")));
	URigMapperDefinitionEditorGraphNode_SDK* Sdk =
		Cast<URigMapperDefinitionEditorGraphNode_SDK>(Graph->FindFeatureNodeByName(TEXT("SdkA")));
	if (!TestNotNull(TEXT("Weighted sum node exists"), Ws)
		|| !TestNotNull(TEXT("Unrelated node exists"), Other) || !TestNotNull(TEXT("SDK node exists"), Sdk))
	{
		return false;
	}
	TestTrue(TEXT("The definition owns its editor graph"), Graph->GetOuter() == Definition && Definition->EditorGraph == Graph);
	TestFalse(TEXT("The rebuilt graph starts clean"), Graph->IsDefinitionOutOfSync());
	const uint32 SavedHash = Definition->ComputeContentHash();
	for (FRigMapperWsInput& Input : Ws->WeightedInputs)
	{
		Input.Weight = Input.Name == TEXT("SourceA") ? 0.7 : 0.65;
	}
	Other->WeightedInputs[0].Weight = 0.85;
	Other->NodeComment = TEXT("Unsaved author note");
	Ws->NodePosX = 731;
	Ws->NodePosY = -219;
	Other->NodePosX = 1049;
	Graph->MarkDefinitionOutOfSync();
	const FGraphSnapshot Snapshot(Graph);
	URigMapperDefinition* Scratch = MakeDefinition();
	Graph->ApplyToDefinition(Scratch);
	const uint32 BeforeHash = Scratch->ComputeContentHash();
	FNotificationCounts Notifications(Definition, Graph);

	const FRigMapperGraphPatchBatchResult Result =
		FRigMapperGraphPatchService::ApplyPatchBatch(Definition, MakeParameterBatch());
	TestTrue(TEXT("All graph parameter operations succeed"), Result.bSucceeded);
	TestEqual(TEXT("All operations are reported"), Result.Results.Num(), 3);
	TestTrue(TEXT("Every node, pin, GUID, link and position survives"), Snapshot.Matches(Graph));
	TestFalse(TEXT("The patch does not request automatic layout"), Graph->NeedsRefreshLayout());
	TestEqual(TEXT("Unrelated author comment survives"), Other->NodeComment, FString(TEXT("Unsaved author note")));
	TestEqual(TEXT("Unrelated unsaved weight survives"), Other->WeightedInputs[0].Weight, 0.85);
	TestEqual(TEXT("No definition rebuild event is emitted"), Notifications.DefinitionPatched, 0);
	TestEqual(TEXT("Graph changed once"), Notifications.GraphChanged, 1);
	TestEqual(TEXT("Preview structure updated once"), Notifications.StructureUpdated, 1);
	TestTrue(TEXT("Graph remains unapplied"), Graph->IsDefinitionOutOfSync());
	TestEqual(TEXT("Saved definition is unchanged"), Definition->ComputeContentHash(), SavedHash);

	Graph->ApplyToDefinition(Scratch);
	const FRigMapperWsFeature* CompiledWs = Scratch->Features.WeightedSums.FindByPredicate(
		[](const FRigMapperWsFeature& Feature)
		{
			return Feature.Name == TEXT("WsA");
		});
	if (TestNotNull(TEXT("Scratch contains the patched weighted sum"), CompiledWs))
	{
		TestEqual(TEXT("Patched weight compiles from graph"), CompiledWs->Inputs.FindRef(TEXT("SourceA")), 0.9);
		TestEqual(TEXT("Unpatched unsaved input compiles from graph"), CompiledWs->Inputs.FindRef(TEXT("SourceB")), 0.65);
		TestTrue(TEXT("Both range bounds are enabled"), CompiledWs->Range.bHasLowerBound && CompiledWs->Range.bHasUpperBound);
		TestEqual(TEXT("Lower bound compiles"), CompiledWs->Range.LowerBound, -0.5);
		TestEqual(TEXT("Upper bound compiles"), CompiledWs->Range.UpperBound, 1.5);
	}
	if (TestEqual(TEXT("Scratch contains the SDK"), Scratch->Features.SDKs.Num(), 1)
		&& TestEqual(TEXT("SDK has both replacement keys"), Scratch->Features.SDKs[0].Keys.Num(), 2))
	{
		TestEqual(TEXT("SDK keys are sorted"), Scratch->Features.SDKs[0].Keys[0].In, 0.0);
		TestEqual(TEXT("SDK first value compiles"), Scratch->Features.SDKs[0].Keys[0].Out, 0.2);
		TestEqual(TEXT("SDK second value compiles"), Scratch->Features.SDKs[0].Keys[1].Out, 0.8);
	}
	const FString Description = FRigMapperGraphPatchService::DescribeDefinition(Definition);
	TSharedPtr<FJsonObject> DescriptionObject;
	if (TestTrue(TEXT("Description is valid JSON"),
		FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Description), DescriptionObject)) && DescriptionObject.IsValid())
	{
		FString Name;
		TestTrue(TEXT("Description contains the asset name field"), DescriptionObject->TryGetStringField(TEXT("name"), Name));
		TestEqual(TEXT("Description retains the original asset name"), Name, Definition->GetName());
		double Weight = 0.0;
		if (TestTrue(TEXT("Description contains WsA.SourceB"),
			TryGetDescribedWeight(DescriptionObject, TEXT("WsA"), TEXT("SourceB"), Weight)))
		{
			TestEqual(TEXT("Description reads the unsaved graph value"), Weight, 0.65);
		}
		if (TestTrue(TEXT("Description contains WsA.SourceA"),
			TryGetDescribedWeight(DescriptionObject, TEXT("WsA"), TEXT("SourceA"), Weight)))
		{
			TestEqual(TEXT("Description reads the patched weight"), Weight, 0.9);
		}
	}
	TestEqual(TEXT("Describe does not write the live definition"), Definition->ComputeContentHash(), SavedHash);
	const uint32 PatchedHash = Scratch->ComputeContentHash();
	TestEqual(TEXT("Batch is exactly one undo unit"), Transactions.Get()->GetQueueLength(), 1);
	TestTrue(TEXT("Graph parameter batch can be undone"), Transactions.Get()->Undo());
	Graph->ApplyToDefinition(Scratch);
	TestEqual(TEXT("Undo restores all prior unsaved graph data"), Scratch->ComputeContentHash(), BeforeHash);
	TestTrue(TEXT("Undo preserves source pins and layout"), Snapshot.Matches(Graph));
	TestTrue(TEXT("Undo preserves the earlier unapplied edit"), Graph->IsDefinitionOutOfSync());
	TestTrue(TEXT("Graph parameter batch can be redone"), Transactions.Get()->Redo());
	Graph->ApplyToDefinition(Scratch);
	TestEqual(TEXT("Redo reapplies the complete batch"), Scratch->ComputeContentHash(), PatchedHash);
	TestTrue(TEXT("Redo preserves graph identities"), Snapshot.Matches(Graph));
	TestEqual(TEXT("Undo and redo never modify the saved definition"), Definition->ComputeContentHash(), SavedHash);

	Graph->ApplyToDefinition();
	TestEqual(TEXT("Only explicit apply updates the live definition"), Definition->ComputeContentHash(), PatchedHash);
	TestFalse(TEXT("Explicit apply clears the dirty indicator"), Graph->IsDefinitionOutOfSync());
	TestTrue(TEXT("The saved batch can be undone"), Transactions.Get()->Undo());
	TestTrue(TEXT("Undoing a saved batch leaves the reverted graph unapplied"), Graph->IsDefinitionOutOfSync());
	TestTrue(TEXT("The saved batch can be redone"), Transactions.Get()->Redo());
	TestFalse(TEXT("Redoing the saved batch matches the definition again"), Graph->IsDefinitionOutOfSync());

	// A resync replaces the nodes outside undo. Undoing the earlier batch restores the replaced nodes but not the
	// graph's node list, so the graph keeps the resynced content.
	Definition->Inputs.Add(TEXT("ExternalInput"));
	Graph->SyncGraphFromDefinition();
	TestNotNull(TEXT("The resync adopts the external input"), Graph->FindFeatureNodeByName(TEXT("ExternalInput")));
	TestTrue(TEXT("The batch from before the resync can be undone"), Transactions.Get()->Undo());
	TestNotNull(TEXT("Undo keeps the resynced nodes"), Graph->FindFeatureNodeByName(TEXT("ExternalInput")));
	TestFalse(TEXT("Undo leaves nothing a save would apply"), Graph->IsDefinitionOutOfSync());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperGraphUndoAcrossResyncTest,
	"RigMapper.CrossRig.GraphUndoAcrossResync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperGraphUndoAcrossResyncTest::RunTest(const FString& InParameters)
{
	using namespace UE::RigMapper::CrossRig::PatchServiceTests;
	FScopedTestTransactor Transactions;
	if (!Transactions.Get())
	{
		AddError(TEXT("Requires an idle editor transactor; no user undo history was touched."));
		return false;
	}
	URigMapperDefinition* Definition = MakeDefinition();
	URigMapperDefinitionEditorGraph* Graph = MakeGraph(Definition);
	const FRigMapperGraphEditService::FResult Added = FRigMapperGraphEditService::AddComment(Definition, TEXT("Note"), {}, 0.0, 0.0);
	if (!TestTrue(TEXT("AddComment succeeds"), Added.bSucceeded)
		|| !TestTrue(TEXT("RemoveComment succeeds"), FRigMapperGraphEditService::RemoveComment(Definition, Added.NodeGuid).bSucceeded))
	{
		return false;
	}

	// A bake or JSON import changes the definition, and the clean graph resyncs by rebuilding outside undo.
	Definition->Inputs.Add(TEXT("ExternalInput"));
	Graph->SyncGraphFromDefinition();
	TestNotNull(TEXT("The resync adopts the external input"), Graph->FindFeatureNodeByName(TEXT("ExternalInput")));
	TestFalse(TEXT("The resynced graph is not in conflict"), Graph->HasSyncConflictWithDefinition());

	// Removing the comment recorded the graph, so undo restores its nodes from before the resync.
	TestTrue(TEXT("The comment removal can be undone"), Transactions.Get()->Undo());
	TestNull(TEXT("Undo restores the nodes from before the resync"), Graph->FindFeatureNodeByName(TEXT("ExternalInput")));
	TestTrue(TEXT("The restored nodes are a conflict, not edits a save would apply"), Graph->HasSyncConflictWithDefinition());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperGraphPatchRejectionTest,
	"RigMapper.CrossRig.GraphPatchRejection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperGraphPatchRejectionTest::RunTest(const FString& InParameters)
{
	using namespace UE::RigMapper::CrossRig::PatchServiceTests;
	FScopedTestTransactor Transactions;
	if (!Transactions.Get())
	{
		AddError(TEXT("Requires an idle editor transactor; no user undo history was touched."));
		return false;
	}

	const ERigMapperGraphPatchOp StructuralOps[] =
	{
		ERigMapperGraphPatchOp::AddNode, ERigMapperGraphPatchOp::RemoveNode, ERigMapperGraphPatchOp::RetuneNode,
		ERigMapperGraphPatchOp::ConnectPins, ERigMapperGraphPatchOp::DisconnectPins
	};
	for (bool bStop : { true, false })
	{
		for (ERigMapperGraphPatchOp Op : StructuralOps)
		{
			URigMapperDefinition* Definition = MakeDefinition();
			URigMapperDefinitionEditorGraph* Graph = MakeGraph(Definition);
			const FGraphSnapshot Snapshot(Graph);
			const uint32 SavedHash = Definition->ComputeContentHash();
			URigMapperDefinition* Scratch = MakeDefinition();
			Graph->ApplyToDefinition(Scratch);
			const uint32 GraphHash = Scratch->ComputeContentHash();
			FNotificationCounts Notifications(Definition, Graph);
			FRigMapperGraphPatchBatch Batch;
			Batch.bStopOnFirstFailure = bStop;
			Batch.Patches.Add(MakeWeightPatch(TEXT("SourceA"), 0.9));
			FRigMapperGraphPatch Structural = MakeAddWeightedSum(TEXT("WsA"), TEXT("SourceA"), 0.7);
			Structural.Op = Op;
			Structural.InputNames.Add(TEXT("SourceA"));
			if (Op == ERigMapperGraphPatchOp::AddNode)
			{
				Structural.NodeName = TEXT("NewNode");
			}
			Batch.Patches.Add(Structural);
			Batch.Patches.Add(MakeWeightPatch(TEXT("SourceB"), 0.8));
			const FRigMapperGraphPatchBatchResult Result = FRigMapperGraphPatchService::ApplyPatchBatch(Definition, Batch);
			TestFalse(TEXT("Structural graph batch is rejected in either diagnostic mode"), Result.bSucceeded);
			Graph->ApplyToDefinition(Scratch);
			TestEqual(TEXT("No graph parameter change leaks from rejection"), Scratch->ComputeContentHash(), GraphHash);
			TestEqual(TEXT("No saved data changes on rejection"), Definition->ComputeContentHash(), SavedHash);
			TestTrue(TEXT("No nodes, pins, links or layout change on rejection"), Snapshot.Matches(Graph));
			TestFalse(TEXT("Rejection does not dirty the graph"), Graph->IsDefinitionOutOfSync());
			TestEqual(TEXT("No rebuild event on rejection"), Notifications.DefinitionPatched, 0);
			TestEqual(TEXT("No graph event on rejection"), Notifications.GraphChanged, 0);
			TestEqual(TEXT("No preview event on rejection"), Notifications.StructureUpdated, 0);
			TestEqual(TEXT("No dirty event on rejection"), Notifications.DirtyChanged, 0);
		}
	}

	URigMapperDefinition* Definition = MakeDefinition();
	URigMapperDefinitionEditorGraph* Graph = MakeGraph(Definition);
	Definition->Inputs.Add(TEXT("SavedOnly"));
	const uint32 SavedHash = Definition->ComputeContentHash();
	const FGraphSnapshot Snapshot(Graph);
	FNotificationCounts Notifications(Definition, Graph);
	const FRigMapperGraphPatchResult NewTerm =
		FRigMapperGraphPatchService::ApplyPatch(Definition, MakeWeightPatch(TEXT("SavedOnly"), 0.6));
	TestFalse(TEXT("SetNodeWeight cannot add a graph input even if it exists in saved data"), NewTerm.bSucceeded);
	TestFalse(TEXT("A unique graph input still requires exact patch casing"),
		FRigMapperGraphPatchService::ApplyPatch(Definition, MakeWeightPatch(TEXT("sourcea"), 0.6)).bSucceeded);
	FRigMapperGraphPatch Missing = MakeWeightPatch(TEXT("SourceA"), 0.6);
	Missing.NodeName = TEXT("MissingNode");
	TestFalse(TEXT("A missing graph node is rejected"), FRigMapperGraphPatchService::ApplyPatch(Definition, Missing).bSucceeded);
	FRigMapperGraphPatch EmptyWeight = MakeWeightPatch(TEXT("SourceA"), 0.6);
	EmptyWeight.InputWeights.Reset();
	TestFalse(TEXT("An empty weight edit is rejected"), FRigMapperGraphPatchService::ApplyPatch(Definition, EmptyWeight).bSucceeded);
	TestFalse(TEXT("An empty batch is rejected"), FRigMapperGraphPatchService::ApplyPatchBatch(Definition, {}).bSucceeded);
	TestFalse(TEXT("A null batch target is rejected"), FRigMapperGraphPatchService::ApplyPatchBatch(nullptr, MakeParameterBatch()).bSucceeded);
	TestTrue(TEXT("Single-operation rejections preserve pins and nodes"), Snapshot.Matches(Graph));
	TestEqual(TEXT("Single-operation rejections preserve saved data"), Definition->ComputeContentHash(), SavedHash);
	TestFalse(TEXT("Single-operation rejections leave graph clean"), Graph->IsDefinitionOutOfSync());
	TestEqual(TEXT("Rejected operations emit no graph change"), Notifications.GraphChanged, 0);
	TestEqual(TEXT("Rejected operations emit no preview change"), Notifications.StructureUpdated, 0);
	TestEqual(TEXT("Rejected operations emit no dirty change"), Notifications.DirtyChanged, 0);
	TestEqual(TEXT("Rejected operations emit no definition change"), Notifications.DefinitionPatched, 0);

	// Staging compiles the array into a case-insensitive map, which cannot preserve ambiguous slots.
	for (bool bStop : { true, false })
	{
		for (const FString& ExtraName : { FString(TEXT("SourceA")), FString(TEXT("sourcea")) })
		{
			URigMapperDefinition* AmbiguousDefinition = MakeDefinition();
			URigMapperDefinitionEditorGraph* AmbiguousGraph = MakeGraph(AmbiguousDefinition);
			URigMapperDefinitionEditorGraphNode_WeightedSum* Ws =
				Cast<URigMapperDefinitionEditorGraphNode_WeightedSum>(AmbiguousGraph->FindFeatureNodeByName(TEXT("WsA")));
			if (!TestNotNull(TEXT("Ambiguous weighted sum exists"), Ws))
			{
				return false;
			}
			FRigMapperWsInput& Extra = Ws->WeightedInputs.AddDefaulted_GetRef();
			Extra.Name = ExtraName;
			Extra.Weight = 0.35;
			AmbiguousGraph->MarkDefinitionOutOfSync();
			const TArray<FRigMapperWsInput> BeforeInputs = Ws->WeightedInputs;
			const FGraphSnapshot AmbiguousSnapshot(AmbiguousGraph);
			const uint32 AmbiguousSavedHash = AmbiguousDefinition->ComputeContentHash();
			FNotificationCounts AmbiguousNotifications(AmbiguousDefinition, AmbiguousGraph);
			FRigMapperGraphPatchBatch Batch;
			Batch.bStopOnFirstFailure = bStop;
			Batch.Patches.Add(MakeWeightPatch(TEXT("SourceB"), 0.8));
			Batch.Patches.Add(MakeWeightPatch(TEXT("SourceA"), 0.9));
			Batch.Patches.Add(MakeWeightPatch(TEXT("SourceB"), 0.6));
			const FRigMapperGraphPatchBatchResult Result = FRigMapperGraphPatchService::ApplyPatchBatch(AmbiguousDefinition, Batch);
			TestFalse(TEXT("Duplicate or case-colliding graph slots reject the entire batch"), Result.bSucceeded);
			TestEqual(TEXT("Ambiguous weight rejection respects diagnostic mode"), Result.Results.Num(), bStop ? 2 : 3);
			for (const FRigMapperGraphPatchResult& Operation : Result.Results)
			{
				TestFalse(TEXT("No operation commits around an ambiguous weight edit"), Operation.bSucceeded);
			}
			if (TestEqual(TEXT("Rejection preserves the raw input slot count"), Ws->WeightedInputs.Num(), BeforeInputs.Num()))
			{
				for (int32 Index = 0; Index < BeforeInputs.Num(); ++Index)
				{
					TestTrue(TEXT("Rejection preserves exact slot spelling and order"),
						Ws->WeightedInputs[Index].Name.Equals(BeforeInputs[Index].Name, ESearchCase::CaseSensitive));
					TestEqual(TEXT("Rejection preserves every raw weight"), Ws->WeightedInputs[Index].Weight, BeforeInputs[Index].Weight);
				}
			}
			TestTrue(TEXT("Ambiguous rejection preserves graph identities"), AmbiguousSnapshot.Matches(AmbiguousGraph));
			TestTrue(TEXT("Ambiguous rejection preserves existing dirty state"), AmbiguousGraph->IsDefinitionOutOfSync());
			TestEqual(TEXT("Ambiguous rejection preserves saved data"), AmbiguousDefinition->ComputeContentHash(), AmbiguousSavedHash);
			TestEqual(TEXT("Ambiguous rejection emits no definition event"), AmbiguousNotifications.DefinitionPatched, 0);
			TestEqual(TEXT("Ambiguous rejection emits no graph event"), AmbiguousNotifications.GraphChanged, 0);
			TestEqual(TEXT("Ambiguous rejection emits no preview event"), AmbiguousNotifications.StructureUpdated, 0);
			TestEqual(TEXT("Ambiguous rejection emits no dirty event"), AmbiguousNotifications.DirtyChanged, 0);
		}
	}

	URigMapperDefinition* Unknown = MakeDefinition();
	Unknown->EditorGraph = NewObject<UEdGraph>(Unknown, NAME_None, RF_Transient | RF_Transactional);
	const uint32 UnknownHash = Unknown->ComputeContentHash();
	FNotificationCounts UnknownNotifications(Unknown);
	const FRigMapperGraphPatch UnknownPatch = MakeWeightPatch(TEXT("SourceA"), 0.5);
	const FRigMapperGraphPatchResult UnknownResult = FRigMapperGraphPatchService::ApplyPatch(Unknown, UnknownPatch);
	TestFalse(TEXT("Unknown graph class is rejected instead of patching saved data"), UnknownResult.bSucceeded);
	TestTrue(TEXT("Unknown graph rejection retains the requested operation"), UnknownResult.Op == UnknownPatch.Op);
	TestTrue(TEXT("Unknown graph rejection retains the requested node name"),
		UnknownResult.NodeName.Equals(UnknownPatch.NodeName, ESearchCase::CaseSensitive));
	TestTrue(TEXT("Unknown graph rejection retains the generic diagnostic"),
		HasErrorContaining(UnknownResult, TEXT("rejected before it could be applied")));
	TestTrue(TEXT("Unknown graph rejection retains the underlying diagnostic"),
		HasErrorContaining(UnknownResult, TEXT("incompatible or uninitialized editor graph")));
	TestEqual(TEXT("Unknown graph rejection leaves saved data alone"), Unknown->ComputeContentHash(), UnknownHash);
	TestEqual(TEXT("Unknown graph rejection emits no event"), UnknownNotifications.DefinitionPatched, 0);
	TestEqual(TEXT("Rejected operations create no undo units"), Transactions.Get()->GetQueueLength(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperGraphPatchNumericSafetyTest,
	"RigMapper.CrossRig.GraphPatchNumericSafety",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperGraphPatchNumericSafetyTest::RunTest(const FString& InParameters)
{
	using namespace UE::RigMapper::CrossRig::PatchServiceTests;
	FScopedTestTransactor Transactions;
	if (!Transactions.Get())
	{
		AddError(TEXT("Requires an idle editor transactor; no user undo history was touched."));
		return false;
	}

	TArray<FRigMapperGraphPatch> Invalid;
	const double NonFinite[] = { std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity() };
	const FRigMapperGraphPatchBatch Parameters = MakeParameterBatch();
	for (double Value : NonFinite)
	{
		Invalid.Add(MakeWeightPatch(TEXT("SourceA"), Value));
		FRigMapperGraphPatch Lower = Parameters.Patches[1];
		Lower.Range.LowerBound = Value;
		Invalid.Add(Lower);
		FRigMapperGraphPatch Upper = Parameters.Patches[1];
		Upper.Range.UpperBound = Value;
		Invalid.Add(Upper);
		FRigMapperGraphPatch Input = Parameters.Patches[2];
		Input.SdkKeys[0].In = Value;
		Invalid.Add(Input);
		FRigMapperGraphPatch Output = Parameters.Patches[2];
		Output.SdkKeys[0].Out = Value;
		Invalid.Add(Output);
	}
	FRigMapperGraphPatch Inverted = Parameters.Patches[1];
	Inverted.Range.LowerBound = 2.0;
	Invalid.Add(Inverted);
	FRigMapperGraphPatch Duplicate = Parameters.Patches[2];
	Duplicate.SdkKeys[1] = Duplicate.SdkKeys[0];
	Invalid.Add(Duplicate);
	Duplicate.SdkKeys[1].Out = 0.3;
	Invalid.Add(Duplicate);
	// One key cannot interpolate: SetSdkKeys and definition validation both refuse it.
	FRigMapperGraphPatch OneKey = Parameters.Patches[2];
	OneKey.SdkKeys.SetNum(1);
	Invalid.Add(OneKey);

	// Definition-only structural payloads must validate by the feature type actually being edited.
	TArray<FRigMapperGraphPatch> InvalidDefinitionPayloads;
	for (const FRigMapperGraphPatch& InvalidPatch : Invalid)
	{
		FRigMapperGraphPatch Payload = InvalidPatch;
		if (Payload.Op == ERigMapperGraphPatchOp::SetSdkKeys)
		{
			Payload.Op = ERigMapperGraphPatchOp::RetuneNode;
			// Retune must inspect SdkA, not trust the caller's unrelated type hint.
			Payload.NodeType = ERigMapperFeatureType::WeightedSum;
		}
		else
		{
			if (Payload.Op == ERigMapperGraphPatchOp::SetNodeRange)
			{
				Payload.InputWeights.Add(TEXT("SourceA"), 0.5);
			}
			Payload.Op = ERigMapperGraphPatchOp::AddNode;
			Payload.NodeType = ERigMapperFeatureType::WeightedSum;
			Payload.NodeName = TEXT("NewWs");
		}
		InvalidDefinitionPayloads.Add(Payload);
	}

	for (bool bWithGraph : { false, true })
	{
		URigMapperDefinition* Definition = MakeDefinition();
		URigMapperDefinitionEditorGraph* Graph = MakeGraph(Definition);
		if (!bWithGraph)
		{
			Definition->EditorGraph = nullptr;
		}
		URigMapperDefinition* Scratch = MakeDefinition();
		Graph->ApplyToDefinition(Scratch);
		const uint32 GraphHash = Scratch->ComputeContentHash();
		const uint32 SavedHash = Definition->ComputeContentHash();
		const FGraphSnapshot Snapshot(Graph);
		FNotificationCounts Notifications(Definition, Graph);
		TArray<FRigMapperGraphPatch> InvalidForMode = Invalid;
		if (!bWithGraph)
		{
			InvalidForMode.Append(InvalidDefinitionPayloads);
		}
		for (bool bStop : { true, false })
		{
			for (const FRigMapperGraphPatch& InvalidPatch : InvalidForMode)
			{
				FRigMapperGraphPatchBatch Batch;
				Batch.bStopOnFirstFailure = bStop;
				Batch.Patches.Add(Parameters.Patches[0]);
				Batch.Patches.Add(InvalidPatch);
				Batch.Patches.Add(Parameters.Patches[1]);
				const FRigMapperGraphPatchBatchResult Result = FRigMapperGraphPatchService::ApplyPatchBatch(Definition, Batch);
				TestFalse(TEXT("Invalid numeric batch is rejected"), Result.bSucceeded);
				TestEqual(TEXT("Stop flag controls diagnostic count only"), Result.Results.Num(), bStop ? 2 : 3);
				for (const FRigMapperGraphPatchResult& Operation : Result.Results)
				{
					TestFalse(TEXT("No rejected-batch operation claims committed success"), Operation.bSucceeded);
				}
				TestFalse(TEXT("Single invalid numeric operation also fails"),
					FRigMapperGraphPatchService::ApplyPatch(Definition, InvalidPatch).bSucceeded);
				Graph->ApplyToDefinition(Scratch);
				TestEqual(TEXT("Invalid payload never reaches graph"), Scratch->ComputeContentHash(), GraphHash);
				TestEqual(TEXT("Invalid payload never reaches definition"), Definition->ComputeContentHash(), SavedHash);
			}
		}
		TestTrue(TEXT("Numeric rejection preserves identities and layout"), Snapshot.Matches(Graph));
		TestFalse(TEXT("Numeric rejection leaves graph clean"), Graph->IsDefinitionOutOfSync());
		TestEqual(TEXT("Numeric rejection emits no definition event"), Notifications.DefinitionPatched, 0);
		TestEqual(TEXT("Numeric rejection emits no graph event"), Notifications.GraphChanged, 0);
		TestEqual(TEXT("Numeric rejection emits no structure event"), Notifications.StructureUpdated, 0);
		TestEqual(TEXT("Numeric rejection emits no dirty event"), Notifications.DirtyChanged, 0);

		TestTrue(TEXT("Setting an existing weight to its current value is accepted"),
			FRigMapperGraphPatchService::ApplyPatch(Definition, MakeWeightPatch(TEXT("SourceA"), 0.5)).bSucceeded);
		TestFalse(TEXT("A current-value patch leaves the clean graph clean"), Graph->IsDefinitionOutOfSync());
		Graph->ApplyToDefinition(Scratch);
		TestEqual(TEXT("A current-value patch preserves graph content"), Scratch->ComputeContentHash(), GraphHash);
		TestEqual(TEXT("A current-value patch preserves saved content"), Definition->ComputeContentHash(), SavedHash);

		FRigMapperGraphPatch NonMonotonic = Parameters.Patches[2];
		FRigMapperSdkKey Middle;
		Middle.In = 0.5;
		Middle.Out = 1.3;
		NonMonotonic.SdkKeys.Add(Middle);
		TestTrue(TEXT("Nonmonotonic SDK outputs are valid authoring"),
			FRigMapperGraphPatchService::ApplyPatch(Definition, NonMonotonic).bSucceeded);
		NonMonotonic.SdkKeys.Reset();
		TestFalse(TEXT("Setting no SDK keys is refused, as SetSdkKeys refuses it"),
			FRigMapperGraphPatchService::ApplyPatch(Definition, NonMonotonic).bSucceeded);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperGraphPatchDefinitionUndoTest,
	"RigMapper.CrossRig.GraphPatchDefinitionUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperGraphPatchDefinitionUndoTest::RunTest(const FString& InParameters)
{
	using namespace UE::RigMapper::CrossRig::PatchServiceTests;
	FScopedTestTransactor Transactions;
	if (!Transactions.Get())
	{
		AddError(TEXT("Requires an idle editor transactor; no user undo history was touched."));
		return false;
	}

	URigMapperDefinition* Definition = MakeDefinition();
	FRigMapperWsFeature Feature(TEXT("WsA"));
	Feature.Inputs.Add(TEXT("SourceA"), 0.5);
	Definition->Features.WeightedSums.Add(Feature);
	Definition->Outputs.Add(TEXT("TargetA"), TEXT("WsA"));
	// Not validated on purpose: validating clears the runtime cache, which would hide whether undo and redo clear it.
	// FRigMapperProcessor warns about the unvalidated definition each time it compiles it.
	AddExpectedMessagePlain(TEXT("was not validated"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
	const TFunction<void(float)> CheckEvaluation = [this, Definition](float Expected)
	{
		FRigMapperProcessor Processor(Definition);
		TestTrue(TEXT("Definition compiles through the runtime cache"), Processor.IsValid());
		const TArray<FName> Names = { FName(TEXT("SourceA")), FName(TEXT("SourceB")) };
		const FRigMapperProcessor::FPoseValues Values = { 1.0f, 0.0f };
		FRigMapperProcessor::FPoseValues Outputs;
		TestTrue(TEXT("Runtime evaluation succeeds"), Processor.EvaluateFrame(Names, Values, Outputs));
		if (TestEqual(TEXT("There is one driven output"), Outputs.Num(), 1)
			&& TestTrue(TEXT("Output has a value"), Outputs[0].IsSet()))
		{
			TestEqual(TEXT("Runtime cache reflects current undo state"), Outputs[0].GetValue(), Expected);
		}
	};
	CheckEvaluation(0.5f);
	FNotificationCounts Notifications(Definition);
	FRigMapperGraphPatchBatch Batch;
	Batch.Patches.Add(MakeWeightPatch(TEXT("SourceA"), 0.7));
	Batch.Patches.Add(MakeWeightPatch(TEXT("SourceA"), 0.9));
	TestTrue(TEXT("No-graph batch succeeds"), FRigMapperGraphPatchService::ApplyPatchBatch(Definition, Batch).bSucceeded);
	TestEqual(TEXT("No-graph batch emits one definition notification"), Notifications.DefinitionPatched, 1);
	TestEqual(TEXT("No-graph batch creates one undo unit"), Transactions.Get()->GetQueueLength(), 1);
	CheckEvaluation(0.9f);
	TestTrue(TEXT("No-graph batch undoes"), Transactions.Get()->Undo());
	CheckEvaluation(0.5f);
	TestTrue(TEXT("No-graph batch redoes"), Transactions.Get()->Redo());
	CheckEvaluation(0.9f);
	FRigMapperDefinitionsSingleton::Get().ClearFromCache(Definition);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperGraphPatchSdkConnectionsTest,
	"RigMapper.CrossRig.GraphPatchSdkConnections",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperGraphPatchSdkConnectionsTest::RunTest(const FString& InParameters)
{
	using namespace UE::RigMapper::CrossRig::PatchServiceTests;
	FScopedTestTransactor Transactions;
	if (!Transactions.Get())
	{
		AddError(TEXT("Requires an idle editor transactor; no user undo history was touched."));
		return false;
	}

	URigMapperDefinition* Definition = MakeDefinition();
	FRigMapperSdkFeature Sdk(TEXT("SdkA"));
	FRigMapperSdkKey Key;
	Sdk.Keys.Add(Key);
	Key.In = 1.0;
	Key.Out = 1.0;
	Sdk.Keys.Add(Key);
	Definition->Features.SDKs.Add(Sdk);
	Definition->Outputs.Add(TEXT("TargetA"), TEXT("SdkA"));
	const uint32 EmptyHash = Definition->ComputeContentHash();
	FNotificationCounts Notifications(Definition);
	FRigMapperGraphPatch Connect;
	Connect.Op = ERigMapperGraphPatchOp::ConnectPins;
	Connect.NodeName = TEXT("SdkA");
	Connect.InputNames.Add(TEXT("SourceA"));

	// An SDK's empty input is a vacant scalar field, not the first element of a name list.
	TestTrue(TEXT("Connecting an empty SDK succeeds"), FRigMapperGraphPatchService::ApplyPatch(Definition, Connect).bSucceeded);
	TestTrue(TEXT("The requested source actually reaches the SDK"),
		Definition->Features.SDKs[0].Input.Equals(TEXT("SourceA"), ESearchCase::CaseSensitive));
	TestTrue(TEXT("Connecting preserves the SDK key table"), Definition->Features.SDKs[0].Keys == Sdk.Keys);
	TestEqual(TEXT("SDK connection creates one undo unit"), Transactions.Get()->GetQueueLength(), 1);
	TestEqual(TEXT("SDK connection emits one event"), Notifications.DefinitionPatched, 1);
	const uint32 ConnectedHash = Definition->ComputeContentHash();
	TestTrue(TEXT("SDK connection can be undone"), Transactions.Get()->Undo());
	TestEqual(TEXT("Undo restores the empty SDK input"), Definition->ComputeContentHash(), EmptyHash);
	TestTrue(TEXT("SDK connection can be redone"), Transactions.Get()->Redo());
	TestEqual(TEXT("Redo restores the SDK source"), Definition->ComputeContentHash(), ConnectedHash);
	TestTrue(TEXT("Reconnecting the identical SDK source succeeds"),
		FRigMapperGraphPatchService::ApplyPatch(Definition, Connect).bSucceeded);
	TestEqual(TEXT("Reconnecting is content-idempotent"), Definition->ComputeContentHash(), ConnectedHash);

	TArray<FRigMapperGraphPatch> Invalid;
	FRigMapperGraphPatch Conflict = Connect;
	Conflict.InputNames = { TEXT("SourceB") };
	Invalid.Add(Conflict);
	FRigMapperGraphPatch WrongCase = Connect;
	WrongCase.InputNames = { TEXT("sourcea") };
	Invalid.Add(WrongCase);
	FRigMapperGraphPatch Multiple = Connect;
	Multiple.InputNames.Add(TEXT("SourceB"));
	Invalid.Add(Multiple);
	Multiple.InputNames = { TEXT("SourceA"), TEXT("SourceA") };
	Invalid.Add(Multiple);

	// Both connection operations reject absent names and empty entries, including mixed valid/empty requests.
	for (ERigMapperGraphPatchOp Op : { ERigMapperGraphPatchOp::ConnectPins, ERigMapperGraphPatchOp::DisconnectPins })
	{
		FRigMapperGraphPatch Empty = Connect;
		Empty.Op = Op;
		Empty.InputNames.Reset();
		Invalid.Add(Empty);
		Empty.InputNames.Add(FString());
		Invalid.Add(Empty);
		Empty.InputNames.Insert(TEXT("SourceA"), 0);
		Invalid.Add(Empty);
	}
	const int32 BeforeRejectedEvents = Notifications.DefinitionPatched;
	const int32 BeforeRejectedUndo = Transactions.Get()->GetQueueLength();
	for (const FRigMapperGraphPatch& Patch : Invalid)
	{
		const FRigMapperGraphPatchResult Result = FRigMapperGraphPatchService::ApplyPatch(Definition, Patch);
		TestFalse(TEXT("Conflicting, multi-source or empty SDK requests are rejected"), Result.bSucceeded);
		TestTrue(TEXT("Rejected SDK requests provide an error"), Result.Validation.HasErrors());
		TestEqual(TEXT("Rejected SDK requests preserve the source and keys"), Definition->ComputeContentHash(), ConnectedHash);
	}
	TestEqual(TEXT("Rejected SDK requests emit no events"), Notifications.DefinitionPatched, BeforeRejectedEvents);
	TestEqual(TEXT("Rejected SDK requests create no undo units"), Transactions.Get()->GetQueueLength(), BeforeRejectedUndo);
	CheckRejectedConnectionBatch(*this, Definition, Transactions.Get(), Conflict);

	FRigMapperGraphPatch Disconnect = Connect;
	Disconnect.Op = ERigMapperGraphPatchOp::DisconnectPins;
	for (const FString& Missing : { FString(TEXT("SourceB")), FString(TEXT("sourcea")) })
	{
		Disconnect.InputNames = { Missing };
		TestTrue(TEXT("Disconnecting a nonmatching SDK source is a no-op"),
			FRigMapperGraphPatchService::ApplyPatch(Definition, Disconnect).bSucceeded);
		TestEqual(TEXT("SDK disconnect matches exact spelling only"), Definition->ComputeContentHash(), ConnectedHash);
	}
	Disconnect.InputNames = { TEXT("SourceB"), TEXT("SourceA") };
	TestTrue(TEXT("SDK disconnect clears an exact match anywhere in the request"),
		FRigMapperGraphPatchService::ApplyPatch(Definition, Disconnect).bSucceeded);
	TestEqual(TEXT("Disconnect clears only the SDK input"), Definition->ComputeContentHash(), EmptyHash);
	TestTrue(TEXT("SDK disconnect can be undone"), Transactions.Get()->Undo());
	TestEqual(TEXT("Undo restores the disconnected SDK source"), Definition->ComputeContentHash(), ConnectedHash);

	FRigMapperGraphPatchBatch Replacement;
	Replacement.Patches.Add(Disconnect);
	Replacement.Patches.Add(Conflict);
	const int32 BeforeReplacementUndo = Transactions.Get()->GetQueueLength();
	TestTrue(TEXT("Explicit disconnect then connect replaces the SDK source"),
		FRigMapperGraphPatchService::ApplyPatchBatch(Definition, Replacement).bSucceeded);
	TestTrue(TEXT("The replacement SDK source is stored"),
		Definition->Features.SDKs[0].Input.Equals(TEXT("SourceB"), ESearchCase::CaseSensitive));
	// Committing after undo replaces the redo entry, rather than extending the queue by two operations.
	TestEqual(TEXT("Explicit SDK replacement is one transaction"), Transactions.Get()->GetQueueLength(), BeforeReplacementUndo);
	TestTrue(TEXT("Explicit SDK replacement can be undone atomically"), Transactions.Get()->Undo());
	TestEqual(TEXT("Replacement undo restores the original SDK input and keys"), Definition->ComputeContentHash(), ConnectedHash);
	TestTrue(TEXT("Explicit SDK replacement can be redone atomically"), Transactions.Get()->Redo());
	TestTrue(TEXT("Replacement redo restores the new SDK source"),
		Definition->Features.SDKs[0].Input.Equals(TEXT("SourceB"), ESearchCase::CaseSensitive));

	FRigMapperGraphPatch Retune;
	Retune.Op = ERigMapperGraphPatchOp::RetuneNode;
	Retune.NodeName = TEXT("SdkA");
	Retune.SdkInput = TEXT("SourceA");
	Retune.SdkKeys = Sdk.Keys;
	TestTrue(TEXT("Retune can explicitly replace an occupied SDK input"),
		FRigMapperGraphPatchService::ApplyPatch(Definition, Retune).bSucceeded);
	TestEqual(TEXT("Retune restores the specified SDK payload"), Definition->ComputeContentHash(), ConnectedHash);
	TestTrue(TEXT("Explicit SDK retune can be undone"), Transactions.Get()->Undo());
	TestTrue(TEXT("Retune undo restores the previous source"),
		Definition->Features.SDKs[0].Input.Equals(TEXT("SourceB"), ESearchCase::CaseSensitive));

	const uint32 OccupiedHash = Definition->ComputeContentHash();
	FRigMapperGraphPatch MultiNameRetune;
	MultiNameRetune.Op = ERigMapperGraphPatchOp::RetuneNode;
	MultiNameRetune.NodeName = TEXT("SdkA");
	MultiNameRetune.InputNames = { TEXT("SourceA"), TEXT("SourceB") };
	MultiNameRetune.SdkKeys = Sdk.Keys;
	const FRigMapperGraphPatchResult MultiNameResult =
		FRigMapperGraphPatchService::ApplyPatch(Definition, MultiNameRetune);
	TestFalse(TEXT("SDK RetuneNode with two InputNames is rejected"), MultiNameResult.bSucceeded);
	TestTrue(TEXT("Ambiguous SDK retune reports a single-input requirement"),
		HasErrorContaining(MultiNameResult, TEXT("exactly one input")));
	TestEqual(TEXT("Ambiguous SDK retune does not change the occupied source"),
		Definition->ComputeContentHash(), OccupiedHash);

	FRigMapperGraphPatch Disagree;
	Disagree.Op = ERigMapperGraphPatchOp::RetuneNode;
	Disagree.NodeName = TEXT("SdkA");
	Disagree.SdkInput = TEXT("SourceA");
	Disagree.InputNames = { TEXT("SourceB") };
	Disagree.SdkKeys = Sdk.Keys;
	TestFalse(TEXT("SDK RetuneNode rejects disagreeing SdkInput and InputNames"),
		FRigMapperGraphPatchService::ApplyPatch(Definition, Disagree).bSucceeded);
	TestEqual(TEXT("Disagreeing SDK fields leave the source unchanged"),
		Definition->ComputeContentHash(), OccupiedHash);

	FRigMapperGraphPatch MultiNameAdd;
	MultiNameAdd.Op = ERigMapperGraphPatchOp::AddNode;
	MultiNameAdd.NodeType = ERigMapperFeatureType::SDK;
	MultiNameAdd.NodeName = TEXT("SdkNew");
	MultiNameAdd.InputNames = { TEXT("SourceA"), TEXT("SourceB") };
	MultiNameAdd.SdkKeys = Sdk.Keys;
	TestFalse(TEXT("SDK AddNode with two InputNames is rejected"),
		FRigMapperGraphPatchService::ApplyPatch(Definition, MultiNameAdd).bSucceeded);
	TestEqual(TEXT("Rejected SDK AddNode does not create a feature"), Definition->Features.SDKs.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperGraphPatchMathConnectionsTest,
	"RigMapper.CrossRig.GraphPatchMathConnections",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperGraphPatchMathConnectionsTest::RunTest(const FString& InParameters)
{
	using namespace UE::RigMapper::CrossRig::PatchServiceTests;
	FScopedTestTransactor Transactions;
	if (!Transactions.Get())
	{
		AddError(TEXT("Requires an idle editor transactor; no user undo history was touched."));
		return false;
	}

	URigMapperDefinition* Definition = MakeDefinition();
	FRigMapperMathFeature Divide(TEXT("DivideA"));
	Divide.Operation = ERigMapperMathOperation::Divide;
	FRigMapperMathInput Input;
	Input.NodeName = TEXT("SourceA");
	Input.ConstantValue = 16.0;
	Divide.Inputs.Add(Input);
	Input.NodeName = TEXT("SourceB");
	Input.ConstantValue = 4.0;
	Divide.Inputs.Add(Input);
	Input.NodeName = TEXT("SourceA");
	Input.ConstantValue = 8.0;
	Divide.Inputs.Add(Input);
	Input.NodeName.Reset();
	Input.ConstantValue = 2.0;
	Divide.Inputs.Add(Input);
	Definition->Features.MathOps.Add(Divide);
	Definition->Outputs.Add(TEXT("TargetA"), TEXT("DivideA"));
	const uint32 BeforeHash = Definition->ComputeContentHash();
	// Not validated on purpose: validating clears the runtime cache, which would hide whether undo and redo clear it.
	// FRigMapperProcessor warns about the unvalidated definition each time it compiles it.
	AddExpectedMessagePlain(TEXT("was not validated"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
	const TFunction<void(float)> CheckEvaluation = [this, Definition](float Expected)
	{
		FRigMapperProcessor Processor(Definition);
		TestTrue(TEXT("Positional math definition compiles through the runtime cache"), Processor.IsValid());
		const TArray<FName> Names = { FName(TEXT("SourceA")), FName(TEXT("SourceB")) };
		const FRigMapperProcessor::FPoseValues Values = { 64.0f, 2.0f };
		FRigMapperProcessor::FPoseValues Outputs;
		TestTrue(TEXT("Positional math evaluation succeeds"), Processor.EvaluateFrame(Names, Values, Outputs));
		if (TestEqual(TEXT("Math evaluation produces one output"), Outputs.Num(), 1)
			&& TestTrue(TEXT("Math output is set"), Outputs[0].IsSet()))
		{
			TestEqual(TEXT("Division respects operand order and constant fallback"), Outputs[0].GetValue(), Expected);
		}
	};
	// 64 / 2 / 64 / 2. The last operand is already an authored constant, not a vacant socket.
	CheckEvaluation(0.25f);
	FNotificationCounts Notifications(Definition);
	FRigMapperGraphPatch Connect;
	Connect.Op = ERigMapperGraphPatchOp::ConnectPins;
	Connect.NodeName = TEXT("DivideA");
	for (const FString& Name : { FString(TEXT("SourceA")), FString(TEXT("SourceB")) })
	{
		Connect.InputNames = { Name };
		const FRigMapperGraphPatchResult Result = FRigMapperGraphPatchService::ApplyPatch(Definition, Connect);
		TestFalse(TEXT("Name-only MathOp connect cannot select an operand, even for an existing source"), Result.bSucceeded);
		TestTrue(TEXT("Rejected MathOp connect explains the operand ambiguity"), HasErrorContaining(Result, TEXT("operand")));
		TestEqual(TEXT("Rejected connect preserves all operands and constants"), Definition->ComputeContentHash(), BeforeHash);
	}
	CheckRejectedConnectionBatch(*this, Definition, Transactions.Get(), Connect);

	FRigMapperGraphPatch Disconnect = Connect;
	Disconnect.Op = ERigMapperGraphPatchOp::DisconnectPins;
	Disconnect.InputNames.Reset();
	for (int32 EmptyCase = 0; EmptyCase < 3; ++EmptyCase)
	{
		TestFalse(TEXT("MathOp disconnect rejects empty names without clearing constant slots"),
			FRigMapperGraphPatchService::ApplyPatch(Definition, Disconnect).bSucceeded);
		TestEqual(TEXT("Invalid MathOp disconnect preserves the complete payload"), Definition->ComputeContentHash(), BeforeHash);
		if (EmptyCase == 0)
		{
			Disconnect.InputNames.Add(FString());
		}
		else
		{
			Disconnect.InputNames.Insert(TEXT("SourceA"), 0);
		}
	}
	TestEqual(TEXT("MathOp rejection emits no events"), Notifications.DefinitionPatched, 0);
	TestEqual(TEXT("MathOp rejection creates no undo units"), Transactions.Get()->GetQueueLength(), 0);
	for (const FString& Missing : { FString(TEXT("sourcea")), FString(TEXT("Missing")) })
	{
		Disconnect.InputNames = { Missing };
		TestTrue(TEXT("Nonmatching MathOp disconnect is a successful no-op"),
			FRigMapperGraphPatchService::ApplyPatch(Definition, Disconnect).bSucceeded);
		TestEqual(TEXT("MathOp disconnect requires exact source spelling"), Definition->ComputeContentHash(), BeforeHash);
	}

	Disconnect.InputNames = { TEXT("SourceA") };
	const int32 BeforeDisconnectUndo = Transactions.Get()->GetQueueLength();
	TestTrue(TEXT("Disconnecting repeated MathOp sources succeeds"),
		FRigMapperGraphPatchService::ApplyPatch(Definition, Disconnect).bSucceeded);
	if (TestEqual(TEXT("Disconnect preserves the MathOp operand count"), Definition->Features.MathOps[0].Inputs.Num(), Divide.Inputs.Num()))
	{
		for (int32 Index = 0; Index < Divide.Inputs.Num(); ++Index)
		{
			const FRigMapperMathInput& Actual = Definition->Features.MathOps[0].Inputs[Index];
			const FString ExpectedName = Index == 1 ? TEXT("SourceB") : TEXT("");
			TestTrue(TEXT("Every exact match clears in place without shifting unrelated operands"),
				Actual.NodeName.Equals(ExpectedName, ESearchCase::CaseSensitive));
			TestEqual(TEXT("Each slot retains its own authored constant"), Actual.ConstantValue, Divide.Inputs[Index].ConstantValue);
		}
	}
	TestTrue(TEXT("Disconnect retains the math operation"), Definition->Features.MathOps[0].Operation == ERigMapperMathOperation::Divide);
	TestEqual(TEXT("MathOp disconnect is one undo unit"), Transactions.Get()->GetQueueLength(), BeforeDisconnectUndo + 1);
	// 16 / 2 / 8 / 2: both occurrences use their own constant, while SourceB stays in the denominator.
	CheckEvaluation(0.5f);
	const uint32 DisconnectedHash = Definition->ComputeContentHash();
	TestTrue(TEXT("MathOp disconnect can be undone"), Transactions.Get()->Undo());
	TestEqual(TEXT("Undo restores every original math operand"), Definition->ComputeContentHash(), BeforeHash);
	CheckEvaluation(0.25f);
	TestTrue(TEXT("MathOp disconnect can be redone"), Transactions.Get()->Redo());
	TestEqual(TEXT("Redo restores cleared slots and constants"), Definition->ComputeContentHash(), DisconnectedHash);
	CheckEvaluation(0.5f);

	Connect.InputNames = { TEXT("SourceA") };
	const int32 BeforeConstantConnectEvents = Notifications.DefinitionPatched;
	const int32 BeforeConstantConnectUndo = Transactions.Get()->GetQueueLength();
	TestFalse(TEXT("Cleared MathOp slots are constants, not available name-only connection targets"),
		FRigMapperGraphPatchService::ApplyPatch(Definition, Connect).bSucceeded);
	TestEqual(TEXT("Rejected connect cannot overwrite constant operands"), Definition->ComputeContentHash(), DisconnectedHash);
	TestEqual(TEXT("Rejected constant connect emits no event"), Notifications.DefinitionPatched, BeforeConstantConnectEvents);
	TestEqual(TEXT("Rejected constant connect creates no undo"), Transactions.Get()->GetQueueLength(), BeforeConstantConnectUndo);
	CheckRejectedConnectionBatch(*this, Definition, Transactions.Get(), Connect);
	CheckEvaluation(0.5f);

	FRigMapperGraphPatch Retune;
	Retune.Op = ERigMapperGraphPatchOp::RetuneNode;
	Retune.NodeName = TEXT("DivideA");
	Retune.MathOperation = ERigMapperMathOperation::Divide;
	Retune.InputNames = { TEXT("SourceA"), TEXT("SourceB") };
	const uint32 AfterDisconnectHash = Definition->ComputeContentHash();
	const FRigMapperGraphPatchResult RetuneResult = FRigMapperGraphPatchService::ApplyPatch(Definition, Retune);
	TestFalse(TEXT("MathOp RetuneNode is rejected because constants cannot be expressed"), RetuneResult.bSucceeded);
	TestTrue(TEXT("Rejected MathOp retune explains the constant limitation"),
		HasErrorContaining(RetuneResult, TEXT("constant")));
	TestEqual(TEXT("Rejected MathOp retune preserves operands and constants"),
		Definition->ComputeContentHash(), AfterDisconnectHash);
	CheckEvaluation(0.5f);

	FRigMapperGraphPatch MissingWeight = MakeWeightPatch(TEXT("SourceA"), 0.9);
	MissingWeight.NodeName = TEXT("DoesNotExist");
	const FRigMapperGraphPatchResult MissingWeightResult =
		FRigMapperGraphPatchService::ApplyPatch(Definition, MissingWeight);
	TestFalse(TEXT("SetNodeWeight on a missing node fails"), MissingWeightResult.bSucceeded);
	TestTrue(TEXT("Missing SetNodeWeight reports no such feature"),
		HasErrorContaining(MissingWeightResult, TEXT("No feature named")));
	TestFalse(TEXT("Missing SetNodeWeight does not claim a type mismatch"),
		HasErrorContaining(MissingWeightResult, TEXT("is not a weighted sum")));

	FRigMapperGraphPatch WrongTypeWeight = MakeWeightPatch(TEXT("SourceA"), 0.9);
	WrongTypeWeight.NodeName = TEXT("DivideA");
	const FRigMapperGraphPatchResult WrongTypeResult =
		FRigMapperGraphPatchService::ApplyPatch(Definition, WrongTypeWeight);
	TestFalse(TEXT("SetNodeWeight on a MathOp fails"), WrongTypeResult.bSucceeded);
	TestTrue(TEXT("Wrong-type SetNodeWeight reports a type mismatch"),
		HasErrorContaining(WrongTypeResult, TEXT("is not a weighted sum")));

	FRigMapperDefinitionsSingleton::Get().ClearFromCache(Definition);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperGraphPatchAddNodeStagingTest,
	"RigMapper.CrossRig.GraphPatchAddNodeStaging",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperGraphPatchAddNodeStagingTest::RunTest(const FString& InParameters)
{
	using namespace UE::RigMapper::CrossRig::PatchServiceTests;
	FScopedTestTransactor Transactions;
	if (!Transactions.Get())
	{
		AddError(TEXT("Requires an idle editor transactor; no user undo history was touched."));
		return false;
	}

	const TFunction<FRigMapperGraphPatch()> MakeInvalidAdd = []()
	{
		FRigMapperGraphPatch Patch = MakeAddWeightedSum(TEXT("NewWs"), TEXT("SourceA"),
			std::numeric_limits<double>::quiet_NaN());
		return Patch;
	};
	const FRigMapperGraphPatch ValidAdd = MakeAddWeightedSum(TEXT("NewWs"), TEXT("SourceA"), 0.5);

	{
		URigMapperDefinition* Definition = MakeDefinition();
		const uint32 BeforeHash = Definition->ComputeContentHash();
		FNotificationCounts Notifications(Definition);
		FRigMapperGraphPatchBatch Batch;
		Batch.bStopOnFirstFailure = false;
		Batch.Patches.Add(MakeInvalidAdd());
		Batch.Patches.Add(ValidAdd);
		const FRigMapperGraphPatchBatchResult Result = FRigMapperGraphPatchService::ApplyPatchBatch(Definition, Batch);
		TestFalse(TEXT("A rejected AddNode payload still rejects the whole batch"), Result.bSucceeded);
		TestEqual(TEXT("Collect-all mode reports both AddNode attempts"), Result.Results.Num(), 2);
		if (Result.Results.Num() == 2)
		{
			TestFalse(TEXT("The invalid AddNode fails"), Result.Results[0].bSucceeded);
			TestFalse(TEXT("The second AddNode is not committed"), Result.Results[1].bSucceeded);
			TestFalse(TEXT("A failed AddNode does not leave a phantom name collision"),
				HasErrorContaining(Result.Results[1], TEXT("already used")));
		}
		TestEqual(TEXT("No feature is created"), Definition->Features.WeightedSums.Num(), 0);
		TestEqual(TEXT("Saved content is unchanged"), Definition->ComputeContentHash(), BeforeHash);
		TestEqual(TEXT("Rejected AddNode staging emits no event"), Notifications.DefinitionPatched, 0);
		TestEqual(TEXT("Rejected AddNode staging creates no undo"), Transactions.Get()->GetQueueLength(), 0);
	}

	{
		URigMapperDefinition* Definition = MakeDefinition();
		const uint32 BeforeHash = Definition->ComputeContentHash();
		FRigMapperGraphPatch Weight = MakeWeightPatch(TEXT("SourceA"), 0.9);
		Weight.NodeName = TEXT("NewWs");
		FRigMapperGraphPatchBatch Batch;
		Batch.bStopOnFirstFailure = false;
		Batch.Patches.Add(MakeInvalidAdd());
		Batch.Patches.Add(Weight);
		const FRigMapperGraphPatchBatchResult Result = FRigMapperGraphPatchService::ApplyPatchBatch(Definition, Batch);
		TestFalse(TEXT("Weighting a never-created node rejects the batch"), Result.bSucceeded);
		if (Result.Results.Num() == 2)
		{
			TestFalse(TEXT("SetNodeWeight cannot target a phantom AddNode"), Result.Results[1].bSucceeded);
			TestFalse(TEXT("Phantom weight failure is not reported as a name collision"),
				HasErrorContaining(Result.Results[1], TEXT("already used")));
		}
		TestEqual(TEXT("No phantom feature is committed"), Definition->Features.WeightedSums.Num(), 0);
		TestEqual(TEXT("Weighting a phantom node leaves saved data alone"), Definition->ComputeContentHash(), BeforeHash);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
