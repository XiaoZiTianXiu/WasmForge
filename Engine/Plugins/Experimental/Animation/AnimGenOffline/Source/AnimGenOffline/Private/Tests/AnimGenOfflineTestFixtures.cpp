// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/AnimGenOfflineTestFixtures.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineActorTabMenu.h"
#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineEdMode.h"
#include "AnimGenOfflineFavoriteThumbnailLoader.h"
#include "AnimGenOfflineGenerationManager.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineSplineActor.h"
#include "AnimGenOfflineTargetPoseSampling.h"
#include "Channels/MovieSceneAudioTriggerChannel.h"
#include "Channels/MovieSceneChannel.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "CineSplineComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "ControlRig.h"
#include "ControlRigAssetReference.h"
#include "ControlRigRuntimeAsset.h"
#include "ControlRigEditorAsset.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMController.h"
#include "Units/Execution/RigUnit_BeginExecution.h"
#include "Units/Execution/RigUnit_InverseExecution.h"
#include "Curves/KeyHandle.h"
#include "IControlRigObjectBinding.h"
#include "EditMode/ControlRigEditMode.h"
#include "Framework/Commands/UIAction.h"
#include "Framework/MultiBox/MultiBox.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "EdMode.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "HAL/PlatformMemory.h"
#include "HAL/UnrealMemory.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "ToolMenu.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/AutomationTest.h"
#include "UObject/GarbageCollection.h"
#include "EditorModeManager.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Components/SceneComponent.h"
#include "UObject/UObjectGlobals.h"
#include "GameFramework/Actor.h"
#include "ISequencer.h"
#include "MVVM/Extensions/IOutlinerExtension.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "MVVM/ViewModels/ViewModel.h"
#include "SAnimGenOfflineKeyNavigationButtons.h"
#include "Layout/Children.h"
#include "MVVM/ViewModels/OutlinerColumns/OutlinerColumnTypes.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "MovieScene.h"
#include "MovieSceneFolder.h"
#include "MovieSceneSpawnableAnnotation.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyElements.h"
#include "ScopedTransaction.h"
#include "Sections/MovieScene3DAttachSection.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Sections/MovieSceneFloatSection.h"
#include "Selection.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "HAL/PlatformTime.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Tracks/MovieScene3DAttachTrack.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "UObject/ReferenceChainSearch.h"
#include "UObject/ObjectKey.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UObjectArray.h"

