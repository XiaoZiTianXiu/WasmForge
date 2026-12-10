// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/AllOf.h"
#include "Algo/Reverse.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/Skeleton.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "ContentBrowserModule.h"
#include "Constraints/ControlRigTransformableHandle.h"
#include "ControlRig.h"
#include "ControlRigAssetReference.h"
#include "ControlRigBlueprintGeneratedClass.h"
#include "ControlRigBlueprintLegacy.h"
#include "ControlRigEditorAsset.h"
#include "ControlRigRuntimeAsset.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "EdGraphNode_Comment.h"
#include "Engine/ObjectLibrary.h"
#include "Engine/PrimaryAssetLabel.h"
#include "Engine/SkeletalMesh.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/FileManager.h"
#include "IContentBrowserSingleton.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "LevelSequence.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "MovieScene.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/RedirectCollector.h"
#include "Misc/ScopeExit.h"
#include "RigMapperAssetService.h"
#include "RigMapperAuthoringSubsystem.h"
#include "RigMapperDefinition.h"
#include "RigMapperDefinitionEditorToolkit.h"
#include "RigMapperDefinitionService.h"
#include "RigMapperEditorGraphUtils.h"
#include "RigMapperEditorSubsystem.h"
#include "RigMapperProcessor.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraph.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraphNode.h"
#include "RigMapperGraph/SRigMapperDefinitionGraphEditor.h"
#include "RigMapperGraphScriptTypes.h"
#include "RigMapperGraphService.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyController.h"
#include "RigVMBlueprintGeneratedClass.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Transform/TransformConstraint.h"
#include "UObject/Linker.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectHash.h"
#include "UObject/UnrealType.h"
#include "Widgets/Docking/SDockTab.h"

namespace UE::RigMapper::EditorGraph::Tests::AssetLifecycle
{
	static const FString TestRoot = TEXT("/Temp/RigMapperAssetLifecycle");

	class FScopedRigMapperDefinitionCache
	{
	public:
		UE_NONCOPYABLE(FScopedRigMapperDefinitionCache);

		FScopedRigMapperDefinitionCache() = default;

		~FScopedRigMapperDefinitionCache()
		{
			for (const TStrongObjectPtr<URigMapperDefinition>& Definition : Definitions)
			{
				if (Definition.IsValid())
				{
					FRigMapperDefinitionsSingleton::Get().ClearFromCache(Definition.Get());
				}
			}
		}

		void Track(URigMapperDefinition* Definition)
		{
			if (Definition)
			{
				Definitions.Emplace(Definition);
			}
		}

	private:
		TArray<TStrongObjectPtr<URigMapperDefinition>> Definitions;
	};

	/**
	 * Routes the services' scoped transactions into a private buffer so a test leaves the editor's undo
	 * history untouched. Restore before unloading test assets: the private buffer references them.
	 */
	class FScopedPrivateUndo
	{
	public:
		UE_NONCOPYABLE(FScopedPrivateUndo);

		FScopedPrivateUndo()
		{
			if (GEditor)
			{
				// The displaced buffer is no longer referenced by GEditor; keep it alive until restored.
				Displaced.Reset(GEditor->Trans);
				UTransBuffer* Buffer = NewObject<UTransBuffer>();
				Buffer->Initialize(4 * 1024 * 1024);
				Private.Reset(Buffer);
				GEditor->Trans = Buffer;
			}
		}

		~FScopedPrivateUndo()
		{
			Restore();
		}

		int32 GetQueueLength() const
		{
			return Private.IsValid() ? Private->GetQueueLength() : 0;
		}

		// The private buffer directly: the editor's undo first commits any pending widget edit into it.
		bool Undo()
		{
			return Private.IsValid() && Private->Undo();
		}

		bool Redo()
		{
			return Private.IsValid() && Private->Redo();
		}

		void ClearHistory()
		{
			if (Private.IsValid())
			{
				Private->Reset(NSLOCTEXT("RigMapperAssetLifecycle", "ClearScopedPrivateUndo", "Clear test undo history"));
			}
		}

		void Restore()
		{
			if (!Private.IsValid())
			{
				return;
			}
			if (GEditor && GEditor->Trans == Private.Get())
			{
				GEditor->Trans = Displaced.Get();
			}
			Private->Reset(NSLOCTEXT("RigMapperAssetLifecycle", "DiscardScopedPrivateUndo", "Discard test undo history"));
			Private.Reset();
			Displaced.Reset();
		}

	private:
		TStrongObjectPtr<UTransactor> Displaced;
		TStrongObjectPtr<UTransBuffer> Private;
	};

