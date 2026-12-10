// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "DisplayClusterTestUtils.h"

#include "Blueprints/DisplayClusterBlueprint.h"
#include "Blueprints/DisplayClusterBlueprintGeneratedClass.h"
#include "ClusterConfiguration/DisplayClusterConfiguratorClusterUtils.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterConfigurationTypes_Viewport.h"
#include "DisplayClusterRootActor.h"
#include "IDisplayClusterConfiguration.h"

#include "Algo/Count.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Internationalization/Text.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Math/Vector2D.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/TextBuffer.h"
#include "Misc/Timespan.h"
#include "PackageTools.h"
#include "ScopedTransaction.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Templates/Function.h"
#include "Tests/AutomationEditorCommon.h"
#include "TimerManager.h"
#include "Toolkits/IToolkit.h"
#include "UObject/GarbageCollection.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectPtr.h"
#include "UObject/Package.h"
#include "UObject/ReferenceChainSearch.h"
#include "UObject/SavePackage.h"
#include "UObject/UObjectHash.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

/**
 * Regression tests for UE-395294 and UE-393817.
 *
 * Cluster nodes and viewports live under the nDisplay Blueprint CDO, where the transaction buffer records them by name path,
 * so undo and redo do not restore their outer or name and re-resolve map values by name. The configurator moves the objects
 * it removes to the transient package and replaces the ones it renames, adds or moves, so undo and redo used to leave
 * Key -> nullptr map entries, records loaded into the wrong object, level instances with stale archetypes and, in the end,
 * two objects with the same outer and name (the "Multiple name collisions detected in the transaction buffer" assert).
 *
 * Each test runs configurator operations in their own transactions, then undoes and redoes all of them three times, with a
 * garbage collection after every step. After each step the config must match the state recorded after the same step: the
 * same objects in every map, in the same outer, named after their key and not transient, the objects removed so far out of
 * the cluster and transient where the configurator parked them, no two objects with the same outer and name, and level
 * instances made from the same archetypes, as undo and redo leave them.
 */
namespace UE::DisplayCluster::UndoRedoTest
{
	/** Owner's map holds Value under Key. */
	struct FMapEntry
	{
		TWeakObjectPtr<UObject> Owner;
		FString Key;
		TWeakObjectPtr<UObject> Value;

		/** For viewports, the key of the owning cluster node. */
		FString OwnerKey;

		/** For cluster nodes, properties that undo and redo must bring back on the recorded object. */
		FString Host;
		FDisplayClusterConfigurationRectangle WindowRect;

		/** For viewports, the same. */
		FDisplayClusterConfigurationRectangle Region;
	};

	/** The maps of a cluster after one step. */
	struct FClusterState
	{
		FString PrimaryNodeId;
		TArray<FMapEntry> Nodes;
		TArray<FMapEntry> Viewports;
		TArray<FMapEntry> HostDisplayData;
	};

	/** A configurator operation, run in its own transaction. */
	struct FOperation
	{
		FString Name;

		/** Returns false if the operation failed. */
		TFunction<bool()> Execute;
	};

	constexpr int32 NumUndoRedoCycles = 3;

	const TCHAR* const HostA = TEXT("10.0.0.1");
	const TCHAR* const HostB = TEXT("10.0.0.2");

	const TCHAR* const ResetTransactionReason = TEXT("DisplayCluster.UndoRedo");

	/** The config asset of most cases: transient, under /Temp/. */
	const TCHAR* const DefaultAssetPackageName = TEXT("/Temp/NewClusterAsset");
	constexpr EObjectFlags DefaultAssetObjectFlags = RF_Transient | RF_Public;

	/**
	 * Mount root of the save and reload asset. /Temp/ is a read-only mount, so the asset lives under /Automation/, mounted on
	 * the automation transient dir (Saved/Automation/Transient) as FTestAssetSandbox mounts it. A run that stops before the
	 * cleanup leaves the file there rather than in the project content.
	 */
	const TCHAR* const SavedAssetMountRoot = TEXT("/Automation/");

	/** The config asset of the save and reload cases, deleted after each case. */
	const TCHAR* const SavedAssetPackageName = TEXT("/Automation/DisplayClusterUndoRedo/SavedClusterAsset");
	constexpr EObjectFlags SavedAssetObjectFlags = RF_Public | RF_Standalone | RF_Transactional;

	/** Timeout of the cases that advance one step per editor tick. */
	const FTimespan TickedCaseTimeout = FTimespan::FromMinutes(3);

	/**
	 * Geometry of the test config, following what the Add dialogs do: nodes of the default preset size (Full HD) in one row
	 * per host, viewports in two columns per node, and hosts sized and placed by hand so the output mapping never resizes
	 * them from their nodes when the editor is open. Host A has room for four nodes, host B for one.
	 */
	constexpr int32 NodeWidth = 1920;
	constexpr int32 NodeHeight = 1080;
	constexpr int32 ViewportWidth = 960;
	constexpr int32 ViewportHeight = 1080;
	constexpr int32 ViewportColumns = NodeWidth / ViewportWidth;
	const FVector2D HostAResolution(4 * NodeWidth, NodeHeight);
	const FVector2D HostAPosition(0, 0);
	const FVector2D HostBResolution(NodeWidth, NodeHeight);
	const FVector2D HostBPosition(0, NodeHeight + 120);

	bool SameRect(const FDisplayClusterConfigurationRectangle& A, const FDisplayClusterConfigurationRectangle& B)
	{
		return A.X == B.X && A.Y == B.Y && A.W == B.W && A.H == B.H;
	}

	FString RectToString(const FDisplayClusterConfigurationRectangle& Rect)
	{
		return FString::Printf(TEXT("(%d, %d, %dx%d)"), Rect.X, Rect.Y, Rect.W, Rect.H);
	}
}

