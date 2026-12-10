// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "EdGraphNode_Comment.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/FileManager.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "RigMapperDefinition.h"
#include "RigMapperAssetService.h"
#include "RigMapperDefinitionService.h"
#include "RigMapperEditorGraphUtils.h"
#include "RigMapperGraphService.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraph.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraphNode.h"
#include "ScopedTransaction.h"
#include "UObject/Linker.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectHash.h"
#include "UObject/UObjectGlobals.h"

/**
 * Document-lifecycle coverage for the editor graph as the authoritative authoring state:
 *  - saving through UPackage::SavePackage (the Save All / content-browser path, which never calls
 *    the toolkit's Save button) applies an unapplied graph to the definition before persisting,
 *  - a definition that changed outside the graph (bake/JSON) must not destroy unapplied graph work,
 *  - inspection verbs read the unsaved graph without creating one and never dirty packages.
 */

namespace UE::RigMapper::EditorGraph::Tests::Lifecycle
{
	static const FString TestRoot = TEXT("/Temp/RigMapperLifecycleTests");

	static URigMapperDefinition* MakeDefinition(UPackage* InPackage)
	{
		URigMapperDefinition* Definition = NewObject<URigMapperDefinition>(InPackage, TEXT("Definition"),
			RF_Public | RF_Standalone | RF_Transactional);
		Definition->Inputs.Add(TEXT("SourceA"));
		FRigMapperWsFeature Blend(TEXT("Blend"));
		Blend.Inputs.Add(TEXT("SourceA"), 1.0);
		Definition->Features.WeightedSums.Add(Blend);
		Definition->Outputs.Add(TEXT("TargetBlend"), TEXT("Blend"));
		return Definition;
	}