	static FString MakeAssetPath(const FString& InPrefix)
	{
		return TestRoot + TEXT("/") + InPrefix + TEXT("_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	}

	static void DeleteSavedFile(const FString& InPackageName)
	{
		const FString Filename = FPackageName::LongPackageNameToFilename(InPackageName, FPackageName::GetAssetPackageExtension());
		IFileManager::Get().Delete(*Filename, false, true, true);
	}

	/**
	 * Lets the next garbage collection reclaim a test package. Its assets are standalone, which the editor's keep
	 * flags would otherwise preserve, so the flag is cleared on every object in it, not only on the package.
	 */
	static void ReleaseTestPackage(const FString& InPackageName)
	{
		if (UPackage* Package = FindPackage(nullptr, *InPackageName))
		{
			// Collected first: deletion subscribers may create or destroy objects, which the iteration forbids.
			TArray<UObject*> Objects;
			GetObjectsWithPackage(Package, Objects, EGetObjectsFlags::None);
			IAssetRegistry* AssetRegistry = IAssetRegistry::Get();
			for (UObject* Object : Objects)
			{
				// A test that returns before deleting its asset would otherwise leave the registry listing it.
				if (AssetRegistry && Object->IsAsset() && AssetRegistry->GetAssetByObjectPath(FSoftObjectPath(Object)).IsValid())
				{
					AssetRegistry->AssetDeleted(Object);
				}
				Object->ClearFlags(RF_Standalone);
			}
			Package->ClearFlags(RF_Standalone);
			Package->MarkAsGarbage();
		}
	}

	static FRigMapperScriptNodeSpec Spec(ERigMapperFeatureType InType, const FString& InName)
	{
		FRigMapperScriptNodeSpec Result;
		Result.NodeType = InType;
		Result.Name = InName;
		return Result;
	}

	static FRigMapperScriptLinkSpec Link(const FString& InFrom, const FString& InTo, int32 InIndex = 0)
	{
		FRigMapperScriptLinkSpec Result;
		Result.FromName = InFrom;
		Result.ToName = InTo;
		Result.InputIndex = InIndex;
		return Result;
	}

	static bool BuildDemoChain(URigMapperDefinition* InDefinition, FAutomationTestBase& InTest)
	{
		if (!InTest.TestTrue(TEXT("Add input"), URigMapperGraphService::AddNode(InDefinition, Spec(ERigMapperFeatureType::Input, TEXT("A"))).bSucceeded))
		{
			return false;
		}
		if (!InTest.TestTrue(TEXT("Add weighted sum"), URigMapperGraphService::AddNode(InDefinition, Spec(ERigMapperFeatureType::WeightedSum, TEXT("Blend"))).bSucceeded))
		{
			return false;
		}
		if (!InTest.TestTrue(TEXT("Add SDK"), URigMapperGraphService::AddNode(InDefinition, Spec(ERigMapperFeatureType::SDK, TEXT("Remap"))).bSucceeded))
		{
			return false;
		}
		if (!InTest.TestTrue(TEXT("Add output"), URigMapperGraphService::AddNode(InDefinition, Spec(ERigMapperFeatureType::Output, TEXT("Y"))).bSucceeded))
		{
			return false;
		}
		if (!InTest.TestTrue(TEXT("Connect A to Blend"), URigMapperGraphService::Connect(InDefinition, Link(TEXT("A"), TEXT("Blend"))).bSucceeded))
		{
			return false;
		}
		if (!InTest.TestTrue(TEXT("Connect Blend to Remap"), URigMapperGraphService::Connect(InDefinition, Link(TEXT("Blend"), TEXT("Remap"))).bSucceeded))
		{
			return false;
		}
		if (!InTest.TestTrue(TEXT("Connect Remap to Y"), URigMapperGraphService::Connect(InDefinition, Link(TEXT("Remap"), TEXT("Y"))).bSucceeded))
		{
			return false;
		}

		FRigMapperScriptWeightedInput Weighted;
		Weighted.Name = TEXT("A");
		Weighted.Weight = 0.5;
		FRigMapperFeatureRange Range;
		Range.bHasLowerBound = true;
		Range.LowerBound = 0.0;
		Range.bHasUpperBound = true;
		Range.UpperBound = 1.0;
		if (!InTest.TestTrue(TEXT("Set WeightedSum"),
			URigMapperGraphService::SetWeightedSum(InDefinition, TEXT("Blend"), { Weighted }, true, Range).bSucceeded))
		{
			return false;
		}

		TArray<FRigMapperSdkKey> Keys;
		Keys.Add({ 0.0, 0.0 });
		Keys.Add({ 1.0, 0.8 });
		return InTest.TestTrue(TEXT("Set SDK keys"), URigMapperGraphService::SetSdkKeys(InDefinition, TEXT("Remap"), Keys).bSucceeded);
	}

	static bool TryFindOutput(const FRigMapperScriptEvaluateResult& InResult, const FString& InName, double& OutValue)
	{
		for (const FRigMapperScriptSample& Sample : InResult.Outputs)
		{
			if (Sample.Name == InName)
			{
				OutValue = Sample.Value;
				return true;
			}
		}
		return false;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAssetLifecycleWorkflowTest,
	"RigMapper.AssetLifecycle.Workflow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAssetLifecycleWorkflowTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::AssetLifecycle;

	const FString AssetPath = MakeAssetPath(TEXT("RM_Workflow"));
	const FString PackageName = AssetPath;
	UTransactor* PreviousTrans = GEditor ? GEditor->Trans.Get() : nullptr;
	UTransBuffer* PrivateUndo = NewObject<UTransBuffer>();
	PrivateUndo->Initialize(4 * 1024 * 1024);
	if (GEditor)
	{
		GEditor->Trans = PrivateUndo;
	}
	ON_SCOPE_EXIT
	{
		if (GEditor)
		{
			GEditor->Trans = PreviousTrans;
		}
		ReleaseTestPackage(PackageName);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		DeleteSavedFile(PackageName);
	};

	FRigMapperScriptAssetInfo Created = URigMapperAssetService::CreateDefinition(AssetPath, false);
	if (!TestTrue(TEXT("CreateDefinition succeeds"), Created.bSucceeded) || !TestNotNull(TEXT("Created definition"), Created.Definition.Get()))
	{
		return false;
	}
	URigMapperDefinition* Definition = Created.Definition;
	if (!BuildDemoChain(Definition, *this))
	{
		return false;
	}

	TArray<FRigMapperScriptSample> Samples;
	FRigMapperScriptSample SampleA;
	SampleA.Name = TEXT("A");
	SampleA.Value = 1.0;
	Samples.Add(SampleA);
	const FRigMapperScriptEvaluateResult Eval = URigMapperDefinitionService::EvaluateDefinition(Definition, Samples);
	TestTrue(TEXT("Evaluate reads the unsaved graph"), Eval.bSucceeded);
	TestTrue(TEXT("Evaluate used the editor graph"), Eval.bFromEditorGraph);
	double EvaluatedY = 0.0;
	TestTrue(TEXT("Evaluate produced output Y"), TryFindOutput(Eval, TEXT("Y"), EvaluatedY));
	TestTrue(TEXT("A=1 maps through 0.5*SDK to 0.4"), FMath::IsNearlyEqual(EvaluatedY, 0.4));

	FRigMapperScriptAssetInfo Saved = URigMapperAssetService::SaveDefinition(Definition);
	if (!TestTrue(TEXT("SaveDefinition succeeds"), Saved.bSucceeded))
	{
		return false;
	}
	TestTrue(TEXT("SaveDefinition validates the valid chain it saves"), Definition->WasDefinitionValidated());
	TestFalse(TEXT("Saved package is not dirty"), Saved.bPackageDirty);

	const FString CreatedObjectPath = Created.AssetPath;
	Created.Definition = nullptr;
	Created.Document.Definition = nullptr;
	Saved.Definition = nullptr;
	Saved.Document.Definition = nullptr;
	if (UPackage* Package = FindPackage(nullptr, *PackageName))
	{
		Package->ClearFlags(RF_Standalone);
		Definition->ClearFlags(RF_Standalone);
		ResetLoaders(Package);
		Package->MarkAsGarbage();
	}
	Definition = nullptr;
	if (GEditor)
	{
		GEditor->Trans = PreviousTrans;
	}
	PrivateUndo->Reset(NSLOCTEXT("RigMapperAssetLifecycle", "DiscardPrivateUndo", "Unload definition"));
	PrivateUndo = nullptr;
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	TestNull(TEXT("GC unloaded the definition"), FindObject<URigMapperDefinition>(nullptr, *CreatedObjectPath));

	// /Temp packages are not scanned by the Asset Registry, so ListDefinitions cannot rediscover
	// them after unload. OpenDefinitionAtPath is the EDA path for a known object path.
	FRigMapperScriptAssetInfo Reopened = URigMapperAssetService::OpenDefinitionAtPath(CreatedObjectPath);
	if (!TestTrue(*FString::Printf(TEXT("OpenDefinitionAtPath after unload: %s"), *Reopened.Status), Reopened.bSucceeded)
		|| !TestNotNull(TEXT("Open after unload loaded the definition"), Reopened.Definition.Get()))
	{
		return false;
	}
	TestTrue(TEXT("Open after unload opened the editor"), Reopened.bEditorOpen);
	URigMapperDefinition* Loaded = Reopened.Definition;
	URigMapperAssetService::CloseDefinition(Loaded, false);
	Reopened.Definition = nullptr;
	Reopened.Document.Definition = nullptr;
	TestTrue(TEXT("Reloaded definition has input A"), Loaded->Inputs.Contains(TEXT("A")));
	TestTrue(TEXT("Reloaded definition has output Y"), Loaded->Outputs.Contains(TEXT("Y")));

	const FRigMapperScriptEvaluateResult ReloadedEval = URigMapperDefinitionService::EvaluateDefinition(Loaded, Samples);
	TestTrue(TEXT("Reloaded evaluate succeeds"), ReloadedEval.bSucceeded);
	double ReloadedY = 0.0;
	TestTrue(TEXT("Reloaded evaluate produced output Y"), TryFindOutput(ReloadedEval, TEXT("Y"), ReloadedY));
	TestTrue(TEXT("Reloaded evaluate matches"), FMath::IsNearlyEqual(ReloadedY, 0.4));

	const FRigMapperScriptAssetInfo Deleted = URigMapperAssetService::DeleteDefinition(Loaded, false, true);
	TestTrue(TEXT("DeleteDefinition succeeds"), Deleted.bSucceeded);
	TestNull(TEXT("Deleted object is gone"), FindObject<URigMapperDefinition>(nullptr, *CreatedObjectPath));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAssetLifecycleGuardsTest,
	"RigMapper.AssetLifecycle.Guards",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAssetLifecycleGuardsTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::AssetLifecycle;

	const FRigMapperScriptAssetInfo EnginePath = URigMapperAssetService::CreateDefinition(TEXT("/Engine/RigMapper/RM_Nope"), false);
	TestFalse(TEXT("Create refuses /Engine"), EnginePath.bSucceeded);

	const FString AssetPath = MakeAssetPath(TEXT("RM_Guards"));
	ON_SCOPE_EXIT
	{
		ReleaseTestPackage(AssetPath);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		DeleteSavedFile(AssetPath);
	};

	const FRigMapperScriptAssetInfo Created = URigMapperAssetService::CreateDefinition(AssetPath, false);
	if (!TestTrue(*FString::Printf(TEXT("CreateDefinition succeeds: %s"), *Created.Status), Created.bSucceeded))
	{
		return false;
	}
	const FRigMapperScriptAssetInfo DuplicateCreate = URigMapperAssetService::CreateDefinition(AssetPath, false);
	TestFalse(TEXT("Create refuses an existing package"), DuplicateCreate.bSucceeded);

	URigMapperLinkedDefinitions* Linked = NewObject<URigMapperLinkedDefinitions>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	Linked->SourceDefinitions.Add(Created.Definition);
	const FRigMapperScriptAssetInfo RefusedDelete = URigMapperAssetService::DeleteDefinition(Created.Definition, false, true);
	TestFalse(TEXT("Delete refuses a referenced definition"), RefusedDelete.bSucceeded);
	TestTrue(TEXT("Referenced refuse names the referencer"), RefusedDelete.Status.Contains(TEXT("referenced")));
	Linked->SourceDefinitions.Reset();

	FRigMapperScriptSample Bad;
	Bad.Name = TEXT("A");
	Bad.Value = FMath::Sqrt(-1.0);
	const FRigMapperScriptEvaluateResult BadEval = URigMapperDefinitionService::EvaluateDefinition(Created.Definition, { Bad });
	TestFalse(TEXT("Evaluate rejects a non-finite sample"), BadEval.bSucceeded);

	const FRigMapperScriptSelectionResult SelectClosed = URigMapperGraphService::SelectNodes(Created.Definition, { TEXT("A") });
	TestFalse(TEXT("Select without an open editor fails"), SelectClosed.bSucceeded);
	TestFalse(TEXT("GetFocusState without an open editor fails"), URigMapperGraphService::GetFocusState(Created.Definition).bSucceeded);
	TestFalse(TEXT("RefreshPreview without an open editor fails"), URigMapperGraphService::RefreshPreview(Created.Definition).bSucceeded);

	const FString DuplicatePath = MakeAssetPath(TEXT("RM_GuardsDup"));
	ON_SCOPE_EXIT
	{
		DeleteSavedFile(DuplicatePath);
	};
	const FRigMapperScriptAssetInfo Duplicated = URigMapperAssetService::DuplicateDefinition(Created.Definition, DuplicatePath);
	TestTrue(TEXT("DuplicateDefinition succeeds"), Duplicated.bSucceeded);
	TestTrue(TEXT("Duplicate is a different object"), Duplicated.Definition != Created.Definition);
	if (Duplicated.Definition)
	{
		URigMapperAssetService::DeleteDefinition(Duplicated.Definition, true, true);
	}

	const FRigMapperScriptAssetInfo Deleted = URigMapperAssetService::DeleteDefinition(Created.Definition, false, true);
	TestTrue(TEXT("Delete of an unreferenced definition succeeds"), Deleted.bSucceeded);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAssetLifecycleContentRootsTest,
	"RigMapper.AssetLifecycle.ContentRoots",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAssetLifecycleContentRootsTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::AssetLifecycle;

	// RigMapper's own content is mounted at /RigMapper from the engine's plugin folder: engine plugin content.
	const FRigMapperScriptAssetInfo EnginePlugin = URigMapperAssetService::CreateDefinition(TEXT("/RigMapper/RM_Nope"), false);
	TestFalse(TEXT("Create refuses an engine plugin's content root"), EnginePlugin.bSucceeded);
	TestNull(TEXT("The refused engine plugin path created no package"), FindPackage(nullptr, TEXT("/RigMapper/RM_Nope")));
	const FRigMapperScriptAssetInfo Script = URigMapperAssetService::CreateDefinition(TEXT("/Script/RigMapper/RM_Nope"), false);
	TestFalse(TEXT("Create refuses a read-only root"), Script.bSucceeded);

	// Stands in for the mount point UEFN gives a project's content, which is neither /Game nor under the engine.
	const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString MountRoot = TEXT("/RigMapperTestMount") + Unique;
	const FString MountFolder = FPaths::ProjectSavedDir() / TEXT("Automation") / (TEXT("RigMapperTestMount") + Unique);
	FPackageName::RegisterMountPoint(MountRoot + TEXT("/"), MountFolder + TEXT("/"));
	const FString AssetPath = MountRoot + TEXT("/RM_Mounted");
	ON_SCOPE_EXIT
	{
		ReleaseTestPackage(AssetPath);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		FPackageName::UnRegisterMountPoint(MountRoot + TEXT("/"), MountFolder + TEXT("/"));
		IFileManager::Get().DeleteDirectory(*MountFolder, false, true);
	};

	const FRigMapperScriptAssetInfo Created = URigMapperAssetService::CreateDefinition(AssetPath, false);
	if (!TestTrue(*FString::Printf(TEXT("Create accepts a project content root other than /Game: %s"), *Created.Status),
		Created.bSucceeded))
	{
		return false;
	}
	const FRigMapperScriptAssetInfo Saved = URigMapperAssetService::SaveDefinition(Created.Definition);
	TestTrue(*FString::Printf(TEXT("Save accepts the project content root: %s"), *Saved.Status), Saved.bSucceeded);
	const FString Filename = FPackageName::LongPackageNameToFilename(AssetPath, FPackageName::GetAssetPackageExtension());
	TestTrue(TEXT("The saved package is in the mounted folder"), IFileManager::Get().FileExists(*Filename));

	const FRigMapperScriptAssetInfo Deleted = URigMapperAssetService::DeleteDefinition(Created.Definition, false, true);
	TestTrue(*FString::Printf(TEXT("Delete accepts the project content root: %s"), *Deleted.Status), Deleted.bSucceeded);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAssetLifecyclePresentationTest,
	"RigMapper.AssetLifecycle.Presentation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAssetLifecyclePresentationTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::AssetLifecycle;
	if (!GEditor)
	{
		AddWarning(TEXT("SKIPPED open/select: GEditor is required."));
		return true;
	}

	FScopedPrivateUndo PrivateUndo;
	const FString AssetPath = MakeAssetPath(TEXT("RM_Present"));
	ON_SCOPE_EXIT
	{
		PrivateUndo.Restore();
		ReleaseTestPackage(AssetPath);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		DeleteSavedFile(AssetPath);
	};

	const FRigMapperScriptAssetInfo Created = URigMapperAssetService::CreateDefinition(AssetPath, false);
	if (!TestTrue(TEXT("CreateDefinition succeeds"), Created.bSucceeded) || !TestNotNull(TEXT("Created definition"), Created.Definition.Get()))
	{
		return false;
	}
	URigMapperDefinition* Definition = Created.Definition;
	if (!BuildDemoChain(Definition, *this))
	{
		return false;
	}
	TestTrue(TEXT("Graph edits are recorded in the private undo buffer"), PrivateUndo.GetQueueLength() > 0);

	const FRigMapperScriptAssetInfo Opened = URigMapperAssetService::OpenDefinitionAtPath(Created.AssetPath);
	if (!TestTrue(*FString::Printf(TEXT("OpenDefinitionAtPath succeeds: %s"), *Opened.Status), Opened.bSucceeded))
	{
		return false;
	}
	TestTrue(TEXT("Editor is open"), Opened.bEditorOpen);
	ON_SCOPE_EXIT
	{
		if (Definition && UE::RigMapper::EditorGraph::IsDefinitionEditorOpen(Definition))
		{
			URigMapperAssetService::CloseDefinition(Definition, true);
		}
	};
	// A restored layout can have the graph tab closed; the selection and focus calls below need it open.
	if (FRigMapperDefinitionEditorToolkit* OpenedToolkit = UE::RigMapper::EditorGraph::FindDefinitionToolkit(Definition))
	{
		if (const TSharedPtr<FTabManager> OpenedTabs = OpenedToolkit->GetTabManager())
		{
			OpenedTabs->TryInvokeTab(FTabId(TEXT("RigMapperEditor_DefinitionGraphView")));
		}
	}

	const FRigMapperScriptSelectionResult Selected = URigMapperGraphService::SelectNodes(Definition, { TEXT("Remap") });
	TestTrue(*FString::Printf(TEXT("SelectNodes succeeds: %s"), *Selected.Status), Selected.bSucceeded);
	TestTrue(TEXT("Selection contains Remap"), Selected.SelectedNames.Contains(TEXT("Remap")));

	const FRigMapperScriptSelectionResult Missing = URigMapperGraphService::SelectNodes(Definition, { TEXT("NoSuchNode") });
	TestFalse(TEXT("Select of a missing name fails"), Missing.bSucceeded);
	if (FRigMapperDefinitionEditorToolkit* Toolkit = UE::RigMapper::EditorGraph::FindDefinitionToolkit(Definition))
	{
		TestTrue(TEXT("A rejected select keeps Remap"), Toolkit->GetSelectedNodeNames().Contains(TEXT("Remap")));
	}

	const FRigMapperScriptSelectionResult Focused = URigMapperGraphService::FocusNode(Definition, TEXT("Blend"));
	TestTrue(TEXT("FocusNode succeeds"), Focused.bSucceeded);
	TestTrue(TEXT("Focus selects the focused node"), Focused.SelectedNames.Contains(TEXT("Blend")));

	const FRigMapperScriptFocusState FocusState = URigMapperGraphService::GetFocusState(Definition);
	TestTrue(TEXT("GetFocusState succeeds"), FocusState.bSucceeded);
	TestTrue(TEXT("Focus mode is on after FocusNode"), FocusState.bFocusMode);
	TestTrue(TEXT("The focused chain runs from A through Blend and Remap to Y"),
		FocusState.FocusedNames == TArray<FString>({ TEXT("A"), TEXT("Blend"), TEXT("Remap"), TEXT("Y") }));
	const FRigMapperScriptFocusState Cleared = URigMapperGraphService::ClearFocus(Definition);
	TestTrue(TEXT("ClearFocus succeeds"), Cleared.bSucceeded);
	TestFalse(TEXT("ClearFocus leaves focus mode"), Cleared.bFocusMode);
	TestFalse(TEXT("GetFocusState agrees focus mode is off"), URigMapperGraphService::GetFocusState(Definition).bFocusMode);
	TestTrue(TEXT("ClearFocus with focus mode off still succeeds"), URigMapperGraphService::ClearFocus(Definition).bSucceeded);

	// A rebuild replaces the focused nodes, so focus mode must not stay on with an empty chain.
	TestTrue(TEXT("Refocus Blend"), URigMapperGraphService::FocusNode(Definition, TEXT("Blend")).bSucceeded);
	// Unlinking a node takes it out of the focused chain; linking it again brings it back.
	TestTrue(TEXT("Disconnect Remap from Y"), URigMapperGraphService::Disconnect(Definition, TEXT("Y"), 0).bSucceeded);
	TestTrue(TEXT("The unlinked output leaves the focused chain"), URigMapperGraphService::GetFocusState(Definition).FocusedNames
		== TArray<FString>({ TEXT("A"), TEXT("Blend"), TEXT("Remap") }));
	TestTrue(TEXT("Reconnect Remap to Y"), URigMapperGraphService::Connect(Definition, Link(TEXT("Remap"), TEXT("Y"))).bSucceeded);
	TestTrue(TEXT("The relinked output rejoins the focused chain"), URigMapperGraphService::GetFocusState(Definition).FocusedNames
		== TArray<FString>({ TEXT("A"), TEXT("Blend"), TEXT("Remap"), TEXT("Y") }));
	if (URigMapperDefinitionEditorGraph* FocusGraph = UE::RigMapper::EditorGraph::FindInitializedGraph(Definition))
	{
		// Unlinked as the graph panel does it, through the schema, which raises no structure update.
		URigMapperDefinitionEditorGraphNode* OutputY = FocusGraph->FindOutputNodeByName(TEXT("Y"));
		UEdGraphPin* OutputPin = OutputY && OutputY->Pins.Num() > 0 ? OutputY->Pins[0] : nullptr;
		if (!OutputPin)
		{
			AddError(TEXT("Y has an input pin"));
		}
		else
		{
			FocusGraph->GetSchema()->BreakPinLinks(*OutputPin, true);
			TestTrue(TEXT("A panel unlink leaves the focused chain"), URigMapperGraphService::GetFocusState(Definition).FocusedNames
				== TArray<FString>({ TEXT("A"), TEXT("Blend"), TEXT("Remap") }));
			TestTrue(TEXT("Reconnect Remap to Y after the panel unlink"),
				URigMapperGraphService::Connect(Definition, Link(TEXT("Remap"), TEXT("Y"))).bSucceeded);
		}
		// Applied first: the rebuild recreates the nodes from the definition, and the rest of the test needs the chain.
		FocusGraph->ApplyToDefinition();
		FocusGraph->RebuildGraph();
		const FRigMapperScriptFocusState Rebuilt = URigMapperGraphService::GetFocusState(Definition);
		TestTrue(TEXT("GetFocusState after a rebuild succeeds"), Rebuilt.bSucceeded);
		TestFalse(TEXT("A rebuild ends focus mode"), Rebuilt.bFocusMode);
	}

	const FRigMapperScriptPreviewInfo IsolateValue = URigMapperGraphService::SetPreviewIsolateValue(Definition, 0.25);
	TestTrue(*FString::Printf(TEXT("SetPreviewIsolateValue succeeds: %s"), *IsolateValue.Status), IsolateValue.bSucceeded);
	TestEqual(TEXT("The preview reports the isolate value"), IsolateValue.IsolateValue, 0.25);
	const FRigMapperScriptPreviewInfo BadIsolateValue = URigMapperGraphService::SetPreviewIsolateValue(Definition, 1.5);
	TestFalse(TEXT("An isolate value outside [0,1] is rejected"), BadIsolateValue.bSucceeded);
	TestEqual(TEXT("A rejected isolate value keeps the previous one"), BadIsolateValue.IsolateValue, 0.25);
	const FRigMapperScriptPreviewInfo Refreshed = URigMapperGraphService::RefreshPreview(Definition);
	TestTrue(*FString::Printf(TEXT("RefreshPreview succeeds: %s"), *Refreshed.Status), Refreshed.bSucceeded);
	TestEqual(TEXT("Refreshing keeps the isolate value"), Refreshed.IsolateValue, 0.25);

	const FRigMapperScriptAssetInfo PosePairs = URigMapperAssetService::OpenPosePairs(Definition);
	TestTrue(*FString::Printf(TEXT("OpenPosePairs succeeds: %s"), *PosePairs.Status), PosePairs.bSucceeded);
	TestTrue(TEXT("OpenPosePairs keeps the editor open"), PosePairs.bEditorOpen);
	// Compared with the Content Browser's own selection: an interactive editor can have assets selected, and the
	// read must report exactly those, while headless both are empty.
	TArray<FAssetData> BrowserSelection;
	if (FContentBrowserModule* ContentBrowser = FModuleManager::GetModulePtr<FContentBrowserModule>(TEXT("ContentBrowser")))
	{
		ContentBrowser->Get().GetSelectedAssets(BrowserSelection);
	}
	const TArray<FRigMapperScriptSelectedAsset> ReportedSelection = URigMapperAssetService::GetContentBrowserSelection();
	if (TestEqual(TEXT("The selection read matches the Content Browser"), ReportedSelection.Num(), BrowserSelection.Num()))
	{
		for (int32 Index = 0; Index < BrowserSelection.Num(); ++Index)
		{
			TestEqual(TEXT("Selected asset path matches"), ReportedSelection[Index].AssetPath, BrowserSelection[Index].GetObjectPathString());
		}
	}

	// The toolkit keeps its graph widget after the graph tab closes; the graph verbs must still see it closed.
	// Layout saving stays off until the editor is closed, so the closed tab never reaches the user's saved layout.
	const TSharedRef<FGlobalTabmanager> GlobalTabs = FGlobalTabmanager::Get();
	const bool bCouldSaveLayouts = GlobalTabs->CanSavePersistentLayouts();
	GlobalTabs->SetCanSavePersistentLayouts(false);
	{
		// Scoped so the tab and its graph widget are released before the asset is deleted.
		FRigMapperDefinitionEditorToolkit* GraphToolkit = UE::RigMapper::EditorGraph::FindDefinitionToolkit(Definition);
		const TSharedPtr<FTabManager> ToolkitTabs = GraphToolkit ? GraphToolkit->GetTabManager() : nullptr;
		const TSharedPtr<SDockTab> GraphDockTab = ToolkitTabs
			? ToolkitTabs->FindExistingLiveTab(FTabId(TEXT("RigMapperEditor_DefinitionGraphView")))
			: nullptr;
		TestNotNull(TEXT("The graph tab is open"), GraphDockTab.Get());
		if (GraphToolkit && GraphDockTab.IsValid())
		{
			TestTrue(TEXT("Select A before closing the graph tab"), URigMapperGraphService::SelectNodes(Definition, { TEXT("A") }).bSucceeded);
			GraphDockTab->RequestCloseTab();
			TestTrue(TEXT("The toolkit keeps its graph widget"), GraphToolkit->GetGraphEditorWidget().IsValid());
			// Otherwise an isolating preview would keep driving the selection no longer shown.
			TestTrue(TEXT("Closing the graph tab clears its selection"), GraphToolkit->GetGraphEditorWidget().IsValid()
				&& GraphToolkit->GetGraphEditorWidget()->GetSelectedNodes().IsEmpty());
			TestFalse(TEXT("GetFocusState with the graph tab closed fails"), URigMapperGraphService::GetFocusState(Definition).bSucceeded);
			TestFalse(TEXT("ClearFocus with the graph tab closed fails"), URigMapperGraphService::ClearFocus(Definition).bSucceeded);
			TestFalse(TEXT("Select with the graph tab closed fails"),
				URigMapperGraphService::SelectNodes(Definition, { TEXT("A") }).bSucceeded);
			TestEqual(TEXT("Nothing is reported selected after the graph tab closes"),
				URigMapperGraphService::GetSelectedNodes(Definition).SelectedNames.Num(), 0);
			// The Structure panel selects through the retained graph editor while the graph tab is closed.
			if (GraphToolkit->GetGraphEditorWidget().IsValid())
			{
				GraphToolkit->GetGraphEditorWidget()->SelectNodes({ TEXT("A") }, {}, {}, {});
				TestTrue(TEXT("A Structure panel selection is reported with the graph tab closed"),
					URigMapperGraphService::GetSelectedNodes(Definition).SelectedNames == TArray<FString>({ TEXT("A") }));
				GraphToolkit->GetGraphEditorWidget()->SelectNodes({}, {}, {}, {});
			}
		}
	}

	const FRigMapperScriptAssetInfo Closed = URigMapperAssetService::CloseDefinition(Definition, false);
	GlobalTabs->SetCanSavePersistentLayouts(bCouldSaveLayouts);
	TestTrue(TEXT("CloseDefinition succeeds"), Closed.bSucceeded);
	TestFalse(TEXT("Editor is closed"), UE::RigMapper::EditorGraph::IsDefinitionEditorOpen(Definition));

	URigMapperAssetService::DeleteDefinition(Definition, true, true);
	Definition = nullptr;
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAssetLifecycleSessionCloseTest,
	"RigMapper.AssetLifecycle.SessionClose",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAssetLifecycleSessionCloseTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::AssetLifecycle;
	if (!GEditor)
	{
		AddWarning(TEXT("SKIPPED session-close: GEditor is required."));
		return true;
	}
	URigMapperAuthoringSubsystem* Subsystem = GEditor->GetEditorSubsystem<URigMapperAuthoringSubsystem>();
	if (!TestNotNull(TEXT("Authoring subsystem exists"), Subsystem))
	{
		return false;
	}

	FScopedPrivateUndo PrivateUndo;
	const FString AssetPath = MakeAssetPath(TEXT("RM_SessionClose"));
	URigMapperDefinition* Definition = nullptr;
	ON_SCOPE_EXIT
	{
		if (Definition)
		{
			URigMapperAssetService::CloseDefinition(Definition, true);
			URigMapperAssetService::DeleteDefinition(Definition, true, true);
		}
		PrivateUndo.Restore();
		ReleaseTestPackage(AssetPath);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		DeleteSavedFile(AssetPath);
	};

	const FRigMapperScriptAssetInfo Created = URigMapperAssetService::CreateDefinition(AssetPath, false);
	if (!TestTrue(TEXT("CreateDefinition succeeds"), Created.bSucceeded) || !TestNotNull(TEXT("Created definition"), Created.Definition.Get()))
	{
		return false;
	}
	Definition = Created.Definition;
	if (!BuildDemoChain(Definition, *this))
	{
		return false;
	}
	if (URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::FindInitializedGraph(Definition))
	{
		Graph->ApplyToDefinition();
		Definition->InvalidateCache();
	}
	if (!TestTrue(TEXT("OpenDefinition succeeds"), URigMapperAssetService::OpenDefinition(Definition).bSucceeded))
	{
		return false;
	}

	TestTrue(TEXT("OpenSession succeeds"), Subsystem->OpenSession(Definition).bSucceeded);
	TestTrue(TEXT("StartNewMappingGroup dirties the session"), Subsystem->StartNewMappingGroup(Definition).bDirty);
	TestTrue(TEXT("Session is dirty before close"), Subsystem->GetSession(Definition).bDirty);

	const FRigMapperScriptAssetInfo Refused = URigMapperAssetService::CloseDefinition(Definition, false);
	TestFalse(TEXT("Close without consent is refused while Pose Pairs is dirty"), Refused.bSucceeded);
	TestTrue(TEXT("Refused close names the Pose Pairs session"), Refused.Status.Contains(TEXT("Pose Pairs")));
	TestTrue(TEXT("Editor stays open after refused close"), UE::RigMapper::EditorGraph::IsDefinitionEditorOpen(Definition));
	TestTrue(TEXT("Dirty session survives refused close"), Subsystem->GetSession(Definition).bExists && Subsystem->GetSession(Definition).bDirty);

	const FRigMapperScriptAssetInfo Discarded = URigMapperAssetService::CloseDefinition(Definition, true);
	TestTrue(TEXT("Consented close succeeds"), Discarded.bSucceeded);
	TestFalse(TEXT("Editor is closed"), UE::RigMapper::EditorGraph::IsDefinitionEditorOpen(Definition));
	TestFalse(TEXT("Consented close discards the session"), Subsystem->GetSession(Definition).bExists);

	TestTrue(TEXT("Reopen editor"), URigMapperAssetService::OpenDefinition(Definition).bSucceeded);
	const FRigMapperScriptSessionInfo ReopenedSession = Subsystem->OpenSession(Definition);
	TestTrue(TEXT("Reopen session succeeds"), ReopenedSession.bSucceeded && ReopenedSession.bExists);
	TestFalse(TEXT("Reopened session is not dirty"), ReopenedSession.bDirty);

	URigMapperAssetService::CloseDefinition(Definition, true);
	URigMapperAssetService::DeleteDefinition(Definition, true, true);
	Definition = nullptr;
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAssetLifecycleConflictCloseTest,
	"RigMapper.AssetLifecycle.ConflictClose",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAssetLifecycleConflictCloseTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::AssetLifecycle;
	if (!GEditor)
	{
		AddWarning(TEXT("SKIPPED conflict-close: GEditor is required."));
		return true;
	}

	FScopedPrivateUndo PrivateUndo;
	const FString AssetPath = MakeAssetPath(TEXT("RM_ConflictClose"));
	URigMapperDefinition* Definition = nullptr;
	ON_SCOPE_EXIT
	{
		if (Definition)
		{
			URigMapperAssetService::CloseDefinition(Definition, true);
			URigMapperAssetService::DeleteDefinition(Definition, true, true);
		}
		PrivateUndo.Restore();
		ReleaseTestPackage(AssetPath);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		DeleteSavedFile(AssetPath);
	};

	const FRigMapperScriptAssetInfo Created = URigMapperAssetService::CreateDefinition(AssetPath, false);
	if (!TestTrue(TEXT("CreateDefinition succeeds"), Created.bSucceeded) || !TestNotNull(TEXT("Created definition"), Created.Definition.Get()))
	{
		return false;
	}
	Definition = Created.Definition;
	if (!BuildDemoChain(Definition, *this))
	{
		return false;
	}
	URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::FindInitializedGraph(Definition);
	if (!TestNotNull(TEXT("Graph is initialized"), Graph))
	{
		return false;
	}
	Graph->ApplyToDefinition();
	Definition->InvalidateCache();
	if (!TestTrue(TEXT("OpenDefinition succeeds"), URigMapperAssetService::OpenDefinition(Definition).bSucceeded))
	{
		return false;
	}

	// Unapplied graph work, then an external definition change the graph has not adopted.
	Graph->MarkDefinitionOutOfSync();
	Definition->Inputs.Add(TEXT("ExternalInput"));
	if (!TestTrue(TEXT("The fixture is a sync conflict"), Graph->HasSyncConflictWithDefinition()))
	{
		return false;
	}

	// A host-driven close bypasses the asset service's conflict refusal and reaches OnClose directly.
	// Count 0 = at least once: the toolkit host can deliver OnClose more than once per close.
	AddExpectedMessage(TEXT("on close: the definition also changed outside the graph"), EAutomationExpectedMessageFlags::Contains, 0);
	GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->CloseAllEditorsForAsset(Definition);
	TestFalse(TEXT("Editor is closed"), UE::RigMapper::EditorGraph::IsDefinitionEditorOpen(Definition));
	TestTrue(TEXT("Closing does not write the graph over the external change"), Definition->Inputs.Contains(TEXT("ExternalInput")));
	TestTrue(TEXT("The conflict remains to be resolved"), Graph->HasSyncConflictWithDefinition());

	URigMapperAssetService::DeleteDefinition(Definition, true, true);
	Definition = nullptr;
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAssetLifecycleUnsavedReferencerTest,
	"RigMapper.AssetLifecycle.UnsavedReferencer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAssetLifecycleUnsavedReferencerTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::AssetLifecycle;

	const FString AssetPath = MakeAssetPath(TEXT("RM_UnsavedRef"));
	const FString ReferencerPackageName = MakeAssetPath(TEXT("RM_UnsavedRefHolder"));
	// Held strongly: the delete below collects garbage, and nothing else keeps this unsaved package alive.
	TStrongObjectPtr<UPackage> ReferencerPackage(CreatePackage(*ReferencerPackageName));
	ON_SCOPE_EXIT
	{
		ReferencerPackage->SetDirtyFlag(false);
		ReferencerPackage->MarkAsGarbage();
		ReferencerPackage.Reset();
		ReleaseTestPackage(AssetPath);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		DeleteSavedFile(AssetPath);
	};

	const FRigMapperScriptAssetInfo Created = URigMapperAssetService::CreateDefinition(AssetPath, false);
	if (!TestTrue(*FString::Printf(TEXT("CreateDefinition succeeds: %s"), *Created.Status), Created.bSucceeded))
	{
		return false;
	}

	// A never-saved asset holding a strong reference: the asset registry has no record of it, and it is
	// none of the RigMapper types the typed scans look for, so delete used to proceed and null the reference.
	UObjectLibrary* Holder = NewObject<UObjectLibrary>(ReferencerPackage.Get(), TEXT("Holder"), RF_Public | RF_Standalone);
	if (!TestTrue(TEXT("Holder references the definition"), Holder->AddObject(Created.Definition)))
	{
		return false;
	}
	ReferencerPackage->MarkPackageDirty();

	const FRigMapperScriptAssetInfo RefusedDelete = URigMapperAssetService::DeleteDefinition(Created.Definition, false, true);
	TestFalse(TEXT("Delete refuses a definition referenced only by unsaved content"), RefusedDelete.bSucceeded);
	TestTrue(TEXT("Refusal names the unsaved referencer"), RefusedDelete.Status.Contains(ReferencerPackageName));

	Holder->RemoveObject(Created.Definition);
	Holder->ClearFlags(RF_Standalone);

	// A soft reference is a serialized path, not a UObject reference, so it needs its own check.
	UPrimaryAssetLabel* SoftHolder = NewObject<UPrimaryAssetLabel>(ReferencerPackage.Get(), TEXT("SoftHolder"), RF_Public | RF_Standalone);
	SoftHolder->ExplicitAssets.Add(TSoftObjectPtr<UObject>(Created.Definition));
	ReferencerPackage->MarkPackageDirty();
	const FRigMapperScriptAssetInfo SoftRefusedDelete = URigMapperAssetService::DeleteDefinition(Created.Definition, false, true);
	if (!TestFalse(TEXT("Delete refuses a definition soft-referenced only by unsaved content"), SoftRefusedDelete.bSucceeded))
	{
		// The definition is gone, so the rest of the test has nothing to delete.
		return false;
	}
	TestTrue(TEXT("Refusal names the unsaved soft referencer"), SoftRefusedDelete.Status.Contains(ReferencerPackageName));
	SoftHolder->ExplicitAssets.Reset();
	SoftHolder->ClearFlags(RF_Standalone);

	const FRigMapperScriptAssetInfo Deleted = URigMapperAssetService::DeleteDefinition(Created.Definition, false, true);
	TestTrue(*FString::Printf(TEXT("Delete succeeds once the reference is gone: %s"), *Deleted.Status), Deleted.bSucceeded);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAssetLifecycleUnsavedControlRigTest,
	"RigMapper.AssetLifecycle.UnsavedControlRig",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAssetLifecycleUnsavedControlRigTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::AssetLifecycle;

	const FString AssetPath = MakeAssetPath(TEXT("RM_UnsavedRig"));
	const FString RigPackageName = MakeAssetPath(TEXT("CR_UnsavedRig"));
	ON_SCOPE_EXIT
	{
		if (UPackage* RigPackage = FindPackage(nullptr, *RigPackageName))
		{
			RigPackage->SetDirtyFlag(false);
		}
		ReleaseTestPackage(RigPackageName);
		ReleaseTestPackage(AssetPath);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		DeleteSavedFile(AssetPath);
	};

	const FRigMapperScriptAssetInfo Created = URigMapperAssetService::CreateDefinition(AssetPath, false);
	if (!TestTrue(*FString::Printf(TEXT("CreateDefinition succeeds: %s"), *Created.Status), Created.bSucceeded))
	{
		return false;
	}

	// An unsaved Control Rig Blueprint that does not reference the definition. Delete serializes the objects of every
	// unsaved package to look for soft references, and this class creates a temporary VM each time it is serialized.
	UPackage* RigPackage = CreatePackage(*RigPackageName);
	const UBlueprint* RigBlueprint = FKismetEditorUtilities::CreateBlueprint(
		UControlRig::StaticClass(),
		RigPackage,
		*FPackageName::GetLongPackageAssetName(RigPackageName),
		BPTYPE_Normal,
		UControlRigBlueprint::StaticClass(),
		URigVMBlueprintGeneratedClass::StaticClass());
	if (!TestNotNull(TEXT("A Control Rig Blueprint is created"), RigBlueprint))
	{
		return false;
	}
	TestNotNull(TEXT("Its class is the one that creates a VM when serialized"),
		Cast<UControlRigBlueprintGeneratedClass>(RigBlueprint->GeneratedClass.Get()));
	RigPackage->MarkPackageDirty();
	TestTrue(TEXT("The Control Rig Blueprint is unsaved"), RigPackage->IsDirty());

	const FRigMapperScriptAssetInfo Deleted = URigMapperAssetService::DeleteDefinition(Created.Definition, false, true);
	TestTrue(*FString::Printf(TEXT("Delete succeeds while a Control Rig Blueprint is unsaved: %s"), *Deleted.Status), Deleted.bSucceeded);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAssetLifecycleFailedConversionTest,
	"RigMapper.AssetLifecycle.FailedConversionDiscardsAsset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAssetLifecycleFailedConversionTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::AssetLifecycle;

	const FString PackageName = MakeAssetPath(TEXT("AS_FailedConversion"));
	const FString AssetName = FPackageName::GetShortName(PackageName);
	const FString CsvPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("RigMapperFailedConversion"), TEXT(".csv"));
	ON_SCOPE_EXIT
	{
		IFileManager::Get().Delete(*CsvPath);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	};

	const TArray<FString> CsvLines = { TEXT("curve_name, frame_number, value"), TEXT("CurveA, 0, 1.0"), TEXT("CurveA, 1, 0.5") };
	if (!TestTrue(TEXT("Test CSV is written"), FFileHelper::SaveStringArrayToFile(CsvLines, *CsvPath)))
	{
		return false;
	}

	// A real skeleton: if the asset survived, its async compression would assert on a boneless one.
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	if (!TestNotNull(TEXT("Engine skeletal cube loads"), Mesh) || !TestNotNull(TEXT("Engine skeletal cube has a skeleton"), Mesh->GetSkeleton()))
	{
		return false;
	}

	FFilePath InputFile;
	InputFile.FilePath = CsvPath;
	FDirectoryPath NewAssetPath;
	NewAssetPath.Path = FPackageName::GetLongPackagePath(PackageName);

	// The file reads fine, but with no definitions the processor is invalid, so the conversion fails only after
	// the destination asset has been created and registered.
	const FString ObjectPath = PackageName + TEXT(".") + AssetName;
	bool bAnnouncedDeleted = false;
	IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
	const FDelegateHandle DeletedHandle = AssetRegistry.OnInMemoryAssetDeleted().AddLambda([&bAnnouncedDeleted, &ObjectPath](UObject* InDeleted)
	{
		bAnnouncedDeleted |= InDeleted && InDeleted->GetPathName() == ObjectPath;
	});
	ON_SCOPE_EXIT
	{
		AssetRegistry.OnInMemoryAssetDeleted().Remove(DeletedHandle);
	};

	AddExpectedErrorPlain(TEXT("Rig Mapper Processor is invalid"), EAutomationExpectedErrorFlags::Contains, 1);
	const UAnimSequence* Converted = URigMapperEditorSubsystem::ConvertCsvToAnimSequenceNew(
		InputFile, Mesh, TArray<URigMapperDefinition*>(), FFrameRate(30, 1), NewAssetPath, FName(*AssetName));
	TestNull(TEXT("Failed conversion returns no asset"), Converted);

	TestFalse(TEXT("Failed conversion leaves no live asset"), IsValid(FindObject<UAnimSequence>(nullptr, *ObjectPath)));
	const UPackage* Package = FindPackage(nullptr, *PackageName);
	TestTrue(TEXT("Failed conversion leaves no dirty package to save"), !Package || !Package->IsDirty());
	// The creation was announced to the asset registry, so the discard must announce the removal too.
	TestTrue(TEXT("Failed conversion tells the asset registry the asset is gone"), bAnnouncedDeleted);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAssetLifecycleCommentsTest,
	"RigMapper.AssetLifecycle.Comments",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAssetLifecycleCommentsTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::AssetLifecycle;
	if (!GEditor || GEditor->IsTransactionActive())
	{
		AddWarning(TEXT("SKIPPED comments: an idle editor is required for undo."));
		return true;
	}

	FScopedPrivateUndo PrivateUndo;
	const FString AssetPath = MakeAssetPath(TEXT("RM_Comments"));
	ON_SCOPE_EXIT
	{
		PrivateUndo.Restore();
		ReleaseTestPackage(AssetPath);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		DeleteSavedFile(AssetPath);
	};

	const FRigMapperScriptAssetInfo Created = URigMapperAssetService::CreateDefinition(AssetPath, false);
	if (!TestTrue(TEXT("CreateDefinition succeeds"), Created.bSucceeded) || !TestNotNull(TEXT("Created definition"), Created.Definition.Get()))
	{
		return false;
	}
	URigMapperDefinition* Definition = Created.Definition;
	const FRigMapperScriptCommentList NoGraph = URigMapperGraphService::ListComments(Definition);
	TestTrue(TEXT("ListComments without a graph succeeds"), NoGraph.bSucceeded);
	TestEqual(TEXT("A definition without a graph has no comments"), NoGraph.Comments.Num(), 0);
	TestNull(TEXT("ListComments does not create a graph"), UE::RigMapper::EditorGraph::FindInitializedGraph(Definition));
	FRigMapperScriptCommentUpdate NoGraphUpdate;
	NoGraphUpdate.bSetText = true;
	NoGraphUpdate.Text = TEXT("Missing");
	TestFalse(TEXT("UpdateComment without a graph fails"), URigMapperGraphService::UpdateComment(Definition, FGuid::NewGuid(), NoGraphUpdate).bSucceeded);
	TestFalse(TEXT("RemoveComment without a graph fails"), URigMapperGraphService::RemoveComment(Definition, FGuid::NewGuid()).bSucceeded);
	TestNull(TEXT("A failed comment edit does not create a graph"), UE::RigMapper::EditorGraph::FindInitializedGraph(Definition));
	if (!BuildDemoChain(Definition, *this))
	{
		return false;
	}

	const FRigMapperScriptGraphEditResult Added = URigMapperGraphService::AddComment(Definition, TEXT("Chain"), { TEXT("Blend"), TEXT("Remap") });
	if (!TestTrue(*FString::Printf(TEXT("AddComment succeeds: %s"), *Added.Status), Added.bSucceeded))
	{
		return false;
	}
	const FGuid CommentGuid = Added.AffectedNodeGuid;
	const auto FindComment = [this, Definition, CommentGuid](FRigMapperScriptCommentInfo& OutInfo)
	{
		const FRigMapperScriptCommentList List = URigMapperGraphService::ListComments(Definition);
		TestTrue(TEXT("ListComments succeeds"), List.bSucceeded);
		const FRigMapperScriptCommentInfo* Found = List.Comments.FindByPredicate([CommentGuid](const FRigMapperScriptCommentInfo& Info)
		{
			return Info.Guid == CommentGuid;
		});
		if (Found)
		{
			OutInfo = *Found;
		}
		return Found != nullptr;
	};

	FRigMapperScriptCommentInfo Info;
	if (!TestTrue(TEXT("ListComments reports the added comment"), FindComment(Info)))
	{
		return false;
	}
	TestEqual(TEXT("Listed text"), Info.Text, FString(TEXT("Chain")));
	TestTrue(TEXT("Listed comment encloses Blend and Remap"),
		Info.EnclosedNodeNames.Contains(TEXT("Blend")) && Info.EnclosedNodeNames.Contains(TEXT("Remap")));
	TestTrue(TEXT("Listed comment has a size"), Info.Width > 0.0 && Info.Height > 0.0);

	FRigMapperScriptCommentUpdate TextUpdate;
	TextUpdate.bSetText = true;
	TextUpdate.Text = TEXT("Remapped chain");
	TestTrue(TEXT("UpdateComment sets the text"), URigMapperGraphService::UpdateComment(Definition, CommentGuid, TextUpdate).bSucceeded);

	FRigMapperScriptCommentUpdate BoundsUpdate;
	BoundsUpdate.bSetBounds = true;
	BoundsUpdate.X = -5000.0;
	BoundsUpdate.Y = -5000.0;
	BoundsUpdate.Width = 120.0;
	BoundsUpdate.Height = 80.0;
	TestTrue(TEXT("UpdateComment sets the bounds"), URigMapperGraphService::UpdateComment(Definition, CommentGuid, BoundsUpdate).bSucceeded);
	if (TestTrue(TEXT("The comment is still listed"), FindComment(Info)))
	{
		TestEqual(TEXT("Updated text"), Info.Text, FString(TEXT("Remapped chain")));
		TestEqual(TEXT("Updated X"), Info.X, -5000.0);
		TestEqual(TEXT("Updated width"), Info.Width, 120.0);
		TestEqual(TEXT("Updated height"), Info.Height, 80.0);
		TestEqual(TEXT("The moved box encloses nothing"), Info.EnclosedNodeNames.Num(), 0);
	}

	FRigMapperScriptCommentUpdate EncloseUpdate;
	EncloseUpdate.bSetEnclosedNodes = true;
	EncloseUpdate.EncloseNames = { TEXT("A") };
	TestTrue(TEXT("UpdateComment refits around nodes"), URigMapperGraphService::UpdateComment(Definition, CommentGuid, EncloseUpdate).bSucceeded);
	if (TestTrue(TEXT("The refit comment is listed"), FindComment(Info)))
	{
		TestTrue(TEXT("The refit comment encloses A only"), Info.EnclosedNodeNames == TArray<FString>({ TEXT("A") }));
	}

	// Membership is the box, as the graph editor sees it when the comment is dragged.
	const URigMapperDefinitionEditorGraph* CommentGraph = UE::RigMapper::EditorGraph::FindInitializedGraph(Definition);
	if (!TestNotNull(TEXT("The comments graph exists"), CommentGraph))
	{
		return false;
	}
	const URigMapperDefinitionEditorGraphNode* NodeA = nullptr;
	for (const UEdGraphNode* Node : CommentGraph->Nodes)
	{
		const URigMapperDefinitionEditorGraphNode* RigMapperNode = Cast<URigMapperDefinitionEditorGraphNode>(Node);
		if (RigMapperNode && RigMapperNode->NodeName == TEXT("A"))
		{
			NodeA = RigMapperNode;
		}
	}
	// A plain check: TestNotNull does not tell static analysis that NodeA is set afterwards.
	if (!NodeA)
	{
		AddError(TEXT("Node A exists"));
		return false;
	}
	// A box holding only A's center is not enough: the graph editor would not move A with it either.
	FRigMapperScriptCommentUpdate PartialBounds = BoundsUpdate;
	PartialBounds.X = NodeA->NodePosX + 1.0;
	PartialBounds.Y = NodeA->NodePosY - 100.0;
	PartialBounds.Width = NodeA->GetDimensions().X;
	PartialBounds.Height = NodeA->GetDimensions().Y + 200.0;
	TestTrue(TEXT("Place the box over part of A"), URigMapperGraphService::UpdateComment(Definition, CommentGuid, PartialBounds).bSucceeded);
	if (TestTrue(TEXT("The partly covering comment is listed"), FindComment(Info)))
	{
		TestFalse(TEXT("A node partly outside the box is not enclosed"), Info.EnclosedNodeNames.Contains(TEXT("A")));
	}
	TestTrue(TEXT("Place Blend on A"), URigMapperGraphService::SetNodePosition(Definition, TEXT("Blend"), NodeA->NodePosX, NodeA->NodePosY).bSucceeded);
	const FRigMapperScriptGraphEditResult RefitOverBlend = URigMapperGraphService::UpdateComment(Definition, CommentGuid, EncloseUpdate);
	TestTrue(TEXT("Refit around A over Blend"), RefitOverBlend.bSucceeded);
	TestTrue(*FString::Printf(TEXT("The refit names the other node it covers: %s"), *RefitOverBlend.Status),
		RefitOverBlend.Status.Contains(TEXT("also covers Blend")));
	const auto EnclosesOnly = [this, &FindComment, &Info](const TCHAR* InWhat, const TArray<FString>& InExpected)
	{
		if (TestTrue(*FString::Printf(TEXT("%s: the comment is listed"), InWhat), FindComment(Info)))
		{
			TestTrue(*FString::Printf(TEXT("%s: encloses %s, got %s"), InWhat, *FString::Join(InExpected, TEXT(",")),
				*FString::Join(Info.EnclosedNodeNames, TEXT(","))), Info.EnclosedNodeNames == InExpected);
		}
	};
	EnclosesOnly(TEXT("Refit over another node"), { TEXT("A"), TEXT("Blend") });
	TestTrue(TEXT("Rename A"), URigMapperGraphService::RenameNode(Definition, TEXT("A"), TEXT("A2")).bSucceeded);
	EnclosesOnly(TEXT("After a rename"), { TEXT("A2"), TEXT("Blend") });
	TestTrue(TEXT("Rename A back"), URigMapperGraphService::RenameNode(Definition, TEXT("A2"), TEXT("A")).bSucceeded);
	TestTrue(TEXT("LayoutNodes succeeds"), URigMapperGraphService::LayoutNodes(Definition).bSucceeded);
	if (TestTrue(TEXT("After a layout: the comment is listed"), FindComment(Info)))
	{
		TestTrue(TEXT("After a layout the comment still encloses A and Blend"),
			Info.EnclosedNodeNames.Contains(TEXT("A")) && Info.EnclosedNodeNames.Contains(TEXT("Blend")));
	}
	TestTrue(TEXT("The layout undoes"), PrivateUndo.Undo());
	EnclosesOnly(TEXT("After undoing the layout"), { TEXT("A"), TEXT("Blend") });
	const int32 AX = NodeA->NodePosX;
	const int32 AY = NodeA->NodePosY;
	TestTrue(TEXT("Move A out of the box"), URigMapperGraphService::SetNodePosition(Definition, TEXT("A"), -9000.0, -9000.0).bSucceeded);
	if (TestTrue(TEXT("The comment is listed after A moves"), FindComment(Info)))
	{
		TestFalse(TEXT("A moved out of the box is no longer enclosed"), Info.EnclosedNodeNames.Contains(TEXT("A")));
	}
	TestTrue(TEXT("Move A back"), URigMapperGraphService::SetNodePosition(Definition, TEXT("A"), AX, AY).bSucceeded);

	FRigMapperScriptCommentUpdate Conflicting = BoundsUpdate;
	Conflicting.bSetEnclosedNodes = true;
	Conflicting.EncloseNames = { TEXT("A") };
	TestFalse(TEXT("Bounds and enclosed nodes together are rejected"),
		URigMapperGraphService::UpdateComment(Definition, CommentGuid, Conflicting).bSucceeded);
	FRigMapperScriptCommentUpdate BadSize = BoundsUpdate;
	BadSize.Width = 0.0;
	TestFalse(TEXT("A zero width is rejected"), URigMapperGraphService::UpdateComment(Definition, CommentGuid, BadSize).bSucceeded);
	TestFalse(TEXT("An empty update is rejected"),
		URigMapperGraphService::UpdateComment(Definition, CommentGuid, FRigMapperScriptCommentUpdate()).bSucceeded);
	TestFalse(TEXT("An unknown GUID is rejected"),
		URigMapperGraphService::UpdateComment(Definition, FGuid::NewGuid(), TextUpdate).bSucceeded);
	const FRigMapperScriptGraphEditResult AddedNode = URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::Input, TEXT("B")));
	if (TestTrue(TEXT("AddNode B succeeds"), AddedNode.bSucceeded && AddedNode.AffectedNodeGuid.IsValid()))
	{
		TestFalse(TEXT("A node GUID is not a comment GUID"),
			URigMapperGraphService::RemoveComment(Definition, AddedNode.AffectedNodeGuid).bSucceeded);
	}