BEGIN_DEFINE_SPEC(FDisplayClusterUndoRedoSpec, "DisplayCluster.UndoRedo", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	UDisplayClusterBlueprint* ClusterAsset = nullptr;
	UDisplayClusterConfigurationCluster* Cluster = nullptr;

	UWorld* World = nullptr;
	ADisplayClusterRootActor* RootActor = nullptr;

	/** Package and flags of the config asset. The defaults make a transient asset; the save and reload cases need one that can be saved. */
	FString AssetPackageName = UE::DisplayCluster::UndoRedoTest::DefaultAssetPackageName;
	EObjectFlags AssetObjectFlags = UE::DisplayCluster::UndoRedoTest::DefaultAssetObjectFlags;

	/** Package file written by SaveAndReloadConfig(), deleted after the test. */
	FString SavedPackageFilename;

	/** Set while the config is open in the nDisplay Config editor. */
	bool bEditorOpen = false;

	/** Value of gc.CollectGarbageEveryFrame before a test raised it, or INDEX_NONE. */
	int32 SavedCollectGarbageEveryFrame = INDEX_NONE;

	/** Steps of a run that advances one step per editor tick, and the id of that run; see RunStepsOnTicks(). */
	TArray<TFunction<bool()>> PendingSteps;
	int32 TickRunId = 0;

	/** The states recorded by the current undo/redo cycle run, and the undo queue length when it started. */
	TArray<UE::DisplayCluster::UndoRedoTest::FClusterState> CycleStates;
	int32 CycleInitialQueueLength = 0;

	/**
	 * Creates a config with two hosts and three cluster nodes with one viewport each, and compiles it. Nothing is transacted,
	 * so none of it can be undone.
	 *
	 * @param bWithLevelInstance Also place an instance of the config in a new editor level.
	 */
	void CreateConfig(bool bWithLevelInstance);

	/** Registers the test cases. They run with and without a level instance. */
	void RegisterTests();

	/** Registers the cases that run with the nDisplay Config editor open, one step per editor tick. */
	void RegisterTickedTests();

	/** Operation sequences shared by the plain groups, the editor-open groups and the save and reload case. */
	TArray<UE::DisplayCluster::UndoRedoTest::FOperation> OperationsReuseNames();
	TArray<UE::DisplayCluster::UndoRedoTest::FOperation> OperationsRenameThenAddOldName();
	TArray<UE::DisplayCluster::UndoRedoTest::FOperation> OperationsRemoveHostA();
	TArray<UE::DisplayCluster::UndoRedoTest::FOperation> OperationsAddNodeWithViewport();
	TArray<UE::DisplayCluster::UndoRedoTest::FOperation> OperationsCreateRenameDropViewport();

	/** Creates or sizes the display data of a host. Sized and placed by hand, so the editor never overwrites them from the nodes. */
	void SetUpHost(const FString& Host, const FVector2D& Resolution, const FVector2D& Position);

	/** The window of the next node on a host: the first free column of the row, at the default preset size. */
	FDisplayClusterConfigurationRectangle NextNodeWindowRect(const FString& Host) const;

	/** The region of the next viewport of a node: the first free column, or the last one when the node is full. */
	FDisplayClusterConfigurationRectangle NextViewportRegion(const UDisplayClusterConfigurationClusterNode* ClusterNode) const;

	/** Adds a cluster node from a template with a host and a window, as the Add Cluster Node dialog does. */
	UDisplayClusterConfigurationClusterNode* AddClusterNode(const FString& Name, const FString& Host = UE::DisplayCluster::UndoRedoTest::HostA);

	/** Adds a viewport from a template with a region, as the Add Viewport dialog does. */
	UDisplayClusterConfigurationViewport* AddViewport(UDisplayClusterConfigurationClusterNode* ClusterNode, const FString& Name);

	UDisplayClusterConfigurationClusterNode* FindClusterNode(const FString& NodeKey) const;
	UDisplayClusterConfigurationViewport* FindViewport(const FString& NodeKey, const FString& ViewportKey) const;

	/** Reruns the construction scripts of level instances, which propagates the config to them, as the editor does after each change. */
	void RefreshLevelInstances();

	/** Compiles the config and finds the level instance again, since compiling reinstances it. */
	void CompileConfig();

	/** Finds the level instance of the config in World, if there is a world. */
	void FindLevelInstance();

	/** Opens the config in the nDisplay Config editor, so its views, undo handling and preview actor take part in the test. */
	bool OpenConfigEditor();
	void CloseConfigEditor();

	/** Raises or restores gc.CollectGarbageEveryFrame, so garbage is collected on every editor tick between steps. */
	void SetCollectGarbageEveryFrame(bool bEnable);

	/** The .ndisplay JSON of the config, or an empty string. */
	FString ExportConfig() const;

	/** Fails with the first differing line when two exports differ, and writes both under Saved/Automation. */
	void CheckExportsEqual(const FString& What, const FString& Expected, const FString& Actual);

	/**
	 * Saves the config asset to its package file and reloads the package, which closes the asset's editors, resets the undo
	 * buffer and reinstances the level instance, then finds the asset, the cluster and the level instance again.
	 */
	bool SaveAndReloadConfig();

	/** Deletes the package file SaveAndReloadConfig() wrote, if any. */
	void DeleteSavedPackageFile();

	UE::DisplayCluster::UndoRedoTest::FClusterState CaptureState() const;

	/**
	 * Runs the operations, then undoes and redoes all of them NumUndoRedoCycles times, checking the config after each step.
	 *
	 * @param BeforeUndo Optional action to run between the operations and the first undo.
	 */
	void RunUndoRedoCycles(const TArray<UE::DisplayCluster::UndoRedoTest::FOperation>& Operations, TFunction<void()> BeforeUndo = nullptr);

	/** RunUndoRedoCycles() one step per editor tick, so the editor's deferred refreshes run between the steps. Calls Done at the end. */
	void RunUndoRedoCyclesOnTicks(const TArray<UE::DisplayCluster::UndoRedoTest::FOperation>& Operations, const FDoneDelegate& Done);

	/** The steps of RunUndoRedoCycles(). A step returns false when the run must stop. */
	TArray<TFunction<bool()>> BuildUndoRedoCycleSteps(const TArray<UE::DisplayCluster::UndoRedoTest::FOperation>& Operations, TFunction<void()> BeforeUndo);

	/** Runs the steps one per editor tick and calls Done once they are through, or one of them failed. */
	void RunStepsOnTicks(TArray<TFunction<bool()>>&& Steps, const FDoneDelegate& Done);
	void RunNextStepOnTick(const FDoneDelegate& Done, int32 RunId);

	/** Checks the config against States[StateIndex]. Objects that were in the maps in an earlier state must be out of the cluster. */
	void CheckState(const FString& Step, const TArray<UE::DisplayCluster::UndoRedoTest::FClusterState>& States, int32 StateIndex);

	/** Every node has a size, a host with a resolution and fits in it; every viewport has a size and fits in its node's window. */
	void CheckGeometry(const FString& Step);

	/** Reports objects that share Outer and name. Only cluster nodes and viewports are considered if bConfigObjectsOnly is set. */
	void CheckUniqueNames(const FString& Step, UObject* Outer, bool bConfigObjectsOnly);

	/** Checks that the level instance has the same nodes and viewports as the config, made from the config objects. */
	void CheckLevelInstance(const FString& Step, const UE::DisplayCluster::UndoRedoTest::FClusterState& Expected);

	/** Cleans up ClusterAsset and reports a generated class that survived, which would break the next test's asset creation. */
	void CleanUpClusterAsset();

END_DEFINE_SPEC(FDisplayClusterUndoRedoSpec)

void FDisplayClusterUndoRedoSpec::Define()
{
	using namespace UE::DisplayCluster::UndoRedoTest;

	Describe("Config only", [this]()
	{
		BeforeEach([this]()
		{
			CreateConfig(/*bWithLevelInstance*/ false);
		});

		RegisterTests();
	});

	Describe("With a level instance", [this]()
	{
		BeforeEach([this]()
		{
			CreateConfig(/*bWithLevelInstance*/ true);
		});

		RegisterTests();

		// Default map propagation outside undo/redo: an instanced object whose key is gone is an orphan and is replaced, while
		// one whose key is still there, with a null value, is reused.
		It("should replace a level instance node left behind by a removed key", [this]()
		{
			UDisplayClusterConfigurationData* InstanceConfig = RootActor ? RootActor->GetConfigData() : nullptr;
			UDisplayClusterConfigurationCluster* InstanceCluster = InstanceConfig ? InstanceConfig->Cluster.Get() : nullptr;

			// The null test is redundant with TestNotNull(), but static analysis cannot see through it and reports C6011 on
			// the dereferences below without it.
			if (!TestNotNull(TEXT("Level instance cluster"), InstanceCluster) || !InstanceCluster)
			{
				return;
			}

			UDisplayClusterConfigurationClusterNode* Orphan = InstanceCluster->Nodes.FindRef(TEXT("Node_2"));
			if (!TestNotNull(TEXT("Level instance node 'Node_2'"), Orphan))
			{
				return;
			}

			// As the property editor leaves an instance when a config map entry is removed: the key is gone, the object stays.
			InstanceCluster->Nodes.Remove(TEXT("Node_2"));
			RefreshLevelInstances();

			const UDisplayClusterConfigurationClusterNode* Replacement = InstanceCluster->Nodes.FindRef(TEXT("Node_2"));
			TestTrue(TEXT("The orphan is replaced by a new level instance node"), Replacement && Replacement != Orphan);
			TestTrue(FString::Printf(TEXT("The orphan is moved out of the level instance, not left in %s"), *GetPathNameSafe(Orphan->GetOuter())),
				Orphan->GetOuter() == GetTransientPackage());
			CheckLevelInstance(TEXT("After the refresh"), CaptureState());
		});

		It("should keep a level instance node whose key has a null value", [this]()
		{
			UDisplayClusterConfigurationData* InstanceConfig = RootActor ? RootActor->GetConfigData() : nullptr;
			UDisplayClusterConfigurationCluster* InstanceCluster = InstanceConfig ? InstanceConfig->Cluster.Get() : nullptr;

			// The null tests are redundant with TestNotNull(), but static analysis cannot see through it and reports C6011 on
			// the dereferences below without them.
			if (!TestNotNull(TEXT("Level instance cluster"), InstanceCluster) || !InstanceCluster)
			{
				return;
			}

			TObjectPtr<UDisplayClusterConfigurationClusterNode>* Value = InstanceCluster->Nodes.Find(TEXT("Node_2"));
			UDisplayClusterConfigurationClusterNode* Existing = Value ? Value->Get() : nullptr;
			if (!TestNotNull(TEXT("Level instance node 'Node_2'"), Existing) || !Value)
			{
				return;
			}

			// [UE-386933] A value that failed to resolve: the key stays, the object is still in the level instance.
			*Value = nullptr;
			RefreshLevelInstances();

			TestTrue(TEXT("The level instance node is reused"), InstanceCluster->Nodes.FindRef(TEXT("Node_2")) == Existing);
			CheckLevelInstance(TEXT("After the refresh"), CaptureState());
		});
	});

	// The same operations with the config open in the nDisplay Config editor: its cluster tree, output mapping graph and
	// preview actor react to every undo and redo, which is where the asserts of UE-395294 were hit. The steps run one per
	// editor tick, so the editor's deferred refreshes run between them, and garbage is collected on every tick.
	for (const bool bWithLevelInstance : { false, true })
	{
		Describe(bWithLevelInstance ? TEXT("With the editor open and a level instance") : TEXT("With the editor open"), [this, bWithLevelInstance]()
		{
			LatentBeforeEach(TickedCaseTimeout, [this, bWithLevelInstance](const FDoneDelegate& Done)
			{
				CreateConfig(bWithLevelInstance);
				if (!GEditor || !TestTrue(TEXT("Config editor opened"), OpenConfigEditor()))
				{
					Done.Execute();
					return;
				}

				SetCollectGarbageEveryFrame(true);

				// One tick for the editor to finish its layout and spawn the preview actor. Whatever that recorded is dropped.
				GEditor->GetTimerManager()->SetTimerForNextTick([this, Done]()
				{
					if (GEditor)
					{
						GEditor->ResetTransaction(FText::FromString(ResetTransactionReason));
					}

					Done.Execute();
				});
			});

			RegisterTickedTests();
		});
	}

	// Undo, redo, compile, save and reload must all leave the same .ndisplay export. The export walks the Nodes and Viewports
	// maps, so a null value, a wrong object or a dropped node shows up as a text difference, and the reload proves that nothing
	// in the cluster was left transient.
	for (const bool bWithLevelInstance : { false, true })
	{
		Describe(bWithLevelInstance ? TEXT("Save and reload with a level instance") : TEXT("Save and reload"), [this, bWithLevelInstance]()
		{
			BeforeEach([this, bWithLevelInstance]()
			{
				// Never unmounted, as FTestAssetSandbox does: other tests share the root, and unmounting it while packages under
				// it are still loaded breaks their name resolution for the rest of the run.
				if (!FPackageName::MountPointExists(SavedAssetMountRoot))
				{
					FPackageName::RegisterMountPoint(SavedAssetMountRoot, FPaths::AutomationTransientDir());
				}

				AssetPackageName = SavedAssetPackageName;
				AssetObjectFlags = SavedAssetObjectFlags;
				CreateConfig(bWithLevelInstance);
			});

			It("should export the same config after undo, redo, compile, save and reload", [this]()
			{
				if (!Cluster || !GEditor)
				{
					return;
				}

				const FString InitialExport = ExportConfig();
				TestFalse(TEXT("The initial export is empty"), InitialExport.IsEmpty());

				// A rename, an add, a drop, a primary change, a removal and an add with a viewport. The rename exercises the
				// viewport Region round-trip through save and reload. Every node keeps at least one viewport, so the reloaded
				// asset compiles without a "node has no viewports" warning.
				TArray<FOperation> Operations = {
					{ TEXT("Rename Node_1 to NodeA"), [this]() { return UE::DisplayClusterConfiguratorClusterUtils::RenameClusterNode(FindClusterNode(TEXT("Node_1")), TEXT("NodeA")); } },
					{ TEXT("Add VP_5 to Node_2"), [this]() { return AddViewport(FindClusterNode(TEXT("Node_2")), TEXT("VP_5")) != nullptr; } },
					{ TEXT("Drop VP_5 onto NodeA"), [this]()
					{
						return UE::DisplayClusterConfiguratorClusterUtils::AddViewportToClusterNode(FindViewport(TEXT("Node_2"), TEXT("VP_5")), FindClusterNode(TEXT("NodeA"))) != nullptr;
					} },
					{ TEXT("Set Node_2 as primary"), [this]() { return UE::DisplayClusterConfiguratorClusterUtils::SetClusterNodeAsPrimary(FindClusterNode(TEXT("Node_2"))); } },
					{ TEXT("Remove Node_3"), [this]() { return UE::DisplayClusterConfiguratorClusterUtils::RemoveClusterNodeFromCluster(FindClusterNode(TEXT("Node_3"))); } }
				};
				Operations.Append(OperationsAddNodeWithViewport());

				TArray<FClusterState> States;
				States.Add(CaptureState());
				for (const FOperation& Operation : Operations)
				{
					bool bSucceeded = false;
					{
						const FScopedTransaction Transaction(FText::FromString(Operation.Name));
						bSucceeded = Operation.Execute();
						RefreshLevelInstances();
					}

					if (!TestTrue(FString::Printf(TEXT("'%s' succeeded"), *Operation.Name), bSucceeded))
					{
						return;
					}

					States.Add(CaptureState());
					CheckState(Operation.Name, States, States.Num() - 1);
				}

				const FString ExportAfterOperations = ExportConfig();
				TestTrue(TEXT("The operations changed the export"), ExportAfterOperations != InitialExport);

				// No refresh of the level instance after undo or redo, as in BuildUndoRedoCycleSteps().
				for (int32 Index = Operations.Num() - 1; Index >= 0; --Index)
				{
					if (!TestTrue(FString::Printf(TEXT("Undo '%s'"), *Operations[Index].Name), GEditor->UndoTransaction()))
					{
						return;
					}

					CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
				}

				CheckState(TEXT("After undoing everything"), States, 0);
				CheckExportsEqual(TEXT("After undoing everything"), InitialExport, ExportConfig());

				for (int32 Index = 0; Index < Operations.Num(); ++Index)
				{
					if (!TestTrue(FString::Printf(TEXT("Redo '%s'"), *Operations[Index].Name), GEditor->RedoTransaction()))
					{
						return;
					}

					CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
				}

				CheckState(TEXT("After redoing everything"), States, States.Num() - 1);
				CheckExportsEqual(TEXT("After redoing everything"), ExportAfterOperations, ExportConfig());

				CompileConfig();
				CheckState(TEXT("After compiling"), States, States.Num() - 1);
				CheckExportsEqual(TEXT("After compiling"), ExportAfterOperations, ExportConfig());

				if (!SaveAndReloadConfig())
				{
					return;
				}

				// The reloaded objects are new, so from here on only the export and the map keys are compared.
				CheckExportsEqual(TEXT("After saving and reloading"), ExportAfterOperations, ExportConfig());

				const FClusterState& Expected = States.Last();
				TestEqual(TEXT("After saving and reloading: number of cluster nodes"), Cluster->Nodes.Num(), Expected.Nodes.Num());
				for (const FMapEntry& Entry : Expected.Nodes)
				{
					const TObjectPtr<UDisplayClusterConfigurationClusterNode>* Value = Cluster->Nodes.Find(Entry.Key);
					TestTrue(FString::Printf(TEXT("After saving and reloading: cluster node '%s' is in the map and alive"), *Entry.Key), Value && IsValid(*Value));
				}

				for (const FMapEntry& Entry : Expected.Viewports)
				{
					const UDisplayClusterConfigurationClusterNode* ClusterNode = FindClusterNode(Entry.OwnerKey);
					const TObjectPtr<UDisplayClusterConfigurationViewport>* Value = ClusterNode ? ClusterNode->Viewports.Find(Entry.Key) : nullptr;
					TestTrue(FString::Printf(TEXT("After saving and reloading: viewport '%s' is in the map and alive"), *Entry.Key), Value && IsValid(*Value));
				}

				if (RootActor)
				{
					const UDisplayClusterConfigurationData* InstanceConfig = RootActor->GetConfigData();
					const UDisplayClusterConfigurationCluster* InstanceCluster = InstanceConfig ? InstanceConfig->Cluster.Get() : nullptr;

					// The null test is redundant with TestNotNull(), but static analysis cannot see through it and reports
					// C6011 on the dereference below without it.
					if (TestNotNull(TEXT("After saving and reloading: level instance cluster"), InstanceCluster) && InstanceCluster)
					{
						TestEqual(TEXT("After saving and reloading: number of cluster nodes in the level instance"), InstanceCluster->Nodes.Num(), Expected.Nodes.Num());
					}
				}
			});
		});
	}

	AfterEach([this]()
	{
		// Stop a ticked run that is still pending, for example after a timeout, before its config is torn down.
		++TickRunId;
		PendingSteps.Reset();

		SetCollectGarbageEveryFrame(false);
		CloseConfigEditor();

		// Drop the undo records first: they hold the config objects, which would keep the generated class alive.
		if (GEditor)
		{
			GEditor->ResetTransaction(FText::FromString(ResetTransactionReason));
		}

		// The editor owns the world, so the level instance is not torn down with it. Destroy it outside any transaction;
		// otherwise it keeps the generated class alive and the next test cannot create the same asset again.
		if (World && IsValid(RootActor))
		{
			World->EditorDestroyActor(RootActor, /*bShouldModifyLevel*/ false);
		}

		World = nullptr;
		RootActor = nullptr;
		Cluster = nullptr;
		CleanUpClusterAsset();
		DeleteSavedPackageFile();

		AssetPackageName = DefaultAssetPackageName;
		AssetObjectFlags = DefaultAssetObjectFlags;
	});
}

void FDisplayClusterUndoRedoSpec::RegisterTests()
{
	using namespace UE::DisplayCluster::UndoRedoTest;

	It("should restore a removed cluster node", [this]()
	{
		RunUndoRedoCycles({
			{ TEXT("Remove Node_3"), [this]() { return UE::DisplayClusterConfiguratorClusterUtils::RemoveClusterNodeFromCluster(FindClusterNode(TEXT("Node_3"))); } }
		});
	});

	It("should restore a removed primary cluster node and the primary node id", [this]()
	{
		RunUndoRedoCycles({
			{ TEXT("Remove Node_1"), [this]() { return UE::DisplayClusterConfiguratorClusterUtils::RemoveClusterNodeFromCluster(FindClusterNode(TEXT("Node_1"))); } }
		});
	});

	It("should restore a renamed cluster node", [this]()
	{
		RunUndoRedoCycles({
			{ TEXT("Rename Node_1 to NodeA"), [this]() { return UE::DisplayClusterConfiguratorClusterUtils::RenameClusterNode(FindClusterNode(TEXT("Node_1")), TEXT("NodeA")); } }
		});
	});

	It("should restore a renamed cluster node after the config is compiled", [this]()
	{
		// The compiler moves the existing config objects to the new CDO rather than recreating them, so undo history from
		// before a compile still refers to the live objects.
		RunUndoRedoCycles({
			{ TEXT("Rename Node_1 to NodeA"), [this]() { return UE::DisplayClusterConfiguratorClusterUtils::RenameClusterNode(FindClusterNode(TEXT("Node_1")), TEXT("NodeA")); } }
		},
		[this]() { CompileConfig(); });
	});

	It("should undo and redo adding a cluster node", [this]()
	{
		RunUndoRedoCycles({
			{ TEXT("Add Node_4"), [this]() { return AddClusterNode(TEXT("Node_4")) != nullptr; } }
		});
	});

	It("should restore a renamed cluster node and a node added with its old name", [this]()
	{
		RunUndoRedoCycles(OperationsRenameThenAddOldName());
	});

	It("should undo and redo adding a viewport", [this]()
	{
		RunUndoRedoCycles({
			{ TEXT("Add VP_4 to Node_2"), [this]() { return AddViewport(FindClusterNode(TEXT("Node_2")), TEXT("VP_4")) != nullptr; } }
		});
	});

	It("should undo and redo adding a viewport to a cluster node without viewports", [this]()
	{
		// The level instance's map is empty when the viewport is added, so the property editor writes the new key into it in
		// place, as it does when the only viewport of a node is renamed.
		RunUndoRedoCycles({
			{ TEXT("Remove VP_1"), [this]() { return UE::DisplayClusterConfiguratorClusterUtils::RemoveViewportFromClusterNode(FindViewport(TEXT("Node_1"), TEXT("VP_1"))); } },
			{ TEXT("Add VP_A to Node_1"), [this]() { return AddViewport(FindClusterNode(TEXT("Node_1")), TEXT("VP_A")) != nullptr; } }
		});
	});

	It("should restore a removed viewport", [this]()
	{
		RunUndoRedoCycles({
			{ TEXT("Remove VP_1"), [this]() { return UE::DisplayClusterConfiguratorClusterUtils::RemoveViewportFromClusterNode(FindViewport(TEXT("Node_1"), TEXT("VP_1"))); } }
		});
	});

	It("should restore a renamed viewport", [this]()
	{
		RunUndoRedoCycles({
			{ TEXT("Rename VP_1 to VP_A"), [this]() { return UE::DisplayClusterConfiguratorClusterUtils::RenameViewport(FindViewport(TEXT("Node_1"), TEXT("VP_1")), TEXT("VP_A")); } }
		});
	});

	It("should restore a viewport dropped onto another cluster node", [this]()
	{
		RunUndoRedoCycles({
			{ TEXT("Drop VP_1 onto Node_2"), [this]()
			{
				return UE::DisplayClusterConfiguratorClusterUtils::AddViewportToClusterNode(FindViewport(TEXT("Node_1"), TEXT("VP_1")), FindClusterNode(TEXT("Node_2"))) != nullptr;
			} }
		});
	});

	It("should restore a viewport that was created, renamed and dropped in turn", [this]()
	{
		RunUndoRedoCycles(OperationsCreateRenameDropViewport());
	});

	It("should restore a viewport renamed to a name another cluster node uses", [this]()
	{
		// Viewport names are unique across the cluster, so the rename gets a free name rather than VP_2.
		RunUndoRedoCycles({
			{ TEXT("Rename VP_1 to VP_2"), [this]()
			{
				return UE::DisplayClusterConfiguratorClusterUtils::RenameViewport(FindViewport(TEXT("Node_1"), TEXT("VP_1")), TEXT("VP_2"))
					&& FindViewport(TEXT("Node_1"), TEXT("VP_2")) == nullptr
					&& FindViewport(TEXT("Node_2"), TEXT("VP_2")) != nullptr;
			} }
		});
	});

	It("should restore a viewport created with a name another cluster node uses", [this]()
	{
		RunUndoRedoCycles({
			{ TEXT("Add VP_2 to Node_1"), [this]()
			{
				const UDisplayClusterConfigurationViewport* NewViewport = AddViewport(FindClusterNode(TEXT("Node_1")), TEXT("VP_2"));
				return NewViewport != nullptr
					&& NewViewport->GetName() != TEXT("VP_2")
					&& FindViewport(TEXT("Node_2"), TEXT("VP_2")) != nullptr;
			} }
		});
	});

	It("should undo and redo a cluster node added with its viewport in one transaction", [this]()
	{
		RunUndoRedoCycles(OperationsAddNodeWithViewport());
	});

	It("should restore every cluster node of a removed host", [this]()
	{
		RunUndoRedoCycles(OperationsRemoveHostA());
	});

	It("should use one identity tracker for a host removal", [this]()
	{
		if (!Cluster || !GEditor)
		{
			return;
		}

		// Every tracker that stores records anchors them on a transient UTextBuffer of its own, named
		// DisplayClusterIdentityAnchor_N, so the number of those objects in a transaction is the number of trackers that stored
		// records. The record count itself does not compare: MarkBlueprintAsStructurallyModified regenerates the skeleton class
		// inside the transaction and adds records each time it runs, and RemoveHost runs it once more than two separate removals do.
		auto CountIdentityAnchors = [this]() -> int32
		{
			const FTransaction* Transaction = GEditor->Trans->GetTransaction(GEditor->Trans->GetQueueLength() - 1);
			if (!Transaction)
			{
				return -1;
			}

			TArray<UObject*> Objects;
			Transaction->GetTransactionObjects(Objects);
			return static_cast<int32>(Algo::CountIf(Objects, [](const UObject* Object)
			{
				return Object->GetOuter() == GetTransientPackage() && Object->GetClass() == UTextBuffer::StaticClass() && Object->GetName().StartsWith(TEXT("DisplayClusterIdentityAnchor"));
			}));
		};

		// Baseline: the two nodes of host A removed one by one, each removal with its own tracker.
		{
			const FScopedTransaction Transaction(FText::FromString(TEXT("Remove Node_1 and Node_2")));
			TestTrue(TEXT("Node_1 removed"), UE::DisplayClusterConfiguratorClusterUtils::RemoveClusterNodeFromCluster(FindClusterNode(TEXT("Node_1"))));
			TestTrue(TEXT("Node_2 removed"), UE::DisplayClusterConfiguratorClusterUtils::RemoveClusterNodeFromCluster(FindClusterNode(TEXT("Node_2"))));
			RefreshLevelInstances();
		}
		TestEqual(TEXT("Trackers in two separate removals"), CountIdentityAnchors(), 2);

		TestTrue(TEXT("Baseline undone"), GEditor->UndoTransaction());
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		GEditor->ResetTransaction(FText::FromString(ResetTransactionReason));

		// RemoveHost wraps the same two removals in one tracker, so their own trackers store nothing.
		RunUndoRedoCycles({
			{ TEXT("Remove host A"), [this]() { return UE::DisplayClusterConfiguratorClusterUtils::RemoveHost(Cluster, HostA); } }
		});

		TestEqual(TEXT("Trackers in the host removal"), CountIdentityAnchors(), 1);
	});

	It("should restore the config after a sequence of operations that reuse names", [this]()
	{
		RunUndoRedoCycles(OperationsReuseNames());
	});

	It("should not add an undo entry when renaming a cluster node to its current name", [this]()
	{
		if (!Cluster || !GEditor)
		{
			return;
		}

		const int32 QueueLength = GEditor->Trans->GetQueueLength();
		const FClusterState Before = CaptureState();

		{
			const FScopedTransaction Transaction(FText::FromString(TEXT("Rename Node_2 to Node_2")));
			TestFalse(TEXT("Rename reports no change"), UE::DisplayClusterConfiguratorClusterUtils::RenameClusterNode(FindClusterNode(TEXT("Node_2")), TEXT("Node_2")));
		}

		TestEqual(TEXT("Undo entries"), GEditor->Trans->GetQueueLength(), QueueLength);
		CheckState(TEXT("After the rename"), { Before }, 0);
	});

	It("should not add an undo entry when adding a viewport fails", [this]()
	{
		if (!Cluster || !GEditor)
		{
			return;
		}

		const int32 QueueLength = GEditor->Trans->GetQueueLength();
		const FClusterState Before = CaptureState();

		AddExpectedMessage(TEXT("Cannot add viewport"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, /*IsRegex*/ false);

		{
			// AddViewportToClusterNode() rejects the null viewport before it builds its tracker, and the transaction is cancelled
			// as the cluster tree's drop handler cancels it when nothing was added. The drop handler's own tracker is not reached
			// here: it is only built for a viewport the handler then passes to AddViewportToClusterNode(), which accepts any valid
			// viewport, so a drop that builds it always adds something.
			FScopedTransaction Transaction(FText::FromString(TEXT("Add nothing to Node_2")));
			if (!UE::DisplayClusterConfiguratorClusterUtils::AddViewportToClusterNode(nullptr, FindClusterNode(TEXT("Node_2"))))
			{
				Transaction.Cancel();
			}
		}

		TestEqual(TEXT("Undo entries"), GEditor->Trans->GetQueueLength(), QueueLength);
		CheckState(TEXT("After the failed add"), { Before }, 0);
	});
}

void FDisplayClusterUndoRedoSpec::CreateConfig(bool bWithLevelInstance)
{
	using namespace UE::DisplayCluster::UndoRedoTest;

	ClusterAsset = DisplayClusterTestUtils::CreateDisplayClusterAsset(AssetPackageName, AssetObjectFlags);
	if (!TestNotNull(TEXT("Cluster asset"), ClusterAsset))
	{
		return;
	}

	UDisplayClusterConfigurationData* Config = ClusterAsset->GetOrLoadConfig();
	Cluster = Config ? Config->Cluster.Get() : nullptr;
	if (!TestNotNull(TEXT("Cluster"), Cluster))
	{
		return;
	}

	SetUpHost(HostA, HostAResolution, HostAPosition);
	SetUpHost(HostB, HostBResolution, HostBPosition);

	for (int32 Index = 1; Index <= 3; ++Index)
	{
		UDisplayClusterConfigurationClusterNode* ClusterNode = AddClusterNode(FString::Printf(TEXT("Node_%d"), Index), Index < 3 ? HostA : HostB);
		if (!TestNotNull(TEXT("Cluster node added"), ClusterNode))
		{
			return;
		}

		TestNotNull(TEXT("Viewport added"), AddViewport(ClusterNode, FString::Printf(TEXT("VP_%d"), Index)));
	}

	TestTrue(TEXT("Primary node set"), UE::DisplayClusterConfiguratorClusterUtils::SetClusterNodeAsPrimary(FindClusterNode(TEXT("Node_1"))));

	// Compile, as the user would before editing further. The tests then also cover undo history that starts after a compile.
	CompileConfig();

	Config = ClusterAsset->GetOrLoadConfig();
	Cluster = Config ? Config->Cluster.Get() : nullptr;
	if (!TestNotNull(TEXT("Cluster after compile"), Cluster))
	{
		return;
	}

	if (bWithLevelInstance)
	{
		// Level instance changes are only transacted in an editor world. This replaces the level that is open in the editor.
		World = FAutomationEditorCommonUtils::CreateNewMap();
		if (TestNotNull(TEXT("Editor world"), World))
		{
			RootActor = World->SpawnActor<ADisplayClusterRootActor>(ClusterAsset->GetGeneratedClass(), FActorSpawnParameters());
			TestNotNull(TEXT("Level instance spawned"), RootActor);
		}
	}

	if (GEditor)
	{
		GEditor->ResetTransaction(FText::FromString(ResetTransactionReason));
	}
}

void FDisplayClusterUndoRedoSpec::SetUpHost(const FString& Host, const FVector2D& Resolution, const FVector2D& Position)
{
	UDisplayClusterConfigurationHostDisplayData* HostData = UE::DisplayClusterConfiguratorClusterUtils::FindOrCreateHostDisplayData(Cluster, Host);
	if (!TestNotNull(FString::Printf(TEXT("Host display data for '%s'"), *Host), HostData))
	{
		return;
	}

	// With automatic sizing and placement the output mapping writes these back from the nodes on every tick while the
	// editor is open, which would make the checks depend on the UI.
	HostData->bAllowManualSizing = true;
	HostData->bAllowManualPlacement = true;
	HostData->HostResolution = Resolution;
	HostData->Position = Position;
}

FDisplayClusterConfigurationRectangle FDisplayClusterUndoRedoSpec::NextNodeWindowRect(const FString& Host) const
{
	using namespace UE::DisplayCluster::UndoRedoTest;

	// The first free column of the host's row: what FindNextAvailablePositionForClusterNode finds for the dialog when the
	// nodes stand in a row. That helper is private to the configurator module.
	TSet<int32> UsedColumns;
	if (Cluster)
	{
		for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& NodePair : Cluster->Nodes)
		{
			if (IsValid(NodePair.Value) && NodePair.Value->Host == Host)
			{
				UsedColumns.Add(NodePair.Value->WindowRect.X / NodeWidth);
			}
		}
	}

	int32 Column = 0;
	while (UsedColumns.Contains(Column))
	{
		++Column;
	}

	return FDisplayClusterConfigurationRectangle(Column * NodeWidth, 0, NodeWidth, NodeHeight);
}

FDisplayClusterConfigurationRectangle FDisplayClusterUndoRedoSpec::NextViewportRegion(const UDisplayClusterConfigurationClusterNode* ClusterNode) const
{
	using namespace UE::DisplayCluster::UndoRedoTest;

	TSet<int32> UsedColumns;
	if (ClusterNode)
	{
		for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationViewport>>& ViewportPair : ClusterNode->Viewports)
		{
			if (IsValid(ViewportPair.Value))
			{
				UsedColumns.Add(ViewportPair.Value->Region.X / ViewportWidth);
			}
		}
	}

	// A full node gets an overlapping viewport in the last column; overlapping viewports are allowed, viewports outside the window are not.
	int32 Column = 0;
	while (Column < ViewportColumns - 1 && UsedColumns.Contains(Column))
	{
		++Column;
	}

	return FDisplayClusterConfigurationRectangle(Column * ViewportWidth, 0, ViewportWidth, ViewportHeight);
}