	/** MakeDefinition's objects are standalone; release them so repeated runs do not accumulate them. */
	static void DiscardTestPackages(const TArray<UPackage*>& InPackages)
	{
		for (UPackage* Package : InPackages)
		{
			ForEachObjectWithPackage(Package, [](UObject* Object)
			{
				Object->ClearFlags(RF_Standalone);
				return true;
			}, EGetObjectsFlags::None);
			Package->ClearFlags(RF_Standalone);
			Package->MarkAsGarbage();
		}
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperDefinitionPreSaveApplyTest,
	"RigMapper.DefinitionLifecycle.PreSaveAppliesGraph",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperDefinitionPreSaveApplyTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::Lifecycle;

	const FString PackageName = TestRoot + TEXT("/RM_PreSave_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* Package = CreatePackage(*PackageName);
	Package->SetDirtyFlag(true);
	URigMapperDefinition* Definition = MakeDefinition(Package);

	URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::GetOrCreateInitializedGraph(Definition);
	if (!TestNotNull(TEXT("The graph is initialized"), Graph))
	{
		return false;
	}
	URigMapperDefinitionEditorGraphNode* Unapplied = Graph->CreateGraphNode(ERigMapperFeatureType::Input,
		nullptr, FVector2f::ZeroVector, false, TEXT("UnsavedInput"));
	if (!TestNotNull(TEXT("The unapplied node was created"), Unapplied))
	{
		return false;
	}
	TestTrue(TEXT("The graph reports unapplied changes before saving"), Graph->IsDefinitionOutOfSync());
	TestFalse(TEXT("The definition does not yet contain the graph edit"), Definition->Inputs.Contains(TEXT("UnsavedInput")));

	const FString Filename = FPackageName::LongPackageNameToFilename(PackageName) + TEXT(".uasset");
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	if (!TestTrue(TEXT("The definition package saves"), UPackage::SavePackage(Package, Definition, *Filename, SaveArgs)))
	{
		return false;
	}
	TestTrue(TEXT("Pre-save applied the graph to the definition"), Definition->Inputs.Contains(TEXT("UnsavedInput")));
	TestFalse(TEXT("The graph is applied after the save"), Graph->IsDefinitionOutOfSync());

	// Unload and reload: the saved package itself must carry the graph content, not just memory.
	ON_SCOPE_EXIT
	{
		if (UPackage* ToUnload = FindPackage(nullptr, *PackageName))
		{
			ToUnload->ClearFlags(RF_Standalone);
			ToUnload->MarkAsGarbage();
		}
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		IFileManager::Get().Delete(*Filename, false, true, true);
	};
	// The old in-memory package must not shadow the reload; GC frees it (find it by name so the
	// PreSave test cannot keep the stale one alive through locals).
	Definition->ClearFlags(RF_Standalone);
	Definition = nullptr;
	Graph = nullptr;
	Package->ClearFlags(RF_Standalone);
	ResetLoaders(Package);
	Package->MarkAsGarbage();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	TestNull(TEXT("GC unloaded the definition"), FindObject<URigMapperDefinition>(nullptr, *(PackageName + TEXT(".Definition"))));

	UPackage* LoadedPackage = LoadPackage(nullptr, *PackageName, LOAD_None);
	if (!TestNotNull(TEXT("The saved package reloads"), LoadedPackage))
	{
		return false;
	}
	URigMapperDefinition* LoadedDefinition = LoadObject<URigMapperDefinition>(LoadedPackage, TEXT("Definition"));
	if (!TestNotNull(TEXT("The saved definition reloads"), LoadedDefinition))
	{
		return false;
	}
	TestTrue(TEXT("The reloaded definition contains the graph edit"), LoadedDefinition->Inputs.Contains(TEXT("UnsavedInput")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperDefinitionSyncConflictTest,
	"RigMapper.DefinitionLifecycle.SyncConflict",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperDefinitionSyncConflictTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::Lifecycle;

	const FString PackageName = TestRoot + TEXT("/RM_ConflictSave_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* Package = CreatePackage(*PackageName);
	URigMapperDefinition* Definition = MakeDefinition(Package);
	URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::GetOrCreateInitializedGraph(Definition);
	URigMapperDefinitionEditorGraphNode* BlendNode = Graph->FindFeatureNodeByName(TEXT("Blend"));
	if (!TestNotNull(TEXT("The blend node exists"), BlendNode))
	{
		return false;
	}

	// Artist edit not yet applied, then the definition changes outside the graph (bake/JSON shape).
	Graph->CreateGraphNode(ERigMapperFeatureType::Input, nullptr, FVector2f::ZeroVector, false, TEXT("ArtistInput"));
	TestTrue(TEXT("The graph holds unapplied work"), Graph->IsDefinitionOutOfSync());
	Definition->Inputs.Add(TEXT("ExternalInput"));
	TestTrue(TEXT("External mutation plus unapplied work is a conflict"), Graph->HasSyncConflictWithDefinition());

	// Both conflict warnings are the behavior under test: one from the refused sync, one from the save.
	AddExpectedMessagePlain(TEXT("changed outside the graph while the graph has unapplied edits"), ELogVerbosity::Warning,
		EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("Skipped applying the unapplied RigMapper graph"), ELogVerbosity::Warning,
		EAutomationExpectedMessageFlags::Contains, 1);
	Graph->SyncGraphFromDefinition();
	TestTrue(TEXT("A conflicting sync keeps the existing nodes"), Graph->FindFeatureNodeByName(TEXT("Blend")) == BlendNode);
	TestNotNull(TEXT("A conflicting sync keeps the unapplied artist node"), Graph->FindFeatureNodeByName(TEXT("ArtistInput")));
	TestNull(TEXT("A conflicting sync does not adopt the external change"), Graph->FindFeatureNodeByName(TEXT("ExternalInput")));

	const FString Filename = FPackageName::LongPackageNameToFilename(PackageName) + TEXT(".uasset");
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	ON_SCOPE_EXIT
	{
		IFileManager::Get().Delete(*Filename, false, true, true);
	};
	if (!TestTrue(TEXT("A conflicting package still saves"), UPackage::SavePackage(Package, Definition, *Filename, SaveArgs)))
	{
		return false;
	}
	TestTrue(TEXT("A conflicting save keeps the external definition edit"), Definition->Inputs.Contains(TEXT("ExternalInput")));
	TestFalse(TEXT("A conflicting save does not apply the unapplied graph over it"), Definition->Inputs.Contains(TEXT("ArtistInput")));
	TestNotNull(TEXT("A conflicting save keeps the unapplied artist node"), Graph->FindFeatureNodeByName(TEXT("ArtistInput")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperDefinitionResolveSyncConflictTest,
	"RigMapper.DefinitionLifecycle.ResolveSyncConflict",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperDefinitionResolveSyncConflictTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::Lifecycle;
	if (!GEditor || GEditor->IsTransactionActive())
	{
		AddWarning(TEXT("SKIPPED conflict resolution coverage: an idle editor is required."));
		return true;
	}

	TStrongObjectPtr<UTransactor> PreviousTransactor(GEditor->Trans);
	TStrongObjectPtr<UTransBuffer> PrivateBuffer(NewObject<UTransBuffer>());
	PrivateBuffer->Initialize(4 * 1024 * 1024);
	GEditor->Trans = PrivateBuffer.Get();
	ON_SCOPE_EXIT
	{
		PrivateBuffer->Reset(FText::FromString(TEXT("Conflict resolution test")));
		GEditor->Trans = PreviousTransactor.Get();
	};
	TArray<UPackage*> TestPackages;
	ON_SCOPE_EXIT
	{
		// Released first, so the collection inside DiscardTestPackages can reclaim what its transactions hold.
		PrivateBuffer->Reset(FText::FromString(TEXT("Conflict resolution test")));
		DiscardTestPackages(TestPackages);
	};

	// Same conflict shape as SyncConflict: an unapplied artist input, then an external definition input.
	const auto MakeConflict = [this, &TestPackages](const TCHAR* InSuffix, URigMapperDefinitionEditorGraph*& OutGraph)
	{
		UPackage* Package = CreatePackage(*(TestRoot + TEXT("/RM_Resolve") + InSuffix + FGuid::NewGuid().ToString(EGuidFormats::Digits)));
		TestPackages.Add(Package);
		URigMapperDefinition* Definition = MakeDefinition(Package);
		OutGraph = UE::RigMapper::EditorGraph::GetOrCreateInitializedGraph(Definition);
		TestFalse(TEXT("A fresh graph has nothing to resolve"),
			URigMapperAssetService::ResolveSyncConflict(Definition, ERigMapperScriptConflictResolution::KeepGraph).bSucceeded);
		OutGraph->CreateGraphNode(ERigMapperFeatureType::Input, nullptr, FVector2f::ZeroVector, false, TEXT("ArtistInput"));
		Definition->Inputs.Add(TEXT("ExternalInput"));
		TestTrue(TEXT("The fixture is in conflict"), URigMapperDefinitionService::GetDocument(Definition).bInSyncConflict);
		return Definition;
	};

	URigMapperDefinitionEditorGraph* KeepGraphGraph = nullptr;
	URigMapperDefinition* KeepGraphDefinition = MakeConflict(TEXT("Graph_"), KeepGraphGraph);

	// A decision read before either side changed again must not discard the newer content it never saw.
	const int64 DefinitionStaleStamp = URigMapperDefinitionService::GetDocument(KeepGraphDefinition).ConflictStamp;
	TestNotEqual(TEXT("A conflict reports a stamp"), DefinitionStaleStamp, static_cast<int64>(INDEX_NONE));
	// AI tools pass the stamp back as a JSON number, which is a double.
	TestEqual(TEXT("The stamp survives a round trip through double"),
		static_cast<int64>(static_cast<double>(DefinitionStaleStamp)), DefinitionStaleStamp);
	KeepGraphDefinition->Inputs.Add(TEXT("LaterExternalInput"));
	TestFalse(TEXT("A stamp read before a later definition change is refused"),
		URigMapperAssetService::ResolveSyncConflict(KeepGraphDefinition, ERigMapperScriptConflictResolution::KeepGraph,
			DefinitionStaleStamp).bSucceeded);
	TestTrue(TEXT("The refused resolution keeps the later definition change"),
		KeepGraphDefinition->Inputs.Contains(TEXT("LaterExternalInput")));
	const int64 GraphStaleStamp = URigMapperDefinitionService::GetDocument(KeepGraphDefinition).ConflictStamp;
	TestNotEqual(TEXT("A definition change moves the stamp"), GraphStaleStamp, DefinitionStaleStamp);
	KeepGraphGraph->CreateGraphNode(ERigMapperFeatureType::Input, nullptr, FVector2f::ZeroVector, false, TEXT("LaterArtistInput"));
	TestFalse(TEXT("A stamp read before a later graph edit is refused"),
		URigMapperAssetService::ResolveSyncConflict(KeepGraphDefinition, ERigMapperScriptConflictResolution::KeepDefinition,
			GraphStaleStamp).bSucceeded);
	TestNotNull(TEXT("The refused resolution keeps the later graph edit"), KeepGraphGraph->FindFeatureNodeByName(TEXT("LaterArtistInput")));

	// Compiling skips a weighted input with no name, but KeepDefinition would still discard its weight.
	URigMapperDefinitionEditorGraphNode_WeightedSum* UnnamedDriverNode = Cast<URigMapperDefinitionEditorGraphNode_WeightedSum>(
		KeepGraphGraph->CreateGraphNode(ERigMapperFeatureType::WeightedSum, nullptr, FVector2f::ZeroVector, false, TEXT("UnnamedDriver")));
	if (TestNotNull(TEXT("The weighted sum node was created"), UnnamedDriverNode))
	{
		UnnamedDriverNode->WeightedInputs.Add(FRigMapperWsInput(FString(), 1.0));
		const int64 BeforeWeightEdit = URigMapperDefinitionService::GetDocument(KeepGraphDefinition).ConflictStamp;
		UnnamedDriverNode->WeightedInputs.Last().Weight = 2.0;
		TestNotEqual(TEXT("An unnamed input's weight edit moves the stamp"),
			URigMapperDefinitionService::GetDocument(KeepGraphDefinition).ConflictStamp, BeforeWeightEdit);
		TestFalse(TEXT("A stamp read before an unnamed input's weight edit is refused"),
			URigMapperAssetService::ResolveSyncConflict(KeepGraphDefinition, ERigMapperScriptConflictResolution::KeepDefinition,
				BeforeWeightEdit).bSucceeded);
		// KeepDefinition recreates the nodes, so it would discard a move as well.
		const int64 BeforeMove = URigMapperDefinitionService::GetDocument(KeepGraphDefinition).ConflictStamp;
		UnnamedDriverNode->NodePosX += 100;
		TestNotEqual(TEXT("A node move moves the stamp"),
			URigMapperDefinitionService::GetDocument(KeepGraphDefinition).ConflictStamp, BeforeMove);
		// Nor does it keep a node's comment bubble, which is no editable property.
		const int64 BeforeBubbleEdit = URigMapperDefinitionService::GetDocument(KeepGraphDefinition).ConflictStamp;
		UnnamedDriverNode->NodeComment = TEXT("Bubble");
		TestNotEqual(TEXT("A comment bubble edit moves the stamp"),
			URigMapperDefinitionService::GetDocument(KeepGraphDefinition).ConflictStamp, BeforeBubbleEdit);
		// KeepDefinition refits a comment around the recreated nodes, discarding a box edit. The editor resizes a
		// box during a conflict; the graph service refuses edits then, so the comment is added directly.
		UEdGraphNode_Comment* Comment = NewObject<UEdGraphNode_Comment>(KeepGraphGraph);
		KeepGraphGraph->AddNode(Comment, false, false);
		const int64 BeforeResize = URigMapperDefinitionService::GetDocument(KeepGraphDefinition).ConflictStamp;
		Comment->NodeWidth += 100;
		TestNotEqual(TEXT("A comment resize moves the stamp"),
			URigMapperDefinitionService::GetDocument(KeepGraphDefinition).ConflictStamp, BeforeResize);
	}

	// The JSON form leaves out a disabled bound, but KeepGraph would still overwrite it.
	FRigMapperWsFeature& Bounded = KeepGraphDefinition->Features.WeightedSums.Add_GetRef(FRigMapperWsFeature(TEXT("BoundedSum")));
	Bounded.Inputs.Add(TEXT("ExternalInput"), 1.0);
	const int64 BeforeBoundEdit = URigMapperDefinitionService::GetDocument(KeepGraphDefinition).ConflictStamp;
	KeepGraphDefinition->Features.WeightedSums.Last().Range.LowerBound = -0.5;
	TestNotEqual(TEXT("A disabled bound edit moves the stamp"),
		URigMapperDefinitionService::GetDocument(KeepGraphDefinition).ConflictStamp, BeforeBoundEdit);

	// As a live anim node would see it, so only a cleared validated state makes it rebuild.
	KeepGraphDefinition->bValidated = true;
	const uint32 RevisionBeforeKeepGraph = KeepGraphDefinition->GetCacheRevision();
	const FRigMapperScriptAssetInfo KeptGraph = URigMapperAssetService::ResolveSyncConflict(KeepGraphDefinition,
		ERigMapperScriptConflictResolution::KeepGraph, URigMapperDefinitionService::GetDocument(KeepGraphDefinition).ConflictStamp);
	TestTrue(*FString::Printf(TEXT("KeepGraph succeeds: %s"), *KeptGraph.Status), KeptGraph.bSucceeded);
	TestTrue(TEXT("KeepGraph writes the artist input"), KeepGraphDefinition->Inputs.Contains(TEXT("ArtistInput")));
	TestFalse(TEXT("KeepGraph drops the external input"), KeepGraphDefinition->Inputs.Contains(TEXT("ExternalInput")));
	TestFalse(TEXT("KeepGraph leaves no conflict"), KeepGraphGraph->HasSyncConflictWithDefinition());
	TestFalse(TEXT("KeepGraph leaves no unapplied edits"), KeepGraphGraph->IsDefinitionOutOfSync());
	TestEqual(TEXT("No conflict reports no stamp"), URigMapperDefinitionService::GetDocument(KeepGraphDefinition).ConflictStamp,
		static_cast<int64>(INDEX_NONE));
	TestTrue(TEXT("KeepGraph leaves the package dirty to save"), KeepGraphDefinition->GetPackage()->IsDirty());
	TestFalse(TEXT("KeepGraph clears the validated state so anim nodes rebuild"), KeepGraphDefinition->WasDefinitionValidated());
	// A save validates again before an anim node may update; the revision still tells the node to rebuild.
	TestNotEqual(TEXT("KeepGraph advances the cache revision"), KeepGraphDefinition->GetCacheRevision(), RevisionBeforeKeepGraph);

	// An undoable external edit, then KeepGraph: undoing that edit restores definition content that never held the
	// kept graph's edits. A clean graph must not be rebuilt from it, or the kept edits would be lost.
	URigMapperDefinitionEditorGraph* UndoKeepGraphGraph = nullptr;
	URigMapperDefinition* UndoKeepGraphDefinition = MakeConflict(TEXT("GraphUndo_"), UndoKeepGraphGraph);
	{
		const FScopedTransaction Transaction(FText::FromString(TEXT("External edit before resolution")));
		UndoKeepGraphDefinition->Modify();
		UndoKeepGraphDefinition->Inputs.Add(TEXT("UndoableExternalInput"));
	}
	TestTrue(TEXT("KeepGraph after an undoable external edit succeeds"),
		URigMapperAssetService::ResolveSyncConflict(UndoKeepGraphDefinition, ERigMapperScriptConflictResolution::KeepGraph).bSucceeded);
	TestTrue(TEXT("The external edit can be undone"), PrivateBuffer->Undo());
	TestFalse(TEXT("The undone definition lacks the kept artist input"), UndoKeepGraphDefinition->Inputs.Contains(TEXT("ArtistInput")));
	TestTrue(TEXT("Undoing an edit from before KeepGraph reports a conflict"), UndoKeepGraphGraph->HasSyncConflictWithDefinition());
	URigMapperDefinitionService::ListNodes(UndoKeepGraphDefinition, FString());
	TestNotNull(TEXT("A read does not rebuild the kept graph from the undone definition"),
		UndoKeepGraphGraph->FindFeatureNodeByName(TEXT("ArtistInput")));
	TestFalse(TEXT("A save refuses the undone definition while in conflict"), URigMapperAssetService::SaveDefinition(UndoKeepGraphDefinition).bSucceeded);
	// The pre-save hook keeps the conflict in the saved flag; a redo that restores the kept definition must clear it.
	UndoKeepGraphGraph->RecordRestoredDefinitionConflict();
	TestTrue(TEXT("The external edit can be redone"), PrivateBuffer->Redo());
	// With no editor open, the next read is what notices.
	URigMapperDefinitionService::ListNodes(UndoKeepGraphDefinition, FString());
	TestFalse(TEXT("Redoing back to the kept definition leaves no conflict"), UndoKeepGraphGraph->HasSyncConflictWithDefinition());
	TestFalse(TEXT("Redoing back to the kept definition clears the recorded conflict"), UndoKeepGraphGraph->IsDefinitionOutOfSync());
	TestTrue(TEXT("The external edit can be undone again"), PrivateBuffer->Undo());
	TestTrue(TEXT("KeepGraph resolves it again"),
		URigMapperAssetService::ResolveSyncConflict(UndoKeepGraphDefinition, ERigMapperScriptConflictResolution::KeepGraph).bSucceeded);
	TestTrue(TEXT("Keeping the graph again writes the artist input"), UndoKeepGraphDefinition->Inputs.Contains(TEXT("ArtistInput")));
	TestFalse(TEXT("No conflict is left"), UndoKeepGraphGraph->HasSyncConflictWithDefinition());

	URigMapperDefinitionEditorGraph* KeepDefinitionGraph = nullptr;
	URigMapperDefinition* KeepDefinitionDefinition = MakeConflict(TEXT("Definition_"), KeepDefinitionGraph);
	{
		const FScopedTransaction Transaction(FText::FromString(TEXT("Artist edit before resolution")));
		KeepDefinitionGraph->Modify();
		KeepDefinitionGraph->CreateGraphNode(ERigMapperFeatureType::Input, nullptr, FVector2f::ZeroVector, false, TEXT("UndoableArtistInput"));
	}
	TestFalse(TEXT("An unknown resolution is rejected"), URigMapperAssetService::ResolveSyncConflict(
		KeepDefinitionDefinition, static_cast<ERigMapperScriptConflictResolution>(2)).bSucceeded);
	TestNotNull(TEXT("An unknown resolution keeps the artist node"), KeepDefinitionGraph->FindFeatureNodeByName(TEXT("ArtistInput")));
	const int32 QueueLengthBeforeResolution = PrivateBuffer->GetQueueLength();
	// As a live anim node would see it: KeepDefinition must clear it, or a save would skip validating the kept content.
	KeepDefinitionDefinition->bValidated = true;
	FRigMapperScriptAssetInfo KeptDefinition;
	{
		// Script can run inside an editor transaction, which must not record the rebuild either.
		const FScopedTransaction Enclosing(FText::FromString(TEXT("Script transaction around the resolution")));
		KeptDefinition = URigMapperAssetService::ResolveSyncConflict(KeepDefinitionDefinition, ERigMapperScriptConflictResolution::KeepDefinition);
	}
	TestTrue(*FString::Printf(TEXT("KeepDefinition succeeds: %s"), *KeptDefinition.Status), KeptDefinition.bSucceeded);
	TestTrue(TEXT("KeepDefinition keeps the external input"), KeepDefinitionDefinition->Inputs.Contains(TEXT("ExternalInput")));
	TestNotNull(TEXT("KeepDefinition adopts the external input in the graph"), KeepDefinitionGraph->FindFeatureNodeByName(TEXT("ExternalInput")));
	TestNull(TEXT("KeepDefinition discards the artist node"), KeepDefinitionGraph->FindFeatureNodeByName(TEXT("ArtistInput")));
	TestFalse(TEXT("KeepDefinition leaves no conflict"), KeepDefinitionGraph->HasSyncConflictWithDefinition());
	TestFalse(TEXT("KeepDefinition clears the validated state"), KeepDefinitionDefinition->WasDefinitionValidated());
	// Undo would restore both sides while the out-of-transaction sync baseline reported them in sync.
	// The enclosing transaction recorded nothing, so the buffer drops it.
	TestEqual(TEXT("Resolutions do not enter undo"), PrivateBuffer->GetQueueLength(), QueueLengthBeforeResolution);

	// That undo still holds the pre-resolution graph; restoring it must not leave edits a save would apply.
	// The private buffer directly: the editor's undo first commits any pending widget edit into it.
	TestTrue(TEXT("The artist edit can be undone"), PrivateBuffer->Undo());
	TestTrue(TEXT("Undoing an edit from before KeepDefinition reports a conflict"),
		KeepDefinitionGraph->HasSyncConflictWithDefinition());
	TestFalse(TEXT("A save does not apply the restored graph"), URigMapperAssetService::SaveDefinition(KeepDefinitionDefinition).bSucceeded);
	TestTrue(TEXT("The definition keeps the external input"), KeepDefinitionDefinition->Inputs.Contains(TEXT("ExternalInput")));

	// Pins sharing a driver compile to their summed weight, which can equal the definition's. An undo that recomputes
	// the sync state must not then report unapplied work holding them as applied, or a rebuild would discard them.
	UPackage* SplitPackage = CreatePackage(*(TestRoot + TEXT("/RM_ResolveSplit_") + FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	TestPackages.Add(SplitPackage);
	URigMapperDefinition* SplitDefinition = MakeDefinition(SplitPackage);
	URigMapperDefinitionEditorGraph* SplitGraph = UE::RigMapper::EditorGraph::GetOrCreateInitializedGraph(SplitDefinition);
	URigMapperDefinitionEditorGraphNode_WeightedSum* SplitBlend = SplitGraph
		? Cast<URigMapperDefinitionEditorGraphNode_WeightedSum>(SplitGraph->FindFeatureNodeByName(TEXT("Blend")))
		: nullptr;
	TestNotNull(TEXT("The split fixture has a Blend node"), SplitBlend);
	if (SplitGraph && SplitBlend)
	{
		SplitBlend->WeightedInputs = { FRigMapperWsInput(TEXT("SourceA"), 0.5), FRigMapperWsInput(TEXT("SourceA"), 0.5) };
		// Any graph edit reports unapplied work; removing the node again leaves only the split pins differing.
		URigMapperDefinitionEditorGraphNode* Extra = SplitGraph->CreateGraphNode(ERigMapperFeatureType::Input, nullptr,
			FVector2f::ZeroVector, false, TEXT("SplitExtra"));
		SplitGraph->RemoveNodes({ Extra });
		TestTrue(TEXT("The split graph holds unapplied work"), SplitGraph->IsDefinitionOutOfSync());
		const FRigMapperScriptGraphEditResult Added = URigMapperGraphService::AddComment(SplitDefinition, TEXT("Split"), { TEXT("Blend") });
		if (TestTrue(*FString::Printf(TEXT("AddComment succeeds: %s"), *Added.Status), Added.bSucceeded))
		{
			TestTrue(TEXT("RemoveComment succeeds"), URigMapperGraphService::RemoveComment(SplitDefinition, Added.AffectedNodeGuid).bSucceeded);
			TestTrue(TEXT("The comment removal can be undone"), PrivateBuffer->Undo());
			TestTrue(TEXT("Undo keeps the split pins reported as unapplied work"), SplitGraph->IsDefinitionOutOfSync());
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperDefinitionScriptPatchBatchTest,
	"RigMapper.DefinitionLifecycle.ScriptPatchBatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperDefinitionScriptPatchBatchTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::Lifecycle;
	if (!GEditor || GEditor->IsTransactionActive())
	{
		AddWarning(TEXT("SKIPPED patch batch coverage: an idle editor is required."));
		return true;
	}
	// A successful batch transacts; keep it out of the editor's undo history.
	const TStrongObjectPtr<UTransactor> PreviousTransactor(GEditor->Trans);
	const TStrongObjectPtr<UTransBuffer> PrivateBuffer(NewObject<UTransBuffer>());
	PrivateBuffer->Initialize(4 * 1024 * 1024);
	GEditor->Trans = PrivateBuffer.Get();
	ON_SCOPE_EXIT
	{
		PrivateBuffer->Reset(FText::FromString(TEXT("Patch batch test")));
		GEditor->Trans = PreviousTransactor.Get();
	};

	const auto MakeWeightPatch = [](double InWeight)
	{
		FRigMapperGraphPatch Patch;
		Patch.Op = ERigMapperGraphPatchOp::SetNodeWeight;
		Patch.NodeName = TEXT("Blend");
		Patch.InputWeights.Add(TEXT("SourceA"), InWeight);
		return Patch;
	};
	const auto GetBlendWeight = [](const URigMapperDefinition* InDefinition)
	{
		const FRigMapperWsFeature* Blend = InDefinition->Features.WeightedSums.FindByPredicate([](const FRigMapperWsFeature& Feature)
		{
			return Feature.Name == TEXT("Blend");
		});
		const double* Weight = Blend ? Blend->Inputs.Find(TEXT("SourceA")) : nullptr;
		return Weight ? *Weight : -1.0;
	};

	TestFalse(TEXT("A batch without a definition is refused"),
		URigMapperGraphService::ApplyPatchBatch(nullptr, FRigMapperGraphPatchBatch()).bSucceeded);

	UPackage* Package = CreatePackage(*(TestRoot + TEXT("/RM_ScriptBatch_") + FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	ON_SCOPE_EXIT
	{
		// Released first, so the collection inside DiscardTestPackages can reclaim what the batch transaction holds.
		PrivateBuffer->Reset(FText::FromString(TEXT("Patch batch test")));
		DiscardTestPackages({ Package });
	};
	URigMapperDefinition* Definition = MakeDefinition(Package);
	FRigMapperGraphPatchBatch Batch;
	Batch.Patches.Add(MakeWeightPatch(0.5));
	const uint32 RevisionBeforeBatch = Definition->GetCacheRevision();
	const FRigMapperGraphPatchBatchResult Applied = URigMapperGraphService::ApplyPatchBatch(Definition, Batch);
	TestTrue(*FString::Printf(TEXT("A headless batch applies: %s"), *Applied.ToString()), Applied.bSucceeded);
	TestEqual(TEXT("The headless batch edits the definition"), GetBlendWeight(Definition), 0.5);
	// The batch leaves the definition validated, so live anim nodes rely on the revision to rebuild.
	TestNotEqual(TEXT("The headless batch advances the cache revision"), Definition->GetCacheRevision(), RevisionBeforeBatch);

	FRigMapperGraphPatch Rejected = MakeWeightPatch(0.9);
	Rejected.NodeName = TEXT("Missing");
	Batch.Patches = { MakeWeightPatch(0.75), Rejected };
	Batch.bStopOnFirstFailure = false;
	const FRigMapperGraphPatchBatchResult RejectedBatch = URigMapperGraphService::ApplyPatchBatch(Definition, Batch);
	TestFalse(TEXT("A batch with a failing patch is rejected"), RejectedBatch.bSucceeded);
	TestEqual(TEXT("Every attempted patch is reported"), RejectedBatch.Results.Num(), 2);
	TestEqual(TEXT("A rejected batch changes nothing"), GetBlendWeight(Definition), 0.5);

	URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::GetOrCreateInitializedGraph(Definition);
	Graph->CreateGraphNode(ERigMapperFeatureType::Input, nullptr, FVector2f::ZeroVector, false, TEXT("ArtistInput"));
	Definition->Inputs.Add(TEXT("ExternalInput"));
	Batch.Patches = { MakeWeightPatch(0.25) };
	const FRigMapperGraphPatchBatchResult Conflicted = URigMapperGraphService::ApplyPatchBatch(Definition, Batch);
	TestFalse(TEXT("A batch is refused during a sync conflict"), Conflicted.bSucceeded);
	FString Messages;
	for (const FRigMapperValidationMessage& Message : Conflicted.Validation.Messages)
	{
		Messages += Message.Message + TEXT(" | ");
	}
	for (const FRigMapperGraphPatchResult& Result : Conflicted.Results)
	{
		for (const FRigMapperValidationMessage& Message : Result.Validation.Messages)
		{
			Messages += Message.Message + TEXT(" | ");
		}
	}
	TestTrue(*FString::Printf(TEXT("The refusal points at conflict resolution: %s"), *Messages),
		Conflicted.Validation.Messages.ContainsByPredicate([](const FRigMapperValidationMessage& Message)
		{
			return Message.Message.Contains(TEXT("ResolveSyncConflict"));
		}));
	TestEqual(TEXT("A refused batch changes nothing"), GetBlendWeight(Definition), 0.5);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperDefinitionInspectionTest,
	"RigMapper.DefinitionLifecycle.Inspection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperDefinitionInspectionTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::Lifecycle;

	const FString PackageName = TestRoot + TEXT("/RM_Inspect_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* Package = CreatePackage(*PackageName);
	URigMapperDefinition* Definition = MakeDefinition(Package);
	ON_SCOPE_EXIT
	{
		if (UPackage* ToUnload = FindPackage(nullptr, *PackageName))
		{
			if (URigMapperDefinition* Remaining = FindObject<URigMapperDefinition>(ToUnload, TEXT("Definition")))
			{
				Remaining->ClearFlags(RF_Standalone);
			}
			ToUnload->ClearFlags(RF_Standalone);
			ToUnload->MarkAsGarbage();
		}
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	};
	Package->SetDirtyFlag(false);

	// Without a graph every verb reads the definition without creating one or dirtying the package.
	FRigMapperScriptNodeList WithoutGraph = URigMapperDefinitionService::ListNodes(Definition, FString());
	TestTrue(TEXT("Listing nodes succeeds"), WithoutGraph.bSucceeded);
	TestFalse(TEXT("Listing nodes did not create a graph"), WithoutGraph.bFromEditorGraph);
	TestEqual(TEXT("All definition entries are listed"), WithoutGraph.Nodes.Num(), 3);
	TestNull(TEXT("No editor graph was created"), UE::RigMapper::EditorGraph::FindInitializedGraph(Definition));
	TestFalse(TEXT("Inspection did not dirty the package"), Package->IsDirty());

	const FRigMapperScriptNodeList Filtered = URigMapperDefinitionService::ListNodes(Definition, TEXT("*Blend*"));
	TestEqual(TEXT("Wildcard filtering matches the feature and its output"), Filtered.Nodes.Num(), 2);

	FRigMapperScriptDocumentInfo Document = URigMapperDefinitionService::GetDocument(Definition);
	TestTrue(TEXT("Document inspection succeeds"), Document.bSucceeded);
	TestFalse(TEXT("No editor graph is reported"), Document.bHasEditorGraph);
	TestFalse(TEXT("No unapplied changes are reported"), Document.bHasUnappliedGraphChanges);

	FRigMapperScriptValidationReport ValidReport = URigMapperDefinitionService::ValidateDefinition(Definition);
	TestTrue(TEXT("Validation succeeds"), ValidReport.bSucceeded);
	TestFalse(TEXT("Validation did not use an editor graph"), ValidReport.bFromEditorGraph);
	TestFalse(TEXT("Validation did not dirty the package"), Package->IsDirty());
	TestTrue(TEXT("Validation produced a valid result"), ValidReport.bValid);

	TestFalse(TEXT("DescribeDefinition without a graph describes the saved definition"),
		URigMapperDefinitionService::DescribeDefinition(Definition).Contains(TEXT("error")));

	// With a graph holding unapplied work, inspection reads the unsaved graph.
	URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::GetOrCreateInitializedGraph(Definition);
	URigMapperDefinitionEditorGraphNode* Unapplied = Graph->CreateGraphNode(ERigMapperFeatureType::Input,
		nullptr, FVector2f::ZeroVector, false, TEXT("UnsavedInput"));
	const FRigMapperScriptNodeList WithGraph = URigMapperDefinitionService::ListNodes(Definition, FString());
	TestTrue(TEXT("Listing nodes uses the editor graph"), WithGraph.bFromEditorGraph);
	TestEqual(TEXT("The unapplied node is listed"), WithGraph.Nodes.Num(), 4);
	const FRigMapperScriptNodeInfo* UnsavedInfo = WithGraph.Nodes.FindByPredicate([](const FRigMapperScriptNodeInfo& Node)
	{
		return Node.Name == TEXT("UnsavedInput");
	});
	if (TestNotNull(TEXT("The unapplied node info exists"), UnsavedInfo))
	{
		TestTrue(TEXT("Graph nodes report their Guid"), UnsavedInfo->NodeGuid == Unapplied->NodeGuid);
	}

	const FRigMapperScriptDocumentInfo DirtyDocument = URigMapperDefinitionService::GetDocument(Definition);
	TestTrue(TEXT("Unapplied graph changes are reported"), DirtyDocument.bHasUnappliedGraphChanges);
	TestFalse(TEXT("No sync conflict without an external definition change"), DirtyDocument.bInSyncConflict);
	TestEqual(TEXT("The graph generation Guid is reported"), DirtyDocument.GraphGuid, Graph->GraphGuid);

	const FRigMapperScriptValidationReport GraphReport = URigMapperDefinitionService::ValidateDefinition(Definition);
	TestTrue(TEXT("Validation reads the unsaved graph"), GraphReport.bFromEditorGraph);
	TestTrue(TEXT("DescribeDefinition reads the unsaved graph"),
		URigMapperDefinitionService::DescribeDefinition(Definition).Contains(TEXT("UnsavedInput")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperDefinitionPreviewMeshReferencesTest,
	"RigMapper.DefinitionLifecycle.PreviewMeshReferences",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperDefinitionPreviewMeshReferencesTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::Lifecycle;
	if (!GEditor || GEditor->IsTransactionActive())
	{
		AddWarning(TEXT("SKIPPED preview mesh persistence and transaction coverage: an idle editor is required."));
		return true;
	}

	const FString PackageName = TestRoot + TEXT("/RM_PreviewMeshes_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Filename = FPackageName::LongPackageNameToFilename(PackageName) + TEXT(".uasset");
	const FSoftObjectPath SourcePath(TEXT("/Temp/RigMapperLifecycleTests/UnresolvedSource.UnresolvedSource"));
	const FSoftObjectPath TargetPath(TEXT("/Temp/RigMapperLifecycleTests/UnresolvedTarget.UnresolvedTarget"));
	UPackage* Package = CreatePackage(*PackageName);
	URigMapperDefinition* Definition = MakeDefinition(Package);
	URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::GetOrCreateInitializedGraph(Definition);
	if (!TestNotNull(TEXT("The definition graph is initialized"), Graph))
	{
		return false;
	}

	ON_SCOPE_EXIT
	{
		if (UPackage* ToUnload = FindPackage(nullptr, *PackageName))
		{
			ToUnload->ClearFlags(RF_Standalone);
			ForEachObjectWithPackage(ToUnload, [](UObject* Object)
			{
				Object->ClearFlags(RF_Standalone);
				return true;
			}, EGetObjectsFlags::IncludeNestedObjects);
			ResetLoaders(ToUnload);
			ToUnload->MarkAsGarbage();
		}
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		IFileManager::Get().Delete(*Filename, false, true, true);
	};

	TestTrue(TEXT("New definition has no persisted source mesh"), Definition->SourceSkeletalMesh.IsNull());
	TestTrue(TEXT("New definition has no persisted target mesh"), Definition->TargetSkeletalMesh.IsNull());
	const uint32 DefinitionHash = Definition->ComputeContentHash();
	const FGuid GraphGuid = Graph->GraphGuid;
	const int32 GraphNodeCount = Graph->Nodes.Num();
	const bool bWasValid = Definition->IsDefinitionValid();
	int32 ChangeNotifications = 0;
	const FDelegateHandle ChangedHandle = Definition->OnPreviewMeshesChanged.AddLambda([&ChangeNotifications]()
	{
		++ChangeNotifications;
	});

	TStrongObjectPtr<UTransactor> PreviousTransactor(GEditor->Trans);
	TStrongObjectPtr<UTransBuffer> PrivateBuffer(NewObject<UTransBuffer>());
	PrivateBuffer->Initialize(4 * 1024 * 1024);
	GEditor->Trans = PrivateBuffer.Get();
	ON_SCOPE_EXIT
	{
		GEditor->Trans = PreviousTransactor.Get();
	};

	TestTrue(TEXT("Publishing previously empty mesh references reports a change"),
		UE::RigMapper::EditorGraph::SetPreviewMeshes(Definition, SourcePath, TargetPath));
	TestEqual(TEXT("Source path is stored without resolving the asset"),
		Definition->SourceSkeletalMesh.ToSoftObjectPath(), SourcePath);
	TestEqual(TEXT("Target path is stored without resolving the asset"),
		Definition->TargetSkeletalMesh.ToSoftObjectPath(), TargetPath);
	TestEqual(TEXT("A mesh-pair change broadcasts once"), ChangeNotifications, 1);
	TestEqual(TEXT("A mesh-pair change creates one undo entry"), PrivateBuffer->GetQueueLength(), 1);
	TestNull(TEXT("Persisting a source soft path does not eagerly load its mesh"),
		FindObject<USkeletalMesh>(nullptr, *SourcePath.ToString()));
	TestNull(TEXT("Persisting a target soft path does not eagerly load its mesh"),
		FindObject<USkeletalMesh>(nullptr, *TargetPath.ToString()));
	TestEqual(TEXT("Preview references do not alter runtime definition content"), Definition->ComputeContentHash(), DefinitionHash);
	TestEqual(TEXT("Preview references do not replace the graph"), Graph->GraphGuid, GraphGuid);
	TestEqual(TEXT("Preview references do not alter graph nodes"), Graph->Nodes.Num(), GraphNodeCount);
	TestEqual(TEXT("Preview references do not alter runtime validation"), Definition->IsDefinitionValid(), bWasValid);

	TestFalse(TEXT("Publishing an unchanged pair is a no-op"),
		UE::RigMapper::EditorGraph::SetPreviewMeshes(Definition, SourcePath, TargetPath));
	TestEqual(TEXT("An unchanged pair does not broadcast"), ChangeNotifications, 1);
	TestEqual(TEXT("An unchanged pair creates no transaction"), PrivateBuffer->GetQueueLength(), 1);
	TestTrue(TEXT("Preview mesh references undo"), PrivateBuffer->Undo());
	TestTrue(TEXT("Undo clears the source reference"), Definition->SourceSkeletalMesh.IsNull());
	TestTrue(TEXT("Undo clears the target reference"), Definition->TargetSkeletalMesh.IsNull());
	TestTrue(TEXT("Preview mesh references redo"), PrivateBuffer->Redo());
	TestEqual(TEXT("Redo restores the source reference"), Definition->SourceSkeletalMesh.ToSoftObjectPath(), SourcePath);
	TestEqual(TEXT("Redo restores the target reference"), Definition->TargetSkeletalMesh.ToSoftObjectPath(), TargetPath);

	Definition->OnPreviewMeshesChanged.Remove(ChangedHandle);
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	const bool bSaved = UPackage::SavePackage(Package, Definition, *Filename, SaveArgs);
	if (!TestTrue(TEXT("The definition package with preview paths saves"), bSaved))
	{
		return false;
	}
	// Release transaction references before forcing the fixture package out of memory.
	PrivateBuffer->Reset(FText::FromString(TEXT("Preview mesh persistence test")));
	GEditor->Trans = PreviousTransactor.Get();
	PrivateBuffer.Reset();
	Definition->ClearFlags(RF_Standalone);
	Definition = nullptr;
	Graph = nullptr;
	Package->ClearFlags(RF_Standalone);
	ResetLoaders(Package);
	Package->MarkAsGarbage();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

	UPackage* LoadedPackage = LoadPackage(nullptr, *PackageName, LOAD_None);
	if (!TestNotNull(TEXT("The saved package reloads"), LoadedPackage))
	{
		return false;
	}
	URigMapperDefinition* LoadedDefinition = LoadObject<URigMapperDefinition>(LoadedPackage, TEXT("Definition"));
	if (!TestNotNull(TEXT("The saved definition reloads"), LoadedDefinition))
	{
		return false;
	}
	TestEqual(TEXT("The source soft path survives package reload"),
		LoadedDefinition->SourceSkeletalMesh.ToSoftObjectPath(), SourcePath);
	TestEqual(TEXT("The target soft path survives package reload"),
		LoadedDefinition->TargetSkeletalMesh.ToSoftObjectPath(), TargetPath);
	TestNull(TEXT("Reloading the definition still does not load the source mesh"),
		FindObject<USkeletalMesh>(nullptr, *SourcePath.ToString()));
	TestNull(TEXT("Reloading the definition still does not load the target mesh"),
		FindObject<USkeletalMesh>(nullptr, *TargetPath.ToString()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperDefinitionDisabledBoundSyncTest,
	"RigMapper.DefinitionLifecycle.DisabledBoundSync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperDefinitionDisabledBoundSyncTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::Lifecycle;
	if (!GEditor || GEditor->IsTransactionActive())
	{
		AddWarning(TEXT("SKIPPED disabled bound sync coverage: an idle editor is required."));
		return true;
	}
	// Graph initialization and edits call Modify; keep the fixture out of the user's undo history.
	TStrongObjectPtr<UTransactor> PreviousTransactor(GEditor->Trans);
	TStrongObjectPtr<UTransBuffer> PrivateBuffer(NewObject<UTransBuffer>());
	PrivateBuffer->Initialize(4 * 1024 * 1024);
	GEditor->Trans = PrivateBuffer.Get();
	ON_SCOPE_EXIT
	{
		PrivateBuffer->Reset(FText::FromString(TEXT("Disabled bound sync test")));
		GEditor->Trans = PreviousTransactor.Get();
	};

	// A disabled bound keeps its value in both the graph and the definition, though the JSON form leaves it out.
	UPackage* Package = CreatePackage(*(TestRoot + TEXT("/RM_DisabledBound_") + FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	ON_SCOPE_EXIT
	{
		// The buffer's records would keep the fixture alive through the collection.
		PrivateBuffer->Reset(FText::FromString(TEXT("Disabled bound sync test")));
		DiscardTestPackages({ Package });
	};
	URigMapperDefinition* Definition = MakeDefinition(Package);
	URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::GetOrCreateInitializedGraph(Definition, false);
	if (!TestNotNull(TEXT("The graph is initialized"), Graph))
	{
		return false;
	}
	const auto GetBlendNode = [Graph]() -> URigMapperDefinitionEditorGraphNode_WeightedSum*
	{
		const TArray<URigMapperDefinitionEditorGraphNode*> Nodes = Graph->GetNodesByName({}, { TEXT("Blend") }, {}, {});
		return Nodes.Num() == 1 ? Cast<URigMapperDefinitionEditorGraphNode_WeightedSum>(Nodes[0]) : nullptr;
	};
	URigMapperDefinitionEditorGraphNode_WeightedSum* BlendNode = GetBlendNode();
	if (!TestNotNull(TEXT("The Blend node exists"), BlendNode))
	{
		return false;
	}
	Graph->RecomputeDefinitionOutOfSync();
	TestFalse(TEXT("A freshly built graph matches its definition"), Graph->IsDefinitionOutOfSync());

	BlendNode->Range.LowerBound = -0.5;
	Graph->RecomputeDefinitionOutOfSync();
	TestTrue(TEXT("A disabled bound edit in the graph is unapplied work"), Graph->IsDefinitionOutOfSync());
	Graph->ApplyToDefinition();
	TestEqual(TEXT("Applying writes the disabled bound"), Definition->Features.WeightedSums[0].Range.LowerBound, -0.5);
	TestFalse(TEXT("The graph is applied"), Graph->IsDefinitionOutOfSync());

	// With no unapplied graph work, a disabled bound changed outside the graph is taken into it.
	Definition->Features.WeightedSums[0].Range.LowerBound = 0.25;
	Graph->SyncGraphFromDefinition();
	BlendNode = GetBlendNode();
	if (TestNotNull(TEXT("The Blend node exists after the sync"), BlendNode))
	{
		TestEqual(TEXT("The sync takes the disabled bound into the graph"), BlendNode->Range.LowerBound, 0.25);

		// With unapplied graph work, the same outside change is a conflict rather than silently overwritten.
		BlendNode->Range.UpperBound = 0.75;
		Graph->MarkDefinitionOutOfSync();
		Definition->Features.WeightedSums[0].Range.LowerBound = 0.125;
		TestTrue(TEXT("A disabled bound changed outside the graph conflicts with unapplied work"),
			Graph->HasSyncConflictWithDefinition());
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