	// Applied first, so a removal that wrongly marks the graph out of sync is caught.
	URigMapperDefinitionEditorGraph* Graph = UE::RigMapper::EditorGraph::FindInitializedGraph(Definition);
	if (!TestNotNull(TEXT("The comments graph exists"), Graph))
	{
		return false;
	}
	Graph->ApplyToDefinition();
	TestFalse(TEXT("The applied graph is in sync"), Graph->IsDefinitionOutOfSync());
	TestTrue(TEXT("RemoveComment succeeds"), URigMapperGraphService::RemoveComment(Definition, CommentGuid).bSucceeded);
	TestFalse(TEXT("The removed comment is no longer listed"), FindComment(Info));
	TestFalse(TEXT("Removing a comment leaves the graph in sync"), Graph->IsDefinitionOutOfSync());

	TestTrue(TEXT("The comment removal undoes"), PrivateUndo.Undo());
	if (TestTrue(TEXT("Undo restores the removed comment"), FindComment(Info)))
	{
		TestEqual(TEXT("The restored comment keeps its text"), Info.Text, FString(TEXT("Remapped chain")));
	}
	TestTrue(TEXT("The comment removal redoes"), PrivateUndo.Redo());
	TestFalse(TEXT("Redo removes the comment again"), FindComment(Info));