UDisplayClusterConfigurationClusterNode* FDisplayClusterUndoRedoSpec::AddClusterNode(const FString& Name, const FString& Host)
{
	UDisplayClusterConfigurationClusterNode* NodeTemplate = NewObject<UDisplayClusterConfigurationClusterNode>(ClusterAsset, NAME_None, RF_Transactional | RF_ArchetypeObject | RF_Public);

	// As the Add Cluster Node dialog: a host and a window at the next free place on it. Without a host, the Config editor's
	// cluster view creates host display data for the empty host when it refreshes, outside the transaction.
	NodeTemplate->Host = Host;
	NodeTemplate->WindowRect = NextNodeWindowRect(Host);

	return UE::DisplayClusterConfiguratorClusterUtils::AddClusterNodeToCluster(NodeTemplate, Cluster, Name);
}

UDisplayClusterConfigurationViewport* FDisplayClusterUndoRedoSpec::AddViewport(UDisplayClusterConfigurationClusterNode* ClusterNode, const FString& Name)
{
	UDisplayClusterConfigurationViewport* ViewportTemplate = NewObject<UDisplayClusterConfigurationViewport>(ClusterAsset, NAME_None, RF_Transactional | RF_ArchetypeObject | RF_Public);

	// As the Add Viewport dialog: a region that fits the node's window.
	ViewportTemplate->Region = NextViewportRegion(ClusterNode);

	return UE::DisplayClusterConfiguratorClusterUtils::AddViewportToClusterNode(ViewportTemplate, ClusterNode, Name);
}