namespace UE::AnimGenOffline::Tests
{
	UBlueprint* CreateDefaultMeshBlueprint(USkeletalMesh& Mesh, FName FirstName, FName SecondName)
	{
		UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), GetTransientPackage(),
			MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), "DefaultMeshBlueprint"), BPTYPE_Normal,
			UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
		USimpleConstructionScript* ConstructionScript = Blueprint ? Blueprint->SimpleConstructionScript.Get() : nullptr;
		if (!Blueprint || !ConstructionScript)
		{
			return nullptr;
		}
		USCS_Node* RootNode = ConstructionScript->CreateNode(USceneComponent::StaticClass(), "CharacterRoot");
		if (!RootNode)
		{
			return nullptr;
		}
		ConstructionScript->AddNode(RootNode);
		const FName ComponentNames[] = {FirstName, SecondName};
		for (FName ComponentName : ComponentNames)
		{
			if (ComponentName.IsNone())
			{
				continue;
			}
			USCS_Node* MeshNode = ConstructionScript->CreateNode(USkeletalMeshComponent::StaticClass(), ComponentName);
			USkeletalMeshComponent* MeshTemplate = MeshNode ? Cast<USkeletalMeshComponent>(MeshNode->ComponentTemplate.Get()) : nullptr;
			if (!MeshNode || !MeshTemplate)
			{
				return nullptr;
			}
			MeshTemplate->SetSkeletalMeshAsset(&Mesh);
			RootNode->AddChildNode(MeshNode);
		}
		FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipGarbageCollection);
		return Blueprint->GeneratedClass ? Blueprint : nullptr;
	}

	namespace Private
	{
		FPlatformMemoryStats TestStartMemory;
		int32 NumTestStartObjects = 0;
		FString PreviousTestNamespace;
		bool bAssetPurgePending = false;

		void LogObjectClassChanges(bool bReportChanges)
		{
			if (!FParse::Param(FCommandLine::Get(), TEXT("AnimGenOfflineTestMemoryDetails")))
			{
				return;
			}
			static TMap<FName, int32> PreviousCounts;
			static TSet<FObjectKey> PreviousMenus;
			const bool bTraceReferences = FParse::Param(FCommandLine::Get(), TEXT("AnimGenOfflineTestMemoryReferences"));
			TSet<FObjectKey> CurrentMenus;
			TMap<FName, int32> NewMenuCounts;
			UObject* NewMenu = nullptr;
			TMap<FName, int32> Counts;
			for (TObjectIterator<UObject> Object; Object; ++Object)
			{
				const FName ClassName = Object->GetClass()->GetFName();
				++Counts.FindOrAdd(ClassName);
				if (bTraceReferences && ClassName == FName("ToolMenu"))
				{
					const FObjectKey Key(*Object);
					CurrentMenus.Add(Key);
					if (!PreviousMenus.Contains(Key))
					{
						const UToolMenu* Menu = Cast<UToolMenu>(*Object);
						if (Menu)
						{
							++NewMenuCounts.FindOrAdd(Menu->GetMenuName());
						}
						if (!NewMenu)
						{
							NewMenu = *Object;
						}
					}
				}
			}
			for (const TPair<FName, int32>& PreviousCount : PreviousCounts)
			{
				Counts.FindOrAdd(PreviousCount.Key);
			}
			if (bReportChanges)
			{
				for (const TPair<FName, int32>& Count : Counts)
				{
					const int32 Difference = Count.Value - PreviousCounts.FindRef(Count.Key);
					if (Difference != 0)
					{
						UE_LOGF(LogAnimGenOffline, Display, "Test object class: %ls Count=%d Change=%+d", *Count.Key.ToString(), Count.Value, Difference);
					}
				}
			}
			if (bReportChanges && bTraceReferences && NewMenu)
			{
				for (const TPair<FName, int32>& MenuCount : NewMenuCounts)
				{
					UE_LOGF(LogAnimGenOffline, Display, "Test surviving menu: %ls Count=%d", *MenuCount.Key.ToString(), MenuCount.Value);
				}
				const FReferenceChainSearch References(NewMenu, EReferenceChainSearchMode::Shortest | EReferenceChainSearchMode::PrintResults);
			}
			PreviousMenus = MoveTemp(CurrentMenus);
			if (bReportChanges && bTraceReferences)
			{
				for (TObjectIterator<ULevelSequence> Sequence; Sequence; ++Sequence)
				{
					const UPackage* Package = Sequence->GetPackage();
					if (Package && Package->GetName().StartsWith(TEXT("/Temp/AnimGenOfflineTests/")))
					{
						const FReferenceChainSearch References(*Sequence,
							EReferenceChainSearchMode::Shortest | EReferenceChainSearchMode::ExternalOnly | EReferenceChainSearchMode::PrintResults);
						break;
					}
				}
			}
			PreviousCounts = MoveTemp(Counts);
		}

		struct FReadinessPollState
		{
			int32 NumPolls = 0;
			double DeadlineTime = 0.0;
		};
	}

	TFunction<bool()> MakeReadinessPoll(TFunction<bool(int32 NumPolls)> Predicate, double DeadlineSeconds)
	{
		const TSharedRef<Private::FReadinessPollState> PollState = MakeShared<Private::FReadinessPollState>();
		return [Predicate = MoveTemp(Predicate), PollState, DeadlineSeconds]() -> bool
			{
				if (PollState->NumPolls == 0)
				{
					PollState->DeadlineTime = FPlatformTime::Seconds() + DeadlineSeconds;
				}
				++PollState->NumPolls;
				return Predicate(PollState->NumPolls) || FPlatformTime::Seconds() >= PollState->DeadlineTime;
			};
	}

	UControlRigRuntimeAsset* CreateRuntimeRigFixture(USkeletalMesh& Mesh, UObject* Outer)
	{
		const FControlRigAssetStrongReference Source(FSoftObjectPath(TestAssetPaths::MannequinBodyControlRig).TryLoad());
		const URigHierarchy* SourceHierarchy = Source.GetDefaultHierarchy();
		if (!Outer || !SourceHierarchy)
		{
			return nullptr;
		}
		const TStrongObjectPtr<UControlRigRuntimeAsset> RigGuard(NewObject<UControlRigRuntimeAsset>(Outer));
		UControlRigRuntimeAsset* Rig = RigGuard.Get();
		if (!Rig)
		{
			return nullptr;
		}
		Rig->Initialize(UControlRigEditorAsset::StaticClass());
		URigHierarchy* Hierarchy = NewObject<URigHierarchy>(Rig);
		if (!Hierarchy)
		{
			return nullptr;
		}
		Hierarchy->CopyHierarchy(SourceHierarchy);
		Rig->SetHierarchy(Hierarchy);
		Rig->SetPreviewSkeletalMesh(&Mesh);
		Rig->GetSourceHierarchyImport() = &Mesh;
		UControlRigEditorAsset* EditorAsset = Cast<UControlRigEditorAsset>(Rig->GetEditorAsset());
		if (!EditorAsset)
		{
			return nullptr;
		}
		FRigVMClient* Client = EditorAsset->URigVMEditorAsset::GetRigVMClient();
		if (!Client)
		{
			return nullptr;
		}
		URigVMController* Controller = EditorAsset->GetOrCreateController();
		if (!Controller)
		{
			const URigVMGraph* Graph = Client->AddModel(TEXT("RigVMGraph"), false);
			Controller = Graph ? Client->GetOrCreateController(Graph) : nullptr;
		}
		if (!Controller)
		{
			return nullptr;
		}
		if (!Controller->AddUnitNode(FRigUnit_BeginExecution::StaticStruct(), FRigUnit::GetMethodName(), FVector2D::ZeroVector, FString(), false) ||
			!Controller->AddUnitNode(FRigUnit_InverseExecution::StaticStruct(), FRigUnit::GetMethodName(), FVector2D(0.0, 200.0), FString(), false))
		{
			return nullptr;
		}
		EditorAsset->RecompileVM();
		return Rig;
	}

	FStringView GetTestPluginNamespace(FStringView TestPath)
	{
		const FStringView HierarchyPrefix = TEXT("Animation.AnimGenOffline.");
		const bool bGroupedTest = TestPath.StartsWith(HierarchyPrefix, ESearchCase::CaseSensitive);
		if (bGroupedTest)
		{
			TestPath = TestPath.RightChop(HierarchyPrefix.Len());
		}
		int32 NamespaceEnd = INDEX_NONE;
		TestPath.FindChar(TEXT('.'), NamespaceEnd);
		const FStringView TestNamespace = NamespaceEnd == INDEX_NONE ? TestPath : TestPath.Left(NamespaceEnd);
		if (bGroupedTest && TestNamespace == TEXT("Core"))
		{
			return TEXT("AnimGenOffline");
		}
		return TestNamespace;
	}

	bool IsUnattendedTestEditor()
	{
		static const bool bUnattendedLaunch = FParse::Param(FCommandLine::Get(), TEXT("unattended"));
		return bUnattendedLaunch;
	}

	void BeginTestMemoryTracking()
	{
		const FString TestPath = FAutomationTestFramework::Get().GetCurrentTestFullPath();
		const FString TestNamespace(GetTestPluginNamespace(TestPath));
		if (IsUnattendedTestEditor() && Private::PreviousTestNamespace != TestNamespace)
		{
			Private::bAssetPurgePending = true;
		}
		Private::PreviousTestNamespace = TestNamespace;
		if (Private::bAssetPurgePending && ReleaseTestMemory(true))
		{
			Private::bAssetPurgePending = false;
		}
		Private::TestStartMemory = FPlatformMemory::GetStats();
		Private::NumTestStartObjects = GUObjectArray.GetObjectArrayNumMinusAvailable();
		Private::LogObjectClassChanges(false);
	}

	bool ReleaseTestMemory(bool bReleaseAssets)
	{
		if (!IsInGameThread() || GIsTransacting || IsGarbageCollecting())
		{
			return false;
		}

		const FAnimGenOfflineGenerationManager* GenerationManager = FAnimGenOfflineModule::GetGenerationManager();
		if (GenerationManager && GenerationManager->IsBusy())
		{
			return false;
		}

		if (GEditor)
		{
			UTransactor* Transactor = GEditor->Trans;
			if (Transactor && Transactor->IsActive())
			{
				return false;
			}
			if (Transactor && IsUnattendedTestEditor())
			{
				Transactor->Reset(NSLOCTEXT("AnimGenOfflineTests", "TestMemoryCleanup", "Automation test completed"));
			}
		}

		const FPlatformMemoryStats MemoryBefore = FPlatformMemory::GetStats();
		const int32 NumObjectsBefore = GUObjectArray.GetObjectArrayNumMinusAvailable();
		const double CleanupStartTime = FPlatformTime::Seconds();
		const bool bPurgeAssets = bReleaseAssets && IsUnattendedTestEditor();
		if (bPurgeAssets)
		{
			FAnimGenOfflineModule::ShutdownWorkerProcess();
		}
		// Thumbnails cached by one test must neither outlive it in memory tracking nor change what the next test loads.
		ResetFavoriteThumbnailCache();
		CollectGarbage(bPurgeAssets ? RF_NoFlags : GARBAGE_COLLECTION_KEEPFLAGS, true);
		FMemory::Trim();
		const double CleanupSeconds = FPlatformTime::Seconds() - CleanupStartTime;
		const int32 NumObjectsAfter = GUObjectArray.GetObjectArrayNumMinusAvailable();
		const FPlatformMemoryStats MemoryAfter = FPlatformMemory::GetStats();
		Private::LogObjectClassChanges(true);
		if (bPurgeAssets)
		{
			UE_LOGF(LogAnimGenOffline, Display,
				"Test asset purge: Path={%ls} PrivateBeforeMiB=%.1f PrivateAfterMiB=%.1f ObjectsBefore=%d ObjectsAfter=%d CleanupSeconds=%.4f",
				*FAutomationTestFramework::Get().GetCurrentTestFullPath(),
				static_cast<double>(MemoryBefore.UsedVirtual) / (1024.0 * 1024.0),
				static_cast<double>(MemoryAfter.UsedVirtual) / (1024.0 * 1024.0), NumObjectsBefore, NumObjectsAfter, CleanupSeconds);
			return true;
		}
		UE_LOGF(LogAnimGenOffline, Display, "Test memory cleanup: %.1f MiB before, %.1f MiB after.",
			static_cast<double>(MemoryBefore.UsedPhysical) / (1024.0 * 1024.0),
			static_cast<double>(MemoryAfter.UsedPhysical) / (1024.0 * 1024.0));
		const FString TestPath = FAutomationTestFramework::Get().GetCurrentTestFullPath();
		UE_LOGF(LogAnimGenOffline, Display,
			"Test memory: Path={%ls} PhysicalStartMiB=%.1f PhysicalBeforeCleanupMiB=%.1f PhysicalAfterMiB=%.1f "
			"PrivateStartMiB=%.1f PrivateBeforeCleanupMiB=%.1f PrivateAfterMiB=%.1f PrivateGrowthMiB=%.1f ObjectsStart=%d ObjectsBeforeCleanup=%d ObjectsAfter=%d CleanupSeconds=%.4f",
			*TestPath,
			static_cast<double>(Private::TestStartMemory.UsedPhysical) / (1024.0 * 1024.0),
			static_cast<double>(MemoryBefore.UsedPhysical) / (1024.0 * 1024.0),
			static_cast<double>(MemoryAfter.UsedPhysical) / (1024.0 * 1024.0),
			static_cast<double>(Private::TestStartMemory.UsedVirtual) / (1024.0 * 1024.0),
			static_cast<double>(MemoryBefore.UsedVirtual) / (1024.0 * 1024.0),
			static_cast<double>(MemoryAfter.UsedVirtual) / (1024.0 * 1024.0),
			(static_cast<double>(MemoryAfter.UsedVirtual) - static_cast<double>(Private::TestStartMemory.UsedVirtual)) /
				(1024.0 * 1024.0),
			Private::NumTestStartObjects, NumObjectsBefore, NumObjectsAfter, CleanupSeconds);
		return true;
	}

	FAnimGenOfflineTestLevelSequence::FAnimGenOfflineTestLevelSequence(const FString& SequenceName, const ULevelSequence* SourceSequence)
	{
		// A /Temp package, like the editor's untitled maps, so the asset editor treats the sequence as a regular
		// asset while nothing ever prompts to save it. The unique object name keeps reruns in one session apart.
		const FString PackageName = FString::Printf(TEXT("/Temp/AnimGenOfflineTests/%s"), *SequenceName);
		UPackage* Package = CreatePackage(*PackageName);
		Package->SetFlags(RF_Transient);

		const FName UniqueName = MakeUniqueObjectName(Package, ULevelSequence::StaticClass(), FName(*SequenceName));
		ULevelSequence* NewLevelSequence = SourceSequence
			? DuplicateObject<ULevelSequence>(SourceSequence, Package, UniqueName)
			: NewObject<ULevelSequence>(Package, UniqueName, RF_Public | RF_Transactional);
		if (!SourceSequence)
		{
			NewLevelSequence->Initialize();
		}
		LevelSequence.Reset(NewLevelSequence);

		ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(NewLevelSequence);
		if (SourceSequence)
		{
			if (const TSharedPtr<ISequencer> Sequencer = GetSequencer())
			{
				const TRange<FFrameNumber> PlaybackRange = NewLevelSequence->GetMovieScene()->GetPlaybackRange();
				Sequencer->SetLocalTimeDirectly(PlaybackRange.HasLowerBound() ? PlaybackRange.GetLowerBoundValue() : FFrameNumber(0));
				Sequencer->ForceEvaluate();
			}
		}
		Package->SetDirtyFlag(false);
	}

	FAnimGenOfflineTestLevelSequence::~FAnimGenOfflineTestLevelSequence()
	{
		Close();
	}

	bool FAnimGenOfflineTestLevelSequence::IsOpen() const
	{
		return LevelSequence.IsValid()
			&& ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence() == LevelSequence.Get()
			&& GetSequencer().IsValid();
	}

	ULevelSequence* FAnimGenOfflineTestLevelSequence::GetLevelSequence() const
	{
		return LevelSequence.Get();
	}

	UMovieScene* FAnimGenOfflineTestLevelSequence::GetMovieScene() const
	{
		return LevelSequence.IsValid() ? LevelSequence->GetMovieScene() : nullptr;
	}

	TSharedPtr<ISequencer> FAnimGenOfflineTestLevelSequence::GetSequencer() const
	{
		if (!LevelSequence.IsValid() || ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence() != LevelSequence.Get())
		{
			return nullptr;
		}
		return FAnimGenOfflineEditorHelpers::GetLevelEditorSequencer();
	}

	void FAnimGenOfflineTestLevelSequence::Close()
	{
		ULevelSequence* Sequence = LevelSequence.Get();
		if (!Sequence)
		{
			return;
		}

		if (GEditor)
		{
			const auto IsOwnedBySequence = [Sequence](AActor* Actor)
			{
				AActor* CurrentActor = Actor;
				while (CurrentActor)
				{
					const TOptional<FMovieSceneSpawnableAnnotation> Annotation = FMovieSceneSpawnableAnnotation::Find(CurrentActor);
					if (Annotation.IsSet() && Annotation->OriginatingSequence.Get() == Sequence)
					{
						return true;
					}
					CurrentActor = CurrentActor->GetParentActor();
				}
				return false;
			};
			bool bSelectionChanged = false;
			USelection* ComponentSelection = GEditor->GetSelectedComponents();
			if (ComponentSelection)
			{
				TArray<UActorComponent*> SelectedComponents;
				ComponentSelection->GetSelectedObjects(SelectedComponents);
				for (UActorComponent* Component : SelectedComponents)
				{
					if (Component && IsOwnedBySequence(Component->GetOwner()))
					{
						GEditor->SelectComponent(Component, false, false, true);
						bSelectionChanged = true;
					}
				}
			}
			USelection* ActorSelection = GEditor->GetSelectedActors();
			if (ActorSelection)
			{
				TArray<AActor*> SelectedActors;
				ActorSelection->GetSelectedObjects(SelectedActors);
				for (AActor* Actor : SelectedActors)
				{
					if (Actor && IsOwnedBySequence(Actor))
					{
						GEditor->SelectActor(Actor, false, false, true);
						bSelectionChanged = true;
					}
				}
			}
			if (bSelectionChanged)
			{
				GEditor->NoteSelectionChange();
			}
			UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
			if (AssetEditorSubsystem)
			{
				AssetEditorSubsystem->CloseAllEditorsForAsset(Sequence);
			}
		}

		Sequence->ClearFlags(RF_Public | RF_Standalone);
		UPackage* Package = Sequence->GetPackage();
		if (Package)
		{
			Package->SetDirtyFlag(false);
		}
		LevelSequence.Reset();
	}

	bool FAnimGenOfflineCharacterChecks::CheckMainActor(const FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput& Creation,
	                                                    const FSoftObjectPath& ExpectedMeshPath,
	                                                    FString& OutError)
	{
		const AActor* MainActor = Creation.MainActor.Get();
		if (!MainActor)
		{
			OutError = TEXT("The main actor does not exist.");
			return false;
		}
		if (!Creation.MainActorBinding.IsValid())
		{
			OutError = TEXT("The main actor has no Sequencer binding.");
			return false;
		}

		const USkeletalMeshComponent* MeshComponent = Cast<USkeletalMeshComponent>(MainActor->GetRootComponent());
		if (!MeshComponent)
		{
			OutError = FString::Printf(TEXT("The root component of '%s' is not a skeletal mesh component."), *MainActor->GetName());
			return false;
		}

		const USkeletalMesh* SkeletalMesh = MeshComponent->GetSkeletalMeshAsset();
		if (!SkeletalMesh)
		{
			OutError = FString::Printf(TEXT("The skeletal mesh component of '%s' has no mesh."), *MainActor->GetName());
			return false;
		}
		if (!ExpectedMeshPath.IsNull() && FSoftObjectPath(SkeletalMesh) != ExpectedMeshPath)
		{
			OutError = FString::Printf(TEXT("The character shows '%s' instead of '%s'."), *SkeletalMesh->GetPathName(), *ExpectedMeshPath.ToString());
			return false;
		}
		if (!SkeletalMesh->GetSkeleton())
		{
			OutError = FString::Printf(TEXT("The mesh '%s' has no skeleton."), *SkeletalMesh->GetPathName());
			return false;
		}
		if (SkeletalMesh->GetRefSkeleton().GetNum() == 0)
		{
			OutError = FString::Printf(TEXT("The mesh '%s' has no bones."), *SkeletalMesh->GetPathName());
			return false;
		}
		return true;
	}

	bool FAnimGenOfflineCharacterChecks::CheckGeneratorSection(const FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput& Creation,
	                                                           const UClass* ExpectedGeneratorClass,
	                                                           FString& OutError)
	{
		const UAnimGenOfflineGeneratorTrack* GeneratorTrack = Creation.GeneratorTrack.Get();
		if (!GeneratorTrack)
		{
			OutError = TEXT("The generator track does not exist.");
			return false;
		}
		const UAnimGenOfflineGeneratorSection* GeneratorSection = Creation.GeneratorSection.Get();
		if (!GeneratorSection)
		{
			OutError = TEXT("The generator section does not exist.");
			return false;
		}
		if (!GeneratorTrack->GetAllSections().Contains(GeneratorSection))
		{
			OutError = TEXT("The generator section is not on the generator track.");
			return false;
		}

		const TRange<FFrameNumber> Range = GeneratorSection->GetRange();
		if (!Range.HasLowerBound() || !Range.HasUpperBound() || Range.IsEmpty())
		{
			OutError = TEXT("The generator section has no finite range.");
			return false;
		}

		const UMovieSceneFolder* Folder = Creation.Folder.Get();
		if (!Folder)
		{
			OutError = TEXT("The character folder does not exist.");
			return false;
		}
		if (!Folder->GetChildObjectBindings().Contains(Creation.MainActorBinding))
		{
			OutError = TEXT("The character folder does not list the main actor binding.");
			return false;
		}

		const UAnimGenOfflinePoseGenerator* Generator = GeneratorSection->GetPoseGenerator();
		if (ExpectedGeneratorClass)
		{
			if (!Generator)
			{
				OutError = FString::Printf(TEXT("The section has no pose generator, expected a %s."), *ExpectedGeneratorClass->GetName());
				return false;
			}
			if (!Generator->IsA(ExpectedGeneratorClass))
			{
				OutError = FString::Printf(TEXT("The section's pose generator is a %s, expected a %s."),
					*Generator->GetClass()->GetName(), *ExpectedGeneratorClass->GetName());
				return false;
			}
		}
		else if (Generator)
		{
			OutError = TEXT("The section has a pose generator although none was selected.");
			return false;
		}

		if (Generator && Generator->GetOuter() != GeneratorSection)
		{
			OutError = TEXT("The pose generator is not owned by its section.");
			return false;
		}
		return true;
	}

	bool FAnimGenOfflineCharacterChecks::CheckSectionChannels(const UAnimGenOfflineGeneratorSection& Section,
	                                                          TConstArrayView<FName> ExpectedChannelNames,
	                                                          FString& OutError)
	{
		const FMovieSceneChannelProxy& ChannelProxy = Section.GetChannelProxy();
		for (const FName ChannelName : ExpectedChannelNames)
		{
			if (!ChannelProxy.GetChannelByName(ChannelName).Get())
			{
				OutError = FString::Printf(TEXT("The generator section exposes no channel named '%s'."), *ChannelName.ToString());
				return false;
			}
		}
		return true;
	}

	bool FAnimGenOfflineCharacterChecks::CheckTransformTrack(const UMovieScene& MovieScene,
	                                                         const FGuid& MainActorBinding,
	                                                         bool bExpected,
	                                                         FString& OutError)
	{
		const TArray<UMovieSceneTrack*> TransformTracks = MovieScene.FindTracks(UMovieScene3DTransformTrack::StaticClass(), MainActorBinding);
		if (!bExpected)
		{
			if (!TransformTracks.IsEmpty())
			{
				OutError = TEXT("The main actor has a transform track although none was requested.");
				return false;
			}
			return true;
		}

		if (TransformTracks.Num() != 1)
		{
			OutError = FString::Printf(TEXT("Expected one transform track on the main actor, found %d."), TransformTracks.Num());
			return false;
		}
		const UMovieSceneTrack* TransformTrack = TransformTracks[0];
		if (!TransformTrack)
		{
			OutError = TEXT("The main actor's transform track is null.");
			return false;
		}

		const TArray<UMovieSceneSection*>& Sections = TransformTrack->GetAllSections();
		if (Sections.Num() != 1)
		{
			OutError = FString::Printf(TEXT("Expected one transform section, found %d."), Sections.Num());
			return false;
		}
		const UMovieScene3DTransformSection* TransformSection = Cast<UMovieScene3DTransformSection>(Sections[0]);
		if (!TransformSection)
		{
			OutError = TEXT("The transform track's section is not a transform section.");
			return false;
		}
		if (TransformSection->GetRange() != TRange<FFrameNumber>::All())
		{
			OutError = TEXT("The transform section does not span the whole sequence.");
			return false;
		}
		return true;
	}

	bool FAnimGenOfflineCharacterChecks::CheckSpline(UMovieScene& MovieScene,
	                                                 const FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput& Creation,
	                                                 bool bExpected,
	                                                 FString& OutError)
	{
		const TArray<UMovieSceneTrack*> AttachTracks = MovieScene.FindTracks(UMovieScene3DAttachTrack::StaticClass(), Creation.MainActorBinding);
		if (!bExpected)
		{
			if (Creation.bCreatedSpline || Creation.SplineActor.IsValid() || Creation.SplineActorBinding.IsValid() || !AttachTracks.IsEmpty())
			{
				OutError = TEXT("A spline was created although none was requested.");
				return false;
			}
			return true;
		}

		const AAnimGenOfflineSplineActor* SplineActor = Creation.SplineActor.Get();
		if (!SplineActor)
		{
			OutError = TEXT("The spline actor does not exist.");
			return false;
		}
		if (!Creation.SplineActorBinding.IsValid())
		{
			OutError = TEXT("The spline actor has no Sequencer binding.");
			return false;
		}
		if (!MovieScene.FindSpawnable(Creation.SplineActorBinding) && !MovieScene.FindPossessable(Creation.SplineActorBinding))
		{
			OutError = TEXT("The spline actor binding is not in the movie scene.");
			return false;
		}

		const UCineSplineComponent* SplineComponent = SplineActor->GetSplineComponent();
		if (!SplineComponent)
		{
			OutError = TEXT("The spline actor has no spline component.");
			return false;
		}
		const int32 NumSplinePoints = SplineComponent->GetNumberOfSplinePoints();
		if (NumSplinePoints < 2)
		{
			OutError = FString::Printf(TEXT("The spline has %d control points, a trajectory needs at least two."), NumSplinePoints);
			return false;
		}
		const FVector SplineDirection = SplineComponent->GetLocationAtSplinePoint(1, ESplineCoordinateSpace::Local)
			- SplineComponent->GetLocationAtSplinePoint(0, ESplineCoordinateSpace::Local);
		if (!SplineDirection.GetSafeNormal().Equals(FVector::YAxisVector))
		{
			OutError = TEXT("The default spline does not move along the positive Y axis.");
			return false;
		}
		if (AttachTracks.Num() != 1)
		{
			OutError = FString::Printf(TEXT("Expected one attach track on the main actor, found %d."), AttachTracks.Num());
			return false;
		}
		const UMovieSceneTrack* AttachTrack = AttachTracks[0];
		if (!AttachTrack || AttachTrack != Creation.AttachTrack.Get())
		{
			OutError = TEXT("The attach track on the main actor is not the one Add Character reported.");
			return false;
		}
		const TArray<UMovieSceneSection*>& AttachSections = AttachTrack->GetAllSections();
		if (AttachSections.Num() != 1)
		{
			OutError = FString::Printf(TEXT("Expected one attach section, found %d."), AttachSections.Num());
			return false;
		}
		const UMovieScene3DAttachSection* AttachSection = Cast<UMovieScene3DAttachSection>(AttachSections[0]);
		if (!AttachSection)
		{
			OutError = TEXT("The attach track's section is not an attach section.");
			return false;
		}
		if (AttachSection->GetConstraintBindingID().GetGuid() != Creation.SplineActorBinding)
		{
			OutError = TEXT("The attach section does not constrain the character to the spline actor.");
			return false;
		}

		const UMovieSceneFloatTrack* RailTrack = nullptr;
		const TArray<UMovieSceneTrack*> FloatTracks = MovieScene.FindTracks(UMovieSceneFloatTrack::StaticClass(), Creation.SplineActorBinding);
		for (const UMovieSceneTrack* FloatTrack : FloatTracks)
		{
			const UMovieSceneFloatTrack* CandidateTrack = Cast<UMovieSceneFloatTrack>(FloatTrack);
			if (CandidateTrack && CandidateTrack->GetPropertyName() == FName("CurrentPositionOnRail"))
			{
				RailTrack = CandidateTrack;
				break;
			}
		}
		if (!RailTrack)
		{
			OutError = TEXT("The spline actor has no CurrentPositionOnRail track.");
			return false;
		}
		const TArray<UMovieSceneSection*>& RailSections = RailTrack->GetAllSections();
		if (RailSections.Num() != 1)
		{
			OutError = FString::Printf(TEXT("Expected one rail position section, found %d."), RailSections.Num());
			return false;
		}
		const UMovieSceneFloatSection* RailSection = Cast<UMovieSceneFloatSection>(RailSections[0]);
		if (!RailSection)
		{
			OutError = TEXT("The rail position track's section is not a float section.");
			return false;
		}
		const FMovieSceneFloatChannel* RailChannel = RailSection->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0);
		if (!RailChannel || RailChannel->GetNumKeys() < 2)
		{
			OutError = TEXT("The rail position track does not key the start and the end of the spline.");
			return false;
		}
		return true;
	}

	bool FAnimGenOfflineCharacterChecks::CheckControlRig(ISequencer& Sequencer,
	                                                            const FGuid& MainActorBinding,
	                                                            bool bExpected,
	                                                            const FSoftObjectPath& ExpectedRigAssetPath,
	                                                            FString& OutError)
	{
		TArray<UMovieSceneControlRigParameterTrack*> ControlRigTracks;
		FAnimGenOfflineEditorHelpers::FindControlRigTracksForBinding(Sequencer, MainActorBinding, ControlRigTracks);
		if (!bExpected)
		{
			// Automatic animating rigs are not part of the managed pose authoring workflow.
			for (const UMovieSceneControlRigParameterTrack* ControlRigTrack : ControlRigTracks)
			{
				if (FAnimGenOfflineControlRigAuthoring::IsPoseTrack(ControlRigTrack))
				{
					OutError = TEXT("A Control Rig track was added although none was requested.");
					return false;
				}
			}
			return true;
		}

		if (ControlRigTracks.Num() != 1)
		{
			OutError = FString::Printf(TEXT("Expected one Control Rig track on the main actor, found %d."), ControlRigTracks.Num());
			return false;
		}
		const UMovieSceneControlRigParameterTrack* ControlRigTrack = ControlRigTracks[0];
		if (!ControlRigTrack)
		{
			OutError = TEXT("The main actor's Control Rig track is null.");
			return false;
		}
		if (ControlRigTrack->GetAllSections().IsEmpty())
		{
			OutError = TEXT("The Control Rig track has no section.");
			return false;
		}

		UControlRig* ControlRig = ControlRigTrack->GetControlRig();
		if (!ControlRig)
		{
			OutError = TEXT("The Control Rig track has no rig instance.");
			return false;
		}
		if (ControlRig->IsAdditive() || !FAnimGenOfflineControlRigAuthoring::IsManagedTrack(ControlRigTrack) || !ControlRigTrack->IsEvalDisabled())
		{
			OutError = TEXT("The normal Control Rig must start muted and associated with its generator track.");
			return false;
		}

		const URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
		if (!Hierarchy)
		{
			OutError = TEXT("The Control Rig has no hierarchy.");
			return false;
		}
		if (Hierarchy->GetControlElements().IsEmpty())
		{
			OutError = TEXT("The Control Rig has no controls.");
			return false;
		}

		{
			const FScopedControlRigPoseSource PoseSource(Sequencer, MainActorBinding, EControlRigPoseSource::Authored);
			Sequencer.ForceEvaluate();
			const TSharedPtr<IControlRigObjectBinding> ObjectBinding = ControlRigTrack->GetControlRig()->GetObjectBinding();
			if (!ObjectBinding.IsValid() || !Cast<USkeletalMeshComponent>(ObjectBinding->GetBoundObject()))
			{
				OutError = TEXT("The Control Rig does not bind to a skeletal mesh component when evaluated for editing.");
				return false;
			}
		}

		if (!ExpectedRigAssetPath.IsNull())
		{
			// The reference knows both rig Blueprints and Control Rig runtime assets, which have no generating class.
			UObject* ExpectedRigAsset = ExpectedRigAssetPath.TryLoad();
			const FControlRigAssetStrongReference ExpectedRigReference(ExpectedRigAsset);
			if (!ExpectedRigAsset || !ExpectedRigReference.IsValid())
			{
				OutError = FString::Printf(TEXT("The expected Control Rig asset '%s' does not load."), *ExpectedRigAssetPath.ToString());
				return false;
			}
			if (!ExpectedRigReference.IsSourceOf(ControlRig))
			{
				OutError = FString::Printf(TEXT("The Control Rig is a %s and was not built from '%s'."),
					*ControlRig->GetClass()->GetName(), *ExpectedRigAssetPath.ToString());
				return false;
			}
		}
		return true;
	}

	bool FAnimGenOfflineCharacterChecks::HasAnyPoseGeneratorClass()
	{
		for (TObjectIterator<UClass> ClassIt; ClassIt; ++ClassIt)
		{
			const UClass* Class = *ClassIt;
			if (Class && Class->IsChildOf(UAnimGenOfflinePoseGenerator::StaticClass()) && !Class->HasAnyClassFlags(CLASS_Abstract | CLASS_Hidden | CLASS_Deprecated | CLASS_NewerVersionExists))
			{
				return true;
			}
		}
		return false;
	}
	namespace
	{
		// Every section of the binding's Control Rig tracks, the sections the target pose keying pins.
		void CollectControlRigSections(ISequencer& Sequencer, const FGuid& BindingGuid,
		                                      TArray<UMovieSceneControlRigParameterSection*>& OutSections)
		{
			OutSections.Reset();

			TArray<UMovieSceneControlRigParameterTrack*> ControlRigTracks;
			FAnimGenOfflineEditorHelpers::FindControlRigTracksForBinding(Sequencer, BindingGuid, ControlRigTracks);
			for (const UMovieSceneControlRigParameterTrack* ControlRigTrack : ControlRigTracks)
			{
				if (!FAnimGenOfflineControlRigAuthoring::IsPoseTrack(ControlRigTrack))
				{
					continue;
				}
				for (UMovieSceneSection* TrackSection : ControlRigTrack->GetAllSections())
				{
					if (UMovieSceneControlRigParameterSection* RigSection = Cast<UMovieSceneControlRigParameterSection>(TrackSection))
					{
						OutSections.Add(RigSection);
					}
				}
			}
		}

		// Handles of the channel's keys sitting exactly on Tick, appended to OutHandles.
		void AppendKeyHandlesAtTick(FMovieSceneChannel& Channel, FFrameNumber Tick, TArray<FKeyHandle>& OutHandles)
		{
			Channel.GetKeys(TRange<FFrameNumber>(Tick, Tick + 1), nullptr, &OutHandles);
		}

		// Key drags and deletes in the timeline report as a value change, which is what the generator edit mode listens to.
		void NotifyKeysChanged(ISequencer& Sequencer)
		{
			Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
		}
	}

	bool FAnimGenOfflineTargetPoseKeyingDriver::GetTargetFrameGridTicks(ISequencer& Sequencer,
	                                                                    const UAnimGenOfflineGeneratorSection& Section,
	                                                                    TArray<FFrameNumber>& OutGridTicks)
	{
		OutGridTicks.Reset();

		const UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		const UMovieSceneSequence* Sequence = Sequencer.GetFocusedMovieSceneSequence();
		const UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
		const TRange<FFrameNumber> SectionRange = Section.GetRange();
		if (!Generator || !MovieScene || !SectionRange.HasLowerBound() || !SectionRange.HasUpperBound())
		{
			return false;
		}

		FAnimGenOfflineHelpers::GenerateFrameNumbers(SectionRange, Generator->GetModelFrameRate(), MovieScene->GetTickResolution(), OutGridTicks);
		return !OutGridTicks.IsEmpty();
	}

	void FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(ISequencer& Sequencer, FFrameNumber Tick)
	{
		Sequencer.SetGlobalTime(FFrameTime(Tick), /*bEvaluate*/ true);
	}

	bool FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode()
	{
		FEdMode* GeneratorMode = GLevelEditorModeTools().GetActiveMode(FAnimGenOfflineGeneratorEdMode::EM_AnimGenOfflineGenerator);
		if (!GeneratorMode)
		{
			return false;
		}
		GeneratorMode->Tick(nullptr, 0.0f);
		return true;
	}

	bool FAnimGenOfflineTargetPoseKeyingDriver::EditControlRigControl(ISequencer& Sequencer,
	                                                                         const FGuid& BindingGuid,
	                                                                         const FVector& TranslationOffset,
	                                                                         FString& OutError)
	{
		OutError.Reset();

		if (FAnimGenOfflineControlRigAuthoring::FindTrack(Sequencer, BindingGuid))
		{
			FAnimGenOfflineControlRigAuthoring::SetEditing(Sequencer, BindingGuid, true);
		}

		TArray<UMovieSceneControlRigParameterTrack*> ControlRigTracks;
		FAnimGenOfflineEditorHelpers::FindControlRigTracksForBinding(Sequencer, BindingGuid, ControlRigTracks);
		UControlRig* PoseControlRig = nullptr;
		for (const UMovieSceneControlRigParameterTrack* ControlRigTrack : ControlRigTracks)
		{
			UControlRig* ControlRig = ControlRigTrack ? ControlRigTrack->GetControlRig() : nullptr;
			if (FAnimGenOfflineControlRigAuthoring::IsPoseTrack(ControlRigTrack))
			{
				PoseControlRig = ControlRig;
				break;
			}
		}
		if (!PoseControlRig)
		{
			OutError = TEXT("The binding has no Control Rig to edit.");
			return false;
		}

		URigHierarchy* Hierarchy = PoseControlRig->GetHierarchy();
		if (!Hierarchy)
		{
			OutError = TEXT("The Control Rig has no hierarchy.");
			return false;
		}

		TArray<FRigControlElement*> Controls;
		PoseControlRig->GetControlsInOrder(Controls);
		FName ControlName = NAME_None;
		for (FRigControlElement* Control : Controls)
		{
			if (!Control || !Hierarchy->IsAnimatable(Control))
			{
				continue;
			}
			const FControlSettingsTopology& ControlSettings = Hierarchy->GetControlSettingsTopology(Control);
			if (ControlSettings.AnimationType != ERigControlAnimationType::AnimationControl)
			{
				continue;
			}
			if (ControlSettings.ControlType == ERigControlType::EulerTransform ||
				ControlSettings.ControlType == ERigControlType::Transform ||
				ControlSettings.ControlType == ERigControlType::TransformNoScale)
			{
				ControlName = Control->GetFName();
				break;
			}
		}
		if (ControlName.IsNone())
		{
			OutError = TEXT("The Control Rig has no animatable transform control.");
			return false;
		}

		// The rig track editor keeps one transaction open for a whole gizmo drag, so the keys the edit triggers join it.
		const FScopedTransaction Transaction(NSLOCTEXT("AnimGenOfflineTests", "EditControlRigControl", "Edit Control"));
		FTransform LocalTransform = PoseControlRig->GetControlLocalTransform(ControlName);
		LocalTransform.AddToTranslation(TranslationOffset);
		PoseControlRig->SetControlLocalTransform(ControlName, LocalTransform, /*bNotify*/ true,
			FRigControlModifiedContext(EControlRigSetKey::DoNotCare), /*bSetupUndo*/ true);

		// A layered rig applies the value and broadcasts the modification only when it evaluates, so evaluate right away
		// like the Control Rig edit mode does after every gizmo move.
		PoseControlRig->Evaluate_AnyThread();
		return true;
	}

	bool FAnimGenOfflineTargetPoseKeyingDriver::AddTargetPoseKeyAtPlayhead(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section)
	{
		FAnimGenOfflineActorTabMenuContext Context;
		Context.Sequencer = Sequencer.AsShared();
		Context.Sections.Add(&Section);
		Context.PlayheadTick = Sequencer.GetLocalTime().Time.FrameNumber;

		const int32 NumKeysAdded = FAnimGenOfflineActorTabMenu::AddKeysAtPlayhead(Context,
			NSLOCTEXT("AnimGenOfflineTests", "AddTargetPoseKey", "Add Target Pose Key"),
			[](const UAnimGenOfflinePoseGenerator& Generator)
				{
					return Generator.GetSupportsTargetPoses();
				},
			&UE::AnimGenOffline::AddTargetPoseKeyAtPlayhead);
		return NumKeysAdded > 0;
	}

	namespace
	{
		class SAnimGenOfflineKeyingTestRow : public UE::Sequencer::ISequencerTreeViewRow
		{
		public:
			SLATE_BEGIN_ARGS(SAnimGenOfflineKeyingTestRow) {}
			SLATE_END_ARGS()

			void Construct(const FArguments& InArgs)
			{
			}

			bool bKeyColumnVisible = false;

			virtual bool IsColumnVisible(const FName& ColumnName) const override
			{
				return bKeyColumnVisible && ColumnName == UE::Sequencer::FCommonOutlinerNames::KeyFrame;
			}
		};

		TSharedPtr<SAnimGenOfflineKeyNavigationButtons> FindKeyNavigationButtons(const TSharedRef<SWidget>& Widget)
		{
			if (Widget->GetType() == FName("SAnimGenOfflineKeyNavigationButtons"))
			{
				return StaticCastSharedRef<SAnimGenOfflineKeyNavigationButtons>(Widget);
			}
			FChildren* Children = Widget->GetChildren();
			if (!Children)
			{
				return nullptr;
			}
			for (int32 ChildIndex = 0; ChildIndex < Children->Num(); ++ChildIndex)
			{
				const TSharedPtr<SAnimGenOfflineKeyNavigationButtons> Buttons =
					FindKeyNavigationButtons(Children->GetChildAt(ChildIndex));
				if (Buttons.IsValid())
				{
					return Buttons;
				}
			}
			return nullptr;
		}
	}

	bool FAnimGenOfflineTargetPoseKeyingDriver::AddTargetTransformKeyThroughOutliner(
		ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, bool bNavigationColumn)
	{
		return AddChannelKeyThroughOutliner(Sequencer, Section, FName("TargetTransformChannel"), bNavigationColumn);
	}

	bool FAnimGenOfflineTargetPoseKeyingDriver::AddChannelKeyThroughOutliner(
		ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
		FName ChannelName, bool bNavigationColumn)
	{
		Sequencer.RefreshTree();
		using namespace UE::Sequencer;
		const TSharedPtr<FSequencerEditorViewModel> EditorModel = Sequencer.GetViewModel();
		if (!EditorModel.IsValid())
		{
			return false;
		}
		const TSharedPtr<FViewModel> RootModel = EditorModel->GetRootModel();
		if (!RootModel.IsValid())
		{
			return false;
		}
		for (const TViewModelPtr<FChannelGroupOutlinerModel>& Group : RootModel->GetDescendantsOfType<FChannelGroupOutlinerModel>())
		{
			const TSharedPtr<FChannelModel> ChannelModel = Group->GetChannel(&Section);
			if (!ChannelModel.IsValid() || ChannelModel->GetChannelName() != ChannelName)
			{
				continue;
			}
			const TSharedRef<SAnimGenOfflineKeyingTestRow> Row = SNew(SAnimGenOfflineKeyingTestRow);
			const FCreateOutlinerViewParams Params(Row, EditorModel);
			const FName ColumnName = bNavigationColumn ? FCommonOutlinerNames::Nav : FCommonOutlinerNames::KeyFrame;
			const TSharedPtr<SWidget> Widget = Group->CreateOutlinerViewForColumn(Params, ColumnName);
			if (!Widget.IsValid())
			{
				return false;
			}
			const TSharedPtr<SAnimGenOfflineKeyNavigationButtons> Buttons = FindKeyNavigationButtons(Widget.ToSharedRef());
			if (!Buttons.IsValid())
			{
				return false;
			}
			Buttons->UpdateAllAttributes();
			if (!Buttons->IsEnabled())
			{
				return false;
			}
			if (!Buttons->IsAddKeyEnabled())
			{
				return false;
			}
			Buttons->OnAddKeyClicked();
			return true;
		}
		return false;
	}

	bool FAnimGenOfflineTargetPoseKeyingDriver::NavigateChannelThroughOutliner(
		ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
		FName ChannelName, bool bNextKey, bool bKeyColumnVisible)
	{
		Sequencer.RefreshTree();
		using namespace UE::Sequencer;
		const TSharedPtr<FSequencerEditorViewModel> EditorModel = Sequencer.GetViewModel();
		if (!EditorModel.IsValid())
		{
			return false;
		}
		const TSharedPtr<FViewModel> RootModel = EditorModel->GetRootModel();
		if (!RootModel.IsValid())
		{
			return false;
		}
		for (const TViewModelPtr<FChannelGroupOutlinerModel>& Group : RootModel->GetDescendantsOfType<FChannelGroupOutlinerModel>())
		{
			const TSharedPtr<FChannelModel> ChannelModel = Group->GetChannel(&Section);
			if (!ChannelModel.IsValid() || ChannelModel->GetChannelName() != ChannelName)
			{
				continue;
			}
			const TSharedRef<SAnimGenOfflineKeyingTestRow> Row = SNew(SAnimGenOfflineKeyingTestRow);
			Row->bKeyColumnVisible = bKeyColumnVisible;
			const FCreateOutlinerViewParams Params(Row, EditorModel);
			const FName ColumnName = FCommonOutlinerNames::Nav;
			const TSharedPtr<SWidget> Widget = Group->CreateOutlinerViewForColumn(Params, ColumnName);
			if (!Widget.IsValid())
			{
				return false;
			}
			const TSharedPtr<SAnimGenOfflineKeyNavigationButtons> Buttons = FindKeyNavigationButtons(Widget.ToSharedRef());
			if (!Buttons.IsValid())
			{
				return false;
			}
			Buttons->UpdateAllAttributes();
			if (!Buttons->IsEnabled())
			{
				return false;
			}
			if (bNextKey)
			{
				Buttons->OnNextKeyClicked();
			}
			else
			{
				Buttons->OnPreviousKeyClicked();
			}
			return true;
		}
		return false;
	}

	bool FAnimGenOfflineTargetPoseKeyingDriver::AddTargetTransformKeyThroughTabMenu()
	{
		FControlRigEditMode* RigEditMode = static_cast<FControlRigEditMode*>(
			GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
		if (!RigEditMode)
		{
			return false;
		}

		FMenuBuilder MenuBuilder(true, nullptr);
		FAnimGenOfflineActorTabMenu::Extend(MenuBuilder, *RigEditMode);
		const TSharedRef<SMultiBoxWidget> MenuWidget = MenuBuilder.GetMultiBox()->MakeWidget(true);
		MenuWidget->BeginSearch('T');
		TArray<TSharedRef<SWidget>, TInlineAllocator<32>> Widgets;
		Widgets.Add(MenuWidget);
		while (!Widgets.IsEmpty())
		{
			const TSharedRef<SWidget> Widget = Widgets.Pop(EAllowShrinking::No);
			if (Widget->GetType() == FName("SMenuEntryBlock"))
			{
				const TSharedPtr<const FMultiBlock> Block = StaticCastSharedRef<SMultiBlockBaseWidget>(Widget)->GetBlock();
				if (Block.IsValid() && Block->GetExtensionHook() == FName("AnimGenOffline.AddTargetTransformKey"))
				{
					const FUIAction& Action = Block->GetDirectActions();
					return Action.IsVisible() == EVisibility::Visible && Action.Execute();
				}
			}
			FChildren* Children = Widget->GetChildren();
			if (!Children)
			{
				continue;
			}
			for (int32 ChildIndex = 0; ChildIndex < Children->Num(); ++ChildIndex)
			{
				Widgets.Add(Children->GetChildAt(ChildIndex));
			}
		}
		return false;
	}

	bool FAnimGenOfflineTargetPoseKeyingDriver::MoveTargetPoseKeys(ISequencer& Sequencer,
	                                                                UAnimGenOfflineGeneratorSection& Section,
	                                                                FFrameNumber FromTick,
	                                                                FFrameNumber ToTick,
	                                                                bool bRemoveDuplicateKeys)
	{
		UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		FMovieSceneAudioTriggerChannel* Channel = Generator ? Generator->GetTargetPoseChannel() : nullptr;
		if (!Channel)
		{
			return false;
		}

		TArray<FKeyHandle> Handles;
		AppendKeyHandlesAtTick(*Channel, FromTick, Handles);
		if (Handles.IsEmpty())
		{
			return false;
		}

		// Sequencer closes the drag transaction before it notifies, so the notification below arrives without one.
		{
			const FScopedTransaction Transaction(NSLOCTEXT("AnimGenOfflineTests", "MoveTargetPoseKeys", "Move Keys"));
			Section.Modify();
			TArray<FFrameNumber> NewTimes;
			NewTimes.Init(ToTick, Handles.Num());
			Channel->SetKeyTimes(Handles, NewTimes);

			if (bRemoveDuplicateKeys)
			{
				TArray<FKeyHandle> DuplicateHandles;
				AppendKeyHandlesAtTick(*Channel, ToTick, DuplicateHandles);
				DuplicateHandles.RemoveAll([&Handles](FKeyHandle DuplicateHandle)
					{
						return Handles.Contains(DuplicateHandle);
					});
				if (!DuplicateHandles.IsEmpty())
				{
					Channel->DeleteKeys(DuplicateHandles);
				}
			}
		}
		NotifyKeysChanged(Sequencer);
		return true;
	}

	bool FAnimGenOfflineTargetPoseKeyingDriver::DeleteTargetPoseKeys(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, FFrameNumber Tick)
	{
		UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		FMovieSceneAudioTriggerChannel* Channel = Generator ? Generator->GetTargetPoseChannel() : nullptr;
		if (!Channel)
		{
			return false;
		}

		TArray<FKeyHandle> Handles;
		AppendKeyHandlesAtTick(*Channel, Tick, Handles);
		if (Handles.IsEmpty())
		{
			return false;
		}

		const FScopedTransaction Transaction(NSLOCTEXT("AnimGenOfflineTests", "DeleteTargetPoseKeys", "Delete Keys"));
		Section.Modify();
		Channel->DeleteKeys(Handles);
		NotifyKeysChanged(Sequencer);
		return true;
	}

	bool FAnimGenOfflineTargetPoseKeyingDriver::MoveControlRigKeys(ISequencer& Sequencer,
	                                                                      const FGuid& BindingGuid,
	                                                                      FFrameNumber FromTick,
	                                                                      FFrameNumber ToTick,
	                                                                      int32 MaxChannels)
	{
		TArray<UMovieSceneControlRigParameterSection*> RigSections;
		CollectControlRigSections(Sequencer, BindingGuid, RigSections);
		if (RigSections.IsEmpty())
		{
			return false;
		}

		// Sequencer deletes the keys a dropped key lands on inside the drag transaction, closes it, and only then
		// notifies, so the notification below arrives without a transaction.
		{
			FScopedTransaction Transaction(NSLOCTEXT("AnimGenOfflineTests", "MoveControlRigKeys", "Move Keys"));
			TArray<FRigControlElement*> ControlsScratch;
			TArray<FKeyHandle> Handles;
			TArray<FKeyHandle> DuplicateHandles;
			TArray<FFrameNumber> NewTimes;
			int32 NumMovedChannels = 0;
			bool bMovedAnyKey = false;
			for (UMovieSceneControlRigParameterSection* RigSection : RigSections)
			{
				bool bModifiedSection = false;
				FAnimGenOfflineEditorHelpers::VisitAnimatableControlChannels(*RigSection, ControlsScratch,
					[RigSection, FromTick, ToTick, MaxChannels, &Handles, &DuplicateHandles, &NewTimes, &NumMovedChannels, &bModifiedSection](FMovieSceneChannel& Channel)
					{
						if (MaxChannels != INDEX_NONE && NumMovedChannels >= MaxChannels)
						{
							return;
						}

						Handles.Reset();
						AppendKeyHandlesAtTick(Channel, FromTick, Handles);
						if (Handles.IsEmpty())
						{
							return;
						}

						if (!bModifiedSection)
						{
							RigSection->SetFlags(RF_Transactional);
							RigSection->Modify();
							bModifiedSection = true;
						}
						NewTimes.Init(ToTick, Handles.Num());
						Channel.SetKeyTimes(Handles, NewTimes);
						++NumMovedChannels;

						DuplicateHandles.Reset();
						AppendKeyHandlesAtTick(Channel, ToTick, DuplicateHandles);
						DuplicateHandles.RemoveAll([&Handles](FKeyHandle DuplicateHandle)
							{
								return Handles.Contains(DuplicateHandle);
							});
						if (!DuplicateHandles.IsEmpty())
						{
							Channel.DeleteKeys(DuplicateHandles);
						}
					});
				bMovedAnyKey |= bModifiedSection;
			}

			if (!bMovedAnyKey)
			{
				Transaction.Cancel();
				return false;
			}
		}
		NotifyKeysChanged(Sequencer);
		return true;
	}

	bool FAnimGenOfflineTargetPoseKeyingDriver::DeleteControlRigKeys(ISequencer& Sequencer,
	                                                                        const FGuid& BindingGuid,
	                                                                        TConstArrayView<FFrameNumber> Ticks)
	{
		TArray<UMovieSceneControlRigParameterSection*> RigSections;
		CollectControlRigSections(Sequencer, BindingGuid, RigSections);
		if (RigSections.IsEmpty())
		{
			return false;
		}

		FScopedTransaction Transaction(NSLOCTEXT("AnimGenOfflineTests", "DeleteControlRigKeys", "Delete Keys"));
		TArray<FRigControlElement*> ControlsScratch;
		TArray<FKeyHandle> Handles;
		bool bDeletedAnyKey = false;
		for (UMovieSceneControlRigParameterSection* RigSection : RigSections)
		{
			bool bModifiedSection = false;
			FAnimGenOfflineEditorHelpers::VisitAnimatableControlChannels(*RigSection, ControlsScratch,
				[RigSection, Ticks, &Handles, &bModifiedSection](FMovieSceneChannel& Channel)
				{
					Handles.Reset();
					if (Ticks.IsEmpty())
					{
						Channel.GetKeys(TRange<FFrameNumber>::All(), nullptr, &Handles);
					}
					else
					{
						for (const FFrameNumber Tick : Ticks)
						{
							AppendKeyHandlesAtTick(Channel, Tick, Handles);
						}
					}
					if (Handles.IsEmpty())
					{
						return;
					}

					if (!bModifiedSection)
					{
						RigSection->SetFlags(RF_Transactional);
						RigSection->Modify();
						bModifiedSection = true;
					}
					Channel.DeleteKeys(Handles);
				});
			bDeletedAnyKey |= bModifiedSection;
		}

		if (!bDeletedAnyKey)
		{
			Transaction.Cancel();
			return false;
		}
		NotifyKeysChanged(Sequencer);
		return true;
	}

	bool FAnimGenOfflineTargetPoseKeyingDriver::Undo()
	{
		return GEditor != nullptr && GEditor->UndoTransaction();
	}

	void FAnimGenOfflineTargetPoseKeyingDriver::GetTargetPoseKeyTicks(const UAnimGenOfflineGeneratorSection& Section, TArray<FFrameNumber>& OutTicks)
	{
		OutTicks.Reset();

		UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		const FMovieSceneAudioTriggerChannel* Channel = Generator ? Generator->GetTargetPoseChannel() : nullptr;
		if (!Channel)
		{
			return;
		}
		const TArrayView<const FFrameNumber> KeyTimes = Channel->GetTimes();
		OutTicks.Append(KeyTimes.GetData(), KeyTimes.Num());
		OutTicks.Sort();
	}

	void FAnimGenOfflineTargetPoseKeyingDriver::GetControlRigKeyTicks(ISequencer& Sequencer, const FGuid& BindingGuid, TArray<FFrameNumber>& OutTicks)
	{
		OutTicks.Reset();

		TArray<UMovieSceneControlRigParameterSection*> RigSections;
		CollectControlRigSections(Sequencer, BindingGuid, RigSections);
		TArray<FRigControlElement*> ControlsScratch;
		TArray<FFrameNumber> KeyTimes;
		for (UMovieSceneControlRigParameterSection* RigSection : RigSections)
		{
			FAnimGenOfflineEditorHelpers::VisitAnimatableControlChannels(*RigSection, ControlsScratch,
				[&OutTicks, &KeyTimes](FMovieSceneChannel& Channel)
				{
					KeyTimes.Reset();
					Channel.GetKeys(TRange<FFrameNumber>::All(), &KeyTimes, nullptr);
					for (const FFrameNumber KeyTime : KeyTimes)
					{
						OutTicks.AddUnique(KeyTime);
					}
				});
		}
		OutTicks.Sort();
	}


	// 1. Create key navigation buttons with live insertion availability and previous and next times.
	// 2. Verify navigation remains available while insertion follows live state and widget enablement.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineKeyNavigationAvailabilityTest,
		"Animation.AnimGenOffline.Core.Sequencer.KeyNavigationAvailability", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineKeyNavigationAvailabilityTest::RunTest(const FString& Parameters)
	{
		bool bCanAddKey = false;
		int32 NumAddedKeys = 0;
		FFrameTime CurrentTime(60);
		const TSharedRef<UE::Sequencer::FViewModel> Model = MakeShared<UE::Sequencer::FViewModel>();
		const TSharedRef<SAnimGenOfflineKeyNavigationButtons> Buttons = SNew(SAnimGenOfflineKeyNavigationButtons, Model,
			MakeAttributeLambda([&bCanAddKey]()
			{
				return bCanAddKey;
			}))
			.Time_Lambda([&CurrentTime]()
			{
				return CurrentTime;
			})
			.GetNavigatableTimes_Lambda([](TArray<FFrameNumber>& OutTimes)
			{
				OutTimes.Reserve(2);
				OutTimes.Add(FFrameNumber(30));
				OutTimes.Add(FFrameNumber(90));
			})
			.OnSetTime_Lambda([&CurrentTime](FFrameTime Time)
			{
				CurrentTime = Time;
			})
			.OnAddKey_Lambda([&NumAddedKeys](FFrameTime Time, TSharedPtr<UE::Sequencer::FViewModel> DataModel)
			{
				++NumAddedKeys;
			});
		TestFalse(TEXT("Key insertion starts disabled"), Buttons->IsAddKeyEnabled());
		Buttons->OnAddKeyClicked();
		TestEqual(TEXT("Disabled insertion does not invoke its delegate"), NumAddedKeys, 0);
		Buttons->OnPreviousKeyClicked();
		TestEqual(TEXT("Disabled insertion still permits previous navigation"), CurrentTime, FFrameTime(30));
		Buttons->OnNextKeyClicked();
		TestEqual(TEXT("Disabled insertion still permits next navigation"), CurrentTime, FFrameTime(90));
		bCanAddKey = true;
		TestTrue(TEXT("Live channel state enables insertion"), Buttons->IsAddKeyEnabled());
		Buttons->OnAddKeyClicked();
		TestEqual(TEXT("Enabled insertion invokes its delegate"), NumAddedKeys, 1);
		bCanAddKey = false;
		Buttons->OnAddKeyClicked();
		TestEqual(TEXT("Changing channel state disables insertion immediately"), NumAddedKeys, 1);
		bCanAddKey = true;
		Buttons->SetEnabled(false);
		Buttons->OnAddKeyClicked();
		TestEqual(TEXT("Disabled widget cannot invoke insertion"), NumAddedKeys, 1);
		return true;
	}

	// 1. Resolve the plugin namespace of test paths for Core, three grouped generator plugins, an ungrouped generator, ungrouped Core, a grouped plugin root and an empty path.
	// 2. Expect Core to resolve to AnimGenOffline, each grouped plugin and its root to its own name, ungrouped paths to keep their first segment and an empty path to give no namespace.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineTestPluginNamespaceTest,
		"Animation.AnimGenOffline.Core.Tests.PluginNamespaces", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineTestPluginNamespaceTest::RunTest(const FString& Parameters)
	{
		TestTrue(TEXT("Core cleanup resolves to the AnimGenOffline module"),
			GetTestPluginNamespace(TEXT("Animation.AnimGenOffline.Core.Data.FrameData")) == TEXT("AnimGenOffline"));
		TestTrue(TEXT("A generator plugin cleanup uses its own plugin boundary"),
			GetTestPluginNamespace(TEXT("Animation.AnimGenOffline.ExampleGenerator.Numerical.MotionCorrection")) == TEXT("ExampleGenerator"));
		TestTrue(TEXT("A second generator plugin cleanup uses its own plugin boundary"),
			GetTestPluginNamespace(TEXT("Animation.AnimGenOffline.SecondGenerator.Native.ClipBoundaries")) == TEXT("SecondGenerator"));
		TestTrue(TEXT("A third generator plugin cleanup uses its own plugin boundary"),
			GetTestPluginNamespace(TEXT("Animation.AnimGenOffline.ThirdGenerator.MovementSource.Migration")) == TEXT("ThirdGenerator"));
		TestTrue(TEXT("An ungrouped generator retains its module namespace"),
			GetTestPluginNamespace(TEXT("OtherGenerator.Integration.Generation")) == TEXT("OtherGenerator"));
		TestTrue(TEXT("Ungrouped Core tests retain their own namespace"),
			GetTestPluginNamespace(TEXT("Core.Containers.Array")) == TEXT("Core"));
		TestTrue(TEXT("A grouped plugin root retains its namespace"),
			GetTestPluginNamespace(TEXT("Animation.AnimGenOffline.ExampleGenerator")) == TEXT("ExampleGenerator"));
		TestTrue(TEXT("An empty test path has no namespace"), GetTestPluginNamespace(FStringView()).IsEmpty());
		return true;
	}

} // namespace UE::AnimGenOffline::Tests

#endif // WITH_DEV_AUTOMATION_TESTS