	// Outputs have their own namespace, so a feature and an output can share a name; a comment takes both.
	TestTrue(TEXT("Add an output named like a feature"),
		URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::Output, TEXT("Remap"))).bSucceeded);
	const FRigMapperScriptGraphEditResult Shared = URigMapperGraphService::AddComment(Definition, TEXT("Shared"), { TEXT("Remap") });
	if (TestTrue(*FString::Printf(TEXT("A shared name can be enclosed: %s"), *Shared.Status), Shared.bSucceeded))
	{
		const FRigMapperScriptCommentList List = URigMapperGraphService::ListComments(Definition);
		const FRigMapperScriptCommentInfo* SharedInfo = List.Comments.FindByPredicate([&Shared](const FRigMapperScriptCommentInfo& CommentInfo)
		{
			return CommentInfo.Guid == Shared.AffectedNodeGuid;
		});
		if (TestNotNull(TEXT("The shared-name comment is listed"), SharedInfo))
		{
			// EnclosedNodeNames lists each name once, so count the nodes the graph's own rule encloses.
			int32 RemapCount = 0;
			for (const TPair<UEdGraphNode_Comment*, TArray<UEdGraphNode*>>& Content : Graph->CollectCommentContents())
			{
				if (Content.Key->NodeGuid != Shared.AffectedNodeGuid)
				{
					continue;
				}
				for (const UEdGraphNode* Node : Content.Value)
				{
					const URigMapperDefinitionEditorGraphNode* RigMapperNode = Cast<URigMapperDefinitionEditorGraphNode>(Node);
					RemapCount += RigMapperNode && RigMapperNode->NodeName == TEXT("Remap") ? 1 : 0;
				}
			}
			TestEqual(TEXT("Both nodes named Remap are enclosed"), RemapCount, 2);
		}
	}
	TestTrue(TEXT("Add an output named like a feature but for case"),
		URigMapperGraphService::AddNode(Definition, Spec(ERigMapperFeatureType::Output, TEXT("blend"))).bSucceeded);
	const FRigMapperScriptGraphEditResult CaseOnly = URigMapperGraphService::AddComment(Definition, TEXT("Case"), { TEXT("Blend"), TEXT("blend") });
	if (TestTrue(*FString::Printf(TEXT("Names differing in case can be enclosed: %s"), *CaseOnly.Status), CaseOnly.bSucceeded))
	{
		const FRigMapperScriptCommentList List = URigMapperGraphService::ListComments(Definition);
		const FRigMapperScriptCommentInfo* CaseInfo = List.Comments.FindByPredicate([&CaseOnly](const FRigMapperScriptCommentInfo& CommentInfo)
		{
			return CommentInfo.Guid == CaseOnly.AffectedNodeGuid;
		});
		if (TestNotNull(TEXT("The case comment is listed"), CaseInfo))
		{
			const auto HasExactName = [CaseInfo](const TCHAR* InName)
			{
				return CaseInfo->EnclosedNodeNames.ContainsByPredicate([InName](const FString& Name)
				{
					return Name.Equals(InName, ESearchCase::CaseSensitive);
				});
			};
			TestTrue(TEXT("ListComments keeps both spellings"), HasExactName(TEXT("Blend")) && HasExactName(TEXT("blend")));
		}
	}

	URigMapperAssetService::DeleteDefinition(Definition, true, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAssetLifecycleScriptDiagnosticsTest,
	"RigMapper.AssetLifecycle.ScriptDiagnostics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAssetLifecycleScriptDiagnosticsTest::RunTest(const FString& Parameters)
{
	// Linked-chain diagnostics.
	URigMapperDefinition* Source = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	const FString Json = TEXT(R"({
		"inputs": ["In"],
		"features": {
			"Sum": { "type": "weighted_sum", "input_features": ["In"], "params": { "weights": [0.5] } }
		},
		"outputs": { "Out": "Sum" }
	})");
	if (!TestTrue(TEXT("Source definition loads"), Source->LoadFromJsonString(Json)))
	{
		return false;
	}
	// Baking needs at least two layers; the second reads the first's output.
	URigMapperDefinition* Layer = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	const FString LayerJson = TEXT(R"({
		"inputs": ["Out"],
		"features": {
			"Scale": { "type": "weighted_sum", "input_features": ["Out"], "params": { "weights": [2.0], "max": 2.0 } },
			"Half": { "type": "weighted_sum", "input_features": ["Out"], "params": { "weights": [0.5] } }
		},
		"outputs": { "Final": "Scale", "Halved": "Half" }
	})");
	if (!TestTrue(TEXT("Second layer loads"), Layer->LoadFromJsonString(LayerJson)))
	{
		return false;
	}
	URigMapperLinkedDefinitions* Linked = NewObject<URigMapperLinkedDefinitions>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	Linked->SourceDefinitions = { Source, Layer };

	// The runtime logs this warning whenever the baked definition fails, alongside the context it fills.
	AddExpectedMessage(TEXT("Failed to validate the baked definition"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);
	const FRigMapperScriptValidationReport NoBaked = URigMapperDefinitionService::ValidateLinkedDefinitions(Linked);
	TestTrue(TEXT("ValidateLinkedDefinitions runs without a baked definition"), NoBaked.bSucceeded);
	TestFalse(TEXT("A chain without a baked definition is invalid"), NoBaked.bValid);
	TestTrue(*FString::Printf(TEXT("Status names the missing baked definition: %s"), *NoBaked.Status),
		NoBaked.Status.Contains(TEXT("No baked definition")));
	TestTrue(TEXT("Context names the missing baked definition"),
		NoBaked.Context.Messages.ContainsByPredicate([](const FRigMapperValidationMessage& Message)
		{
			return Message.Message.Contains(TEXT("No baked definition"));
		}));

	Linked->BakedDefinition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	const FRigMapperScriptValidationReport Unbaked = URigMapperDefinitionService::ValidateLinkedDefinitions(Linked);
	TestFalse(TEXT("An unbaked chain is invalid"), Unbaked.bValid);
	TestTrue(*FString::Printf(TEXT("Status says to bake: %s"), *Unbaked.Status), Unbaked.Status.Contains(TEXT("BakeDefinitions")));
	TestTrue(TEXT("The unbaked chain reports errors in Context"), Unbaked.Context.HasErrors());

	if (TestTrue(TEXT("The chain bakes"), Linked->BakeDefinitions()))
	{
		const FRigMapperScriptValidationReport Baked = URigMapperDefinitionService::ValidateLinkedDefinitions(Linked);
		TestTrue(*FString::Printf(TEXT("A baked chain is valid: %s"), *Baked.Status), Baked.bValid);
		TestFalse(TEXT("A valid chain reports no errors"), Baked.Context.HasErrors());
		const auto HasStaleWarning = [](const FRigMapperScriptValidationReport& InReport)
		{
			return InReport.Context.Messages.ContainsByPredicate([](const FRigMapperValidationMessage& Message)
			{
				return Message.Message.Contains(TEXT("differs from baking the current source definitions"));
			});
		};
		TestFalse(TEXT("A fresh bake is not reported out of date"), HasStaleWarning(Baked));

		// The order a bake lists features in follows the final source's outputs and does not change the mapping.
		FRigMapperFeatureDefinitions& BakedFeatures = Linked->BakedDefinition->Features;
		if (TestTrue(TEXT("The bake has features to reorder"), BakedFeatures.WeightedSums.Num() > 1))
		{
			const FRigMapperFeatureDefinitions FreshFeatures = BakedFeatures;
			Algo::Reverse(BakedFeatures.WeightedSums);
			TestFalse(TEXT("A bake with its features reordered is not reported out of date"),
				HasStaleWarning(URigMapperDefinitionService::ValidateLinkedDefinitions(Linked)));
			BakedFeatures = FreshFeatures;
		}

		// A source edit without a rebake leaves both bakes valid, but the runtime still evaluates the stored one.
		Source->Features.WeightedSums[0].Inputs[TEXT("In")] = 0.25;
		const FRigMapperScriptValidationReport Stale = URigMapperDefinitionService::ValidateLinkedDefinitions(Linked);
		TestTrue(TEXT("A stale bake is reported out of date"), HasStaleWarning(Stale));
		TestTrue(*FString::Printf(TEXT("Status says the bake is out of date: %s"), *Stale.Status), Stale.Status.Contains(TEXT("out of date")));
		Source->Features.WeightedSums[0].Inputs[TEXT("In")] = 0.5;

		// Graph edits applied on save leave a definition's earlier validated state set.
		Source->bValidated = true;
		Source->Outputs.Add(TEXT("Broken"), TEXT("MissingFeature"));
		TestFalse(TEXT("A definition validated before its latest edit is rechecked"),
			URigMapperDefinitionService::ValidateLinkedDefinitions(Linked).bValid);
		Source->Outputs.Remove(TEXT("Broken"));

		// A layer that no longer reads the previous layer's output still leaves the stored bake valid, and the
		// chain check only warns about it; baking the current layers would drop every output.
		URigMapperDefinition* StoredBake = Linked->BakedDefinition;
		const TArray<FString> StoredBakeOutputs = [StoredBake]()
		{
			TArray<FString> Keys;
			StoredBake->Outputs.GetKeys(Keys);
			return Keys;
		}();
		Layer->Inputs = { TEXT("Unconnected") };
		// Every feature moves to the new input, so the layer itself stays valid and only the bake can fail.
		for (FRigMapperWsFeature& Feature : Layer->Features.WeightedSums)
		{
			Feature.Inputs = { { TEXT("Unconnected"), 2.0 } };
		}
		TestTrue(TEXT("The disconnected layer is itself valid"), Layer->IsDefinitionValid(nullptr, false, true));
		const FRigMapperScriptValidationReport Disconnected = URigMapperDefinitionService::ValidateLinkedDefinitions(Linked);
		TestFalse(TEXT("A chain whose current layers no longer bake is invalid"), Disconnected.bValid);
		TestTrue(TEXT("The bake is what fails"), Disconnected.Context.Messages.ContainsByPredicate([](const FRigMapperValidationMessage& Message)
		{
			return Message.Message.Contains(TEXT("Baking the current source definitions gives an invalid definition"));
		}));
		TestTrue(TEXT("The failed bake is reported in Context"), Disconnected.Context.HasErrors());
		TestTrue(TEXT("The check leaves the stored bake in place"), Linked->BakedDefinition == StoredBake);
		TArray<FString> OutputsAfter;
		StoredBake->Outputs.GetKeys(OutputsAfter);
		TestEqual(TEXT("The check leaves the stored bake unchanged"), OutputsAfter, StoredBakeOutputs);
	}
	TestFalse(TEXT("ValidateLinkedDefinitions rejects null"), URigMapperDefinitionService::ValidateLinkedDefinitions(nullptr).bSucceeded);

	// Rig channel discovery.
	TestFalse(TEXT("ListRigChannels rejects a null mesh"), URigMapperDefinitionService::ListRigChannels(nullptr, {}, FString()).bSucceeded);
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr,
		TEXT("/Engine/Tutorial/SubEditors/TutorialAssets/Character/TutorialTPP.TutorialTPP"));
	if (!TestNotNull(TEXT("Test mesh loads"), Mesh))
	{
		return false;
	}
	TestFalse(TEXT("ListRigChannels rejects bones"),
		URigMapperDefinitionService::ListRigChannels(Mesh, { ERigMapperRigElementSource::Bone }, FString()).bSucceeded);
	const FRigMapperScriptRigChannelList All = URigMapperDefinitionService::ListRigChannels(Mesh, {}, FString());
	TestTrue(*FString::Printf(TEXT("ListRigChannels succeeds: %s"), *All.Status), All.bSucceeded);
	// Otherwise the filter checks below would be skipped by a discovery that lost every channel.
	// Curve metadata, which discovery lists; morph targets alone are not channels.
	const bool bMeshHasCurves = Mesh->GetSkeleton() && Mesh->GetSkeleton()->GetNumCurveMetaData() > 0;
	if (bMeshHasCurves)
	{
		TestTrue(TEXT("A mesh with curves lists channels"), All.Channels.Num() > 0);
	}
	bool bSorted = true;
	bool bAllDrivable = true;
	for (int32 Index = 0; Index < All.Channels.Num(); ++Index)
	{
		bAllDrivable &= All.Channels[Index].IsDrivable();
		if (Index > 0 && All.Channels[Index - 1].Name.Compare(All.Channels[Index].Name, ESearchCase::CaseSensitive) > 0)
		{
			bSorted = false;
		}
	}
	TestTrue(TEXT("Channels are sorted by name"), bSorted);
	TestTrue(TEXT("Only drivable channels are listed"), bAllDrivable);
	const FRigMapperScriptRigChannelList None = URigMapperDefinitionService::ListRigChannels(Mesh, {}, TEXT("NoChannelHasThisName_7f3a"));
	TestTrue(TEXT("A filter matching nothing still succeeds"), None.bSucceeded);
	TestEqual(TEXT("A filter matching nothing lists nothing"), None.Channels.Num(), 0);
	if (!All.Channels.IsEmpty())
	{
		const FRigMapperRigElement& First = All.Channels[0];
		const FRigMapperScriptRigChannelList Filtered = URigMapperDefinitionService::ListRigChannels(Mesh, { First.Source },
			First.Name.ToUpper());
		TestTrue(TEXT("The name filter is case-insensitive and the source filter keeps the channel"), Filtered.Channels.Contains(First));
		TestTrue(TEXT("The source filter excludes other kinds"), Algo::AllOf(Filtered.Channels, [&First](const FRigMapperRigElement& Element)
		{
			return Element.Source == First.Source;
		}));
	}
	else
	{
		AddInfo(TEXT("The test mesh exposes no curves; filter checks were skipped."));
	}

	// A default rig that loads but provides no hierarchy lists no Control Rig channels, so discovery must not succeed.
	const TSoftObjectPtr<UObject> OriginalRig = Mesh->GetDefaultAnimatingRig();
	Mesh->SetDefaultAnimatingRig(TSoftObjectPtr<UObject>(Mesh->GetSkeleton()));
	const FRigMapperScriptRigChannelList NoHierarchy = URigMapperDefinitionService::ListRigChannels(Mesh,
		{ ERigMapperRigElementSource::ControlRigControl }, FString());
	const FRigMapperScriptRigChannelList CurvesOnly = URigMapperDefinitionService::ListRigChannels(Mesh,
		{ ERigMapperRigElementSource::SkeletonCurve }, FString());
	Mesh->SetDefaultAnimatingRig(OriginalRig);
	TestFalse(TEXT("A default rig without a hierarchy fails Control Rig discovery"), NoHierarchy.bSucceeded);
	TestTrue(*FString::Printf(TEXT("Discovery that skips the Control Rig still succeeds: %s"), *CurvesOnly.Status),
		CurvesOnly.bSucceeded);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRigMapperAssetLifecycleControlRigSectionUndoTest,
	"RigMapper.AssetLifecycle.ControlRigSectionConversionUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperAssetLifecycleControlRigSectionUndoTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::AssetLifecycle;
	if (!GEditor || GEditor->IsTransactionActive())
	{
		AddWarning(TEXT("SKIPPED Control Rig conversion undo: an idle editor is required."));
		return true;
	}

	FScopedRigMapperDefinitionCache DefinitionCache;
	const FString CsvPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("RigMapperSectionUndo"), TEXT(".csv"));
	ON_SCOPE_EXIT
	{
		IFileManager::Get().Delete(*CsvPath);
	};

	// This rig provides real transform float channels. It is optional content in MHATest, so report
	// an explicit skip when the test project does not contain the MetaHuman face control board.
	// The package is checked first: a failed LoadObject logs a warning, which -TREATLOADWARNINGSASERRORS makes an error.
	const TCHAR* RigPackageName = TEXT("/Game/MetaHumans/Common/Face/Face_ControlBoard_CtrlRig");
	UObject* RigAsset = FPackageName::DoesPackageExist(RigPackageName)
		? LoadObject<UObject>(nullptr, TEXT("/Game/MetaHumans/Common/Face/Face_ControlBoard_CtrlRig.Face_ControlBoard_CtrlRig"))
		: nullptr;
	if (!RigAsset)
	{
		AddWarning(TEXT("SKIPPED Control Rig conversion undo: the MetaHuman face control board rig is not in this project."));
		return true;
	}

	UTransBuffer* UserUndoBuffer = GEditor ? Cast<UTransBuffer>(GEditor->Trans.Get()) : nullptr;
	const int32 UserUndoQueueLength = UserUndoBuffer ? UserUndoBuffer->GetQueueLength() : 0;
	FScopedPrivateUndo PrivateUndo;

	TStrongObjectPtr<ULevelSequence> Sequence(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transient));
	Sequence->Initialize();
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	MovieScene->SetDisplayRate(FFrameRate(30, 1));
	MovieScene->SetTickResolutionDirectly(FFrameRate(24000, 1));
	const FControlRigAssetStrongReference RigAssetReference(RigAsset);
	const auto CreateSection = [this, MovieScene, &RigAssetReference](const TCHAR* InLabel, FString& OutControlName)
	{
		UMovieSceneControlRigParameterTrack* Track = Cast<UMovieSceneControlRigParameterTrack>(
			MovieScene->AddTrack(UMovieSceneControlRigParameterTrack::StaticClass()));
		if (!TestNotNull(*FString::Printf(TEXT("%s track is created"), InLabel), Track))
		{
			return static_cast<UMovieSceneControlRigParameterSection*>(nullptr);
		}

		UControlRig* ControlRig = RigAssetReference.CreateInstance(Track, NAME_None, RF_Transactional);
		if (!TestNotNull(*FString::Printf(TEXT("%s rig instance is created"), InLabel), ControlRig))
		{
			return static_cast<UMovieSceneControlRigParameterSection*>(nullptr);
		}
		ControlRig->Initialize();
		const URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
		for (const FRigControlElement* Control : Hierarchy->GetControlsDepthFirst())
		{
			const FRigControlSettings Settings = Hierarchy->GetControlSettings(Control->GetKey());
			if (Settings.ControlType == ERigControlType::EulerTransform
				&& Settings.AnimationType == ERigControlAnimationType::AnimationControl)
			{
				OutControlName = Control->GetFName().ToString();
				break;
			}
		}

		return Cast<UMovieSceneControlRigParameterSection>(Track->CreateControlRigSection(0, ControlRig, true));
	};

	FString TargetControlName;
	UMovieSceneControlRigParameterSection* TargetSection = CreateSection(TEXT("Target"), TargetControlName);
	if (!TestNotNull(TEXT("Target Control Rig section is created"), TargetSection))
	{
		return false;
	}
	if (TargetControlName.IsEmpty())
	{
		AddWarning(TEXT("SKIPPED Control Rig conversion undo: the rig has no transform animation control."));
		return true;
	}

	const FString InputCurveName = TEXT("A");
	const FString CurveName = TargetControlName + TEXT(".tx");
	URigMapperDefinition* Definition = NewObject<URigMapperDefinition>(GetTransientPackage(), NAME_None, RF_Transient);
	DefinitionCache.Track(Definition);
	FRigMapperWsFeature Blend(TEXT("Blend"));
	Blend.Inputs.Add(InputCurveName, 1.0);
	Definition->Inputs.Add(InputCurveName);
	Definition->Features.WeightedSums.Add(Blend);
	Definition->Outputs.Add(CurveName, TEXT("Blend"));
	// The conversion compiles every definition it is given, and warns about any that were not validated.
	TestTrue(TEXT("The conversion definition validates"), Definition->Validate());

	const TArray<FString> CsvLines = { TEXT("curve_name, frame_number, value"),
		InputCurveName + TEXT(", 0, 1.0"), InputCurveName + TEXT(", 1, 0.5") };
	if (!TestTrue(TEXT("Test CSV is written"), FFileHelper::SaveStringArrayToFile(CsvLines, *CsvPath)))
	{
		return false;
	}
	FFilePath InputFile;
	InputFile.FilePath = CsvPath;

	const auto CountKeys = [](const UMovieSceneControlRigParameterSection* InSection)
	{
		int32 Count = 0;
		if (const FMovieSceneChannelEntry* Entry = InSection->GetChannelProxy().FindEntry(FMovieSceneFloatChannel::StaticStruct()->GetFName()))
		{
			for (const FMovieSceneChannel* Channel : Entry->GetChannels())
			{
				Count += static_cast<const FMovieSceneFloatChannel*>(Channel)->GetNumKeys();
			}
		}
		return Count;
	};

	const auto FindTargetChannel = [&TargetControlName](UMovieSceneControlRigParameterSection* Section) -> FMovieSceneFloatChannel*
	{
		for (FTransformParameterNameAndCurves& Parameter : Section->GetTransformParameterNamesAndCurves())
		{
			if (Parameter.ParameterName == FName(*TargetControlName))
			{
				return &Parameter.Translation[0];
			}
		}
		return nullptr;
	};
	const auto VerifyTargetKeys = [this, &FindTargetChannel](UMovieSceneControlRigParameterSection* Section,
		const FString& Context, const TArray<FFrameNumber>& ExpectedTimes, const TArray<float>& ExpectedValues)
	{
		const FMovieSceneFloatChannel* Channel = FindTargetChannel(Section);
		if (TestNotNull(Context + TEXT(" target translation-X channel exists"), Channel)
			&& TestEqual(Context + TEXT(" target key count"), Channel->GetNumKeys(), ExpectedTimes.Num()))
		{
			for (int32 KeyIndex = 0; KeyIndex < ExpectedTimes.Num(); ++KeyIndex)
			{
				TestEqual(Context + TEXT(" target key time"), Channel->GetTimes()[KeyIndex], ExpectedTimes[KeyIndex]);
				TestEqual(Context + TEXT(" target key value"), Channel->GetValues()[KeyIndex].Value, ExpectedValues[KeyIndex]);
			}
		}
	};
	const TArray<FFrameNumber> ConvertedTimes = { FFrameNumber(0), FFrameNumber(800) };
	const TArray<float> ConvertedValues = { 1.0f, 0.5f };

	USkeletalMesh* FixtureMesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	if (!TestNotNull(TEXT("Animation fixture mesh is available"), FixtureMesh)
		|| !TestNotNull(TEXT("Animation fixture has a skeleton"), FixtureMesh->GetSkeleton()))
	{
		return false;
	}
	TStrongObjectPtr<UAnimSequence> Animation(NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient));
	Animation->SetSkeleton(DuplicateObject<USkeleton>(FixtureMesh->GetSkeleton(), Animation.Get()));
	IAnimationDataController& Controller = Animation->GetController();
	Controller.InitializeModel();
	Controller.SetFrameRate(FFrameRate(30, 1), false);
	Controller.SetNumberOfFrames(1, false);
	const FAnimationCurveIdentifier CurveId(FName(*InputCurveName), ERawCurveTrackTypes::RCT_Float);
	Controller.AddCurve(CurveId, AACF_DefaultCurve, false);
	Controller.SetCurveKey(CurveId, FRichCurveKey(0.0f, 1.0f), false);
	Controller.SetCurveKey(CurveId, FRichCurveKey(1.0f / 30.0f, 0.5f), false);
	Controller.NotifyPopulated();

	FString SourceControlName;
	UMovieSceneControlRigParameterSection* SourceSection = CreateSection(TEXT("Source"), SourceControlName);
	if (!TestNotNull(TEXT("Source Control Rig section is created"), SourceSection)
		|| !TestTrue(TEXT("Source section is seeded"),
			URigMapperEditorSubsystem::ConvertCsvToControlRigSection(InputFile, SourceSection, { Definition })))
	{
		return false;
	}
	URigMapperDefinition* SectionDefinition = NewObject<URigMapperDefinition>(GetTransientPackage(), NAME_None, RF_Transient);
	DefinitionCache.Track(SectionDefinition);
	SectionDefinition->Inputs.Add(CurveName);
	SectionDefinition->Outputs.Add(CurveName, CurveName);
	TestTrue(TEXT("The section definition validates"), SectionDefinition->Validate());

	PrivateUndo.ClearHistory();
	TestEqual(TEXT("Destination starts without keys"), CountKeys(TargetSection), 0);
	FMovieSceneFloatChannel* SeedChannel = FindTargetChannel(TargetSection);
	if (!TestNotNull(TEXT("The existing section has the requested output channel"), SeedChannel))
	{
		return false;
	}
	const TArray<FFrameNumber> SeedTimes = { FFrameNumber(400), FFrameNumber(1600) };
	const TArray<float> SeedValues = { 9.0f, 8.0f };
	UControlRig* TargetControlRig = TargetSection->GetControlRig();
	URigHierarchy* TargetHierarchy = TargetControlRig ? TargetControlRig->GetHierarchy() : nullptr;
	if (TargetHierarchy == nullptr)
	{
		AddError(TEXT("Target Control Rig live hierarchy is missing."));
		return false;
	}
	FRigControlElement* TargetControl = TargetHierarchy->Find<FRigControlElement>(
		FRigElementKey(FName(*TargetControlName), ERigElementType::Control));
	if (TargetControl == nullptr)
	{
		AddError(TEXT("Target control is missing from the live hierarchy."));
		return false;
	}
	const FTransform SeedLivePose(FRotator(17.0, -21.0, 43.0), FVector(12.0, -7.0, 3.0), FVector(1.2, 0.8, 1.1));
	const FRigElementKey TargetControlKey = TargetControl->GetKey();
	// Exercise hierarchy pose storage directly, independent of control limits and preferred-Euler value presentation.
	TargetHierarchy->SetLocalTransform(TargetControlKey, SeedLivePose);
	const auto VerifyLivePose = [this, TargetHierarchy, TargetControlKey](const FString& Context, const FTransform& Expected)
	{
		const FTransform Actual = TargetHierarchy->GetLocalTransform(TargetControlKey);
		TestTrue(FString::Printf(TEXT("%s live control pose matches (actual %s; expected %s)"),
			*Context, *Actual.ToString(), *Expected.ToString()), Actual.Equals(Expected, 1.e-3));
	};
	VerifyLivePose(TEXT("Before conversion"), SeedLivePose);
	for (int32 KeyIndex = 0; KeyIndex < SeedTimes.Num(); ++KeyIndex)
	{
		SeedChannel->AddCubicKey(SeedTimes[KeyIndex], SeedValues[KeyIndex]);
	}
	VerifyTargetKeys(TargetSection, TEXT("Before conversion"), SeedTimes, SeedValues);
	TestTrue(TEXT("CSV conversion into the existing section succeeds"),
		URigMapperEditorSubsystem::ConvertCsvToControlRigSection(InputFile, TargetSection, { Definition }));
	TestEqual(TEXT("Both frames are keyed"), CountKeys(TargetSection), 2);
	VerifyTargetKeys(TargetSection, TEXT("CSV conversion"), ConvertedTimes, ConvertedValues);
	TestEqual(TEXT("Conversion is one undo step"), PrivateUndo.GetQueueLength(), 1);
	TestTrue(TEXT("Conversion undo succeeds"), PrivateUndo.Undo());
	TestEqual(TEXT("Undo restores the replaced keys"), CountKeys(TargetSection), 2);
	VerifyTargetKeys(TargetSection, TEXT("CSV undo"), SeedTimes, SeedValues);
	VerifyLivePose(TEXT("CSV undo"), SeedLivePose);
	TestTrue(TEXT("Conversion redo succeeds"), PrivateUndo.Redo());
	TestEqual(TEXT("Redo restores the written keys"), CountKeys(TargetSection), 2);
	VerifyTargetKeys(TargetSection, TEXT("CSV redo"), ConvertedTimes, ConvertedValues);
	TestTrue(TEXT("Final undo restores the original target keys"), PrivateUndo.Undo());
	VerifyTargetKeys(TargetSection, TEXT("Final CSV undo"), SeedTimes, SeedValues);
	VerifyLivePose(TEXT("Final CSV undo"), SeedLivePose);
	PrivateUndo.ClearHistory();
	if (FMovieSceneFloatChannel* RestoredChannel = FindTargetChannel(TargetSection))
	{
		RestoredChannel->Reset();
	}

	for (const bool bFromAnimation : { true, false })
	{
		const FString Route = bFromAnimation ? TEXT("Animation") : TEXT("Control Rig section");
		const bool bConverted = bFromAnimation
			? URigMapperEditorSubsystem::ConvertAnimSequenceToControlRigSection(Animation.Get(), TargetSection, { Definition })
			: URigMapperEditorSubsystem::ConvertControlRigSection(SourceSection, TargetSection, { SectionDefinition });
		TestTrue(Route + TEXT(" conversion succeeds"), bConverted);
		TestEqual(Route + TEXT(" writes both frames"), CountKeys(TargetSection), 2);
		VerifyTargetKeys(TargetSection, Route, ConvertedTimes, ConvertedValues);
		TestEqual(Route + TEXT(" is one undo step"), PrivateUndo.GetQueueLength(), 1);
		TestTrue(Route + TEXT(" undo succeeds"), PrivateUndo.Undo());
		TestEqual(Route + TEXT(" undo removes keys"), CountKeys(TargetSection), 0);
		TestTrue(Route + TEXT(" redo succeeds"), PrivateUndo.Redo());
		TestEqual(Route + TEXT(" redo restores keys"), CountKeys(TargetSection), 2);
		VerifyTargetKeys(TargetSection, Route + TEXT(" redo"), ConvertedTimes, ConvertedValues);
		TestTrue(Route + TEXT(" final undo succeeds"), PrivateUndo.Undo());
		PrivateUndo.ClearHistory();
	}

	// SetControlRig assigns the instance but does not populate the section's parameter arrays. Conversion must
	// initialize and recreate those channels before resolving the output curve.
	UMovieSceneControlRigParameterSection* FreshSection = NewObject<UMovieSceneControlRigParameterSection>(MovieScene, NAME_None, RF_Transient);
	FreshSection->SetControlRig(TargetSection->GetControlRig());
	TestFalse(TEXT("SetControlRig alone does not create the target parameter channel"),
		FreshSection->HasTransformParameter(FName(*TargetControlName)));
	TestTrue(TEXT("Conversion initializes a fresh SetControlRig-only section"),
		URigMapperEditorSubsystem::ConvertCsvToControlRigSection(InputFile, FreshSection, { Definition }));
	TestEqual(TEXT("Fresh section conversion writes both frames"), CountKeys(FreshSection), 2);
	VerifyTargetKeys(FreshSection, TEXT("Fresh section"), ConvertedTimes, ConvertedValues);
	TestEqual(TEXT("Fresh section conversion is one undo step"), PrivateUndo.GetQueueLength(), 1);
	TestTrue(TEXT("Fresh section conversion undo succeeds"), PrivateUndo.Undo());
	TestEqual(TEXT("Fresh section conversion undo removes the keys"), CountKeys(FreshSection), 0);
	PrivateUndo.ClearHistory();

	// A failed conversion remains undoable because initialization may have changed the rig or section.
	URigMapperDefinition* UnmatchedDefinition = NewObject<URigMapperDefinition>(GetTransientPackage(), NAME_None, RF_Transient);
	DefinitionCache.Track(UnmatchedDefinition);
	FRigMapperWsFeature UnmatchedBlend(TEXT("Blend"));
	UnmatchedBlend.Inputs.Add(InputCurveName, 1.0);
	UnmatchedDefinition->Inputs.Add(InputCurveName);
	UnmatchedDefinition->Features.WeightedSums.Add(UnmatchedBlend);
	UnmatchedDefinition->Outputs.Add(TEXT("NoSuchControl.tx"), TEXT("Blend"));
	TestTrue(TEXT("The unmatched definition validates"), UnmatchedDefinition->Validate());
	AddExpectedErrorPlain(TEXT("Rig Mapper conversion failed: no output curves match a float channel in the initialized target section"),
		EAutomationExpectedErrorFlags::Contains, 2);
	for (int32 KeyIndex = 0; KeyIndex < SeedTimes.Num(); ++KeyIndex)
	{
		if (FMovieSceneFloatChannel* Channel = FindTargetChannel(TargetSection))
		{
			Channel->AddCubicKey(SeedTimes[KeyIndex], SeedValues[KeyIndex]);
		}
	}
	VerifyTargetKeys(TargetSection, TEXT("Before unmatched output"), SeedTimes, SeedValues);
	TestFalse(TEXT("Unmatched output is a failed conversion"),
		URigMapperEditorSubsystem::ConvertCsvToControlRigSection(InputFile, TargetSection, { UnmatchedDefinition }));
	TestEqual(TEXT("Unmatched output leaves destination key count untouched"), CountKeys(TargetSection), 2);
	VerifyTargetKeys(TargetSection, TEXT("Unmatched output"), SeedTimes, SeedValues);
	TestEqual(TEXT("Failed conversion initialization remains one undo step"), PrivateUndo.GetQueueLength(), 1);
	TestTrue(TEXT("Failed conversion initialization can be undone"), PrivateUndo.Undo());
	TestEqual(TEXT("Unmatched output undo preserves destination key count"), CountKeys(TargetSection), 2);
	VerifyTargetKeys(TargetSection, TEXT("Unmatched output undo"), SeedTimes, SeedValues);
	VerifyLivePose(TEXT("Unmatched output undo"), SeedLivePose);
	PrivateUndo.ClearHistory();
	if (FMovieSceneFloatChannel* RestoredChannel = FindTargetChannel(TargetSection))
	{
		RestoredChannel->Reset();
	}
	TestEqual(TEXT("Unmatched output fixture restores the empty destination baseline"), CountKeys(TargetSection), 0);

	URigMapperDefinition* WeightDefinition = NewObject<URigMapperDefinition>(GetTransientPackage(), NAME_None, RF_Transient);
	DefinitionCache.Track(WeightDefinition);
	FRigMapperWsFeature WeightBlend(TEXT("Blend"));
	WeightBlend.Inputs.Add(InputCurveName, 1.0);
	WeightDefinition->Inputs.Add(InputCurveName);
	WeightDefinition->Features.WeightedSums.Add(WeightBlend);
	WeightDefinition->Outputs.Add(TEXT("Weight.tx"), TEXT("Blend"));
	TestTrue(TEXT("The weight definition validates"), WeightDefinition->Validate());
	TargetSection->Weight.AddCubicKey(FFrameNumber(0), 0.75f);
	TestFalse(TEXT("The reserved Weight channel alone is not a matching control in a nonempty rig"),
		URigMapperEditorSubsystem::ConvertCsvToControlRigSection(InputFile, TargetSection, { WeightDefinition }));
	if (TestEqual(TEXT("Rejected Weight output preserves the reserved channel's keys"), TargetSection->Weight.GetNumKeys(), 1))
	{
		TestEqual(TEXT("Rejected Weight output preserves the reserved channel's value"), TargetSection->Weight.GetValues()[0].Value, 0.75f);
	}
	TestTrue(TEXT("Reserved Weight rejection initialization can be undone"), PrivateUndo.Undo());
	TargetSection->Weight.Reset();
	PrivateUndo.ClearHistory();

	// Use an actual rig control: adding a section parameter alone does not make it a rig-owned channel.
	UMovieSceneControlRigParameterSection* WeightSection = NewObject<UMovieSceneControlRigParameterSection>(
		MovieScene, NAME_None, RF_Transient);
	UControlRigRuntimeAsset* WeightRigAsset = NewObject<UControlRigRuntimeAsset>(WeightSection, NAME_None, RF_Transient);
	WeightRigAsset->Initialize(UControlRigEditorAsset::StaticClass());
	WeightRigAsset->SetHierarchy(NewObject<URigHierarchy>(WeightRigAsset));
	FRigControlSettings WeightSettings;
	WeightSettings.ControlType = ERigControlType::Float;
	WeightSettings.AnimationType = ERigControlAnimationType::AnimationControl;
	WeightSettings.LimitEnabled.Reset();
	const FRigElementKey WeightControl = WeightRigAsset->GetHierarchy()->GetController(true)->AddControl(
		TEXT("Weight"), FRigElementKey(), WeightSettings, FRigControlValue::Make<float>(0.0f),
		FTransform::Identity, FTransform::Identity, false);
	TestTrue(TEXT("Native fixture has a real Weight control"), WeightControl.IsValid());
	const FControlRigAssetStrongReference WeightRigReference(WeightRigAsset);
	UControlRig* WeightRig = WeightRigReference.CreateInstance(WeightSection, NAME_None, RF_Transactional);
	if (!TestNotNull(TEXT("Weight control rig instance is created"), WeightRig))
	{
		return false;
	}
	WeightSection->SetControlRig(WeightRig);
	TestTrue(TEXT("Output named Weight maps to a real Control Rig channel"),
		URigMapperEditorSubsystem::ConvertCsvToControlRigSection(InputFile, WeightSection, { WeightDefinition }));

	bool bFoundReservedWeightChannel = false;
	bool bFoundKeyedRealWeightChannel = false;
	if (const FMovieSceneChannelEntry* Entry = WeightSection->GetChannelProxy().FindEntry(FMovieSceneFloatChannel::StaticStruct()->GetFName()))
	{
		const TArrayView<FMovieSceneChannel* const> Channels = Entry->GetChannels();
		const TArrayView<const FMovieSceneChannelMetaData> MetaData = Entry->GetMetaData();
		for (int32 ChannelIndex = 0; ChannelIndex < MetaData.Num() && Channels.IsValidIndex(ChannelIndex); ++ChannelIndex)
		{
			if (MetaData[ChannelIndex].Name != FName(TEXT("Weight")))
			{
				continue;
			}
			const FMovieSceneFloatChannel* Channel = static_cast<const FMovieSceneFloatChannel*>(Channels[ChannelIndex]);
			if (WeightSection->GetChannelMetaData(Channels[ChannelIndex]))
			{
				bFoundKeyedRealWeightChannel |= Channel->GetNumKeys() == 2;
			}
			else
			{
				bFoundReservedWeightChannel = true;
				TestEqual(TEXT("Reserved section Weight channel remains untouched"), Channel->GetNumKeys(), 0);
			}
		}
	}
	TestTrue(TEXT("The reserved Weight channel is present in the nonempty rig section"), bFoundReservedWeightChannel);
	TestTrue(TEXT("The legitimate Weight parameter receives both keys"), bFoundKeyedRealWeightChannel);
	TestTrue(TEXT("Weight conversion undo succeeds"), PrivateUndo.Undo());
	TestEqual(TEXT("Weight conversion undo removes its keys"), CountKeys(WeightSection), 0);
	PrivateUndo.ClearHistory();

	UMovieSceneControlRigParameterTrack* RenamedTrack = Cast<UMovieSceneControlRigParameterTrack>(
		MovieScene->AddTrack(UMovieSceneControlRigParameterTrack::StaticClass()));
	if (!TestNotNull(TEXT("The renamed-control track is created"), RenamedTrack))
	{
		return false;
	}
	UMovieSceneControlRigParameterSection* RenamedSection = NewObject<UMovieSceneControlRigParameterSection>(
		RenamedTrack, NAME_None, RF_Transactional);
	UControlRigRuntimeAsset* RenamedRigAsset = NewObject<UControlRigRuntimeAsset>(RenamedSection, NAME_None, RF_Transient);
	RenamedRigAsset->Initialize(UControlRigEditorAsset::StaticClass());
	RenamedRigAsset->SetHierarchy(NewObject<URigHierarchy>(RenamedRigAsset));
	FRigControlSettings TransformSettings;
	TransformSettings.ControlType = ERigControlType::EulerTransform;
	TransformSettings.AnimationType = ERigControlAnimationType::AnimationControl;
	TransformSettings.LimitEnabled.Reset();
	const FName OldControlName(TEXT("OldTransform"));
	const FName NewControlName(TEXT("NewTransform"));
	URigHierarchyController* RenameController = RenamedRigAsset->GetHierarchy()->GetController(true);
	const FRigElementKey OldControlKey = RenameController->AddControl(
		OldControlName, FRigElementKey(), TransformSettings, FRigControlValue::Make<FRigControlValue::FEulerTransform_Float>(FEulerTransform()),
		FTransform::Identity, FTransform::Identity, false);
	const FRigElementKey RenamedControlKey = RenameController->RenameElement(OldControlKey, NewControlName);
	if (!TestTrue(TEXT("The native transform control is renamed"), RenamedControlKey.IsValid()))
	{
		return false;
	}
	// Conversion initializes from the asset hierarchy, so the previous-name map must be part of that hierarchy.
	const FControlRigAssetStrongReference RenamedRigReference(RenamedRigAsset);
	UControlRig* RenamedRig = RenamedRigReference.CreateInstance(RenamedTrack, NAME_None, RF_Transactional);
	if (!TestNotNull(TEXT("The renamed control rig instance is created"), RenamedRig))
	{
		return false;
	}
	RenamedRig->Initialize();
	RenamedTrack->ReplaceControlRig(RenamedRig, false);
	TestFalse(TEXT("The rename fixture is non-modular"), RenamedRig->IsModularRig());
	TestEqual(TEXT("The instance retains its control's previous name"),
		RenamedRig->GetHierarchy()->GetPreviousName(RenamedControlKey), OldControlName);
	RenamedSection->SetControlRig(RenamedRig);
	RenamedSection->AddTransformParameter(OldControlName, TOptional<FEulerTransform>(), false);
	UTickableParentConstraint* Constraint = NewObject<UTickableParentConstraint>(RenamedSection, NAME_None, RF_Transactional);
	UTransformableControlHandle* ChildHandle = NewObject<UTransformableControlHandle>(Constraint, NAME_None, RF_Transactional);
	ChildHandle->ControlRig = RenamedRig;
	ChildHandle->ControlName = OldControlName;
	Constraint->ChildTRSHandle = ChildHandle;
	RenamedSection->AddConstraintChannel(Constraint);
	RenamedTrack->AddSection(*RenamedSection);
	UMovieSceneControlRigParameterSection* SiblingSection = NewObject<UMovieSceneControlRigParameterSection>(
		RenamedTrack, NAME_None, RF_Transactional);
	SiblingSection->SetControlRig(RenamedRig);
	SiblingSection->AddTransformParameter(OldControlName, TOptional<FEulerTransform>(), false);
	UTickableParentConstraint* SiblingConstraint = NewObject<UTickableParentConstraint>(SiblingSection, NAME_None, RF_Transactional);
	UTransformableControlHandle* SiblingHandle = NewObject<UTransformableControlHandle>(SiblingConstraint, NAME_None, RF_Transactional);
	SiblingHandle->ControlRig = RenamedRig;
	SiblingHandle->ControlName = OldControlName;
	SiblingConstraint->ChildTRSHandle = SiblingHandle;
	SiblingSection->AddConstraintChannel(SiblingConstraint);
	RenamedTrack->AddSection(*SiblingSection);
	TStrongObjectPtr<UPackage> ChangedTrackPackage(CreatePackage(*MakeAssetPath(TEXT("RM_ChangedTrack"))));
	TStrongObjectPtr<UPackage> UnchangedTrackPackage(CreatePackage(*MakeAssetPath(TEXT("RM_UnchangedTrack"))));
	TStrongObjectPtr<UPackage> PiePackage(CreatePackage(*MakeAssetPath(TEXT("RM_PieTransaction"))));
	PiePackage->SetPackageFlags(PKG_PlayInEditor);
	ON_SCOPE_EXIT
	{
		PrivateUndo.ClearHistory();
		ChangedTrackPackage->SetDirtyFlag(false);
		UnchangedTrackPackage->SetDirtyFlag(false);
		ChangedTrackPackage->MarkAsGarbage();
		UnchangedTrackPackage->MarkAsGarbage();
		PiePackage->SetDirtyFlag(false);
		PiePackage->MarkAsGarbage();
	};
	TStrongObjectPtr<ULevelSequence> ChangedSequence(NewObject<ULevelSequence>(ChangedTrackPackage.Get(), NAME_None, RF_Transactional));
	TStrongObjectPtr<ULevelSequence> UnchangedSequence(NewObject<ULevelSequence>(UnchangedTrackPackage.Get(), NAME_None, RF_Transactional));
	TStrongObjectPtr<ULevelSequence> PieSequence(NewObject<ULevelSequence>(PiePackage.Get(), NAME_None, RF_Transactional));
	ChangedSequence->Initialize();
	UnchangedSequence->Initialize();
	PieSequence->Initialize();
	UMovieSceneControlRigParameterTrack* PieTrack = Cast<UMovieSceneControlRigParameterTrack>(
		PieSequence->GetMovieScene()->AddTrack(UMovieSceneControlRigParameterTrack::StaticClass()));
	if (PieTrack == nullptr)
	{
		AddError(TEXT("The PIE shared track could not be created."));
		return false;
	}
	UMovieSceneControlRigParameterTrack* SharedTrack = Cast<UMovieSceneControlRigParameterTrack>(
		ChangedSequence->GetMovieScene()->AddTrack(UMovieSceneControlRigParameterTrack::StaticClass()));
	UMovieSceneControlRigParameterTrack* UnchangedTrack = Cast<UMovieSceneControlRigParameterTrack>(
		UnchangedSequence->GetMovieScene()->AddTrack(UMovieSceneControlRigParameterTrack::StaticClass()));
	UMovieSceneControlRigParameterTrack* RigOuterTrack = Cast<UMovieSceneControlRigParameterTrack>(
		MovieScene->AddTrack(UMovieSceneControlRigParameterTrack::StaticClass()));
	if (!TestNotNull(TEXT("The additional shared track is created"), SharedTrack)
		|| !TestNotNull(TEXT("The unchanged shared track is created"), UnchangedTrack)
		|| !TestNotNull(TEXT("The rig's separate outer track is created"), RigOuterTrack))
	{
		return false;
	}
	SharedTrack->ReplaceControlRig(RenamedRig, false);
	UnchangedTrack->ReplaceControlRig(RenamedRig, false);
	// Persistent snapshots must not treat the generated key of keyless text as a change.
	UnchangedTrack->SetDisplayName(FText::FromString(TEXT("Keyless shared track")));
	PieTrack->ReplaceControlRig(RenamedRig, false);
	RigOuterTrack->ReplaceControlRig(RenamedRig, false);
	UMovieSceneControlRigParameterSection* PieSection = NewObject<UMovieSceneControlRigParameterSection>(
		PieTrack, NAME_None, RF_Transactional);
	PieSection->SetControlRig(RenamedRig);
	PieSection->AddTransformParameter(OldControlName, TOptional<FEulerTransform>(), false);
	PieTrack->AddSection(*PieSection);
	ChildHandle->ControlRig = RenamedRig;
	SiblingHandle->ControlRig = RenamedRig;
	TestTrue(TEXT("The shared track is neither the conversion target's track nor the rig's outer"),
		SharedTrack != RenamedSection->GetTypedOuter<UMovieSceneControlRigParameterTrack>() && RenamedRig->GetOuter() == RigOuterTrack);
	UMovieSceneControlRigParameterSection* SharedSection = NewObject<UMovieSceneControlRigParameterSection>(
		SharedTrack, NAME_None, RF_Transactional);
	SharedSection->SetControlRig(RenamedRig);
	SharedSection->AddTransformParameter(OldControlName, TOptional<FEulerTransform>(), false);
	SharedTrack->AddSection(*SharedSection);
	UMovieSceneControlRigParameterSection* UnchangedSection = NewObject<UMovieSceneControlRigParameterSection>(
		UnchangedTrack, NAME_None, RF_Transactional);
	UnchangedSection->RecreateWithThisControlRig(RenamedRig, true);
	UnchangedTrack->AddSection(*UnchangedSection);
	UnchangedSection->GetChannelProxy();

	TStrongObjectPtr<UPackage> ChangedHandlePackage(CreatePackage(*MakeAssetPath(TEXT("RM_ChangedHandle"))));
	TStrongObjectPtr<UPackage> UnchangedHandlePackage(CreatePackage(*MakeAssetPath(TEXT("RM_UnchangedHandle"))));
	TStrongObjectPtr<UPackage> SharedHierarchyHandlePackage(CreatePackage(*MakeAssetPath(TEXT("RM_SharedHierarchyHandle"))));
	ON_SCOPE_EXIT
	{
		PrivateUndo.ClearHistory();
		ChangedHandlePackage->SetDirtyFlag(false);
		UnchangedHandlePackage->SetDirtyFlag(false);
		SharedHierarchyHandlePackage->SetDirtyFlag(false);
		ChangedHandlePackage->MarkAsGarbage();
		UnchangedHandlePackage->MarkAsGarbage();
		SharedHierarchyHandlePackage->MarkAsGarbage();
	};
	TStrongObjectPtr<UTickableParentConstraint> ExternalConstraint(
		NewObject<UTickableParentConstraint>(ChangedHandlePackage.Get(), NAME_None, RF_Transactional));
	UTransformableControlHandle* ExternalHandle = NewObject<UTransformableControlHandle>(
		ExternalConstraint.Get(), NAME_None, RF_Transactional);
	ExternalHandle->ControlRig = RenamedRig;
	ExternalHandle->ControlName = OldControlName;
	ExternalConstraint->ParentTRSHandle = ExternalHandle;
	ExternalHandle->RegisterDelegates();
	TStrongObjectPtr<UTickableParentConstraint> UnchangedConstraint(
		NewObject<UTickableParentConstraint>(UnchangedHandlePackage.Get(), NAME_None, RF_Transactional));
	UTransformableControlHandle* UnchangedHandle = NewObject<UTransformableControlHandle>(
		UnchangedConstraint.Get(), NAME_None, RF_Transactional);
	UnchangedHandle->ControlRig = RenamedRig;
	UnchangedHandle->ControlName = NewControlName;
	UnchangedConstraint->ParentTRSHandle = UnchangedHandle;
	UnchangedHandle->RegisterDelegates();
	// Modular rig instances use this same API to share the parent's live hierarchy.
	TStrongObjectPtr<UControlRig> SharedHierarchyRig(NewObject<UControlRig>(GetTransientPackage(), NAME_None, RF_Transient));
	SharedHierarchyRig->SetDynamicHierarchy(RenamedRig->GetHierarchy());
	TestTrue(TEXT("Distinct rig instances share the live hierarchy"),
		SharedHierarchyRig.Get() != RenamedRig && SharedHierarchyRig->GetHierarchy() == RenamedRig->GetHierarchy());
	TStrongObjectPtr<UTickableParentConstraint> SharedHierarchyConstraint(
		NewObject<UTickableParentConstraint>(SharedHierarchyHandlePackage.Get(), NAME_None, RF_Transactional));
	UTransformableControlHandle* SharedHierarchyHandle = NewObject<UTransformableControlHandle>(
		SharedHierarchyConstraint.Get(), NAME_None, RF_Transactional);
	SharedHierarchyHandle->ControlRig = SharedHierarchyRig.Get();
	SharedHierarchyHandle->ControlName = OldControlName;
	SharedHierarchyConstraint->ParentTRSHandle = SharedHierarchyHandle;
	SharedHierarchyHandle->RegisterDelegates();
	TStrongObjectPtr<UControlRig> UnrelatedPieRig(NewObject<UControlRig>(PiePackage.Get(), NAME_None, RF_Transactional));
	UTransformableControlHandle* SectionPieHandle = NewObject<UTransformableControlHandle>(PiePackage.Get(), NAME_None, RF_Transactional);
	SectionPieHandle->ControlRig = UnrelatedPieRig.Get();
	SectionPieHandle->ControlName = OldControlName;
	Constraint->ParentTRSHandle = SectionPieHandle;
	TStrongObjectPtr<UTransformableControlHandle> GlobalPieHandle(
		NewObject<UTransformableControlHandle>(PiePackage.Get(), NAME_None, RF_Transactional));
	GlobalPieHandle->ControlRig = SharedHierarchyRig.Get();
	GlobalPieHandle->ControlName = OldControlName;
	GlobalPieHandle->RegisterDelegates();
	TestTrue(TEXT("The PIE track and handles are transactional"), PieTrack->HasAnyFlags(RF_Transactional)
		&& SectionPieHandle->HasAnyFlags(RF_Transactional) && GlobalPieHandle->HasAnyFlags(RF_Transactional));
	TestTrue(TEXT("The converted rig remains editor-owned despite the PIE track reference"),
		!RenamedRig->GetOutermost()->HasAnyPackageFlags(PKG_PlayInEditor));
	ON_SCOPE_EXIT
	{
		ExternalHandle->UnregisterDelegates();
		UnchangedHandle->UnregisterDelegates();
		SharedHierarchyHandle->UnregisterDelegates();
		GlobalPieHandle->UnregisterDelegates();
	};
	ChangedTrackPackage->SetDirtyFlag(false);
	UnchangedTrackPackage->SetDirtyFlag(false);
	ChangedHandlePackage->SetDirtyFlag(false);
	UnchangedHandlePackage->SetDirtyFlag(false);
	SharedHierarchyHandlePackage->SetDirtyFlag(false);
	URigMapperDefinition* RenamedDefinition = NewObject<URigMapperDefinition>(GetTransientPackage(), NAME_None, RF_Transient);
	DefinitionCache.Track(RenamedDefinition);
	RenamedDefinition->Inputs.Add(InputCurveName);
	RenamedDefinition->Outputs.Add(NewControlName.ToString() + TEXT(".tx"), InputCurveName);
	TestTrue(TEXT("The renamed definition validates"), RenamedDefinition->Validate());
	PrivateUndo.ClearHistory();
	TestEqual(TEXT("The constraint starts with its stale control name"), ChildHandle->ControlName, OldControlName);
	bool bReconstructedDuringConstruction = false;
	const FDelegateHandle ConstructionDelegate = RenamedRig->OnPostConstruction_AnyThread().AddLambda(
		[RenamedSection, SiblingSection, SharedSection, UnchangedSection, RenamedControlKey, &bReconstructedDuringConstruction](
			UControlRig* Rig, const FName& EventName)
		{
			// Force synchronous reconstruction and the hierarchy notification received by external constraints.
			RenamedSection->RecreateWithThisControlRig(Rig, true);
			SiblingSection->RecreateWithThisControlRig(Rig, true);
			SharedSection->RecreateWithThisControlRig(Rig, true);
			UnchangedSection->RecreateWithThisControlRig(Rig, true);
			URigHierarchy* Hierarchy = Rig->GetHierarchy();
			Hierarchy->OnModified().Broadcast(ERigHierarchyNotification::ElementRenamed, Hierarchy,
				FRigNotificationSubject(RenamedControlKey));
			bReconstructedDuringConstruction = true;
		});
	// Construction would mutate PIE consumers outside the editor transaction, so they must veto the conversion up front.
	// Expected twice: once for PIE tracks and handles, once for a detached PIE section below.
	AddExpectedErrorPlain(TEXT("Play-in-Editor objects use the target Control Rig hierarchy"), EAutomationExpectedErrorFlags::Contains, 2);
	TestFalse(TEXT("PIE consumers of the target hierarchy reject conversion"),
		URigMapperEditorSubsystem::ConvertCsvToControlRigSection(InputFile, RenamedSection, { RenamedDefinition }));
	TestFalse(TEXT("Shared-PIE rejection happens before Control Rig construction"), bReconstructedDuringConstruction);
	TestEqual(TEXT("Shared-PIE rejection leaves the editor child handle unchanged"), ChildHandle->ControlName, OldControlName);
	TestEqual(TEXT("Shared-PIE rejection leaves the shared-hierarchy handle unchanged"),
		SharedHierarchyHandle->ControlName, OldControlName);
	TestEqual(TEXT("Shared-PIE rejection leaves the external handle unchanged"), ExternalHandle->ControlName, OldControlName);
	TestEqual(TEXT("Shared-PIE rejection leaves the PIE handle unchanged"), GlobalPieHandle->ControlName, OldControlName);
	TestTrue(TEXT("Shared-PIE rejection leaves the PIE section unchanged"), PieSection->HasTransformParameter(OldControlName));
	TestTrue(TEXT("Shared-PIE rejection leaves the shared editor section unchanged"), SharedSection->HasTransformParameter(OldControlName));
	TestFalse(TEXT("Shared-PIE rejection leaves editor packages clean"), ChangedTrackPackage->IsDirty()
		|| ChangedHandlePackage->IsDirty() || SharedHierarchyHandlePackage->IsDirty());
	TestEqual(TEXT("Shared-PIE rejection leaves no undo step"), PrivateUndo.GetQueueLength(), 0);
	TestTrue(TEXT("Shared-PIE rejection leaves PIE transactional flags unchanged"), PieTrack->HasAnyFlags(RF_Transactional)
		&& PieSection->HasAnyFlags(RF_Transactional) && SectionPieHandle->HasAnyFlags(RF_Transactional)
		&& GlobalPieHandle->HasAnyFlags(RF_Transactional));

	// Once PIE no longer observes the hierarchy, every construction side effect belongs to the editor transaction.
	Constraint->ParentTRSHandle = nullptr;
	GlobalPieHandle->UnregisterDelegates();
	GlobalPieHandle->ControlRig = UnrelatedPieRig.Get();
	PieTrack->ReplaceControlRig(nullptr, false);
	PieSection->SetControlRig(UnrelatedPieRig.Get());
	// SetControlRig broadcasts override changes to every section bound to the rig, including ones without a track.
	UMovieSceneControlRigParameterSection* DetachedPieSection = NewObject<UMovieSceneControlRigParameterSection>(
		PiePackage.Get(), NAME_None, RF_Transactional);
	DetachedPieSection->SetControlRig(RenamedRig);
	TestFalse(TEXT("A detached PIE section bound to the target rig rejects conversion"),
		URigMapperEditorSubsystem::ConvertCsvToControlRigSection(InputFile, RenamedSection, { RenamedDefinition }));
	TestFalse(TEXT("Detached-section rejection happens before Control Rig construction"), bReconstructedDuringConstruction);
	TestEqual(TEXT("Detached-section rejection leaves no undo step"), PrivateUndo.GetQueueLength(), 0);
	DetachedPieSection->SetControlRig(UnrelatedPieRig.Get());
	TestTrue(TEXT("Conversion into the renamed control succeeds"),
		URigMapperEditorSubsystem::ConvertCsvToControlRigSection(InputFile, RenamedSection, { RenamedDefinition }));
	RenamedRig->OnPostConstruction_AnyThread().Remove(ConstructionDelegate);
	TestTrue(TEXT("Reconstruction occurred inside the construction callback"), bReconstructedDuringConstruction);
	TestEqual(TEXT("The detached PIE handle is not renamed"), GlobalPieHandle->ControlName, OldControlName);
	TestTrue(TEXT("The detached PIE section is not reconstructed"), PieSection->HasTransformParameter(OldControlName));
	TestEqual(TEXT("Reconstruction renames the non-modular child handle"), ChildHandle->ControlName, NewControlName);
	TestEqual(TEXT("Construction also renames the sibling section's handle"), SiblingHandle->ControlName, NewControlName);
	TestTrue(TEXT("Construction reconstructs the additional shared track's section"), SharedSection->HasTransformParameter(NewControlName));
	TestTrue(TEXT("A reconstructed shared section dirties its sequence package"), ChangedTrackPackage->IsDirty());
	TestFalse(TEXT("Snapshotting an unchanged shared track and section leaves their package clean"), UnchangedTrackPackage->IsDirty());
	TestEqual(TEXT("The shared-hierarchy notification renames the other rig's handle"), SharedHierarchyHandle->ControlName, NewControlName);
	TestTrue(TEXT("The shared-hierarchy handle dirties its own package"), SharedHierarchyHandlePackage->IsDirty());
	TestEqual(TEXT("The hierarchy notification renames the external constraint handle"), ExternalHandle->ControlName, NewControlName);
	TestTrue(TEXT("A renamed external handle dirties its package"), ChangedHandlePackage->IsDirty());
	TestEqual(TEXT("The already-canonical handle keeps its name"), UnchangedHandle->ControlName, NewControlName);
	TestFalse(TEXT("Snapshotting an unchanged external handle does not dirty its package"), UnchangedHandlePackage->IsDirty());
	TestEqual(TEXT("Constraint handle rename is part of the conversion undo step"), PrivateUndo.GetQueueLength(), 1);
	TestTrue(TEXT("Renamed-control conversion undo succeeds"), PrivateUndo.Undo());
	TestEqual(TEXT("Undo restores the child handle's original control name"), ChildHandle->ControlName, OldControlName);
	TestEqual(TEXT("Undo restores the sibling handle's original name"), SiblingHandle->ControlName, OldControlName);
	TestTrue(TEXT("Undo restores the sibling section's original parameter"), SiblingSection->HasTransformParameter(OldControlName));
	TestTrue(TEXT("Undo restores the additional shared track's original parameter"), SharedSection->HasTransformParameter(OldControlName));
	TestFalse(TEXT("Undo restores the changed shared sequence package's clean state"), ChangedTrackPackage->IsDirty());
	TestFalse(TEXT("Undo leaves the unchanged shared sequence package clean"), UnchangedTrackPackage->IsDirty());
	TestEqual(TEXT("Undo restores the other rig's shared-hierarchy handle"), SharedHierarchyHandle->ControlName, OldControlName);
	TestFalse(TEXT("Undo restores the shared-hierarchy handle package's clean state"), SharedHierarchyHandlePackage->IsDirty());
	TestEqual(TEXT("Undo restores the external constraint handle"), ExternalHandle->ControlName, OldControlName);
	TestFalse(TEXT("Undo restores the external handle package's clean state"), ChangedHandlePackage->IsDirty());
	TestFalse(TEXT("Undo leaves the unchanged external handle package clean"), UnchangedHandlePackage->IsDirty());
	TestTrue(TEXT("Renamed-control conversion redo succeeds"), PrivateUndo.Redo());
	TestEqual(TEXT("Redo restores the child handle's canonical control name"), ChildHandle->ControlName, NewControlName);
	TestEqual(TEXT("Redo restores the sibling handle's canonical name"), SiblingHandle->ControlName, NewControlName);
	TestTrue(TEXT("Redo reconstructs the additional shared track's parameter"), SharedSection->HasTransformParameter(NewControlName));
	TestTrue(TEXT("Redo restores the changed shared sequence package's dirty state"), ChangedTrackPackage->IsDirty());
	TestFalse(TEXT("Redo leaves the unchanged shared sequence package clean"), UnchangedTrackPackage->IsDirty());
	TestEqual(TEXT("Redo restores the other rig's shared-hierarchy handle"), SharedHierarchyHandle->ControlName, NewControlName);
	TestTrue(TEXT("Redo restores the shared-hierarchy handle package's dirty state"), SharedHierarchyHandlePackage->IsDirty());
	TestEqual(TEXT("Redo restores the external constraint handle's canonical name"), ExternalHandle->ControlName, NewControlName);
	TestTrue(TEXT("Redo restores the renamed external handle package's dirty state"), ChangedHandlePackage->IsDirty());
	TestFalse(TEXT("Redo leaves the unchanged external handle package clean"), UnchangedHandlePackage->IsDirty());
	TestTrue(TEXT("Final renamed-control undo succeeds"), PrivateUndo.Undo());
	PrivateUndo.ClearHistory();

	// Save-style inspection must not resolve redirected soft paths before a rejected conversion can record undo.
	FArrayProperty* OverrideAssetsProperty = FindFProperty<FArrayProperty>(RenamedSection->GetClass(), TEXT("OverrideAssets"));
	if (OverrideAssetsProperty == nullptr)
	{
		AddError(TEXT("The section's override asset property is missing."));
		return false;
	}
	FSoftObjectProperty* OverrideAssetProperty = CastField<FSoftObjectProperty>(OverrideAssetsProperty->Inner);
	if (OverrideAssetProperty == nullptr)
	{
		AddError(TEXT("The section's override asset entries must be soft object references."));
		return false;
	}
	FScriptArrayHelper OverrideAssets(OverrideAssetsProperty, OverrideAssetsProperty->ContainerPtrToValuePtr<void>(RenamedSection));
	const FSoftObjectPath OriginalOverridePath(MakeAssetPath(TEXT("RM_OverrideOriginal")) + TEXT(".Override"));
	const FSoftObjectPath RedirectedOverridePath(MakeAssetPath(TEXT("RM_OverrideRedirected")) + TEXT(".Override"));
	const int32 OverrideIndex = OverrideAssets.AddValue();
	OverrideAssetProperty->SetPropertyValue(OverrideAssets.GetRawPtr(OverrideIndex), FSoftObjectPtr(OriginalOverridePath));
	GRedirectCollector.AddAssetPathRedirection(OriginalOverridePath, RedirectedOverridePath);
	ON_SCOPE_EXIT
	{
		GRedirectCollector.RemoveAssetPathRedirection(OriginalOverridePath);
		if (OverrideAssets.IsValidIndex(OverrideIndex))
		{
			OverrideAssets.RemoveValues(OverrideIndex);
		}
	};
	// A regression that drops the entry must fail the path assertions instead of reading past the array.
	const auto GetOverridePath = [OverrideAssetProperty, &OverrideAssets, OverrideIndex]()
	{
		return OverrideAssets.IsValidIndex(OverrideIndex)
			? OverrideAssetProperty->GetPropertyValue(OverrideAssets.GetRawPtr(OverrideIndex)).GetUniqueID().ToString()
			: FString();
	};
	TestEqual(TEXT("The soft path redirect is registered"),
		GRedirectCollector.GetAssetPathRedirection(OriginalOverridePath), RedirectedOverridePath);
	const bool bWasSectionPackageDirty = RenamedSection->GetPackage()->IsDirty();
	AddExpectedErrorPlain(TEXT("have pending redirects that undo cannot preserve"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("A pending soft path redirect rejects conversion before native undo capture"),
		URigMapperEditorSubsystem::ConvertCsvToControlRigSection(InputFile, RenamedSection, { RenamedDefinition }));
	TestEqual(TEXT("Redirect rejection preserves the literal override asset path"), GetOverridePath(), OriginalOverridePath.ToString());
	TestEqual(TEXT("Redirect rejection preserves the section package's dirty state"),
		RenamedSection->GetPackage()->IsDirty(), bWasSectionPackageDirty);
	TestTrue(TEXT("Redirect rejection leaves the section's original parameter intact"),
		RenamedSection->HasTransformParameter(OldControlName));
	TestEqual(TEXT("Redirect rejection leaves no undo step"), PrivateUndo.GetQueueLength(), 0);

	// An editor-owned section can still poison undo through a serialized PIE constraint reference.
	UTickableParentConstraint* PieConstraint = NewObject<UTickableParentConstraint>(PiePackage.Get(), NAME_None, RF_Transactional);
	// AddConstraintChannel would reparent the constraint into the editor package, removing the unsafe reference.
	RenamedSection->GetConstraintsChannels().Add(FConstraintAndActiveChannel(PieConstraint));
	TestTrue(TEXT("The referenced constraint remains PIE-owned"), PieConstraint->GetOutermost()->HasAnyPackageFlags(PKG_PlayInEditor));
	TestTrue(TEXT("The editor target contains the PIE constraint reference"), RenamedSection->HasConstraintChannel(PieConstraint->ConstraintID));
	AddExpectedErrorPlain(TEXT("Play-in-Editor objects cannot participate in the conversion transaction"),
		EAutomationExpectedErrorFlags::Contains, 2);
	TestFalse(TEXT("An editor section with a PIE reference rejects conversion before mutation"),
		URigMapperEditorSubsystem::ConvertCsvToControlRigSection(InputFile, RenamedSection, { RenamedDefinition }));
	TestEqual(TEXT("Rejected conversion preserves the literal override asset path"), GetOverridePath(), OriginalOverridePath.ToString());
	TestEqual(TEXT("Rejected conversion preserves the section package's dirty state"),
		RenamedSection->GetPackage()->IsDirty(), bWasSectionPackageDirty);
	TestTrue(TEXT("Rejected PIE references leave the editor section's original parameter intact"),
		RenamedSection->HasTransformParameter(OldControlName));
	TestEqual(TEXT("Rejected PIE references leave editor handles unchanged"), ChildHandle->ControlName, OldControlName);
	TestEqual(TEXT("Rejected PIE references leave no partial undo step"), PrivateUndo.GetQueueLength(), 0);
	TestFalse(TEXT("Conversion directly into a PIE section is rejected"),
		URigMapperEditorSubsystem::ConvertCsvToControlRigSection(InputFile, PieSection, { RenamedDefinition }));
	TestEqual(TEXT("A rejected PIE target leaves no undo step"), PrivateUndo.GetQueueLength(), 0);
	TestTrue(TEXT("Rejected conversions preserve PIE participants' transactional flags"), PieTrack->HasAnyFlags(RF_Transactional)
		&& PieSection->HasAnyFlags(RF_Transactional) && SectionPieHandle->HasAnyFlags(RF_Transactional)
		&& GlobalPieHandle->HasAnyFlags(RF_Transactional));

	// Without pending redirects, native undo capture must keep the literal path through conversion, undo, and redo.
	RenamedSection->GetConstraintsChannels().RemoveAll([PieConstraint](const FConstraintAndActiveChannel& ConstraintChannel)
	{
		return ConstraintChannel.GetConstraint() == PieConstraint;
	});
	GRedirectCollector.RemoveAssetPathRedirection(OriginalOverridePath);
	const bool bWasPackageDirtyBeforeLiteralConversion = RenamedSection->GetPackage()->IsDirty();
	// The override path names no asset on purpose. Undo and redo make the section reload its override assets.
	AddExpectedMessagePlain(FString::Printf(TEXT("Failed to find object 'Object %s'"), *OriginalOverridePath.ToString()), ELogVerbosity::Warning,
		EAutomationExpectedMessageFlags::Contains, 0);
	TestTrue(TEXT("Conversion without pending redirects succeeds"),
		URigMapperEditorSubsystem::ConvertCsvToControlRigSection(InputFile, RenamedSection, { RenamedDefinition }));
	const bool bWasPackageDirtyAfterLiteralConversion = RenamedSection->GetPackage()->IsDirty();
	TestEqual(TEXT("Successful conversion keeps the literal override path"), GetOverridePath(), OriginalOverridePath.ToString());
	TestEqual(TEXT("Successful conversion records one undo step"), PrivateUndo.GetQueueLength(), 1);
	TestTrue(TEXT("Literal-path conversion undo succeeds"), PrivateUndo.Undo());
	TestEqual(TEXT("Undo keeps the literal override path"), GetOverridePath(), OriginalOverridePath.ToString());
	TestEqual(TEXT("Undo restores the section package's dirty state"),
		RenamedSection->GetPackage()->IsDirty(), bWasPackageDirtyBeforeLiteralConversion);
	TestTrue(TEXT("Literal-path conversion redo succeeds"), PrivateUndo.Redo());
	TestEqual(TEXT("Redo keeps the literal override path"), GetOverridePath(), OriginalOverridePath.ToString());
	TestEqual(TEXT("Redo restores the section package's dirty state"),
		RenamedSection->GetPackage()->IsDirty(), bWasPackageDirtyAfterLiteralConversion);
	PrivateUndo.ClearHistory();

	UMovieSceneControlRigParameterSection* EmptySection = NewObject<UMovieSceneControlRigParameterSection>(MovieScene, NAME_None, RF_Transient);
	UControlRig* EmptyRig = NewObject<UControlRig>(EmptySection, NAME_None, RF_Transient);
	EmptyRig->Initialize();
	EmptySection->SetControlRig(EmptyRig);
	AddExpectedErrorPlain(TEXT("Rig Mapper conversion failed: initialized target section has no float channels"),
		EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("A section without controls rejects the conversion"),
		URigMapperEditorSubsystem::ConvertCsvToControlRigSection(InputFile, EmptySection, { Definition }));
	TestEqual(TEXT("A section without controls receives no keys"), CountKeys(EmptySection), 0);
	TestEqual(TEXT("An empty section with no serialized changes does not create an undo step"), PrivateUndo.GetQueueLength(), 0);
	PrivateUndo.ClearHistory();

	PrivateUndo.Restore();
	TestTrue(TEXT("The editor undo buffer is restored"), !GEditor || GEditor->Trans.Get() == UserUndoBuffer);
	if (UserUndoBuffer)
	{
		TestEqual(TEXT("The editor undo history is unchanged"), UserUndoBuffer->GetQueueLength(), UserUndoQueueLength);
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