UDisplayClusterConfigurationClusterNode* FDisplayClusterUndoRedoSpec::FindClusterNode(const FString& NodeKey) const
{
	const TObjectPtr<UDisplayClusterConfigurationClusterNode>* ClusterNode = Cluster ? Cluster->Nodes.Find(NodeKey) : nullptr;
	return ClusterNode ? ClusterNode->Get() : nullptr;
}

UDisplayClusterConfigurationViewport* FDisplayClusterUndoRedoSpec::FindViewport(const FString& NodeKey, const FString& ViewportKey) const
{
	const UDisplayClusterConfigurationClusterNode* ClusterNode = FindClusterNode(NodeKey);
	const TObjectPtr<UDisplayClusterConfigurationViewport>* Viewport = ClusterNode ? ClusterNode->Viewports.Find(ViewportKey) : nullptr;
	return Viewport ? Viewport->Get() : nullptr;
}

void FDisplayClusterUndoRedoSpec::RefreshLevelInstances()
{
	if (ClusterAsset)
	{
		FBlueprintEditorUtils::PostEditChangeBlueprintActors(ClusterAsset);
	}
}

void FDisplayClusterUndoRedoSpec::CompileConfig()
{
	if (!ClusterAsset)
	{
		return;
	}

	FKismetEditorUtilities::CompileBlueprint(ClusterAsset);
	FindLevelInstance();
}

void FDisplayClusterUndoRedoSpec::FindLevelInstance()
{
	if (!World || !ClusterAsset)
	{
		return;
	}

	RootActor = nullptr;
	for (TActorIterator<ADisplayClusterRootActor> It(World); It; ++It)
	{
		if (It->GetClass() == ClusterAsset->GetGeneratedClass())
		{
			RootActor = *It;
			break;
		}
	}

	TestNotNull(TEXT("Level instance"), RootActor);
}

bool FDisplayClusterUndoRedoSpec::OpenConfigEditor()
{
	UAssetEditorSubsystem* AssetEditors = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	if (!AssetEditors || !ClusterAsset)
	{
		return false;
	}

	bEditorOpen = AssetEditors->OpenEditorForAsset(ClusterAsset, EToolkitMode::Standalone, TSharedPtr<IToolkitHost>(), /*bShowProgressWindow*/ false);
	return bEditorOpen && AssetEditors->FindEditorForAsset(ClusterAsset, /*bFocusIfOpen*/ false) != nullptr;
}

void FDisplayClusterUndoRedoSpec::CloseConfigEditor()
{
	if (bEditorOpen && GEditor && ClusterAsset)
	{
		GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->CloseAllEditorsForAsset(ClusterAsset);
	}

	bEditorOpen = false;
}

void FDisplayClusterUndoRedoSpec::SetCollectGarbageEveryFrame(bool bEnable)
{
	IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("gc.CollectGarbageEveryFrame"));
	if (!CVar)
	{
		return;
	}

	if (bEnable)
	{
		if (SavedCollectGarbageEveryFrame == INDEX_NONE)
		{
			SavedCollectGarbageEveryFrame = CVar->GetInt();
		}

		CVar->Set(1, ECVF_SetByCode);
	}
	else if (SavedCollectGarbageEveryFrame != INDEX_NONE)
	{
		CVar->Set(SavedCollectGarbageEveryFrame, ECVF_SetByCode);
		SavedCollectGarbageEveryFrame = INDEX_NONE;
	}
}

FString FDisplayClusterUndoRedoSpec::ExportConfig() const
{
	if (!ClusterAsset)
	{
		return FString();
	}

	// Fills in the asset path and the scene section from the components, as the Blueprint does before it is saved or
	// exported. Without it a freshly created asset exports an empty asset path and a loaded one exports its path.
	ClusterAsset->PrepareConfigForExport();

	FString Json;
	const UDisplayClusterConfigurationData* Config = ClusterAsset->GetOrLoadConfig();
	if (!Config || !IDisplayClusterConfiguration::Get().ConfigAsString(Config, Json))
	{
		return FString();
	}

	return Json;
}

void FDisplayClusterUndoRedoSpec::CheckExportsEqual(const FString& What, const FString& Expected, const FString& Actual)
{
	if (!TestFalse(FString::Printf(TEXT("%s: the export is empty"), *What), Expected.IsEmpty() || Actual.IsEmpty()))
	{
		return;
	}

	if (Expected == Actual)
	{
		return;
	}

	TArray<FString> ExpectedLines;
	TArray<FString> ActualLines;
	Expected.ParseIntoArrayLines(ExpectedLines, /*bCullEmpty*/ false);
	Actual.ParseIntoArrayLines(ActualLines, /*bCullEmpty*/ false);

	int32 Line = 0;
	while (Line < ExpectedLines.Num() && Line < ActualLines.Num() && ExpectedLines[Line] == ActualLines[Line])
	{
		++Line;
	}

	const FString Directory = FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("DisplayClusterUndoRedo");
	const FString BaseName = FPaths::MakeValidFileName(What);
	FFileHelper::SaveStringToFile(Expected, *(Directory / BaseName + TEXT(".expected.ndisplay")));
	FFileHelper::SaveStringToFile(Actual, *(Directory / BaseName + TEXT(".actual.ndisplay")));

	AddError(FString::Printf(TEXT("%s: the exported config differs at line %d. Expected '%s', got '%s'. Both exports are in %s."),
		*What, Line + 1,
		ExpectedLines.IsValidIndex(Line) ? *ExpectedLines[Line] : TEXT("<end>"),
		ActualLines.IsValidIndex(Line) ? *ActualLines[Line] : TEXT("<end>"),
		*Directory));
}

bool FDisplayClusterUndoRedoSpec::SaveAndReloadConfig()
{
	if (!ClusterAsset || !GEditor)
	{
		return false;
	}

	UPackage* Package = ClusterAsset->GetPackage();
	const FString AssetPath = ClusterAsset->GetPathName();
	const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
	SavedPackageFilename = Filename;

	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	SaveArgs.SaveFlags = SAVE_NoError;
	SaveArgs.Error = GWarn;
	if (!TestTrue(TEXT("Config asset saved"), UPackage::SavePackage(Package, ClusterAsset, *Filename, SaveArgs)))
	{
		return false;
	}

	// CreateDisplayClusterAsset() rooted the asset and its package. The reload replaces both, so the replacements are rooted
	// instead, which keeps the cleanup the same.
	ClusterAsset->RemoveFromRoot();
	Package->RemoveFromRoot();
	CloseConfigEditor();

	FText ErrorMessage;
	if (!TestTrue(TEXT("Config package reloaded"), UPackageTools::ReloadPackages({ Package }, ErrorMessage, EReloadPackagesInteractionMode::AssumePositive)))
	{
		AddError(ErrorMessage.ToString());
		return false;
	}

	ClusterAsset = FindObject<UDisplayClusterBlueprint>(nullptr, *AssetPath);
	if (!TestNotNull(TEXT("Config asset after reload"), ClusterAsset))
	{
		return false;
	}

	ClusterAsset->AddToRoot();
	ClusterAsset->GetPackage()->AddToRoot();

	UDisplayClusterConfigurationData* Config = ClusterAsset->GetOrLoadConfig();
	Cluster = Config ? Config->Cluster.Get() : nullptr;
	FindLevelInstance();

	return TestNotNull(TEXT("Cluster after reload"), Cluster);
}

void FDisplayClusterUndoRedoSpec::DeleteSavedPackageFile()
{
	if (SavedPackageFilename.IsEmpty())
	{
		return;
	}

	IFileManager::Get().Delete(*SavedPackageFilename, /*bRequireExists*/ false, /*bEvenReadOnly*/ true);
	SavedPackageFilename.Reset();
}

UE::DisplayCluster::UndoRedoTest::FClusterState FDisplayClusterUndoRedoSpec::CaptureState() const
{
	using namespace UE::DisplayCluster::UndoRedoTest;

	FClusterState State;
	if (!Cluster)
	{
		return State;
	}

	State.PrimaryNodeId = Cluster->PrimaryNode.Id;

	for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& NodePair : Cluster->Nodes)
	{
		UDisplayClusterConfigurationClusterNode* ClusterNode = NodePair.Value.Get();
		FMapEntry& NodeEntry = State.Nodes.Add_GetRef({ Cluster, NodePair.Key, ClusterNode });

		if (ClusterNode)
		{
			NodeEntry.Host = ClusterNode->Host;
			NodeEntry.WindowRect = ClusterNode->WindowRect;

			for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationViewport>>& ViewportPair : ClusterNode->Viewports)
			{
				FMapEntry& ViewportEntry = State.Viewports.Add_GetRef({ ClusterNode, ViewportPair.Key, ViewportPair.Value.Get(), NodePair.Key });
				if (const UDisplayClusterConfigurationViewport* Viewport = ViewportPair.Value.Get())
				{
					ViewportEntry.Region = Viewport->Region;
				}
			}
		}
	}

	for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationHostDisplayData>>& HostPair : Cluster->HostDisplayData)
	{
		State.HostDisplayData.Add({ Cluster, HostPair.Key, HostPair.Value.Get() });
	}

	return State;
}

void FDisplayClusterUndoRedoSpec::RunUndoRedoCycles(const TArray<UE::DisplayCluster::UndoRedoTest::FOperation>& Operations, TFunction<void()> BeforeUndo)
{
	for (const TFunction<bool()>& Step : BuildUndoRedoCycleSteps(Operations, BeforeUndo))
	{
		if (!Step())
		{
			return;
		}
	}
}

void FDisplayClusterUndoRedoSpec::RunUndoRedoCyclesOnTicks(const TArray<UE::DisplayCluster::UndoRedoTest::FOperation>& Operations, const FDoneDelegate& Done)
{
	RunStepsOnTicks(BuildUndoRedoCycleSteps(Operations, nullptr), Done);
}

TArray<TFunction<bool()>> FDisplayClusterUndoRedoSpec::BuildUndoRedoCycleSteps(const TArray<UE::DisplayCluster::UndoRedoTest::FOperation>& Operations, TFunction<void()> BeforeUndo)
{
	using namespace UE::DisplayCluster::UndoRedoTest;

	TArray<TFunction<bool()>> Steps;
	if (!Cluster || !GEditor)
	{
		return Steps;
	}

	Steps.Add([this]()
	{
		CycleStates.Reset();
		CycleInitialQueueLength = GEditor->Trans->GetQueueLength();
		CycleStates.Add(CaptureState());
		CheckState(TEXT("Initial state"), CycleStates, 0);
		return true;
	});

	for (const FOperation& Operation : Operations)
	{
		Steps.Add([this, Operation]()
		{
			bool bSucceeded = false;
			{
				const FScopedTransaction Transaction(FText::FromString(Operation.Name));
				bSucceeded = Operation.Execute();
				RefreshLevelInstances();
			}

			if (!TestTrue(FString::Printf(TEXT("'%s' succeeded"), *Operation.Name), bSucceeded))
			{
				return false;
			}

			CycleStates.Add(CaptureState());
			CheckState(Operation.Name, CycleStates, CycleStates.Num() - 1);
			return true;
		});
	}

	const int32 NumOperations = Operations.Num();
	Steps.Add([this, NumOperations]()
	{
		return TestEqual(TEXT("One undo entry per operation"), GEditor->Trans->GetQueueLength(), CycleInitialQueueLength + NumOperations);
	});

	if (BeforeUndo)
	{
		Steps.Add([this, BeforeUndo]()
		{
			BeforeUndo();
			CheckState(TEXT("Before the first undo"), CycleStates, CycleStates.Num() - 1);
			return true;
		});
	}

	// No refresh of the level instances after undo or redo: the editor does not run one. A level instance is restored by its
	// own records and by its PostEditUndo, which reruns its construction script with GIsTransacting set, so the checks see what
	// undo and redo leave.
	for (int32 Cycle = 1; Cycle <= NumUndoRedoCycles; ++Cycle)
	{
		for (int32 Index = NumOperations - 1; Index >= 0; --Index)
		{
			const FString Step = FString::Printf(TEXT("Cycle %d, undo '%s'"), Cycle, *Operations[Index].Name);
			Steps.Add([this, Step, Index]()
			{
				if (!TestTrue(Step, GEditor->UndoTransaction()))
				{
					return false;
				}

				CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
				CheckState(Step, CycleStates, Index);
				return true;
			});
		}

		for (int32 Index = 0; Index < NumOperations; ++Index)
		{
			const FString Step = FString::Printf(TEXT("Cycle %d, redo '%s'"), Cycle, *Operations[Index].Name);
			Steps.Add([this, Step, Index]()
			{
				if (!TestTrue(Step, GEditor->RedoTransaction()))
				{
					return false;
				}

				CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
				CheckState(Step, CycleStates, Index + 1);
				return true;
			});
		}
	}

	return Steps;
}

void FDisplayClusterUndoRedoSpec::RunStepsOnTicks(TArray<TFunction<bool()>>&& Steps, const FDoneDelegate& Done)
{
	PendingSteps = MoveTemp(Steps);
	RunNextStepOnTick(Done, ++TickRunId);
}

void FDisplayClusterUndoRedoSpec::RunNextStepOnTick(const FDoneDelegate& Done, int32 RunId)
{
	if (RunId != TickRunId)
	{
		// AfterEach stopped the run, for example after a timeout; the test is over.
		return;
	}

	if (PendingSteps.IsEmpty() || !GEditor)
	{
		PendingSteps.Reset();
		Done.Execute();
		return;
	}

	GEditor->GetTimerManager()->SetTimerForNextTick([this, Done, RunId]()
	{
		if (RunId != TickRunId)
		{
			return;
		}

		TFunction<bool()> Step = MoveTemp(PendingSteps[0]);
		PendingSteps.RemoveAt(0);
		if (!Step())
		{
			PendingSteps.Reset();
		}

		RunNextStepOnTick(Done, RunId);
	});
}

void FDisplayClusterUndoRedoSpec::CheckState(const FString& Step, const TArray<UE::DisplayCluster::UndoRedoTest::FClusterState>& States, int32 StateIndex)
{
	using namespace UE::DisplayCluster::UndoRedoTest;

	const FClusterState& Expected = States[StateIndex];

	const UDisplayClusterConfigurationData* Config = ClusterAsset ? ClusterAsset->GetOrLoadConfig() : nullptr;
	if (!TestTrue(FString::Printf(TEXT("%s: the config has the same cluster"), *Step), Config && Config->Cluster == Cluster))
	{
		return;
	}

	TestEqual(FString::Printf(TEXT("%s: primary node"), *Step), *Cluster->PrimaryNode.Id, *Expected.PrimaryNodeId);

	TSet<TWeakObjectPtr<UObject>> ObjectsInMaps;

	// The map must hold the recorded object, in the recorded outer and named after its key. It must not be transient, or
	// saving the config would drop it.
	auto CheckEntry = [this, &Step, &ObjectsInMaps](const TCHAR* What, const FMapEntry& Entry, const UObject* Actual, bool bHasKey)
	{
		ObjectsInMaps.Add(Entry.Value);

		const UObject* Object = Entry.Value.Get();
		if (!TestNotNull(FString::Printf(TEXT("%s: %s '%s' is alive"), *Step, What, *Entry.Key), Object)
			|| !TestTrue(FString::Printf(TEXT("%s: %s '%s' is in the map"), *Step, What, *Entry.Key), bHasKey))
		{
			return;
		}

		TestTrue(FString::Printf(TEXT("%s: %s '%s' is the recorded object, not %s"), *Step, What, *Entry.Key, *GetPathNameSafe(Actual)), Actual == Object);
		TestTrue(FString::Printf(TEXT("%s: %s '%s' is in its recorded outer, not %s"), *Step, What, *Entry.Key, *GetPathNameSafe(Object->GetOuter())), Object->GetOuter() == Entry.Owner.Get());
		TestEqual(FString::Printf(TEXT("%s: %s '%s' object name"), *Step, What, *Entry.Key), *Object->GetName(), *Entry.Key);
		TestFalse(FString::Printf(TEXT("%s: %s '%s' is transient"), *Step, What, *Entry.Key), Object->HasAnyFlags(RF_Transient));
	};

	TestEqual(FString::Printf(TEXT("%s: number of cluster nodes"), *Step), Cluster->Nodes.Num(), Expected.Nodes.Num());
	for (const FMapEntry& Entry : Expected.Nodes)
	{
		const TObjectPtr<UDisplayClusterConfigurationClusterNode>* Value = Cluster->Nodes.Find(Entry.Key);
		CheckEntry(TEXT("cluster node"), Entry, Value ? Value->Get() : nullptr, Value != nullptr);

		if (const UDisplayClusterConfigurationClusterNode* ClusterNode = Cast<UDisplayClusterConfigurationClusterNode>(Entry.Value.Get()))
		{
			// A record that loaded into the wrong object leaves the right object in the map with another node's properties.
			TestEqual(FString::Printf(TEXT("%s: cluster node '%s' host"), *Step, *Entry.Key), *ClusterNode->Host, *Entry.Host);
			TestTrue(FString::Printf(TEXT("%s: cluster node '%s' window %s is the recorded %s"), *Step, *Entry.Key, *RectToString(ClusterNode->WindowRect), *RectToString(Entry.WindowRect)),
				SameRect(ClusterNode->WindowRect, Entry.WindowRect));

			const int32 NumViewports = static_cast<int32>(Algo::CountIf(Expected.Viewports, [ClusterNode](const FMapEntry& Viewport) { return Viewport.Owner.Get() == ClusterNode; }));
			TestEqual(FString::Printf(TEXT("%s: number of viewports in '%s'"), *Step, *Entry.Key), ClusterNode->Viewports.Num(), NumViewports);
		}
	}

	for (const FMapEntry& Entry : Expected.Viewports)
	{
		const UDisplayClusterConfigurationClusterNode* ClusterNode = Cast<UDisplayClusterConfigurationClusterNode>(Entry.Owner.Get());
		const TObjectPtr<UDisplayClusterConfigurationViewport>* Value = ClusterNode ? ClusterNode->Viewports.Find(Entry.Key) : nullptr;
		CheckEntry(TEXT("viewport"), Entry, Value ? Value->Get() : nullptr, Value != nullptr);

		if (const UDisplayClusterConfigurationViewport* Viewport = Cast<UDisplayClusterConfigurationViewport>(Entry.Value.Get()))
		{
			TestTrue(FString::Printf(TEXT("%s: viewport '%s' region %s is the recorded %s"), *Step, *Entry.Key, *RectToString(Viewport->Region), *RectToString(Entry.Region)),
				SameRect(Viewport->Region, Entry.Region));
		}
	}

	TestEqual(FString::Printf(TEXT("%s: number of hosts"), *Step), Cluster->HostDisplayData.Num(), Expected.HostDisplayData.Num());
	for (const FMapEntry& Entry : Expected.HostDisplayData)
	{
		const TObjectPtr<UDisplayClusterConfigurationHostDisplayData>* Value = Cluster->HostDisplayData.Find(Entry.Key);
		TestTrue(FString::Printf(TEXT("%s: host display data '%s' is the recorded object"), *Step, *Entry.Key), Entry.Value.IsValid() && Value && Value->Get() == Entry.Value.Get());
	}

	// Objects that were in the maps in an earlier state and are not now were removed or replaced. They must stay alive for
	// undo, and out of the cluster. Those the configurator parked in the transient package must still be transient: the
	// configurator flags them, and on redo the identity tracker puts the flag back. Viewports inside a parked node move with
	// it and are not flagged themselves.
	TSet<TWeakObjectPtr<UObject>> RemovedObjects;
	TSet<UObject*> ClusterNodes;
	for (int32 EarlierIndex = 0; EarlierIndex <= StateIndex; ++EarlierIndex)
	{
		for (const TArray<FMapEntry>* Entries : { &States[EarlierIndex].Nodes, &States[EarlierIndex].Viewports })
		{
			for (const FMapEntry& Entry : *Entries)
			{
				if (Entries == &States[EarlierIndex].Nodes && Entry.Value.IsValid())
				{
					ClusterNodes.Add(Entry.Value.Get());
				}

				if (ObjectsInMaps.Contains(Entry.Value) || RemovedObjects.Contains(Entry.Value))
				{
					continue;
				}

				RemovedObjects.Add(Entry.Value);

				const UObject* Object = Entry.Value.Get();
				if (!TestNotNull(FString::Printf(TEXT("%s: removed object '%s' is alive"), *Step, *Entry.Key), Object))
				{
					continue;
				}

				TestFalse(FString::Printf(TEXT("%s: removed object '%s' is in the cluster"), *Step, *Object->GetPathName()), Object->IsIn(Cluster));

				if (Object->GetOuter() == GetTransientPackage())
				{
					TestTrue(FString::Printf(TEXT("%s: removed object '%s' is transient"), *Step, *Object->GetPathName()), Object->HasAnyFlags(RF_Transient));
				}
			}
		}
	}

	// Objects that first appear in a later state were created by a step that is undone now. They must not stay in the cluster
	// alive, where they would hold a name and catch records that find their objects by name. Either they are moved out of the
	// cluster or undo marks them as garbage.
	for (int32 LaterIndex = StateIndex + 1; LaterIndex < States.Num(); ++LaterIndex)
	{
		for (const TArray<FMapEntry>* Entries : { &States[LaterIndex].Nodes, &States[LaterIndex].Viewports })
		{
			for (const FMapEntry& Entry : *Entries)
			{
				if (ObjectsInMaps.Contains(Entry.Value) || RemovedObjects.Contains(Entry.Value))
				{
					continue;
				}

				if (const UObject* Object = Entry.Value.Get())
				{
					TestFalse(FString::Printf(TEXT("%s: object '%s' created by a later step is in the cluster"), *Step, *Object->GetPathName()), Object->IsIn(Cluster));
				}
			}
		}
	}

	// A second object with the same outer and name is what trips the transaction buffer's name collision assert.
	CheckUniqueNames(Step, Cluster, /*bConfigObjectsOnly*/ false);
	for (UObject* ClusterNode : ClusterNodes)
	{
		CheckUniqueNames(Step, ClusterNode, /*bConfigObjectsOnly*/ false);
	}
	CheckUniqueNames(Step, GetTransientPackage(), /*bConfigObjectsOnly*/ true);

	CheckGeometry(Step);
	CheckLevelInstance(Step, Expected);
}

void FDisplayClusterUndoRedoSpec::CheckGeometry(const FString& Step)
{
	using namespace UE::DisplayCluster::UndoRedoTest;

	for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationClusterNode>>& NodePair : Cluster->Nodes)
	{
		// A missing node is reported by CheckState.
		const UDisplayClusterConfigurationClusterNode* ClusterNode = NodePair.Value.Get();
		if (!IsValid(ClusterNode))
		{
			continue;
		}

		const FDisplayClusterConfigurationRectangle& Window = ClusterNode->WindowRect;
		TestTrue(FString::Printf(TEXT("%s: cluster node '%s' window %s has a size and a non-negative position"), *Step, *NodePair.Key, *RectToString(Window)),
			Window.W > 0 && Window.H > 0 && Window.X >= 0 && Window.Y >= 0);

		const UDisplayClusterConfigurationHostDisplayData* HostData = Cluster->HostDisplayData.FindRef(ClusterNode->Host);
		if (TestTrue(FString::Printf(TEXT("%s: cluster node '%s' has host display data for its host '%s'"), *Step, *NodePair.Key, *ClusterNode->Host), !ClusterNode->Host.IsEmpty() && IsValid(HostData)))
		{
			const FVector2D& Resolution = HostData->HostResolution;
			TestTrue(FString::Printf(TEXT("%s: host '%s' resolution %.0fx%.0f has a size"), *Step, *ClusterNode->Host, Resolution.X, Resolution.Y),
				Resolution.X > 0 && Resolution.Y > 0);
			TestTrue(FString::Printf(TEXT("%s: cluster node '%s' window %s fits in host '%s' resolution %.0fx%.0f"), *Step, *NodePair.Key, *RectToString(Window), *ClusterNode->Host, Resolution.X, Resolution.Y),
				Window.X + Window.W <= Resolution.X && Window.Y + Window.H <= Resolution.Y);
		}

		for (const TPair<FString, TObjectPtr<UDisplayClusterConfigurationViewport>>& ViewportPair : ClusterNode->Viewports)
		{
			const UDisplayClusterConfigurationViewport* Viewport = ViewportPair.Value.Get();
			if (!IsValid(Viewport))
			{
				continue;
			}

			const FDisplayClusterConfigurationRectangle& Region = Viewport->Region;
			TestTrue(FString::Printf(TEXT("%s: viewport '%s' region %s has a size and a non-negative position"), *Step, *ViewportPair.Key, *RectToString(Region)),
				Region.W > 0 && Region.H > 0 && Region.X >= 0 && Region.Y >= 0);
			TestTrue(FString::Printf(TEXT("%s: viewport '%s' region %s fits in the window %s of '%s'"), *Step, *ViewportPair.Key, *RectToString(Region), *RectToString(Window), *NodePair.Key),
				Region.X + Region.W <= Window.W && Region.Y + Region.H <= Window.H);
		}
	}
}

void FDisplayClusterUndoRedoSpec::CheckUniqueNames(const FString& Step, UObject* Outer, bool bConfigObjectsOnly)
{
	TArray<UObject*> Children;
	GetObjectsWithOuter(Outer, Children, EGetObjectsFlags::None);

	TMap<FName, const UObject*> ChildrenByName;
	for (const UObject* Child : Children)
	{
		if (bConfigObjectsOnly && !Child->IsA<UDisplayClusterConfigurationClusterNode>() && !Child->IsA<UDisplayClusterConfigurationViewport>())
		{
			continue;
		}

		if (const UObject* const* Other = ChildrenByName.Find(Child->GetFName()))
		{
			AddError(FString::Printf(TEXT("%s: %s (%p) and %s (%p) have the same outer and name."), *Step, *Child->GetFullName(), Child, *(*Other)->GetFullName(), *Other));
		}
		else
		{
			ChildrenByName.Add(Child->GetFName(), Child);
		}
	}
}

void FDisplayClusterUndoRedoSpec::CheckLevelInstance(const FString& Step, const UE::DisplayCluster::UndoRedoTest::FClusterState& Expected)
{
	using namespace UE::DisplayCluster::UndoRedoTest;

	if (!RootActor)
	{
		return;
	}

	const UDisplayClusterConfigurationData* InstanceConfig = RootActor->GetConfigData();
	const UDisplayClusterConfigurationCluster* InstanceCluster = InstanceConfig ? InstanceConfig->Cluster.Get() : nullptr;

	// The null test is redundant with TestNotNull(), but static analysis cannot see through it and reports C6011 on the
	// dereferences below without it.
	if (!TestNotNull(FString::Printf(TEXT("%s: level instance cluster"), *Step), InstanceCluster) || !InstanceCluster)
	{
		return;
	}

	TestEqual(FString::Printf(TEXT("%s: number of cluster nodes in the level instance"), *Step), InstanceCluster->Nodes.Num(), Expected.Nodes.Num());
	for (const FMapEntry& Entry : Expected.Nodes)
	{
		const TObjectPtr<UDisplayClusterConfigurationClusterNode>* InstanceNode = InstanceCluster->Nodes.Find(Entry.Key);
		const UObject* Archetype = InstanceNode && IsValid(*InstanceNode) ? (*InstanceNode)->GetArchetype() : nullptr;
		TestTrue(FString::Printf(TEXT("%s: level instance node '%s' is made from the config node, not %s"), *Step, *Entry.Key, *GetPathNameSafe(Archetype)),
			Archetype && Archetype == Entry.Value.Get());

		if (InstanceNode && IsValid(*InstanceNode))
		{
			const int32 NumViewports = static_cast<int32>(Algo::CountIf(Expected.Viewports, [&Entry](const FMapEntry& Viewport) { return Viewport.OwnerKey == Entry.Key; }));
			TestEqual(FString::Printf(TEXT("%s: number of viewports in level instance node '%s'"), *Step, *Entry.Key), (*InstanceNode)->Viewports.Num(), NumViewports);

			// Propagation carries the geometry.
			TestTrue(FString::Printf(TEXT("%s: level instance node '%s' window %s is the config's %s"), *Step, *Entry.Key, *RectToString((*InstanceNode)->WindowRect), *RectToString(Entry.WindowRect)),
				SameRect((*InstanceNode)->WindowRect, Entry.WindowRect));
		}
	}

	for (const FMapEntry& Entry : Expected.Viewports)
	{
		const TObjectPtr<UDisplayClusterConfigurationClusterNode>* InstanceNode = InstanceCluster->Nodes.Find(Entry.OwnerKey);
		const TObjectPtr<UDisplayClusterConfigurationViewport>* InstanceViewport = InstanceNode && IsValid(*InstanceNode) ? (*InstanceNode)->Viewports.Find(Entry.Key) : nullptr;
		const UObject* Archetype = InstanceViewport && IsValid(*InstanceViewport) ? (*InstanceViewport)->GetArchetype() : nullptr;
		TestTrue(FString::Printf(TEXT("%s: level instance viewport '%s' is made from the config viewport, not %s"), *Step, *Entry.Key, *GetPathNameSafe(Archetype)),
			Archetype && Archetype == Entry.Value.Get());

		if (InstanceViewport && IsValid(*InstanceViewport))
		{
			TestTrue(FString::Printf(TEXT("%s: level instance viewport '%s' region %s is the config's %s"), *Step, *Entry.Key, *RectToString((*InstanceViewport)->Region), *RectToString(Entry.Region)),
				SameRect((*InstanceViewport)->Region, Entry.Region));
		}
	}
}

void FDisplayClusterUndoRedoSpec::CleanUpClusterAsset()
{
	if (!ClusterAsset)
	{
		return;
	}

	const FWeakObjectPtr GeneratedClass(ClusterAsset->GetGeneratedClass());

	// CreateDisplayClusterAsset() announces the asset to the asset registry, so the Blueprint action database (once the editor
	// has built it) adds variable spawners that hold the skeleton class and, through it, the generated class. Announce the
	// deletion too, so the database lets go of them.
	FAssetRegistryModule::AssetDeleted(ClusterAsset);

	DisplayClusterTestUtils::CleanUpAssetAndPackage(ClusterAsset);
	ClusterAsset = nullptr;

	// Every test creates the same asset again. A generated class that survives the cleanup breaks that compilation
	// (reinstancing ensure in MoveCDOToNewClass), so report what still references it.
	if (UObject* SurvivingClass = GeneratedClass.GetEvenIfUnreachable())
	{
		AddInfo(FString::Printf(TEXT("Generated class %s survived the cleanup. Reference chain follows in the log."), *SurvivingClass->GetPathName()));
		FReferenceChainSearch ReferenceChainSearch(SurvivingClass, EReferenceChainSearchMode::Shortest | EReferenceChainSearchMode::PrintResults);
	}
}

void FDisplayClusterUndoRedoSpec::RegisterTickedTests()
{
	using namespace UE::DisplayCluster::UndoRedoTest;

	LatentIt("should restore the config after a sequence of operations that reuse names", TickedCaseTimeout, [this](const FDoneDelegate& Done)
	{
		RunUndoRedoCyclesOnTicks(OperationsReuseNames(), Done);
	});

	LatentIt("should restore a renamed cluster node and a node added with its old name", TickedCaseTimeout, [this](const FDoneDelegate& Done)
	{
		RunUndoRedoCyclesOnTicks(OperationsRenameThenAddOldName(), Done);
	});

	LatentIt("should restore every cluster node of a removed host", TickedCaseTimeout, [this](const FDoneDelegate& Done)
	{
		RunUndoRedoCyclesOnTicks(OperationsRemoveHostA(), Done);
	});

	LatentIt("should undo and redo a cluster node added with its viewport in one transaction", TickedCaseTimeout, [this](const FDoneDelegate& Done)
	{
		RunUndoRedoCyclesOnTicks(OperationsAddNodeWithViewport(), Done);
	});

	LatentIt("should restore a viewport that was created, renamed and dropped in turn", TickedCaseTimeout, [this](const FDoneDelegate& Done)
	{
		RunUndoRedoCyclesOnTicks(OperationsCreateRenameDropViewport(), Done);
	});
}

TArray<UE::DisplayCluster::UndoRedoTest::FOperation> FDisplayClusterUndoRedoSpec::OperationsReuseNames()
{
	using namespace UE::DisplayCluster::UndoRedoTest;

	// Each step parks or replaces objects whose names a later step reuses: NodeA replaces Node_1, the viewport dropped out
	// of NodeA is replaced again on Node_2, the primary node moves to Node_2, which is then removed, and Node_3 is finally
	// renamed to Node_1, the name of the original node that undo has to bring back.
	return {
		{ TEXT("Rename Node_1 to NodeA"), [this]() { return UE::DisplayClusterConfiguratorClusterUtils::RenameClusterNode(FindClusterNode(TEXT("Node_1")), TEXT("NodeA")); } },
		{ TEXT("Drop VP_1 onto Node_2"), [this]()
		{
			return UE::DisplayClusterConfiguratorClusterUtils::AddViewportToClusterNode(FindViewport(TEXT("NodeA"), TEXT("VP_1")), FindClusterNode(TEXT("Node_2"))) != nullptr;
		} },
		{ TEXT("Set Node_2 as primary"), [this]() { return UE::DisplayClusterConfiguratorClusterUtils::SetClusterNodeAsPrimary(FindClusterNode(TEXT("Node_2"))); } },
		{ TEXT("Remove the primary node"), [this]() { return UE::DisplayClusterConfiguratorClusterUtils::RemoveClusterNodeFromCluster(FindClusterNode(Cluster->PrimaryNode.Id)); } },
		{ TEXT("Rename Node_3 to Node_1"), [this]() { return UE::DisplayClusterConfiguratorClusterUtils::RenameClusterNode(FindClusterNode(TEXT("Node_3")), TEXT("Node_1")); } }
	};
}

TArray<UE::DisplayCluster::UndoRedoTest::FOperation> FDisplayClusterUndoRedoSpec::OperationsRenameThenAddOldName()
{
	using namespace UE::DisplayCluster::UndoRedoTest;

	// The rename's records are keyed by Node_1's name path. Once the add is undone, nothing in the cluster may hold that
	// name, or undoing the rename would load the original node's state into the added node, which redo then brings back.
	return {
		{ TEXT("Rename Node_1 to NodeA"), [this]() { return UE::DisplayClusterConfiguratorClusterUtils::RenameClusterNode(FindClusterNode(TEXT("Node_1")), TEXT("NodeA")); } },
		{ TEXT("Add Node_1"), [this]() { return AddClusterNode(TEXT("Node_1")) != nullptr; } }
	};
}

TArray<UE::DisplayCluster::UndoRedoTest::FOperation> FDisplayClusterUndoRedoSpec::OperationsRemoveHostA()
{
	using namespace UE::DisplayCluster::UndoRedoTest;

	return {
		{ TEXT("Remove host A"), [this]() { return UE::DisplayClusterConfiguratorClusterUtils::RemoveHost(Cluster, HostA); } }
	};
}

TArray<UE::DisplayCluster::UndoRedoTest::FOperation> FDisplayClusterUndoRedoSpec::OperationsAddNodeWithViewport()
{
	using namespace UE::DisplayCluster::UndoRedoTest;

	return {
		{ TEXT("Add Node_4 with VP_4"), [this]()
		{
			UDisplayClusterConfigurationClusterNode* NewNode = AddClusterNode(TEXT("Node_4"));
			if (!NewNode)
			{
				return false;
			}

			// The Add Cluster Node dialog creates the viewport template in the new node, the size of its window.
			UDisplayClusterConfigurationViewport* ViewportTemplate = NewObject<UDisplayClusterConfigurationViewport>(NewNode, NAME_None, RF_Transactional | RF_ArchetypeObject | RF_Public);
			ViewportTemplate->Region = FDisplayClusterConfigurationRectangle(0, 0, NewNode->WindowRect.W, NewNode->WindowRect.H);
			return UE::DisplayClusterConfiguratorClusterUtils::AddViewportToClusterNode(ViewportTemplate, NewNode, TEXT("VP_4")) != nullptr;
		} }
	};
}

TArray<UE::DisplayCluster::UndoRedoTest::FOperation> FDisplayClusterUndoRedoSpec::OperationsCreateRenameDropViewport()
{
	using namespace UE::DisplayCluster::UndoRedoTest;

	// The three viewport operations on one object: each later step reuses what the earlier one created or renamed.
	return {
		{ TEXT("Add VP_4 to Node_1"), [this]() { return AddViewport(FindClusterNode(TEXT("Node_1")), TEXT("VP_4")) != nullptr; } },
		{ TEXT("Rename VP_4 to VP_A"), [this]() { return UE::DisplayClusterConfiguratorClusterUtils::RenameViewport(FindViewport(TEXT("Node_1"), TEXT("VP_4")), TEXT("VP_A")); } },
		{ TEXT("Drop VP_A onto Node_2"), [this]()
		{
			return UE::DisplayClusterConfiguratorClusterUtils::AddViewportToClusterNode(FindViewport(TEXT("Node_1"), TEXT("VP_A")), FindClusterNode(TEXT("Node_2"))) != nullptr;
		} }
	};
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
