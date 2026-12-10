// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimationRuntime.h"
#include "BoneContainer.h"
#include "Animation/BoneReference.h"
#include "Animation/NodeMappingContainer.h"
#include "Tools/ControlRigHierarchyMappings.h"
#include "AnimGenOfflineGeneratorTrackEditor.h"
#include "ControlRigSequencerEditorLibrary.h"
#include "Animation/SkeletalMeshActor.h"
#include "Engine/World.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "Types/SlateAttributeMetaData.h"
#include "MVVM/Extensions/IOutlinerExtension.h"
#include "MVVM/ViewModels/ObjectBindingModel.h"
#include "MVVM/ViewModels/OutlinerColumns/OutlinerColumnTypes.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/SBoxPanel.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineMovementSource.h"
#include "AnimGenOfflineTargetPoseData.h"
#include "Tests/AnimGenOfflineDrawSplineTest.h"
#include "AnimGenOfflineControlRigListener.h"
#include "AnimGenOfflineEdMode.h"
#include "EditorModeManager.h"
#include "AnimGenOfflineActorTransformSources.h"
#include "AnimGenOfflineHelpers.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "AnimGenOfflineControlRigPoseFit.h"
#include "AnimGenOfflineControlRigPoseImport.h"
#include "AnimGenOfflineCharacterRigSelection.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Animation/Skeleton.h"
#include "AnimGenOfflineCharacterFavoriteUsageStore.h"
#include "Framework/Application/SlateApplication.h"
#include "ControlRigAssetReference.h"
#include "ControlRigRuntimeAsset.h"
#include "ControlRigEditorAsset.h"
#include "Rigs/RigHierarchyController.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineEditorSettings.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "AnimGenOfflineMenuActions.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineRegistry.h"
#include "AnimGenOfflineTargetPoseSampling.h"
#include "Animation/AnimSequence.h"
#include "Channels/MovieSceneChannel.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "ControlRig.h"
#include "CoreGlobals.h"
#include "ControlRigObjectBinding.h"
#include "IControlRigObjectBinding.h"
#include "ControlRigGizmoActor.h"
#include "LevelEditorViewport.h"
#include "Slate/SceneViewport.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Engine/SkeletalMesh.h"
#include "ReferenceSkeleton.h"
#include "Units/Execution/RigUnit_BeginExecution.h"
#include "Units/Execution/RigUnit_InverseExecution.h"
#include "ISequencer.h"
#include "HAL/PlatformTime.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopedCVar.h"
#include "MovieSceneBinding.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "MovieScene.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/FKControlRig.h"
#include "Units/Execution/RigUnit_BeginExecution.h"
#include "SAnimGenOfflineAddCharacterDialog.h"
#include "ScopedTransaction.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "HAL/ThreadSafeCounter.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "Tests/AnimGenOfflineRegressionFixtures.h"
#include "Tests/AnimGenOfflineTestFixtures.h"
#include "Tests/AutomationCommon.h"
#include "UObject/UnrealType.h"
#include "UObject/Package.h"
#include "UObject/ObjectKey.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/StrongObjectPtr.h"

#include <atomic>

namespace UE::AnimGenOffline::Tests
{
	bool TestComponentSpacePose(FAutomationTestBase& Test, const USkeletalMeshComponent& MeshComponent,
		TConstArrayView<FTransform> ExpectedPose, const TCHAR* Context)
	{
		const USkeletalMesh* SkeletalMesh = MeshComponent.GetSkeletalMeshAsset();
		if (!Test.TestNotNull(TEXT("Pose comparison mesh asset"), SkeletalMesh) || !SkeletalMesh)
		{
			return false;
		}
		const TArray<FTransform>& ActualPose = MeshComponent.GetComponentSpaceTransforms();
		if (!Test.TestEqual(Context, ActualPose.Num(), ExpectedPose.Num()))
		{
			return false;
		}
		for (int32 BoneIndex = 0; BoneIndex < ExpectedPose.Num(); ++BoneIndex)
		{
			if (!ExpectedPose[BoneIndex].Equals(ActualPose[BoneIndex], 0.01))
			{
				return Test.TestTrue(FString::Printf(TEXT("%s: bone %s expected %s, actual %s"), Context,
					*SkeletalMesh->GetRefSkeleton().GetBoneName(BoneIndex).ToString(),
					*ExpectedPose[BoneIndex].ToString(), *ActualPose[BoneIndex].ToString()), false);
			}
		}
		return true;
	}

	struct FScopedTestMeshLOD
	{
		explicit FScopedTestMeshLOD(USkeletalMeshComponent& InMeshComponent)
			: MeshComponent(InMeshComponent), PreviousLOD(InMeshComponent.GetForcedLOD())
		{
			MeshComponent.SetForcedLOD(1);
			MeshComponent.UpdateLODStatus();
		}

		~FScopedTestMeshLOD()
		{
			MeshComponent.SetForcedLOD(PreviousLOD);
			MeshComponent.UpdateLODStatus();
		}

		USkeletalMeshComponent& MeshComponent;
		int32 PreviousLOD;
	};

	// Restores the Control Rig edit mode activation on every exit path, for cases that deactivate it on purpose.
	struct FScopedTestControlRigEditMode
	{
		FScopedTestControlRigEditMode()
			: bWasActive(GLevelEditorModeTools().IsModeActive(FControlRigEditMode::ModeName))
		{
		}

		~FScopedTestControlRigEditMode()
		{
			if (bWasActive && !GLevelEditorModeTools().IsModeActive(FControlRigEditMode::ModeName))
			{
				GLevelEditorModeTools().ActivateMode(FControlRigEditMode::ModeName);
			}
		}

		bool bWasActive;
	};

	struct FScopedTestControlRigViewport
	{
		FLevelEditorViewportClient* ViewportClient = nullptr;
		UObject* Settings = nullptr;
		FBoolProperty* HideShapesProperty = nullptr;
		bool bPreviousHideShapes = false;

		bool Initialize(FAutomationTestBase& Test)
		{
			if (!GEditor)
			{
				Test.AddError(TEXT("Control Rig viewport coverage requires the editor"));
				return false;
			}
			const TArray<FLevelEditorViewportClient*>& ViewportClients = GEditor->GetLevelViewportClients();
			ViewportClient = ViewportClients.IsEmpty() ? nullptr : ViewportClients[0];
			if (!ViewportClient)
			{
				Test.AddError(TEXT("Control Rig viewport coverage requires a level viewport"));
				return false;
			}
			UClass* SettingsClass = FindObject<UClass>(nullptr, TEXT("/Script/ControlRigEditor.ControlRigEditModeSettings"));
			Settings = SettingsClass ? SettingsClass->GetDefaultObject() : nullptr;
			HideShapesProperty = Settings ? FindFProperty<FBoolProperty>(Settings->GetClass(), TEXT("bHideControlShapes")) : nullptr;
			if (!Settings || !HideShapesProperty)
			{
				Test.AddError(TEXT("Control Rig viewport coverage requires a level viewport and shape visibility settings"));
				return false;
			}
			bPreviousHideShapes = HideShapesProperty->GetPropertyValue_InContainer(Settings);
			HideShapesProperty->SetPropertyValue_InContainer(Settings, false);
			return true;
		}

		~FScopedTestControlRigViewport()
		{
			if (Settings && HideShapesProperty)
			{
				HideShapesProperty->SetPropertyValue_InContainer(Settings, bPreviousHideShapes);
			}
		}
	};

	class FControlRigDragViewport : public FSceneViewport
	{
	public:
		FControlRigDragViewport()
			: FSceneViewport(TSharedPtr<SViewport>())
		{
		}

		virtual bool KeyState(FKey Key) const override
		{
			return Key == EKeys::LeftMouseButton;
		}
	};

	class SManualCharacterOutlinerRow : public UE::Sequencer::ISequencerTreeViewRow
	{
	public:
		SLATE_BEGIN_ARGS(SManualCharacterOutlinerRow) {}
		SLATE_END_ARGS()

		void Construct(const FArguments& Arguments)
		{
		}

		virtual bool IsColumnVisible(const FName& ColumnName) const override
		{
			return ColumnName == UE::Sequencer::FCommonOutlinerNames::Nav;
		}
	};

	TSharedRef<SHorizontalBox> BuildManualCharacterControls(ISequencer& Sequencer, const FMovieSceneBinding& Binding)
	{
		using namespace UE::Sequencer;
		const TSharedRef<SHorizontalBox> Controls = SNew(SHorizontalBox);
		const TViewModelPtr<FObjectBindingModel> BindingModel = MakeShared<FObjectBindingModel>(nullptr, Binding);
		const FCreateOutlinerViewParams ViewParams(SNew(SManualCharacterOutlinerRow), nullptr);
		FAnimGenOfflineGeneratorTrackEditor TrackEditor(Sequencer.AsShared());
		TrackEditor.BuildObjectBindingColumnWidgets([Controls]() { return Controls; }, BindingModel, ViewParams, FCommonOutlinerNames::Nav);
		return Controls;
	}

	struct FControlRigAuthoringState
	{
		TSharedPtr<FAnimGenOfflineTestLevelSequence> Sequence;
		FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Creation;
		bool bPreviousLiveUpdate = false;
		bool bPreviousAllowPosingInViewMode = true;
		bool bInitialized = false;
		bool bRegisteredDrawSplineGenerator = false;
		TWeakObjectPtr<ASkeletalMeshActor> ManualActor;

		bool Initialize(
			FAutomationTestBase& Test,
			bool bUseGeneratorRig = false,
			bool bAllowPosingInViewMode = true)
		{
			UAnimGenOfflineEditorSettings* Settings = GetMutableDefault<UAnimGenOfflineEditorSettings>();
			if (Settings == nullptr)
			{
				Test.AddError(TEXT("Editor settings are unavailable"));
				return false;
			}
			FBoolProperty* AllowPosingProperty = FindFProperty<FBoolProperty>(Settings->GetClass(), FName("bAllowPosingInViewMode"));
			Test.TestNotNull(TEXT("Allow posing in view mode property"), AllowPosingProperty);
			if (AllowPosingProperty == nullptr)
			{
				return false;
			}
			bPreviousAllowPosingInViewMode = Settings->IsPosingAllowedInViewMode();
			AllowPosingProperty->SetPropertyValue_InContainer(Settings, bAllowPosingInViewMode);
			bPreviousLiveUpdate = GetDefault<UAnimGenOfflineEditorUserState>()->IsLiveUpdateEnabled();
			GetMutableDefault<UAnimGenOfflineEditorUserState>()->SetLiveUpdateEnabled(false);
			FAnimGenOfflineRegistry& Registry = FModuleManager::GetModuleChecked<FAnimGenOfflineModule>("AnimGenOffline").GetRegistry();
			Registry.RegisterPoseGenerator(UAnimGenOfflineRegressionGenerator::StaticClass(), &UAnimGenOfflineRegressionEditor::MakeInstance);
			bInitialized = true;
			Sequence = MakeShared<FAnimGenOfflineTestLevelSequence>(TEXT("LS_ControlRigAuthoring"));
			FAnimGenOfflineAddCharacterOptions Options;
			Options.PoseGeneratorClass = UAnimGenOfflineRegressionGenerator::StaticClass();
			Options.SkeletalMeshPath = GetDefault<UAnimGenOfflineRegressionGenerator>()->GetGenerationSkeletalMeshPath();
			Options.bCreateSpline = false;
			Options.bAddTransformTrack = false;
			Options.bSetupLayeredControlRig = true;
			if (bUseGeneratorRig)
			{
				Options.ControlRigAssetPath = GetDefault<UAnimGenOfflineRegressionGenerator>()->GetControlRigAssetPath();
			}
			if (!Sequence->IsOpen() || !FAnimGenOfflineMenuActions::AddCharacter(Options, Creation))
			{
				return false;
			}
			UAnimGenOfflineGeneratorSection* GeneratorSection = Creation.GeneratorSection.Get();
			Test.TestNotNull(TEXT("Created generator section"), GeneratorSection);
			if (GeneratorSection == nullptr)
			{
				return false;
			}
			GeneratorSection->SetRange(TRange<FFrameNumber>(0, 2400));
			return true;
		}

		~FControlRigAuthoringState()
		{
			if (Sequence)
			{
				Sequence->Close();
			}
			if (ASkeletalMeshActor* Actor = ManualActor.Get())
			{
				if (UWorld* World = Actor->GetWorld())
				{
					World->DestroyActor(Actor);
				}
			}
			if (bInitialized)
			{
				FAnimGenOfflineRegistry& Registry = FModuleManager::GetModuleChecked<FAnimGenOfflineModule>("AnimGenOffline").GetRegistry();
				UAnimGenOfflineGeneratorSection* GeneratorSection = Creation.GeneratorSection.Get();
				if (GeneratorSection)
				{
					Registry.RemovePoseGeneratorEditorInstance(GeneratorSection->GetPoseGenerator());
				}
				Registry.UnregisterPoseGenerator(UAnimGenOfflineRegressionGenerator::StaticClass());
				if (bRegisteredDrawSplineGenerator)
				{
					Registry.UnregisterPoseGenerator(UAnimGenOfflineDrawSplineTestGenerator::StaticClass());
				}
				GetMutableDefault<UAnimGenOfflineEditorUserState>()->SetLiveUpdateEnabled(bPreviousLiveUpdate);
				UAnimGenOfflineEditorSettings* Settings = GetMutableDefault<UAnimGenOfflineEditorSettings>();
				if (Settings == nullptr)
				{
					return;
				}
				FBoolProperty* AllowPosingProperty = FindFProperty<FBoolProperty>(Settings->GetClass(), FName("bAllowPosingInViewMode"));
				if (AllowPosingProperty)
				{
					AllowPosingProperty->SetPropertyValue_InContainer(Settings, bPreviousAllowPosingInViewMode);
				}
			}
		}

		bool PublishGeneratedPose(USkeletalMesh& Mesh, double RootStep = 20.0, int32 NumFrames = 3)
		{
			const FReferenceSkeleton& Skeleton = Mesh.GetRefSkeleton();
			TArray<FName> BoneNames;
			BoneNames.Reserve(Skeleton.GetNum());
			for (int32 BoneIndex = 0; BoneIndex < Skeleton.GetNum(); ++BoneIndex)
			{
				BoneNames.Add(Skeleton.GetBoneName(BoneIndex));
			}
			FAnimGenOfflineFrameData Data(NumFrames, BoneNames, FFrameRate(30, 1));
			for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
			{
				for (int32 BoneIndex = 0; BoneIndex < Skeleton.GetNum(); ++BoneIndex)
				{
					FTransform Transform = Skeleton.GetRefBonePose()[BoneIndex];
					if (BoneIndex == 0)
					{
						Transform.AddToTranslation(FVector(RootStep * FrameIndex, 0.0, 0.0));
					}
					Data.SetBoneTransform(FrameIndex, BoneIndex, Transform);
				}
			}
			UAnimGenOfflineGeneratorSection* GeneratorSection = Creation.GeneratorSection.Get();
			if (!GeneratorSection)
			{
				return false;
			}
			UAnimSequence* Animation = NewObject<UAnimSequence>(GeneratorSection);
			Data.ToAnimSequence(&Mesh, *Animation);
			GeneratorSection->SetFrameData(MoveTemp(Data));
			GeneratorSection->SetAnimSequence(*Animation);
			GeneratorSection->SetNeedsRegenerate(false);
			return true;
		}
	};
}

// 1. Create an isolated character with a managed absolute rig and generated motion, then run the selected scenario below.
// 2. DirectGeneratedPreviewAvailability checks mute, locking, hidden previews, and shape reuse without adding keys.
// 3. DirectGeneratedDrag applies two viewport deltas and checks visible motion before release, persistent keys, and generated scrubbing.
// 4. DirectGeneratedScrubAutoKey repeats the drag with AutoKey enabled and verifies scrubbing adds no keys.
//    DirectGeneratedTransaction holds a mouse down transaction and verifies ticks before movement leave target keys empty.
//    DirectGeneratedRebind repeats unbinding and checks fresh and cached preview binding.
// 5. DirectGeneratedTrajectory repeats the world pose checks with a translated and rotated generated actor track.
//    DirectGeneratedNewTrajectory creates sources during the temporary edit and verifies scrubbing switches to generated placement.
// 6. DirectGeneratedPlayback starts playback during the edit and verifies generated pose evaluation resumes at advancing times.
//    DirectGeneratedSectionRemoved removes the section and verifies the temporary edit ends and viewing returns.
//    DirectGeneratedReadOnly locks the sequence, verifies the edit ends, and rejects further generated pose editing.
// 7. DirectGeneratedUndo undoes and redoes the adjustment, checking target and rig keys and temporary edit state.
//    DirectGeneratedModes explicitly enables authored editing and verifies scrubbing keeps that persistent choice.
// 8. TrajectoryMultipleTurns publishes 90 samples with 20 degree yaw increments and verifies continuous rotation channels.
//    TrajectoryEmptyUndo also verifies undo restores an existing empty authoring track and redo restores its default section.
// 9. TrajectorySources, TrajectoryAuthored, and TrajectoryImport establish independent authored and generated transform sources.
//     Author two rig samples or import a generated pose, replace generated trajectory data, and verify authored channels and handles survive.
//     Scrub repeatedly, sample in a scoped override, duplicate the sequence, and check placement outside generated ranges and undo/redo.
//     Clear generated output and verify the authored pose and placement remain available.
// 10. TrajectoryAuthored starts with authored transform curves. TrajectoryImport verifies capture preserves viewing before enabling editing.
//     TrajectorySources also tests first publication undo/redo, overlapping and disjoint sections, and clearing one of multiple outputs.
// 11. EditInterpolationIsolated authors two root keys, replaces generated motion, and compares repeated authored scrubs and isolated samples.
//     Verify switching to generated viewing exposes the new output, undo/redo remains stable, and inconsistent mute state is repaired.
// 12. GeneratedPose and GeneratedPoseEditMode capture a generated pose and preserve the prior viewing choice.
//     Compare captured and isolated authored bones, enable editing when needed, move the root, and verify the section becomes outdated.
// 13. GeneratedPoseUndo undoes and redoes captured target and rig keys while preserving generated viewing.
//     GeneratedPoseTargetPin and GeneratedPoseOffGridPin verify an existing target pins the rig on the model frame grid.
//     Notify a rig channel change and verify source recapture is scheduled without creating an off grid key.
// 14. GeneratedPoseRollback removes the rig destination after partial multiple frame keying and verifies failed capture restores channels,
//     key handles, and section range.
// 15. ModesPreserveChannels toggles viewing and editing through undo/redo and compares defaults, values, times, tangents, handles,
//     channel revision, and outdated state.
// 16. Completion checks background, stale explicit, and current explicit completions, preserving newer choices and authored channels.
//     Only a current explicit completion switches back to generated viewing.
// 17. SamplingRestoresState samples authored data while the rig is muted and verifies playhead, both mute states, and input serial restore.
//     ReadOnly rejects mode changes and capture with a diagnostic. UnrelatedRig verifies another rig remains unchanged.
// 18. DuplicateSequence verifies the copied association points to the copied rig track and retains channels and viewing state.
// 19. ViewModePosingDisabled checks startup and live disabling, verifies no preview events or construction, and restores posing.
//     Verify disabled viewing rejects viewport posing while explicit capture and authored editing remain available.
// 20. GeneratedPoseChannels selects hands, hips and feet, all targets, or none, with viewing and disabled posing variants.
//     Verify only enabled channels receive capture keys and undo and redo preserve the mode and captured poses.
// 21. TrajectorySwitch checks viewing, editing, muted, shared, and invalid shared sources when generated movement is disabled.
//     Verify authored placement returns, shared output survives, invalid output rolls back, and undo and redo preserve pose mode.
// 22. GeneratedPoseBaseLayer verifies capture keys the absolute base without changing additive layer channels.
// 23. GeneratedPoseAssociationRollback locks an unassociated destination and verifies failed capture restores association state.
//     Reject generated pose editing without leaving an undo entry in the isolated transaction buffer.
// 24. GeneratedPoseKeyingIsolation verifies imports and baking preserve defaults, unrelated rig keys, locks, and AutoKey behavior.
// 25. DirectGeneratedUnmanagedDrag verifies dragging leaves the rig unassociated, skips generated editing, and creates no target.
// 26. CompletionPreservesUnmanagedRig verifies background and explicit completion preserve unassociated rig curves and key identities.
// 27. Release the authoring fixture, close temporary sequences, destroy created actors, and restore temporary editor settings.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FAnimGenOfflineControlRigAuthoringTest, "Animation.AnimGenOffline.Core.Sequencer.ControlRigAuthoring",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FAnimGenOfflineControlRigAuthoringTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {TEXT("TrajectoryMultipleTurns"), TEXT("TrajectoryEmptyUndo"), TEXT("GeneratedPoseTargetPin"), TEXT("GeneratedPoseOffGridPin"), TEXT("GeneratedPoseRollback"), TEXT("DirectGeneratedPreviewAvailability"), TEXT("DirectGeneratedDrag"), TEXT("DirectGeneratedScrubAutoKey"), TEXT("DirectGeneratedTransaction"), TEXT("DirectGeneratedRebind"), TEXT("DirectGeneratedUndo"), TEXT("DirectGeneratedTrajectory"), TEXT("DirectGeneratedModes"), TEXT("DirectGeneratedReadOnly"), TEXT("DirectGeneratedSectionRemoved"), TEXT("DirectGeneratedNewTrajectory"), TEXT("DirectGeneratedPlayback"), TEXT("EditInterpolationIsolated"), TEXT("TrajectorySources"), TEXT("TrajectoryAuthored"), TEXT("TrajectoryImport"), TEXT("ModesPreserveChannels"), TEXT("GeneratedPose"), TEXT("GeneratedPoseTrajectory"), TEXT("GeneratedPoseEditMode"), TEXT("GeneratedPoseUndo"), TEXT("Completion"), TEXT("CompletionPreservesUnmanagedRig"),
		TEXT("SamplingRestoresState"), TEXT("ReadOnly"), TEXT("UnrelatedRig"), TEXT("DuplicateSequence")};
	Names.Append({TEXT("TrajectorySwitchShared"), TEXT("TrajectorySwitchInvalidShared"), TEXT("TrajectorySwitchView"), TEXT("TrajectorySwitchEdit"), TEXT("TrajectorySwitchMuted"), TEXT("DirectGeneratedUnmanagedDrag"), TEXT("GeneratedPoseBaseLayer"), TEXT("GeneratedPoseAssociationRollback"), TEXT("GeneratedPoseChannelsHands"), TEXT("GeneratedPoseChannelsHandsEditMode"),
		TEXT("GeneratedPoseChannelsHipsFeet"), TEXT("GeneratedPoseChannelsAll"), TEXT("GeneratedPoseChannelsNone"),
		TEXT("GeneratedPoseChannelsHandsPosingDisabled"), TEXT("GeneratedPoseChannelsAllPosingDisabled"),
		TEXT("ViewModePosingDisabledStartup"), TEXT("ViewModePosingDisabledLive"), TEXT("GeneratedPoseKeyingIsolation")});
	Commands = Names;
}

bool FAnimGenOfflineControlRigAuthoringTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;

	const int32 NumAnimationDuplicates = Parameters == TEXT("TrajectorySources") ? 3 :
		(Parameters == TEXT("DuplicateSequence") || Parameters == TEXT("TrajectoryAuthored") || Parameters == TEXT("TrajectoryImport") ? 1 : 0);
	if (NumAnimationDuplicates > 0)
	{
		AddExpectedMessage(TEXT("EnsureDependenciesAreLoaded: \\[ConditionalPostLoad Dependency\\] .*LS_ControlRigAuthoring[^\\r\\n]*\\.AnimSequence_[0-9]+\\.AssetImportData"),
			ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, NumAnimationDuplicates);
	}

	const TSharedRef<FControlRigAuthoringState> State = MakeShared<FControlRigAuthoringState>();
	if (!TestTrue(TEXT("Create authoring character"), State->Initialize(*this,
		Parameters == TEXT("DirectGeneratedPreviewAvailability"),
		Parameters != TEXT("ViewModePosingDisabledStartup") && !Parameters.EndsWith(TEXT("PosingDisabled")))))
	{
		return false;
	}
	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FFunctionLatentCommand>([this, State, Parameters]()
	{
		const TSharedPtr<ISequencer> Sequencer = State->Sequence->GetSequencer();
		UAnimGenOfflineGeneratorSection* Section = State->Creation.GeneratorSection.Get();
		TestTrue(TEXT("Sequence remains open"), Sequencer.IsValid());
		TestNotNull(TEXT("Generator section"), Section);
		if (!Sequencer || Section == nullptr)
		{
			return true;
		}
		const FGuid Binding = Section->GetBindingGuid();
		UMovieScene* OwnerMovieScene = Section->GetMovieScene();
		if (!OwnerMovieScene)
		{
			AddError(TEXT("The authoring section requires a movie scene"));
			return true;
		}
		const auto GetTargetKeyCount = [this, Section]() -> int32
		{
			UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
			if (!Generator)
			{
				AddError(TEXT("Target key validation requires a pose generator"));
				return INDEX_NONE;
			}
			FMovieSceneAudioTriggerChannel* TargetChannel = Generator->GetTargetPoseChannel();
			if (!TargetChannel)
			{
				AddError(TEXT("Target key validation requires a target channel"));
				return INDEX_NONE;
			}
			return TargetChannel->GetNumKeys();
		};
		UMovieSceneControlRigParameterTrack* Track = FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, Binding);
		TestNotNull(TEXT("Managed rig"), Track);
		if (Track == nullptr)
		{
			return true;
		}
		UControlRig* ControlRig = Track->GetControlRig();
		TestNotNull(TEXT("Rig instance"), ControlRig);
		if (ControlRig == nullptr)
		{
			return true;
		}
		TestFalse(TEXT("New rig is absolute"), ControlRig->IsAdditive());
		TestFalse(TEXT("New characters view generated output"), FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, Binding));
		if (!TestEqual(TEXT("New character creates only the authoring rig section"), Track->GetAllSections().Num(), 1))
		{
			return true;
		}
		UMovieSceneControlRigParameterSection* RigSection = Cast<UMovieSceneControlRigParameterSection>(Track->GetAllSections()[0]);
		USkeletalMeshComponent* MeshComponent = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(Section, *Sequencer);
		TestNotNull(TEXT("Rig section"), RigSection);
		TestNotNull(TEXT("Character mesh"), MeshComponent);
		if (RigSection == nullptr || MeshComponent == nullptr)
		{
			return true;
		}
		USkeletalMesh* SkeletalMesh = MeshComponent->GetSkeletalMeshAsset();
		TestNotNull(TEXT("Character mesh asset"), SkeletalMesh);
		if (SkeletalMesh == nullptr)
		{
			return true;
		}
		if (Parameters.StartsWith(TEXT("GeneratedPoseChannels")))
		{
			UAnimGenOfflineDrawSplineTestGenerator* Generator = NewObject<UAnimGenOfflineDrawSplineTestGenerator>(Section);
			Generator->EffectorTargetChannels.Reserve(GetEffectorValues().Num());
			for (const EAnimGenOfflineEffector Effector : GetEffectorValues())
			{
				Generator->EffectorTargetChannels.Add(Effector);
			}
			FAnimGenOfflineRegistry& Registry = FModuleManager::GetModuleChecked<FAnimGenOfflineModule>("AnimGenOffline").GetRegistry();
			Registry.RemovePoseGeneratorEditorInstance(Section->GetPoseGenerator());
			Registry.RegisterPoseGenerator(UAnimGenOfflineDrawSplineTestGenerator::StaticClass(), &UAnimGenOfflineRegressionEditor::MakeInstance);
			State->bRegisteredDrawSplineGenerator = true;
			Section->SetPoseGenerator(Generator, false);
		}
		const FScopedTestMeshLOD MeshLOD(*MeshComponent);
		const int32 NumGeneratedFrames = Parameters == TEXT("GeneratedPoseKeyingIsolation") ? 4 : 3;
		Section->SetRange(TRange<FFrameNumber>(0, NumGeneratedFrames * 800));
		if (!TestTrue(TEXT("Publish generated motion"), State->PublishGeneratedPose(*SkeletalMesh, 20.0, NumGeneratedFrames)))
		{
			return true;
		}
		Sequencer->SetLocalTimeDirectly(FFrameNumber(800));
		TArrayView<FMovieSceneFloatChannel*> Channels = RigSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
		TestTrue(TEXT("Rig exposes pose channels"), Channels.Num() > 0);
		if (Channels.IsEmpty() || Channels[0] == nullptr)
		{
			return true;
		}

		if (Parameters.StartsWith(TEXT("ViewModePosingDisabled")))
		{
			UControlRig* Rig = Track->GetControlRig();
			UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
			UAnimGenOfflineEditorSettings* Settings = GetMutableDefault<UAnimGenOfflineEditorSettings>();
			if (Rig == nullptr || Generator == nullptr || Settings == nullptr)
			{
				AddError(TEXT("View mode posing requires a rig, generator, and editor settings"));
				return true;
			}
			FBoolProperty* AllowPosingProperty = FindFProperty<FBoolProperty>(Settings->GetClass(), FName("bAllowPosingInViewMode"));
			FMovieSceneAudioTriggerChannel* TargetChannel = Generator->GetTargetPoseChannel();
			if (AllowPosingProperty == nullptr || TargetChannel == nullptr)
			{
				AddError(TEXT("View mode posing requires its setting property and a target channel"));
				return true;
			}
			if (Parameters == TEXT("ViewModePosingDisabledLive"))
			{
				TestTrue(TEXT("Enabled preview ticks"), FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode());
				TestTrue(TEXT("Enabled preview exposes controls"), Rig->GetControlsVisible());
				AllowPosingProperty->SetPropertyValue_InContainer(Settings, false);
			}
			TestTrue(TEXT("Disabled preview ticks"), FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode());
			TestFalse(TEXT("Disabled preview hides controls"), Rig->GetControlsVisible());
			TestTrue(TEXT("Disabled view mode keeps the rig evaluation muted"), Track->IsEvalDisabled());
			FControlRigEditMode* EditMode = static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
			TestTrue(TEXT("Disabled view mode removes viewport posing"), !EditMode || !EditMode->GetControlRigs().Contains(Rig));
			{
				MeshComponent->HandleExistingParallelEvaluationTask(true, true);
				FThreadSafeCounter NumExecutions;
				FThreadSafeCounter NumConstructions;
				const FDelegateHandle ExecutionHandle = Rig->OnExecuted_AnyThread().AddLambda(
					[&NumExecutions](URigVMHost*, const FName&) { NumExecutions.Increment(); });
				const FDelegateHandle ConstructionHandle = Rig->OnPostConstruction_AnyThread().AddLambda(
					[&NumConstructions](UControlRig*, const FName&) { NumConstructions.Increment(); });
				ON_SCOPE_EXIT
				{
					MeshComponent->HandleExistingParallelEvaluationTask(true, true);
					Rig->OnExecuted_AnyThread().Remove(ExecutionHandle);
					Rig->OnPostConstruction_AnyThread().Remove(ConstructionHandle);
					Sequencer->SetPlaybackStatus(EMovieScenePlayerStatus::Stopped);
					Sequencer->SetLocalTimeDirectly(FFrameNumber(800));
				};
				constexpr int32 NumFrames = 3;
				for (const EMovieScenePlayerStatus::Type Status : {EMovieScenePlayerStatus::Stopped, EMovieScenePlayerStatus::Playing})
				{
					Sequencer->SetPlaybackStatus(Status);
					MeshComponent->HandleExistingParallelEvaluationTask(true, true);
					NumExecutions.Reset();
					NumConstructions.Reset();
					double PreviewSeconds = 0.0;
					for (int32 SampleIndex = 0; SampleIndex < NumFrames; ++SampleIndex)
					{
						FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, FFrameNumber((SampleIndex % 3) * 800));
						MeshComponent->TickAnimation(0.0f, false);
						MeshComponent->RefreshBoneTransforms();
						MeshComponent->HandleExistingParallelEvaluationTask(true, true);
						const double PreviewStart = FPlatformTime::Seconds();
						FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode();
						PreviewSeconds += FPlatformTime::Seconds() - PreviewStart;
					}
					MeshComponent->HandleExistingParallelEvaluationTask(true, true);
					TestEqual(TEXT("Disabled view mode executes no rig events"), NumExecutions.GetValue(), 0);
					TestEqual(TEXT("Disabled view mode performs no rig construction"), NumConstructions.GetValue(), 0);
					TestTrue(TEXT("Disabled view mode preserves muted rig evaluation"), Track->IsEvalDisabled());
					AddInfo(FString::Printf(TEXT("Disabled posing %s %s: %d frames, preview %.3f ms/frame, executions %d, constructions %d"),
						*Parameters, Status == EMovieScenePlayerStatus::Playing ? TEXT("playing") : TEXT("scrubbing"), NumFrames,
						PreviewSeconds * 1000.0 / NumFrames, NumExecutions.GetValue(), NumConstructions.GetValue()));
				}
			}
			FText Error;
			TArray<FTransform> PreviewPose;
			FControlRigPoseImportState ImportState;
			TestFalse(TEXT("Disabled view mode rejects preview evaluation"),
				FAnimGenOfflineControlRigAuthoring::UpdateGeneratedPoseControls(*Sequencer, *Section, PreviewPose, Error, ImportState));
			TestTrue(TEXT("Disabled preview does not sample bones"), PreviewPose.IsEmpty());
			TestFalse(TEXT("Disabled view mode rejects generated posing"),
				FAnimGenOfflineControlRigAuthoring::BeginGeneratedPoseEdit(*Sequencer, *Section, Error));
			TestEqual(TEXT("Rejected posing adds no targets"), TargetChannel->GetNumKeys(), 0);
			for (const FMovieSceneFloatChannel* Channel : Channels)
			{
				if (Channel == nullptr)
				{
					AddError(TEXT("Rig channel is unavailable"));
					continue;
				}
				TestEqual(TEXT("Rejected posing adds no rig keys"), Channel->GetNumKeys(), 0);
			}
			if (!TestTrue(TEXT("Keyframe capture works with posing disabled"),
				FAnimGenOfflineControlRigAuthoring::AddKeyFromGeneratedPose(*Sequencer, *Section, Error)))
			{
				AddError(Error.ToString());
				return true;
			}
			TestEqual(TEXT("Keyframe capture creates a full body target"), TargetChannel->GetNumKeys(), 1);
			TestFalse(TEXT("Keyframe capture preserves view mode"), FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, Binding));
			TestTrue(TEXT("Capture returns to the disabled preview"), FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode());
			TestFalse(TEXT("Capture leaves controls hidden"), Rig->GetControlsVisible());
			if (!TestTrue(TEXT("Edit mode enables posing with the setting disabled"), FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, true)))
			{
				return true;
			}
			TestTrue(TEXT("Edit mode ticks"), FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode());
			TestFalse(TEXT("Edit mode enables rig evaluation"), Track->IsEvalDisabled());
			TestTrue(TEXT("Edit mode exposes controls"), Rig->GetControlsVisible());
			EditMode = static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
			TestTrue(TEXT("Edit mode restores viewport posing"), EditMode && EditMode->GetControlRigs().Contains(Rig));
			FString EditError;
			TestTrue(TEXT("Edit mode can modify the target pose"),
				FAnimGenOfflineTargetPoseKeyingDriver::EditControlRigControl(*Sequencer, Binding, FVector(0.0, 0.0, 10.0), EditError));
			TestTrue(TEXT("Return to view mode"), FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, false));
			TestTrue(TEXT("Returned view mode ticks"), FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode());
			TestFalse(TEXT("Returned view mode hides controls"), Rig->GetControlsVisible());
			AllowPosingProperty->SetPropertyValue_InContainer(Settings, true);
			TestTrue(TEXT("Reenabled preview ticks"), FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode());
			TestTrue(TEXT("Reenabling restores controls at the same frame"), Rig->GetControlsVisible());
			if (!TestTrue(TEXT("Reenabling allows generated pose editing"), FAnimGenOfflineControlRigAuthoring::BeginGeneratedPoseEdit(*Sequencer, *Section, Error)))
			{
				AddError(Error.ToString());
				return true;
			}
			const int32 NumTargetKeys = TargetChannel->GetNumKeys();
			AllowPosingProperty->SetPropertyValue_InContainer(Settings, false);
			TestTrue(TEXT("Disabling an active adjustment ticks"), FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode());
			TestFalse(TEXT("Disabling ends the generated pose adjustment"), FAnimGenOfflineControlRigAuthoring::IsEditingGeneratedPose(*Sequencer, Binding));
			TestTrue(TEXT("Disabling restores generated evaluation"), Track->IsEvalDisabled());
			TestFalse(TEXT("Disabling the adjustment hides controls"), Rig->GetControlsVisible());
			TestEqual(TEXT("Disabling preserves authored targets"), TargetChannel->GetNumKeys(), NumTargetKeys);
			return true;
		}

		if (Parameters.StartsWith(TEXT("GeneratedPoseChannels")))
		{
			UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
			UAnimGenOfflineGeneratorTrack* GeneratorTrack = Section->GetTypedOuter<UAnimGenOfflineGeneratorTrack>();
			if (Generator == nullptr || GeneratorTrack == nullptr)
			{
				AddError(TEXT("Channel capture requires a generator and its owning track"));
				return true;
			}
			const bool bAllChannels = Parameters == TEXT("GeneratedPoseChannelsAll") || Parameters == TEXT("GeneratedPoseChannelsAllPosingDisabled");
			const bool bHipsFeet = Parameters == TEXT("GeneratedPoseChannelsHipsFeet");
			const bool bNoChannels = Parameters == TEXT("GeneratedPoseChannelsNone");
			const bool bEditing = Parameters == TEXT("GeneratedPoseChannelsHandsEditMode");
			const EAnimGenOfflineEffector ExpectedEffectors = bNoChannels ? EAnimGenOfflineEffector::None :
				(bAllChannels ? (EAnimGenOfflineEffector::Hips | EAnimGenOfflineEffector::LeftHand | EAnimGenOfflineEffector::RightHand |
					EAnimGenOfflineEffector::LeftFoot | EAnimGenOfflineEffector::RightFoot) : (bHipsFeet ?
					EAnimGenOfflineEffector::Hips | EAnimGenOfflineEffector::LeftFoot | EAnimGenOfflineEffector::RightFoot :
					EAnimGenOfflineEffector::LeftHand | EAnimGenOfflineEffector::RightHand));
			GeneratorTrack->SetAutoKeyFullBody(bAllChannels);
			for (const EAnimGenOfflineEffector Effector : GetEffectorValues())
			{
				GeneratorTrack->SetAutoKeyEffector(Effector, EnumHasAnyFlags(ExpectedEffectors, Effector));
			}
			if (bEditing && !FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, true))
			{
				AddError(TEXT("Could not enter edit mode before capturing channels"));
				return true;
			}
			TArray<FTransform> GeneratedPose;
			{
				const FScopedControlRigPoseSource Source(*Sequencer, Binding, EControlRigPoseSource::Generated);
				Sequencer->ForceEvaluate();
				MeshComponent->TickAnimation(0.0f, false);
				MeshComponent->RefreshBoneTransforms();
				GeneratedPose = MeshComponent->GetComponentSpaceTransforms();
			}
			FText Error;
			if (!TestTrue(TEXT("Capture generated pose on enabled channels"),
				FAnimGenOfflineControlRigAuthoring::AddKeyFromGeneratedPose(*Sequencer, *Section, Error)))
			{
				AddError(Error.ToString());
				return true;
			}
			TestEqual(TEXT("Channel capture preserves edit/view mode"),
				FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, Binding), bEditing);
			const auto TestChannelKeys = [this, Generator, GeneratorTrack](bool bHasCapturedKeys)
			{
				if (Generator == nullptr || GeneratorTrack == nullptr)
				{
					AddError(TEXT("Channel validation requires a generator and its owning track"));
					return;
				}
				TArray<FAnimGenOfflinePoseTargetChannel> TargetChannels;
				Generator->GetPoseTargetChannels(TargetChannels);
				TestEqual(TEXT("Capture exposes all six target channels"), TargetChannels.Num(), 6);
				for (const FAnimGenOfflinePoseTargetChannel& TargetChannel : TargetChannels)
				{
					if (TargetChannel.Channel == nullptr)
					{
						AddError(TEXT("Target channel is missing"));
						continue;
					}
					const bool bExpectedKey = bHasCapturedKeys && GeneratorTrack->ShouldAutoKeyChannel(TargetChannel.Id);
					TestEqual(FString::Printf(TEXT("%s contains only its enabled capture key"), *TargetChannel.Id.ToString()),
						TargetChannel.Channel->GetNumKeys(), bExpectedKey ? 1 : 0);
					TestEqual(TEXT("Enabled channel keys use the generated frame tick"),
						TargetChannel.Channel->GetData().GetTimes().Contains(FFrameNumber(800)), bExpectedKey);
				}
			};
			TestChannelKeys(true);
			const FAnimGenOfflineTargetPoseData& TargetData = Section->GetTargetPoseData();
			TestEqual(TEXT("Enabled targets share one captured pose"), TargetData.PoseKeyframes.Num(), bNoChannels ? 0 : 1);
			if (!bNoChannels && TargetData.PoseKeyframes.Num() == 1)
			{
				TestEqual(TEXT("Captured pose has only the enabled Full Body constraint"),
					TargetData.PoseKeyframes[0].bIsFullBodyTarget, bAllChannels);
				TestEqual(TEXT("Captured pose has exactly the enabled effector constraints"),
					TargetData.PoseKeyframes[0].Effectors, ExpectedEffectors);
			}
			{
				const FScopedControlRigPoseSource Source(*Sequencer, Binding, EControlRigPoseSource::Authored);
				Sequencer->ForceEvaluate();
				MeshComponent->TickAnimation(0.0f, false);
				MeshComponent->RefreshBoneTransforms();
				TestComponentSpacePose(*this, *MeshComponent, GeneratedPose, TEXT("Channel keys capture the generated pose"));
			}
			if (GEditor == nullptr)
			{
				AddError(TEXT("Undo and redo require the editor"));
				return true;
			}
			if (TestTrue(TEXT("Undo channel capture"), GEditor->UndoTransaction()))
			{
				TestChannelKeys(false);
				TestEqual(TEXT("Undo preserves edit/view mode"),
					FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, Binding), bEditing);
				if (TestTrue(TEXT("Redo channel capture"), GEditor->RedoTransaction()))
				{
					TestChannelKeys(true);
					TestEqual(TEXT("Redo preserves edit/view mode"),
						FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, Binding), bEditing);
				}
			}
			return true;
		}

		FScopedTestControlRigViewport ViewportSettings;
		if ((Parameters == TEXT("DirectGeneratedPreviewAvailability") || Parameters == TEXT("DirectGeneratedDrag")) &&
			!ViewportSettings.Initialize(*this))
		{
			return true;
		}

		if (Parameters == TEXT("DirectGeneratedPreviewAvailability"))
		{
			UControlRig* Rig = Track->GetControlRig();
			if (!Rig)
			{
				AddError(TEXT("Generated preview requires a Control Rig instance"));
				return true;
			}
			TestFalse(TEXT("The preview cache fixture uses a backward solve rig"), Rig->IsA<UFKControlRig>());
			TestTrue(TEXT("Generated preview ticks"), FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode());
			TestTrue(TEXT("Generated preview warms at the same frame"), FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode());
			TestTrue(TEXT("Generated controls are visible"), Rig->GetControlsVisible());
			Track->SetLocalEvalDisabled(true);
			TestTrue(TEXT("Muted preview ticks at the cached frame"), FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode());
			TestFalse(TEXT("A locally muted rig hides cached generated controls"), Rig->GetControlsVisible());
			Track->SetLocalEvalDisabled(false);
			TestTrue(TEXT("Unmuted preview ticks at the same frame"), FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode());
			TestTrue(TEXT("Unmuting restores generated controls"), Rig->GetControlsVisible());
			OwnerMovieScene->SetReadOnly(true);
			TestTrue(TEXT("Locked preview ticks at the cached frame"), FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode());
			TestFalse(TEXT("A locked sequence hides cached generated controls"), Rig->GetControlsVisible());
			OwnerMovieScene->SetReadOnly(false);
			TestTrue(TEXT("Unlocked preview ticks at the same frame"), FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode());
			TestTrue(TEXT("Unlocking restores generated controls"), Rig->GetControlsVisible());
			FLevelEditorViewportClient* ViewportClient = ViewportSettings.ViewportClient;
			UObject* ShapeSettings = ViewportSettings.Settings;
			FBoolProperty* HideShapesProperty = ViewportSettings.HideShapesProperty;
			FControlRigEditMode* EditMode = static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
			URigHierarchy* Hierarchy = Rig->GetHierarchy();
			if (!ViewportClient || !ShapeSettings || !HideShapesProperty || !EditMode || !Hierarchy || SkeletalMesh->GetRefSkeleton().GetNum() == 0)
			{
				AddError(TEXT("Preview reuse requires viewport shapes and an initialized rig hierarchy"));
				return true;
			}
			EditMode->Tick(ViewportClient, 0.0f);
			FName ShapeControl;
			TWeakObjectPtr<AControlRigShapeActor> PreviewShape;
			for (const FRigControlElement* Control : Hierarchy->GetControlElements())
			{
				if (!Control)
				{
					continue;
				}
				AControlRigShapeActor* Shape = EditMode->GetControlShapeFromControlName(Rig, Control->GetFName());
				if (Shape && !Shape->IsHiddenEd())
				{
					ShapeControl = Control->GetFName();
					PreviewShape = Shape;
					break;
				}
			}
			if (!PreviewShape.IsValid())
			{
				AddError(TEXT("Preview reuse requires a visible Control Rig shape"));
				return true;
			}
			MeshComponent->HandleExistingParallelEvaluationTask(true, true);
			FThreadSafeCounter NumExecutions;
			FThreadSafeCounter NumConstructions;
			const FDelegateHandle ExecutionHandle = Rig->OnExecuted_AnyThread().AddLambda(
				[&NumExecutions](URigVMHost*, const FName&) { NumExecutions.Increment(); });
			const FDelegateHandle ConstructionHandle = Rig->OnPostConstruction_AnyThread().AddLambda(
				[&NumConstructions](UControlRig*, const FName&) { NumConstructions.Increment(); });
			ON_SCOPE_EXIT
			{
				MeshComponent->HandleExistingParallelEvaluationTask(true, true);
				Rig->OnExecuted_AnyThread().Remove(ExecutionHandle);
				Rig->OnPostConstruction_AnyThread().Remove(ConstructionHandle);
				Sequencer->SetPlaybackStatus(EMovieScenePlayerStatus::Stopped);
			};
			const FRigElementKey RootBone(SkeletalMesh->GetRefSkeleton().GetBoneName(0), ERigElementType::Bone);
			for (const EMovieScenePlayerStatus::Type Status : {EMovieScenePlayerStatus::Stopped, EMovieScenePlayerStatus::Playing})
			{
				Sequencer->SetPlaybackStatus(Status);
				for (int32 FrameIndex = 0; FrameIndex < 3; ++FrameIndex)
				{
					FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, FFrameNumber(FrameIndex * 800));
					FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode();
					EditMode->Tick(ViewportClient, 0.0f);
					TestTrue(TEXT("Steady preview keeps its original shape alive"), PreviewShape.IsValid());
					TestTrue(TEXT("Steady preview reuses its viewport shape"), PreviewShape.Get() == EditMode->GetControlShapeFromControlName(Rig, ShapeControl));
					TestTrue(TEXT("Steady preview keeps rig evaluation muted"), Track->IsEvalDisabled());
				}
			}
			MeshComponent->HandleExistingParallelEvaluationTask(true, true);
			TestEqual(TEXT("Steady preview does not reconstruct the rig"), NumConstructions.GetValue(), 0);
			Sequencer->SetPlaybackStatus(EMovieScenePlayerStatus::Stopped);
			HideShapesProperty->SetPropertyValue_InContainer(ShapeSettings, true);
			FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode();
			MeshComponent->HandleExistingParallelEvaluationTask(true, true);
			const FTransform VisibleRoot = Hierarchy->GetGlobalTransform(RootBone);
			NumExecutions.Reset();
			NumConstructions.Reset();
			for (int32 FrameIndex = 0; FrameIndex < 2; ++FrameIndex)
			{
				FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, FFrameNumber(FrameIndex * 800));
				FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode();
			}
			MeshComponent->HandleExistingParallelEvaluationTask(true, true);
			TestEqual(TEXT("Hidden previews execute no rig events"), NumExecutions.GetValue(), 0);
			TestEqual(TEXT("Hidden previews retain rig initialization"), NumConstructions.GetValue(), 0);
			TestTrue(TEXT("Hidden previews preserve the last rig pose"), Hierarchy->GetGlobalTransform(RootBone).Equals(VisibleRoot, 0.01));
			TestFalse(TEXT("Hidden previews keep controls unavailable"), Rig->GetControlsVisible());
			HideShapesProperty->SetPropertyValue_InContainer(ShapeSettings, false);
			FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode();
			MeshComponent->HandleExistingParallelEvaluationTask(true, true);
			const TArray<FTransform>& CurrentPose = MeshComponent->GetComponentSpaceTransforms();
			if (CurrentPose.IsEmpty())
			{
				AddError(TEXT("Visible preview requires evaluated mesh bones"));
				return true;
			}
			TestTrue(TEXT("Showing controls refreshes the current frame"), Hierarchy->GetGlobalTransform(RootBone).Equals(CurrentPose[0], 0.1));
			TestTrue(TEXT("Showing controls evaluates the rig before exposing them"), NumExecutions.GetValue() > 0 && Rig->GetControlsVisible());
			TestEqual(TEXT("Showing controls reuses initialization"), NumConstructions.GetValue(), 0);
			HideShapesProperty->SetPropertyValue_InContainer(ShapeSettings, true);
			FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode();
			MeshComponent->HandleExistingParallelEvaluationTask(true, true);
			NumExecutions.Reset();
			HideShapesProperty->SetPropertyValue_InContainer(ShapeSettings, false);
			FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode();
			MeshComponent->HandleExistingParallelEvaluationTask(true, true);
			TestTrue(TEXT("Showing controls refreshes without a time change"), NumExecutions.GetValue() > 0);
			TestEqual(TEXT("Availability changes create no targets"), GetTargetKeyCount(), 0);
			for (const FMovieSceneFloatChannel* Channel : Channels)
			{
				if (!Channel)
				{
					AddError(TEXT("Preview availability requires valid rig channels"));
					continue;
				}
				TestEqual(TEXT("Availability changes create no rig keys"), Channel->GetNumKeys(), 0);
			}
			return true;
		}

		if (Parameters.StartsWith(TEXT("DirectGenerated")))
		{
			const EAutoChangeMode PreviousAutoChangeMode = Sequencer->GetAutoChangeMode();
			ON_SCOPE_EXIT
			{
				Sequencer->SetAutoChangeMode(PreviousAutoChangeMode);
			};
			if (Parameters == TEXT("DirectGeneratedPlayback") || Parameters == TEXT("DirectGeneratedScrubAutoKey"))
			{
				Sequencer->SetAutoChangeMode(EAutoChangeMode::AutoKey);
			}
			UControlRig* Rig = Track->GetControlRig();
			if (!Rig)
			{
				AddError(TEXT("Generated preview requires a Control Rig instance"));
				return true;
			}
			const FName RootControl = UFKControlRig::GetControlName(SkeletalMesh->GetRefSkeleton().GetBoneName(0), ERigElementType::Bone);
			if (Parameters == TEXT("DirectGeneratedTrajectory"))
			{
				FAnimGenOfflineFrameData Data = Section->GetFrameData();
				TArray<FTransform> Transforms;
				Transforms.Init(FTransform(FRotator(0.0, 45.0, 0.0), FVector(300.0, 75.0, 0.0)), Data.GetNumFrames());
				Data.SetTrajectoryTransforms(Transforms);
				Data.SetTrajectoryDrivesActor(true);
				Section->SetFrameData(Data);
				TestTrue(TEXT("Publish trajectory"), FAnimGenOfflineEditorHelpers::ApplyTrajectoryToActorTransformTrack(*Section, *Sequencer));
			}
			Sequencer->ForceEvaluate();
			MeshComponent->TickAnimation(0.0f, false);
			MeshComponent->RefreshBoneTransforms();
			const FTransform GeneratedWorldRoot = MeshComponent->GetComponentSpaceTransforms()[0] * MeshComponent->GetComponentTransform();
			const FFrameTime ScrubTimes[] = {FFrameNumber(1600), FFrameNumber(0), FFrameNumber(800), FFrameTime(FFrameNumber(1200), 0.5f)};
			TArray<FTransform> GeneratedScrubRoots;
			GeneratedScrubRoots.Reserve(UE_ARRAY_COUNT(ScrubTimes));
			for (FFrameTime ScrubTime : ScrubTimes)
			{
				Sequencer->SetLocalTimeDirectly(ScrubTime);
				MeshComponent->TickAnimation(0.0f, false);
				MeshComponent->RefreshBoneTransforms();
				GeneratedScrubRoots.Add(MeshComponent->GetComponentSpaceTransforms()[0] * MeshComponent->GetComponentTransform());
			}
			Sequencer->SetLocalTimeDirectly(FFrameNumber(800));
			const FScopedTestControlRigEditMode EditModeActivation;
			if (Parameters == TEXT("DirectGeneratedRebind"))
			{
				GLevelEditorModeTools().DeactivateMode(FControlRigEditMode::ModeName);
				Rig->GetObjectBinding()->UnbindFromObject();
			}
			TestTrue(TEXT("Generator mode ticks"), FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode());
			if (Parameters == TEXT("DirectGeneratedRebind"))
			{
				TestEqual(TEXT("Generated preview restores the mesh binding"), Rig->GetObjectBinding()->GetBoundObject(), static_cast<UObject*>(MeshComponent));
				GLevelEditorModeTools().DeactivateMode(FControlRigEditMode::ModeName);
				Rig->GetObjectBinding()->UnbindFromObject();
				TestTrue(TEXT("Cached frame restores viewport state"), FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode());
				TestEqual(TEXT("Cached preview restores the mesh binding"), Rig->GetObjectBinding()->GetBoundObject(), static_cast<UObject*>(MeshComponent));
			}
			TestTrue(TEXT("Generated controls follow the world pose"),
				(Rig->GetControlGlobalTransform(RootControl) * MeshComponent->GetComponentTransform()).Equals(GeneratedWorldRoot, 0.01));
			TestTrue(TEXT("Generated controls are visible"), Rig->GetControlsVisible());
			TestEqual(TEXT("Preview creates no targets"), GetTargetKeyCount(), 0);
			for (const FMovieSceneFloatChannel* Channel : Channels)
			{
				TestEqual(TEXT("Preview creates no rig keys"), Channel->GetNumKeys(), 0);
			}

			FControlRigEditMode* EditMode = static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
			if (!TestNotNull(TEXT("Control Rig edit mode"), EditMode) || !EditMode)
			{
				return true;
			}
			TestTrue(TEXT("Generated rig is registered in the viewport"), EditMode->GetControlRigs().Contains(Rig));
			FMultiControlRigElementSelection Selection;
			Selection.Rigs.Add(Rig);
			Selection.KeysPerRig.AddDefaulted_GetRef().Add(FRigElementKey(RootControl, ERigElementType::Control));
			FControlRigInteractionTransformContext Context;
			EditMode->OnGizmoInteractionPreUpdated().Broadcast(Selection, Context);
			EditMode->OnGizmoInteractionEnded().Broadcast(Selection);
			TestEqual(TEXT("Selection without movement creates no target"), GetTargetKeyCount(), 0);
			TUniquePtr<FScopedTransaction> DragTransaction;
			if (Parameters == TEXT("DirectGeneratedTransaction"))
			{
				DragTransaction = MakeUnique<FScopedTransaction>(NSLOCTEXT("AnimGenOfflineTests", "GeneratedDrag", "Move Generated Pose Control"));
				TestTrue(TEXT("Mouse down transaction is active"), GEditor->IsTransactionActive());
				TestTrue(TEXT("Generator ticks while the mouse is held"), FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode());
				Sequencer->OnGlobalTimeChanged().Broadcast();
				TestEqual(TEXT("Mouse down preserves target keys"), GetTargetKeyCount(), 0);
			}
			if (Parameters == TEXT("DirectGeneratedUnmanagedDrag"))
			{
				UAnimGenOfflineGeneratorTrack* GeneratorTrack = Section->GetTypedOuter<UAnimGenOfflineGeneratorTrack>();
				if (!GeneratorTrack)
				{
					AddError(TEXT("The unmanaged drag fixture needs its generator track"));
					return true;
				}
				GeneratorTrack->AuthoringControlRigTrack = nullptr;
				Rig->SetControlsVisible(true);
				Context.bTranslation = true;
				Context.Drag = FVector(0.0, 0.0, 10.0);
				EditMode->OnGizmoInteractionPreUpdated().Broadcast(Selection, Context);
				EditMode->OnGizmoInteractionEnded().Broadcast(Selection);
				TestNull(TEXT("Dragging an unmanaged rig does not associate it"), GeneratorTrack->AuthoringControlRigTrack.Get());
				TestFalse(TEXT("Dragging an unmanaged rig does not start generated editing"),
					FAnimGenOfflineControlRigAuthoring::IsEditingGeneratedPose(*Sequencer, Binding));
				TestEqual(TEXT("Dragging an unmanaged rig creates no target"), GetTargetKeyCount(), 0);
				return true;
			}
			if (Parameters == TEXT("DirectGeneratedDrag"))
			{
				FLevelEditorViewportClient* ViewportClient = ViewportSettings.ViewportClient;
				if (!ViewportClient || !Rig->FindControl(RootControl))
				{
					AddError(TEXT("Viewport dragging requires a level viewport and an editable root control"));
					return true;
				}
				const UE::Widget::EWidgetMode PreviousWidgetMode = GLevelEditorModeTools().GetWidgetMode();
				const EAxisList::Type PreviousAxis = ViewportClient->GetCurrentWidgetAxis();
				const ECoordSystem PreviousCoordinateSystem = GLevelEditorModeTools().GetCoordSystem();
				ON_SCOPE_EXIT
				{
					GLevelEditorModeTools().SetWidgetMode(PreviousWidgetMode);
					GLevelEditorModeTools().SetCoordSystem(PreviousCoordinateSystem);
					ViewportClient->SetCurrentWidgetAxis(PreviousAxis);
				};
				Sequencer->SetAutoChangeMode(EAutoChangeMode::AutoKey);
				GLevelEditorModeTools().SetWidgetMode(UE::Widget::WM_Translate);
				GLevelEditorModeTools().SetCoordSystem(COORD_World);
				ViewportClient->SetCurrentWidgetAxis(EAxisList::Z);
				Rig->ClearControlSelection();
				Rig->SelectControl(RootControl, true);
				EditMode->Tick(ViewportClient, 0.0f);
				const AControlRigShapeActor* RootShape = EditMode->GetControlShapeFromControlName(Rig, RootControl);
				if (!RootShape || !RootShape->IsSelected() || !RootShape->IsEnabled())
				{
					AddError(TEXT("Viewport dragging requires a selected, enabled root shape"));
					return true;
				}
				FControlRigDragViewport DragViewport;
				DragTransaction = MakeUnique<FScopedTransaction>(NSLOCTEXT("AnimGenOfflineTests", "ViewportGeneratedDrag", "Move Generated Pose Control"));
				if (!TestTrue(TEXT("Viewport drag starts"), EditMode->StartTracking(ViewportClient, &DragViewport)))
				{
					return true;
				}
				ON_SCOPE_EXIT
				{
					EditMode->EndTracking(ViewportClient, &DragViewport);
				};
				FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode();
				TestEqual(TEXT("Viewport mouse down creates no target"), GetTargetKeyCount(), 0);
				for (int32 DragIndex = 0; DragIndex < 2; ++DragIndex)
				{
					MeshComponent->TickPose(0.0f, false);
					MeshComponent->RefreshBoneTransforms();
					FVector Drag(0.0, 0.0, 5.0);
					FRotator Rotation = FRotator::ZeroRotator;
					FVector Scale = FVector::ZeroVector;
					TestTrue(TEXT("Viewport applies mouse movement"), EditMode->InputDelta(ViewportClient, &DragViewport, Drag, Rotation, Scale));
					TestTrue(TEXT("Viewport movement starts generated-frame editing"), FAnimGenOfflineControlRigAuthoring::IsEditingGeneratedPose(*Sequencer, Binding));
					const TArray<FTransform>& VisiblePose = MeshComponent->GetComponentSpaceTransforms();
					if (VisiblePose.IsEmpty())
					{
						AddError(TEXT("Viewport dragging requires evaluated mesh bones"));
						return true;
					}
					FTransform ExpectedVisibleRoot = GeneratedWorldRoot;
					ExpectedVisibleRoot.AddToTranslation(FVector(0.0, 0.0, 5.0 * (DragIndex + 1)));
					TestTrue(TEXT("Viewport dragging updates the visible mesh before release"),
						(VisiblePose[0] * MeshComponent->GetComponentTransform()).Equals(ExpectedVisibleRoot, 0.01));
					FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode();
				}
				TestFalse(TEXT("Viewport dragging preserves View Generated mode"), FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, Binding));
			}
			else
			{
				Context.bTranslation = true;
				Context.Drag = FVector(0.0, 0.0, 10.0);
				EditMode->OnGizmoInteractionPreUpdated().Broadcast(Selection, Context);
				if (!TestTrue(TEXT("First delta starts generated-frame editing"), FAnimGenOfflineControlRigAuthoring::IsEditingGeneratedPose(*Sequencer, Binding)))
				{
					EditMode->OnGizmoInteractionEnded().Broadcast(Selection);
					return true;
				}
				TestFalse(TEXT("Generated-frame editing remains in view mode"), FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, Binding));
				TestTrue(TEXT("Handoff preserves world pose"),
					(Rig->GetControlGlobalTransform(RootControl) * MeshComponent->GetComponentTransform()).Equals(GeneratedWorldRoot, 0.01));
				FRigControlModifiedContext NoKeyContext(EControlRigSetKey::Never);
				FTransform EditedRoot = Rig->GetControlGlobalTransform(RootControl);
				EditedRoot.AddToTranslation(FVector(0.0, 0.0, 10.0));
				Rig->SetControlGlobalTransform(RootControl, EditedRoot, true, NoKeyContext, false);
				Rig->Evaluate_AnyThread();
				EditMode->OnGizmoInteractionPostUpdated().Broadcast(Selection, Context);
				EditMode->OnGizmoInteractionEnded().Broadcast(Selection);
			}
			DragTransaction.Reset();
			Sequencer->ForceEvaluate();
			MeshComponent->TickAnimation(0.0f, false);
			MeshComponent->RefreshBoneTransforms();
			FTransform ExpectedWorldRoot = GeneratedWorldRoot;
			ExpectedWorldRoot.AddToTranslation(FVector(0.0, 0.0, 10.0));
			TestTrue(TEXT("First movement is keyed even with deferred auto-key"),
				(MeshComponent->GetComponentSpaceTransforms()[0] * MeshComponent->GetComponentTransform()).Equals(ExpectedWorldRoot, 0.01));
			TestTrue(TEXT("Mouse release keeps the adjusted frame"), FAnimGenOfflineControlRigAuthoring::IsEditingGeneratedPose(*Sequencer, Binding));
			TestEqual(TEXT("One full body target is created"), GetTargetKeyCount(), 1);
			TArray<FRigControlElement*> KeyedControls;
			int32 NumKeyedChannels = 0;
			FAnimGenOfflineEditorHelpers::VisitAnimatableControlChannels(*RigSection, KeyedControls, [this, &NumKeyedChannels](FMovieSceneChannel& Channel)
			{
				++NumKeyedChannels;
				TestEqual(TEXT("Every animatable control channel has a full body key"), Channel.GetNumKeys(), 1);
			});
			TestTrue(TEXT("The full body key covers animatable control channels"), NumKeyedChannels > 0);
			if (Parameters == TEXT("DirectGeneratedNewTrajectory"))
			{
				TestTrue(TEXT("Create trajectory sources while adjusting"), EnsureActorTransformSources(*Section, *Sequencer));
				UAnimGenOfflineGeneratorTrack* Sources = FindActorTransformSources(OwnerMovieScene, Binding);
				if (!TestNotNull(TEXT("Trajectory sources exist"), Sources) || !Sources)
				{
					return true;
				}
				if (!Sources->AuthoringTransformTrack || !Sources->GeneratedTransformTrack)
				{
					AddError(TEXT("Trajectory validation requires its transform tracks"));
					return true;
				}
				TestTrue(TEXT("New trajectory stays disabled during adjustment"), Sources->GeneratedTransformTrack->IsEvalDisabled());
				TestFalse(TEXT("Authoring reference stays active during adjustment"), Sources->AuthoringTransformTrack->IsEvalDisabled());
				Sequencer->SetLocalTimeDirectly(FFrameNumber(1600));
				TestFalse(TEXT("Scrubbing enables the new trajectory"), Sources->GeneratedTransformTrack->IsEvalDisabled());
				TestTrue(TEXT("Scrubbing disables the authoring reference"), Sources->AuthoringTransformTrack->IsEvalDisabled());
			}
			if (Parameters == TEXT("DirectGeneratedPlayback"))
			{
				Sequencer->SetPlaybackStatus(EMovieScenePlayerStatus::Playing);
				FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode();
				TestFalse(TEXT("Playback ends temporary editing"), FAnimGenOfflineControlRigAuthoring::IsEditingGeneratedPose(*Sequencer, Binding));
				TestTrue(TEXT("Playback restores generated evaluation"), Track->IsEvalDisabled());
				TestTrue(TEXT("Starting playback restores the visible generated pose"),
					(MeshComponent->GetComponentSpaceTransforms()[0] * MeshComponent->GetComponentTransform()).Equals(GeneratedWorldRoot, 0.01));
				Sequencer->SetLocalTimeDirectly(ScrubTimes[0]);
				FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode();
				TestTrue(TEXT("Advancing playback shows the next generated pose"),
					(MeshComponent->GetComponentSpaceTransforms()[0] * MeshComponent->GetComponentTransform()).Equals(GeneratedScrubRoots[0], 0.01));
				Sequencer->SetPlaybackStatus(EMovieScenePlayerStatus::Stopped);
			}
			if (Parameters == TEXT("DirectGeneratedSectionRemoved"))
			{
				UMovieSceneTrack* GeneratorTrack = Section->GetTypedOuter<UMovieSceneTrack>();
				GeneratorTrack->RemoveSection(*Section);
				FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode();
				TestFalse(TEXT("Removing the generated section ends its edit"), FAnimGenOfflineControlRigAuthoring::IsEditingGeneratedPose(*Sequencer, Binding));
				TestTrue(TEXT("Removing the section restores view mode"), Track->IsEvalDisabled());
				return true;
			}
			if (Parameters == TEXT("DirectGeneratedReadOnly"))
			{
				OwnerMovieScene->SetReadOnly(true);
				FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode();
				TestFalse(TEXT("Locking ends the temporary edit"), FAnimGenOfflineControlRigAuthoring::IsEditingGeneratedPose(*Sequencer, Binding));
				TestTrue(TEXT("Locking restores generated playback"), Track->IsEvalDisabled());
				FText Error;
				TestFalse(TEXT("Locked sequences reject generated editing"), FAnimGenOfflineControlRigAuthoring::BeginGeneratedPoseEdit(*Sequencer, *Section, Error));
				OwnerMovieScene->SetReadOnly(false);
				return true;
			}
			if (Parameters == TEXT("DirectGeneratedUndo"))
			{
				TestTrue(TEXT("Undo the whole adjustment"), GEditor->UndoTransaction());
				if (!TestNotNull(TEXT("Undo preserves the generator"), Section->GetPoseGenerator()))
				{
					return true;
				}
				TestEqual(TEXT("Undo removes the target"), GetTargetKeyCount(), 0);
				TestFalse(TEXT("Undo ends the temporary edit"), FAnimGenOfflineControlRigAuthoring::IsEditingGeneratedPose(*Sequencer, Binding));
				TestTrue(TEXT("Undo restores generated evaluation"), Track->IsEvalDisabled());
				TArray<FFrameNumber> RigKeyTicks;
				FAnimGenOfflineTargetPoseKeyingDriver::GetControlRigKeyTicks(*Sequencer, Binding, RigKeyTicks);
				TestTrue(TEXT("Undo removes the full body key"), RigKeyTicks.IsEmpty());
				TestTrue(TEXT("Redo the whole adjustment"), GEditor->RedoTransaction());
				TestTrue(TEXT("Redo restores generated-frame editing"), FAnimGenOfflineControlRigAuthoring::IsEditingGeneratedPose(*Sequencer, Binding));
			}
			if (Parameters == TEXT("DirectGeneratedModes"))
			{
				FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, true);
				TestTrue(TEXT("Explicit edit switches to authored interpolation"), FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, Binding));
				TestFalse(TEXT("Explicit edit ends temporary editing"), FAnimGenOfflineControlRigAuthoring::IsEditingGeneratedPose(*Sequencer, Binding));
				Sequencer->SetLocalTimeDirectly(FFrameNumber(1600));
				TestTrue(TEXT("Edit mode stays active on scrub"), FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, Binding));
				return true;
			}
			Sequencer->SetLocalTimeDirectly(FFrameNumber(1600));
			FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode();
			TestFalse(TEXT("Scrubbing ends temporary editing"), FAnimGenOfflineControlRigAuthoring::IsEditingGeneratedPose(*Sequencer, Binding));
			TestTrue(TEXT("Scrubbing restores generated playback"), Track->IsEvalDisabled());
			TestFalse(TEXT("Scrubbing does not enter edit mode"), FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, Binding));
			for (int32 SampleIndex = 0; SampleIndex < UE_ARRAY_COUNT(ScrubTimes); ++SampleIndex)
			{
				Sequencer->SetLocalTimeDirectly(ScrubTimes[SampleIndex]);
				FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode();
				TestTrue(TEXT("Scrubbing restores the visible generated pose"),
					(MeshComponent->GetComponentSpaceTransforms()[0] * MeshComponent->GetComponentTransform()).Equals(GeneratedScrubRoots[SampleIndex], 0.01));
				TestTrue(TEXT("Scrubbing restores controls to the generated pose"),
					(Rig->GetControlGlobalTransform(RootControl) * MeshComponent->GetComponentTransform()).Equals(GeneratedScrubRoots[SampleIndex], 0.01));
			}
			TestEqual(TEXT("Scrubbing preserves the target"), GetTargetKeyCount(), 1);
			TArray<FFrameNumber> PreservedKeyTicks;
			FAnimGenOfflineTargetPoseKeyingDriver::GetControlRigKeyTicks(*Sequencer, Binding, PreservedKeyTicks);
			TestEqual(TEXT("Preview after editing adds no rig keys"), PreservedKeyTicks.Num(), 1);
			TestTrue(TEXT("Preview preserves the authored frame"), PreservedKeyTicks.Contains(FFrameNumber(800)));
			return true;
		}

		if (Parameters.StartsWith(TEXT("TrajectorySwitch")))
		{
			UAnimGenOfflinePoseGenerator* Generator = NewObject<UAnimGenOfflineDrawSplineTestGenerator>(Section);
			Section->SetPoseGenerator(Generator, false);
			UMovieScene* MovieScene = OwnerMovieScene;
			if (!Generator || !MovieScene)
			{
				AddError(TEXT("The transition requires a generator and movie scene"));
				return true;
			}
			Generator->SetMovementSource(EAnimGenOfflineMovementSource::GeneratedAnimation);
			UMovieScene3DTransformTrack* AuthoringTrack = FAnimGenOfflineHelpers::CreateTransformTrack(MovieScene, Binding);
			if (!AuthoringTrack)
			{
				AddError(TEXT("The transition requires an authored Transform track"));
				return true;
			}
			constexpr int32 NumFrames = 3;
			Section->SetRange(TRange<FFrameNumber>(0, NumFrames * 800));
			FAnimGenOfflineFrameData Data(NumFrames, {FName("root")}, FFrameRate(30, 1));
			TArray<FTransform> Trajectory;
			Trajectory.Reserve(NumFrames);
			for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
			{
				Data.SetBoneTransform(FrameIndex, 0, FTransform::Identity);
				Trajectory.Emplace(FVector(FrameIndex * 10.0, 0.0, 0.0));
			}
			Data.SetTrajectoryTransforms(Trajectory);
			Data.SetTrajectoryDrivesActor(true);
			TArray<FAnimGenOfflineGeneratedVariation> Variations;
			Variations.SetNum(2);
			for (FAnimGenOfflineGeneratedVariation& Variation : Variations)
			{
				Variation.FrameData = Data;
			}
			Section->SetGeneratedVariations(MoveTemp(Variations), 0);
			const bool bOriginallyMuted = Parameters == TEXT("TrajectorySwitchMuted");
			AuthoringTrack->SetEvalDisabled(bOriginallyMuted);
			if (!TestTrue(TEXT("Create generated transform sources"), FAnimGenOfflineEditorHelpers::ApplyTrajectoryToActorTransformTrack(*Section, *Sequencer)))
			{
				return true;
			}
			UAnimGenOfflineGeneratorTrack* Sources = FindActorTransformSources(MovieScene, Binding);
			if (!Sources)
			{
				AddError(TEXT("Generated transform sources are required"));
				return true;
			}
			UMovieScene3DTransformTrack* GeneratedTrack = Sources->GeneratedTransformTrack.Get();
			if (!GeneratedTrack)
			{
				AddError(TEXT("Generated Trajectory is required"));
				return true;
			}
			const bool bShared = Parameters == TEXT("TrajectorySwitchShared") || Parameters == TEXT("TrajectorySwitchInvalidShared");
			UAnimGenOfflineGeneratorSection* OtherSection = nullptr;
			if (bShared)
			{
				OtherSection = Cast<UAnimGenOfflineGeneratorSection>(Sources->CreateNewSection());
				if (!OtherSection)
				{
					AddError(TEXT("The shared trajectory test requires a second section."));
					return true;
				}
				UAnimGenOfflinePoseGenerator* OtherGenerator = NewObject<UAnimGenOfflineDrawSplineTestGenerator>(OtherSection);
				OtherSection->SetPoseGenerator(OtherGenerator, false);
				OtherGenerator->SetMovementSource(EAnimGenOfflineMovementSource::GeneratedAnimation);
				OtherSection->SetFrameData(Data);
				OtherSection->SetRange(TRange<FFrameNumber>(NumFrames * 800, NumFrames * 1600));
				Sources->UMovieSceneTrack::AddSection(*OtherSection);
				if (!TestTrue(TEXT("Publish another section's generated trajectory"), FAnimGenOfflineEditorHelpers::ApplyTrajectoryToActorTransformTrack(*OtherSection, *Sequencer)))
				{
					return true;
				}
				if (Parameters == TEXT("TrajectorySwitchInvalidShared"))
				{
					OtherSection->SetRange(TRange<FFrameNumber>(NumFrames * 800, (NumFrames + 1) * 800));
					AddExpectedError(TEXT("Generated trajectory could not be rebuilt after switching to Sequencer"), EAutomationExpectedErrorFlags::Contains, 1);
				}
			}
			const bool bEditing = Parameters == TEXT("TrajectorySwitchEdit");
			TestTrue(TEXT("Set the initial pose mode"), FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, bEditing));
			TestEqual(TEXT("Generated movement selects the correct Transform source"), AuthoringTrack->IsEvalDisabled(false), !bEditing || bOriginallyMuted);
			const TSharedRef<FAnimGenOfflineGeneratorSectionEditor> SectionEditor = MakeShared<FAnimGenOfflineGeneratorSectionEditor>(*Section, Sequencer);
			{
				const FScopedTransaction Transaction(FText::FromString(TEXT("Switch trajectory to Sequencer")));
				Generator->Modify();
				Generator->SetMovementSource(EAnimGenOfflineMovementSource::Sequencer);
			}
			if (Parameters == TEXT("TrajectorySwitchShared"))
			{
				TestEqual(TEXT("A valid remaining section retains generated transform sources"), FindActorTransformSources(MovieScene, Binding), Sources);
				UMovieSceneSection* Replacement = FAnimGenOfflineHelpers::FindActiveSectionAtFrame(GeneratedTrack, FFrameNumber(800));
				if (!Replacement)
				{
					AddError(TEXT("The switched range must have authored placement."));
					return true;
				}
				FMovieSceneDoubleChannel* GeneratedLocation = Replacement->GetChannelProxy().GetChannel<FMovieSceneDoubleChannel>(0);
				UMovieSceneSection* AuthoredSection = FAnimGenOfflineHelpers::FindActiveSectionAtFrame(AuthoringTrack, FFrameNumber(800));
				FMovieSceneDoubleChannel* AuthoredLocation = AuthoredSection ? AuthoredSection->GetChannelProxy().GetChannel<FMovieSceneDoubleChannel>(0) : nullptr;
				if (!GeneratedLocation || !AuthoredLocation)
				{
					AddError(TEXT("The transition requires authored and generated location channels."));
					return true;
				}
				double ActualLocation = 0.0;
				double ExpectedLocation = 0.0;
				TestTrue(TEXT("Switched range evaluates"), GeneratedLocation->Evaluate(FFrameTime(800), ActualLocation));
				TestTrue(TEXT("Authored range evaluates"), AuthoredLocation->Evaluate(FFrameTime(800), ExpectedLocation));
				TestEqual(TEXT("The switched range uses authored placement"), ActualLocation, ExpectedLocation);
				TestEqual(TEXT("Only the other section contributes generated movement"), Sources->GeneratedTrajectorySectionOrder.Num(), 1);
				return true;
			}
			TestNull(TEXT("Sequencer releases generated transform sources"), FindActorTransformSources(MovieScene, Binding));
			const FMovieSceneBinding* ObjectBinding = MovieScene->FindBinding(Binding);
			if (!ObjectBinding)
			{
				AddError(TEXT("Character binding is required"));
				return true;
			}
			TestFalse(TEXT("Sequencer removes Generated Trajectory"), ObjectBinding->GetTracks().Contains(GeneratedTrack));
			TestEqual(TEXT("Sequencer restores authored Transform evaluation"), AuthoringTrack->IsEvalDisabled(false), bOriginallyMuted);
			TestEqual(TEXT("The switch preserves pose mode"), FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, Binding), bEditing);
			TestEqual(TEXT("Control Rig evaluation follows pose mode"), Track->IsEvalDisabled(false), !bEditing);
			TestEqual(TEXT("Generator evaluation follows pose mode"), Sources->IsEvalDisabled(false), bEditing);
			if (!TestTrue(TEXT("Undo trajectory mode switch"), GEditor->UndoTransaction()))
			{
				return true;
			}
			TestEqual(TEXT("Undo restores movement mode"), Generator->GetMovementSource(), EAnimGenOfflineMovementSource::GeneratedAnimation);
			TestNotNull(TEXT("Undo restores generated transform sources"), FindActorTransformSources(MovieScene, Binding));
			TestEqual(TEXT("Undo restores Transform evaluation"), AuthoringTrack->IsEvalDisabled(false), !bEditing || bOriginallyMuted);
			if (!TestTrue(TEXT("Redo trajectory mode switch"), GEditor->RedoTransaction()))
			{
				return true;
			}
			TestNull(TEXT("Redo removes generated transform sources"), FindActorTransformSources(MovieScene, Binding));
			TestEqual(TEXT("Redo restores authored Transform evaluation"), AuthoringTrack->IsEvalDisabled(false), bOriginallyMuted);
			TestTrue(TEXT("Select a stored generated variation"), Section->SetActiveVariationIndex(1));
			TestTrue(TEXT("The stored variation still contains its generated movement"), Section->GetFrameData().ShouldTrajectoryDriveActor());
			TestTrue(TEXT("Publishing a variation honors Sequencer movement"), FAnimGenOfflineEditorHelpers::ApplyTrajectoryToActorTransformTrack(*Section, *Sequencer));
			TestNull(TEXT("A stored variation cannot recreate Generated Trajectory in Sequencer mode"), FindActorTransformSources(MovieScene, Binding));
			TestEqual(TEXT("A stored variation cannot mute authored Transform evaluation"), AuthoringTrack->IsEvalDisabled(false), bOriginallyMuted);
			return true;
		}

		if (Parameters == TEXT("TrajectoryMultipleTurns") || Parameters == TEXT("TrajectoryEmptyUndo"))
		{
			UMovieScene3DTransformTrack* AuthoringTrack = FAnimGenOfflineHelpers::CreateTransformTrack(OwnerMovieScene, Binding);
			TestEqual(TEXT("Existing authoring track starts empty"), AuthoringTrack->GetAllSections().Num(), 0);
			constexpr int32 NumFrames = 90;
			Section->SetRange(TRange<FFrameNumber>(0, NumFrames * 800));
			FAnimGenOfflineFrameData Data(NumFrames, {FName("root")}, FFrameRate(30, 1));
			TArray<FTransform> Transforms;
			Transforms.Reserve(NumFrames);
			for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
			{
				Data.SetBoneTransform(FrameIndex, 0, FTransform::Identity);
				Transforms.Emplace(FRotator(0.0, FrameIndex * 20.0, 0.0), FVector::ZeroVector);
			}
			Data.SetTrajectoryTransforms(Transforms);
			Data.SetTrajectoryDrivesActor(true);
			{
				const FScopedTransaction Transaction(FText::FromString(TEXT("Publish multi-turn trajectory")));
				Section->Modify();
				Section->SetFrameData(Data);
				if (!TestTrue(TEXT("Publish multi-turn trajectory"), FAnimGenOfflineEditorHelpers::ApplyTrajectoryToActorTransformTrack(*Section, *Sequencer)))
				{
					return true;
				}
			}
			UAnimGenOfflineGeneratorTrack* Sources = FindActorTransformSources(OwnerMovieScene, Binding);
			if (!TestNotNull(TEXT("Generated transform sources"), Sources) || !Sources)
			{
				return true;
			}
			if (!Sources->GeneratedTransformTrack)
			{
				AddError(TEXT("Trajectory validation requires its transform tracks"));
				return true;
			}
			UMovieSceneSection* GeneratedSection = FAnimGenOfflineHelpers::FindActiveSectionAtFrame(Sources->GeneratedTransformTrack, FFrameNumber(0));
			if (!TestNotNull(TEXT("Generated trajectory section"), GeneratedSection) || !GeneratedSection)
			{
				return true;
			}
			FMovieSceneDoubleChannel* Yaw = GeneratedSection->GetChannelProxy().GetChannel<FMovieSceneDoubleChannel>(5);
			if (!Yaw)
			{
				AddError(TEXT("The trajectory section requires a yaw channel"));
				return true;
			}
			for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
			{
				double Value = 0.0;
				TestTrue(TEXT("Trajectory yaw evaluates"), Yaw->Evaluate(FFrameTime(FrameIndex * 800), Value));
				TestTrue(TEXT("Yaw remains continuous through multiple turns"), FMath::IsNearlyEqual(Value, FrameIndex * 20.0, 0.001));
			}
			if (Parameters == TEXT("TrajectoryEmptyUndo"))
			{
				if (!TestTrue(TEXT("Undo trajectory publication"), GEditor->UndoTransaction()))
				{
					return true;
				}
				TestEqual(TEXT("Undo restores the existing empty track"), AuthoringTrack->GetAllSections().Num(), 0);
				TestTrue(TEXT("Redo trajectory publication"), GEditor->RedoTransaction());
				TestEqual(TEXT("Redo restores default authoring section"), AuthoringTrack->GetAllSections().Num(), 1);
			}
			return true;
		}

		if (Parameters == TEXT("TrajectorySources") || Parameters == TEXT("TrajectoryAuthored") || Parameters == TEXT("TrajectoryImport"))
		{
			const auto PublishTrajectory = [this, Section, &Sequencer](double Offset)
			{
				FAnimGenOfflineFrameData Data = Section->GetFrameData();
				TArray<FTransform> Transforms;
				Transforms.Reserve(Data.GetNumFrames());
				for (int32 FrameIndex = 0; FrameIndex < Data.GetNumFrames(); ++FrameIndex)
				{
					Transforms.Emplace(FRotator(0.0, 30.0 + FrameIndex * 25.0, 0.0), FVector(Offset + FrameIndex * 100.0, 75.0, 0.0));
				}
				Data.SetTrajectoryTransforms(Transforms);
				Data.SetTrajectoryDrivesActor(true);
				const FScopedTransaction Transaction(FText::FromString(TEXT("Publish test trajectory")));
				Section->Modify();
				Section->SetFrameData(Data);
				return TestTrue(TEXT("Apply generated actor trajectory"),
					FAnimGenOfflineEditorHelpers::ApplyTrajectoryToActorTransformTrack(*Section, *Sequencer));
			};
			const auto EvaluateWorldRoot = [&Sequencer, MeshComponent](FFrameTime Time)
			{
				Sequencer->SetLocalTimeDirectly(Time);
				Sequencer->ForceEvaluate();
				MeshComponent->TickAnimation(0.0f, false);
				MeshComponent->RefreshBoneTransforms();
				MeshComponent->HandleExistingParallelEvaluationTask(true, true);
				return MeshComponent->GetComponentSpaceTransforms()[0] * MeshComponent->GetComponentTransform();
			};
			if (Parameters == TEXT("TrajectoryAuthored"))
			{
				UMovieScene3DTransformTrack* AuthoringTrack = FAnimGenOfflineHelpers::CreateTransformTrack(OwnerMovieScene, Binding);
				UMovieScene3DTransformSection* AuthoringSection = CastChecked<UMovieScene3DTransformSection>(AuthoringTrack->CreateNewSection());
				AuthoringSection->SetRange(TRange<FFrameNumber>::All());
				const TArrayView<FMovieSceneDoubleChannel*> AuthoringChannels = AuthoringSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
				for (int32 ChannelIndex = 0; ChannelIndex < 9; ++ChannelIndex)
				{
					AuthoringChannels[ChannelIndex]->SetDefault(ChannelIndex < 6 ? 0.0 : 1.0);
				}
				AuthoringChannels[0]->AddCubicKey(FFrameNumber(0), 150.0);
				AuthoringChannels[0]->AddCubicKey(FFrameNumber(1600), 250.0);
				AuthoringChannels[5]->AddLinearKey(FFrameNumber(0), 45.0);
				AuthoringChannels[5]->AddLinearKey(FFrameNumber(1600), 75.0);
				AuthoringTrack->UMovieSceneTrack::AddSection(*AuthoringSection);
				Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemAdded);
			}
			if (!PublishTrajectory(300.0))
			{
				return true;
			}
			UAnimGenOfflineGeneratorTrack* Sources = FindActorTransformSources(OwnerMovieScene, Binding);
			if (!TestNotNull(TEXT("Explicit actor transform sources"), Sources) || !Sources)
			{
				return true;
			}
			if (!Sources->AuthoringTransformTrack || !Sources->GeneratedTransformTrack)
			{
				AddError(TEXT("Trajectory sources require both transform tracks"));
				return true;
			}
			TestTrue(TEXT("Authoring and generated transforms are independent"), Sources->AuthoringTransformTrack != Sources->GeneratedTransformTrack);
			const auto TestSourceVisibility = [this, Sources]()
			{
				for (const UMovieScene3DTransformTrack* TransformTrack : {Sources->AuthoringTransformTrack.Get(), Sources->GeneratedTransformTrack.Get()})
				{
					if (!TransformTrack)
					{
						AddError(TEXT("Trajectory visibility requires a transform track"));
						continue;
					}
					const bool bHasVisibleTrajectory = TransformTrack->GetAllSections().ContainsByPredicate([this](const UMovieSceneSection* TransformSection)
					{
						const UMovieScene3DTransformSection* TrajectorySection = Cast<UMovieScene3DTransformSection>(TransformSection);
						if (!TrajectorySection)
						{
							AddError(TEXT("Trajectory visibility requires a transform section"));
							return false;
						}
						return TrajectorySection->GetShow3DTrajectory() != EShow3DTrajectory::EST_Never;
					});
					TestEqual(TEXT("Only the active transform source displays its trajectory"), bHasVisibleTrajectory, !TransformTrack->IsEvalDisabled());
				}
			};
			TestSourceVisibility();
			FTransform AuthoringTransform;
			FTransform OutsideTransforms[2];
			const FFrameNumber OutsideTimes[] = {FFrameNumber(-800), FFrameNumber(3200)};
			{
				const FScopedControlRigPoseSource Source(*Sequencer, Binding, EControlRigPoseSource::Authored);
				EvaluateWorldRoot(FFrameNumber(800));
				AuthoringTransform = MeshComponent->GetComponentTransform();
				for (int32 SampleIndex = 0; SampleIndex < UE_ARRAY_COUNT(OutsideTimes); ++SampleIndex)
				{
					EvaluateWorldRoot(OutsideTimes[SampleIndex]);
					OutsideTransforms[SampleIndex] = MeshComponent->GetComponentTransform();
				}
			}
			UMovieScene3DTransformTrack* AuthoringTrack = Sources->AuthoringTransformTrack.Get();
			if (!AuthoringTrack || AuthoringTrack->GetAllSections().IsEmpty())
			{
				AddError(TEXT("Authored curves require a track and section"));
				return true;
			}
			UMovieSceneSection* AuthoringSection = AuthoringTrack->GetAllSections()[0];
			if (!AuthoringSection)
			{
				AddError(TEXT("Authored curves require a transform section"));
				return true;
			}
			const TArrayView<FMovieSceneDoubleChannel*> AuthoringChannels = AuthoringSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
			TArray<FMovieSceneDoubleChannel> BeforeAuthoringChannels;
			BeforeAuthoringChannels.Reserve(AuthoringChannels.Num());
			for (const FMovieSceneDoubleChannel* Channel : AuthoringChannels)
			{
				BeforeAuthoringChannels.Add(*Channel);
			}
			const FTransform GeneratedWorldPose = EvaluateWorldRoot(FFrameNumber(800));
			if (Parameters == TEXT("TrajectorySources"))
			{
				TestTrue(TEXT("Undo first trajectory publication"), GEditor->UndoTransaction());
				TestNull(TEXT("Undo removes the new source associations"), FindActorTransformSources(OwnerMovieScene, Binding));
				TestTrue(TEXT("Redo first trajectory publication"), GEditor->RedoTransaction());
				Sources = FindActorTransformSources(OwnerMovieScene, Binding);
				if (!TestNotNull(TEXT("Redo restores source associations"), Sources) || !Sources)
				{
					return true;
				}
				if (!Sources->AuthoringTransformTrack || !Sources->GeneratedTransformTrack)
				{
					AddError(TEXT("Trajectory validation requires its transform tracks"));
					return true;
				}
				TestTrue(TEXT("Redo restores generated world placement"), EvaluateWorldRoot(FFrameNumber(800)).Equals(GeneratedWorldPose, 0.01));
				Channels = RigSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
			}
			if (Parameters == TEXT("TrajectoryImport"))
			{
				FText Error;
				if (!TestTrue(TEXT("Import generated pose into authoring space"),
					FAnimGenOfflineControlRigAuthoring::AddKeyFromGeneratedPose(*Sequencer, *Section, Error)))
				{
					AddError(Error.ToString());
					return true;
				}
				TestFalse(TEXT("Import preserves generated viewing"), FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, Binding));
				TestTrue(TEXT("Enter edit mode to inspect the imported pose"), FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, true));
				TestTrue(TEXT("Imported pose keeps its world position and rotation"),
					EvaluateWorldRoot(FFrameNumber(800)).Equals(GeneratedWorldPose, 0.01));
			}
			else
			{
				FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, true);
				TestSourceVisibility();
				UControlRig* Rig = Track->GetControlRig();
				if (!Rig)
				{
					AddError(TEXT("Pose authoring requires a Control Rig instance"));
					return true;
				}
				const FName RootControl = UFKControlRig::GetControlName(
					SkeletalMesh->GetRefSkeleton().GetBoneName(0), ERigElementType::Bone);
				FRigControlModifiedContext Context;
				Context.SetKey = EControlRigSetKey::Never;
				for (int32 KeyIndex = 0; KeyIndex < 2; ++KeyIndex)
				{
					const FFrameNumber Tick(KeyIndex * 1600);
					Sequencer->SetLocalTimeDirectly(Tick);
					Rig->SetControlGlobalTransform(RootControl,
						FTransform(FRotator(0.0, KeyIndex * 60.0, 0.0), FVector(KeyIndex * 90.0, 35.0, 0.0)), false, Context, false);
					Rig->Evaluate_AnyThread();
					TestTrue(TEXT("Author translated and rotated root keys"),
						FAnimGenOfflineEditorHelpers::KeyAllControlRigControls(*Sequencer, Binding, Tick, Rig));
				}
			}
			TArray<FMovieSceneFloatChannel> BeforeChannels;
			TArray<TArray<FKeyHandle>> BeforeHandles;
			BeforeChannels.Reserve(Channels.Num());
			BeforeHandles.SetNum(Channels.Num());
			for (int32 ChannelIndex = 0; ChannelIndex < Channels.Num(); ++ChannelIndex)
			{
				BeforeChannels.Add(*Channels[ChannelIndex]);
				Channels[ChannelIndex]->GetKeys(TRange<FFrameNumber>::All(), nullptr, &BeforeHandles[ChannelIndex]);
			}
			const FFrameTime SampleTimes[] = {FFrameNumber(0), FFrameTime(FFrameNumber(400), 0.5f), FFrameNumber(800), FFrameNumber(1200), FFrameNumber(1600)};
			FTransform BeforePoses[UE_ARRAY_COUNT(SampleTimes)];
			for (int32 SampleIndex = 0; SampleIndex < UE_ARRAY_COUNT(SampleTimes); ++SampleIndex)
			{
				BeforePoses[SampleIndex] = EvaluateWorldRoot(SampleTimes[SampleIndex]);
			}
			if (!PublishTrajectory(1300.0))
			{
				return true;
			}
			FAnimGenOfflineControlRigAuthoring::CompleteGeneration(*Sequencer, *Section, true,
				FAnimGenOfflineControlRigAuthoring::GetModeSerial(*Sequencer, Binding));
			TestFalse(TEXT("Playback uses the replacement trajectory"), EvaluateWorldRoot(FFrameNumber(800)).Equals(GeneratedWorldPose, 0.01));
			TestSourceVisibility();
			FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, true);
			TestSourceVisibility();
			const double StartTime = FPlatformTime::Seconds();
			for (int32 ScrubIndex = 0; ScrubIndex < 30; ++ScrubIndex)
			{
				const int32 SampleIndex = ScrubIndex % UE_ARRAY_COUNT(SampleTimes);
				TestTrue(TEXT("Regeneration preserves authored world-space interpolation"),
					EvaluateWorldRoot(SampleTimes[SampleIndex]).Equals(BeforePoses[SampleIndex], 0.01));
			}
			const double ElapsedSeconds = FPlatformTime::Seconds() - StartTime;
			AddInfo(FString::Printf(TEXT("Thirty transform-source scrubs took %.3f seconds."), ElapsedSeconds));
			for (int32 ChannelIndex = 0; ChannelIndex < Channels.Num(); ++ChannelIndex)
			{
				TestTrue(TEXT("Generation preserves CR values, times, tangents and defaults"),
					FMovieSceneFloatChannel::StaticStruct()->CompareScriptStruct(&BeforeChannels[ChannelIndex], Channels[ChannelIndex], 0));
				TArray<FKeyHandle> Handles;
				Channels[ChannelIndex]->GetKeys(TRange<FFrameNumber>::All(), nullptr, &Handles);
				TestTrue(TEXT("Generation preserves CR key identities"), Handles == BeforeHandles[ChannelIndex]);
			}
			{
				const FScopedControlRigPoseSource GeneratedSource(*Sequencer, Binding, EControlRigPoseSource::Generated);
				TestFalse(TEXT("Generated sampling enables generated actor motion"), Sources->GeneratedTransformTrack->IsEvalDisabled());
				TArray<FTransform> SampledTransforms;
				const TArray<FFrameNumber> SampleFrames = {FFrameNumber(800)};
				FAnimGenOfflineEditorHelpers::SampleActorTransforms(
					FAnimGenOfflineEditorHelpers::FindActorForSection(*Section, *Sequencer), *Sequencer,
					OwnerMovieScene->GetTickResolution(), SampleFrames, SampledTransforms);
				TestTrue(TEXT("Generation input uses the stable authoring transform"),
					SampledTransforms.Num() == 1 && SampledTransforms[0].Equals(AuthoringTransform, 0.01));
				TestFalse(TEXT("Nested sampling restores generated actor evaluation"), Sources->GeneratedTransformTrack->IsEvalDisabled());
			}
			TestTrue(TEXT("Sampling restores editing actor evaluation"), Sources->GeneratedTransformTrack->IsEvalDisabled());
			ULevelSequence* Original = CastChecked<ULevelSequence>(Sequencer->GetFocusedMovieSceneSequence());
			TStrongObjectPtr<ULevelSequence> Duplicate(DuplicateObject<ULevelSequence>(Original, GetTransientPackage()));
			if (!Duplicate)
			{
				AddError(TEXT("Trajectory source duplication requires a sequence"));
				return true;
			}
			UMovieScene* DuplicateMovieScene = Duplicate->GetMovieScene();
			if (!DuplicateMovieScene)
			{
				AddError(TEXT("The duplicated sequence requires a movie scene"));
				return true;
			}
			UAnimGenOfflineGeneratorTrack* CopiedSources = FindActorTransformSources(DuplicateMovieScene, Binding);
			if (TestNotNull(TEXT("Source associations survive duplication"), CopiedSources) && CopiedSources)
			{
				if (!CopiedSources->AuthoringTransformTrack || !CopiedSources->GeneratedTransformTrack)
				{
					AddError(TEXT("Duplicated trajectory sources require both transform tracks"));
					return true;
				}
				TestTrue(TEXT("Duplicated authoring source belongs to copied sequence"), CopiedSources->AuthoringTransformTrack->GetTypedOuter<UMovieScene>() == Duplicate->GetMovieScene());
				TestTrue(TEXT("Duplicated generated source belongs to copied sequence"), CopiedSources->GeneratedTransformTrack->GetTypedOuter<UMovieScene>() == Duplicate->GetMovieScene());
			}
			FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, false);
			for (int32 SampleIndex = 0; SampleIndex < UE_ARRAY_COUNT(OutsideTimes); ++SampleIndex)
			{
				EvaluateWorldRoot(OutsideTimes[SampleIndex]);
				TestTrue(TEXT("Outside generated ranges the authored trajectory is restored"),
					MeshComponent->GetComponentTransform().Equals(OutsideTransforms[SampleIndex], 0.01));
			}
			FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, true);
			TestTrue(TEXT("Undo source switch"), GEditor->UndoTransaction());
			if (!Sources->GeneratedTransformTrack)
			{
				AddError(TEXT("Trajectory validation requires its transform tracks"));
				return true;
			}
			TestFalse(TEXT("Undo restores generated source"), Sources->GeneratedTransformTrack->IsEvalDisabled());
			TestTrue(TEXT("Redo source switch"), GEditor->RedoTransaction());
			if (!Sources->GeneratedTransformTrack)
			{
				AddError(TEXT("Trajectory validation requires its transform tracks"));
				return true;
			}
			TestTrue(TEXT("Redo restores authoring source"), Sources->GeneratedTransformTrack->IsEvalDisabled());
			UMovieScene3DTransformTrack* CurrentAuthoringTrack = Sources->AuthoringTransformTrack.Get();
			if (!CurrentAuthoringTrack || CurrentAuthoringTrack->GetAllSections().IsEmpty())
			{
				AddError(TEXT("Authored curves require a track and section"));
				return true;
			}
			UMovieSceneSection* CurrentAuthoringSection = CurrentAuthoringTrack->GetAllSections()[0];
			if (!CurrentAuthoringSection)
			{
				AddError(TEXT("Authored curves require a transform section"));
				return true;
			}
			const TArrayView<FMovieSceneDoubleChannel*> CurrentAuthoringChannels = CurrentAuthoringSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
			for (int32 ChannelIndex = 0; ChannelIndex < CurrentAuthoringChannels.Num(); ++ChannelIndex)
			{
				TestTrue(TEXT("Generation preserves authored transform curves"),
					FMovieSceneDoubleChannel::StaticStruct()->CompareScriptStruct(&BeforeAuthoringChannels[ChannelIndex], CurrentAuthoringChannels[ChannelIndex], 0));
			}
			FAnimGenOfflineEditorHelpers::RemoveActorTrajectoryKeys(*Section);
			FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, false);
			EvaluateWorldRoot(FFrameNumber(800));
			TestTrue(TEXT("Cleared output restores authoring placement"), MeshComponent->GetComponentTransform().Equals(AuthoringTransform, 0.01));
			FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, true);
			TestTrue(TEXT("Clearing output preserves the authored pose"), EvaluateWorldRoot(SampleTimes[2]).Equals(BeforePoses[2], 0.01));
			if (Parameters == TEXT("TrajectorySources"))
			{
				UAnimGenOfflineGeneratorSection* OtherSection = DuplicateObject<UAnimGenOfflineGeneratorSection>(Section, Sources);
				OtherSection->SetRange(TRange<FFrameNumber>(1600, 4000));
				FAnimGenOfflineFrameData OtherData = Section->GetFrameData();
				TArray<FTransform> OtherTransforms;
				OtherTransforms.Reserve(OtherData.GetNumFrames());
				for (int32 FrameIndex = 0; FrameIndex < OtherData.GetNumFrames(); ++FrameIndex)
				{
					OtherTransforms.Emplace(FRotator(0.0, -45.0, 0.0), FVector(5000.0 + FrameIndex * 100.0, 0.0, 0.0));
				}
				OtherData.SetTrajectoryTransforms(OtherTransforms);
				OtherSection->SetFrameData(OtherData);
				Sources->UMovieSceneTrack::AddSection(*OtherSection);
				TestTrue(TEXT("Publish overlapping section output"), FAnimGenOfflineEditorHelpers::ApplyTrajectoryToActorTransformTrack(*OtherSection, *Sequencer));
				const FScopedControlRigPoseSource GeneratedSource(*Sequencer, Binding, EControlRigPoseSource::Generated);
				EvaluateWorldRoot(FFrameNumber(800));
				TestTrue(TEXT("Another section preserves earlier output outside its range"),
					MeshComponent->GetComponentTransform().Equals(Section->GetFrameData().GetTrajectoryTransforms()[1], 0.01));
				EvaluateWorldRoot(FFrameNumber(1600));
				TestTrue(TEXT("The latest section owns the overlapping output interval"),
					MeshComponent->GetComponentTransform().Equals(OtherTransforms[0], 0.01));
				EvaluateWorldRoot(FFrameNumber(3200));
				TestTrue(TEXT("Another section retains its nonoverlapping output"),
					MeshComponent->GetComponentTransform().Equals(OtherTransforms[2], 0.01));
				TestTrue(TEXT("Republish the earlier section"), FAnimGenOfflineEditorHelpers::ApplyTrajectoryToActorTransformTrack(*Section, *Sequencer));
				UAnimGenOfflineGeneratorSection* ThirdSection = DuplicateObject<UAnimGenOfflineGeneratorSection>(OtherSection, Sources);
				ThirdSection->SetRange(TRange<FFrameNumber>(4800, 7200));
				Sources->UMovieSceneTrack::AddSection(*ThirdSection);
				TestTrue(TEXT("Publish a disjoint section"), FAnimGenOfflineEditorHelpers::ApplyTrajectoryToActorTransformTrack(*ThirdSection, *Sequencer));
				EvaluateWorldRoot(FFrameNumber(1600));
				TestTrue(TEXT("A disjoint publication preserves existing overlap precedence"),
					MeshComponent->GetComponentTransform().Equals(Section->GetFrameData().GetTrajectoryTransforms()[2], 0.01));
				FAnimGenOfflineEditorHelpers::RemoveActorTrajectoryKeys(*OtherSection);
				EvaluateWorldRoot(FFrameNumber(1600));
				TestTrue(TEXT("Clearing one output preserves the other section's motion"),
					MeshComponent->GetComponentTransform().Equals(Section->GetFrameData().GetTrajectoryTransforms()[2], 0.01));
			}
			return true;
		}

		if (Parameters == TEXT("EditInterpolationIsolated"))
		{
			UAnimGenOfflineGeneratorTrack* GeneratorTrack = CastChecked<UAnimGenOfflineGeneratorTrack>(Section->GetOuter());
			UControlRig* Rig = Track->GetControlRig();
			if (!Rig)
			{
				AddError(TEXT("Pose authoring requires a Control Rig instance"));
				return true;
			}
			const FName RootControl = UFKControlRig::GetControlName(
				SkeletalMesh->GetRefSkeleton().GetBoneName(0), ERigElementType::Bone);
			if (!TestNotNull(TEXT("Root control exists"), Rig->FindControl(RootControl)))
			{
				return true;
			}
			FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, true);
			TestTrue(TEXT("Editing disables generated animation"), GeneratorTrack->IsEvalDisabled(false));
			FRigControlModifiedContext Context;
			Context.SetKey = EControlRigSetKey::Never;
			for (int32 KeyIndex = 0; KeyIndex < 2; ++KeyIndex)
			{
				const FFrameNumber Tick(KeyIndex * 1600);
				Sequencer->SetLocalTimeDirectly(Tick);
				Rig->SetControlGlobalTransform(RootControl, FTransform(FVector(KeyIndex * 80.0, 0.0, 0.0)), false, Context, false);
				Rig->Evaluate_AnyThread();
				if (!TestTrue(TEXT("Author root pose key"), FAnimGenOfflineEditorHelpers::KeyAllControlRigControls(*Sequencer, Binding, Tick, Rig)))
				{
					return true;
				}
			}
			RigSection->Weight.SetDefault(0.5f);
			RigSection->MarkAsChanged();
			const auto EvaluateRoot = [&Sequencer, MeshComponent](FFrameNumber Tick)
			{
				Sequencer->SetLocalTimeDirectly(Tick);
				Sequencer->ForceEvaluate();
				MeshComponent->TickAnimation(0.0f, false);
				MeshComponent->RefreshBoneTransforms();
				MeshComponent->HandleExistingParallelEvaluationTask(true, true);
				return MeshComponent->GetComponentSpaceTransforms()[0];
			};
			const FFrameNumber SampleTicks[] = {FFrameNumber(400), FFrameNumber(800), FFrameNumber(1200)};
			FTransform ExpectedPoses[UE_ARRAY_COUNT(SampleTicks)];
			{
				const FScopedControlRigPoseSource Source(*Sequencer, Binding, EControlRigPoseSource::Authored);
				for (int32 SampleIndex = 0; SampleIndex < UE_ARRAY_COUNT(SampleTicks); ++SampleIndex)
				{
					ExpectedPoses[SampleIndex] = EvaluateRoot(SampleTicks[SampleIndex]);
				}
			}
			TestTrue(TEXT("The rig interpolates between authored keys"),
				ExpectedPoses[0].GetLocation().X < ExpectedPoses[1].GetLocation().X &&
				ExpectedPoses[1].GetLocation().X < ExpectedPoses[2].GetLocation().X);
			for (int32 SampleIndex = 0; SampleIndex < UE_ARRAY_COUNT(SampleTicks); ++SampleIndex)
			{
				TestTrue(TEXT("Normal edit scrubbing matches the isolated rig"),
					EvaluateRoot(SampleTicks[SampleIndex]).Equals(ExpectedPoses[SampleIndex], 0.001));
			}
			if (!TestTrue(TEXT("Replace the generated motion"), State->PublishGeneratedPose(*SkeletalMesh, 200.0)))
			{
				return true;
			}
			UAnimSequence* CachedAnimation = Section->GetAnimSequence();
			const double StartTime = FPlatformTime::Seconds();
			for (int32 ScrubIndex = 0; ScrubIndex < 30; ++ScrubIndex)
			{
				const int32 SampleIndex = ScrubIndex % UE_ARRAY_COUNT(SampleTicks);
				TestTrue(TEXT("Replacing generated motion cannot change rig interpolation"),
					EvaluateRoot(SampleTicks[SampleIndex]).Equals(ExpectedPoses[SampleIndex], 0.001));
			}
			const double ElapsedSeconds = FPlatformTime::Seconds() - StartTime;
			AddInfo(FString::Printf(TEXT("Thirty isolated rig scrubs took %.3f seconds."), ElapsedSeconds));
			{
				const FScopedControlRigPoseSource Source(*Sequencer, Binding, EControlRigPoseSource::Generated);
				TestTrue(TEXT("Explicit generated sampling remains available while editing"),
					FMath::IsNearlyEqual(EvaluateRoot(FFrameNumber(800)).GetLocation().X, 200.0, 0.01));
			}
			TestTrue(TEXT("Generated sampling restores isolated editing"), GeneratorTrack->IsEvalDisabled(false));
			FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, false);
			TestFalse(TEXT("Viewing restores generated evaluation"), GeneratorTrack->IsEvalDisabled(false));
			TestTrue(TEXT("Viewing plays the replacement generated motion"),
				FMath::IsNearlyEqual(EvaluateRoot(FFrameNumber(800)).GetLocation().X, 200.0, 0.01));
			FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, true);
			TestTrue(TEXT("Returning to editing restores rig interpolation"),
				EvaluateRoot(FFrameNumber(800)).Equals(ExpectedPoses[1], 0.001));
			TestTrue(TEXT("Mode changes keep the cached generated animation"), Section->GetAnimSequence() == CachedAnimation);
			TestTrue(TEXT("Undo edit mode"), GEditor->UndoTransaction());
			TestFalse(TEXT("Undo restores generated evaluation"), GeneratorTrack->IsEvalDisabled(false));
			TestTrue(TEXT("Redo edit mode"), GEditor->RedoTransaction());
			TestTrue(TEXT("Redo isolates the rig again"), GeneratorTrack->IsEvalDisabled(false));
			TestTrue(TEXT("Redo restores rig interpolation"), EvaluateRoot(FFrameNumber(800)).Equals(ExpectedPoses[1], 0.001));
			GeneratorTrack->SetEvalDisabled(false);
			GeneratorTrack->MarkAsChanged();
			FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, true);
			TestTrue(TEXT("Reapplying edit mode repairs a mismatched generator state"), GeneratorTrack->IsEvalDisabled(false));
			return true;
		}

		if (Parameters == TEXT("UnrelatedRig"))
		{
			UMovieScene* MovieScene = OwnerMovieScene;
			UMovieSceneControlRigParameterTrack* Unrelated = DuplicateObject<UMovieSceneControlRigParameterTrack>(Track, MovieScene);
			if (!TestNotNull(TEXT("Duplicated unrelated rig track"), Unrelated) || !Unrelated)
			{
				return true;
			}
			MovieScene->AddGivenTrack(Unrelated, Binding);
			Unrelated->SetEvalDisabled(false);
			UControlRig* UnrelatedRig = Unrelated->GetControlRig();
			if (!TestNotNull(TEXT("Unrelated rig instance"), UnrelatedRig) || !UnrelatedRig ||
				!TestTrue(TEXT("Unrelated rig has a section"), Unrelated->GetAllSections().Num() > 0))
			{
				return true;
			}
			UnrelatedRig->SetIsAdditive(true);
			TestFalse(TEXT("Other rigs on the character are not pose inputs"), FAnimGenOfflineControlRigAuthoring::IsPoseTrack(Unrelated));
			UMovieSceneSection* UnrelatedSection = Unrelated->GetAllSections()[0];
			if (!UnrelatedSection)
			{
				AddError(TEXT("The unrelated rig requires a section"));
				return true;
			}
			FMovieSceneFloatChannel* OtherChannel = UnrelatedSection->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0);
			if (!TestNotNull(TEXT("Unrelated rig channel"), OtherChannel) || !OtherChannel)
			{
				return true;
			}
			OtherChannel->AddLinearKey(FFrameNumber(400), 37.0f);
			const FMovieSceneFloatChannel Before = *OtherChannel;
			FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, true);
			FAnimGenOfflineEditorHelpers::KeyAllControlRigControls(*Sequencer, Binding, FFrameNumber(800));
			FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, false);
			TestFalse(TEXT("Viewing does not mute unrelated rigs"), Unrelated->IsEvalDisabled());
			TestTrue(TEXT("Keying does not touch unrelated channels"), FMovieSceneFloatChannel::StaticStruct()->CompareScriptStruct(&Before, OtherChannel, 0));
			return true;
		}

		if (Parameters == TEXT("DuplicateSequence"))
		{
			Channels[0]->AddLinearKey(FFrameNumber(800), 18.0f);
			const FMovieSceneFloatChannel Before = *Channels[0];
			ULevelSequence* Original = CastChecked<ULevelSequence>(Sequencer->GetFocusedMovieSceneSequence());
			TStrongObjectPtr<ULevelSequence> Duplicate(DuplicateObject<ULevelSequence>(Original, GetTransientPackage()));
			if (!TestTrue(TEXT("Duplicated sequence"), Duplicate.IsValid()))
			{
				return true;
			}
			UMovieScene* MovieScene = Duplicate->GetMovieScene();
			if (!TestNotNull(TEXT("Duplicated movie scene"), MovieScene) || !MovieScene)
			{
				return true;
			}
			UAnimGenOfflineGeneratorTrack* DuplicatedGenerator = Cast<UAnimGenOfflineGeneratorTrack>(MovieScene->FindTrack(UAnimGenOfflineGeneratorTrack::StaticClass(), Binding, NAME_None));
			if (TestNotNull(TEXT("Duplicated generator track"), DuplicatedGenerator) && DuplicatedGenerator)
			{
				UMovieSceneControlRigParameterTrack* DuplicatedRig = Cast<UMovieSceneControlRigParameterTrack>(DuplicatedGenerator->AuthoringControlRigTrack);
				if (TestNotNull(TEXT("Duplicated authoring association"), DuplicatedRig) && DuplicatedRig)
				{
					TestTrue(TEXT("Association refers to the duplicated sequence"), DuplicatedRig->GetTypedOuter<UMovieScene>() == MovieScene);
					TestTrue(TEXT("Association does not retain the original rig"), DuplicatedRig != Track);
					TestTrue(TEXT("View mode survives serialization"), DuplicatedRig->IsEvalDisabled());
					if (!TestTrue(TEXT("Duplicated rig has a section"), DuplicatedRig->GetAllSections().Num() > 0))
					{
						return true;
					}
					UMovieSceneSection* DuplicatedSection = DuplicatedRig->GetAllSections()[0];
					if (!DuplicatedSection)
					{
						AddError(TEXT("The duplicated rig requires a section"));
						return true;
					}
					FMovieSceneFloatChannel* DuplicatedChannel = DuplicatedSection->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0);
					if (!TestNotNull(TEXT("Duplicated rig channel"), DuplicatedChannel) || !DuplicatedChannel)
					{
						return true;
					}
					TestTrue(TEXT("Authored channel survives serialization"), FMovieSceneFloatChannel::StaticStruct()->CompareScriptStruct(&Before, DuplicatedChannel, 0));
				}
			}
			return true;
		}

		if (Parameters == TEXT("ReadOnly"))
		{
			UMovieScene* MovieScene = OwnerMovieScene;
			MovieScene->SetReadOnly(true);
			FText Error;
			TestFalse(TEXT("Read-only toggle rejected"), FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, true));
			TestFalse(TEXT("Read-only capture rejected"), FAnimGenOfflineControlRigAuthoring::AddKeyFromGeneratedPose(*Sequencer, *Section, Error));
			TestTrue(TEXT("Capture supplies a reason"), !Error.IsEmpty());
			TestFalse(TEXT("Read-only remains viewing"), FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, Binding));
			MovieScene->SetReadOnly(false);
			return true;
		}

		if (Parameters == TEXT("SamplingRestoresState"))
		{
			const uint64 Serial = Section->GetInputEditSerial();
			Track->SetLocalEvalDisabled(true);
			{
				const FScopedControlRigPoseSource Source(*Sequencer, Binding, EControlRigPoseSource::Authored);
				TestFalse(TEXT("Sampling evaluates muted authoring rig"), Track->IsEvalDisabled());
				Sequencer->SetLocalTimeDirectly(FFrameNumber(1600));
			}
			TestTrue(TEXT("Sampling restores persistent mute"), Track->IsEvalDisabled(false));
			TestTrue(TEXT("Sampling restores local mute"), Track->IsLocalEvalDisabled());
			TestEqual(TEXT("Sampling restores playhead"), Sequencer->GetLocalTime().Time, FFrameTime(800));
			TestEqual(TEXT("Sampling is not an input edit"), Section->GetInputEditSerial(), Serial);
			Track->SetLocalEvalDisabled(false);
			return true;
		}

		if (Parameters == TEXT("GeneratedPoseBaseLayer"))
		{
			UControlRig* Rig = Track->GetControlRig();
			if (!Rig)
			{
				AddError(TEXT("Base layer capture requires a rig"));
				return true;
			}
			UMovieSceneControlRigParameterSection* Layer = Cast<UMovieSceneControlRigParameterSection>(
				Track->CreateControlRigSection(FFrameNumber(0), Rig, true));
			if (!Layer)
			{
				AddError(TEXT("The additive layer must exist"));
				return true;
			}
			Layer->SetBlendType(EMovieSceneBlendType::Additive);
			Layer->SetRowIndex(1);
			Layer->SetRange(TRange<FFrameNumber>(0, 2400));
			Track->SetSectionToKey(Layer);
			FText Error;
			TestTrue(TEXT("Generated capture succeeds with an additive layer selected"),
				FAnimGenOfflineControlRigAuthoring::AddKeyFromGeneratedPose(*Sequencer, *Section, Error));
			const FMovieSceneFloatChannel* BaseChannel = RigSection->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0);
			TestTrue(TEXT("Generated capture keys the absolute base"),
				BaseChannel && BaseChannel->GetData().GetTimes().Contains(FFrameNumber(800)));
			for (const FMovieSceneFloatChannel* LayerChannel : Layer->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>())
			{
				if (LayerChannel)
				{
					TestEqual(TEXT("Generated capture leaves additive values unkeyed"), LayerChannel->GetNumKeys(), 0);
				}
			}
			return true;
		}
		if (Parameters == TEXT("GeneratedPoseAssociationRollback"))
		{
			UAnimGenOfflineGeneratorTrack* GeneratorTrack = Section->GetTypedOuter<UAnimGenOfflineGeneratorTrack>();
			if (!GeneratorTrack)
			{
				AddError(TEXT("The rollback fixture needs its generator track"));
				return true;
			}
			GeneratorTrack->AuthoringControlRigTrack = nullptr;
			GeneratorTrack->SetEvalDisabled(false);
			Track->SetEvalDisabled(false);
			const uint64 OriginalSerial = GeneratorTrack->ControlRigModeSerial;
			const FFrameTime OriginalEditTime(1200);
			GeneratorTrack->GeneratedPoseEditTime = OriginalEditTime;
			RigSection->SetIsLocked(true);
			AddExpectedMessagePlain(TEXT("KeyAllControlRigControls found no authoring Control Rig section"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);
			FText Error;
			TestFalse(TEXT("A locked destination rejects generated capture"),
				FAnimGenOfflineControlRigAuthoring::AddKeyFromGeneratedPose(*Sequencer, *Section, Error));
			TestNull(TEXT("Failed capture restores the missing association"), GeneratorTrack->AuthoringControlRigTrack.Get());
			TestFalse(TEXT("Failed capture restores generator evaluation"), GeneratorTrack->IsEvalDisabled(false));
			TestFalse(TEXT("Failed capture restores rig evaluation"), Track->IsEvalDisabled(false));
			TestEqual(TEXT("Failed capture restores the mode serial"), GeneratorTrack->ControlRigModeSerial, OriginalSerial);
			TestEqual(TEXT("Failed capture restores the pose edit time"), GeneratorTrack->GeneratedPoseEditTime, OriginalEditTime);
			if (GEditor == nullptr)
			{
				AddError(TEXT("The rollback test requires the editor transaction buffer"));
				return true;
			}
			TStrongObjectPtr<UTransBuffer> TestTransactions(NewObject<UTransBuffer>());
			UTransBuffer* TransactionBuffer = TestTransactions.Get();
			if (TransactionBuffer == nullptr)
			{
				AddError(TEXT("The rollback test requires an isolated transaction buffer"));
				return true;
			}
			TransactionBuffer->Initialize(1024 * 1024);
			TGuardValue<decltype(GEditor->Trans)> TransactionGuard(GEditor->Trans, TransactionBuffer);
			Track->SetEvalDisabled(true);
			TestFalse(TEXT("The rollback fixture enters generated viewing"), FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, Binding));
			TestFalse(TEXT("A locked destination rejects generated pose editing"),
				FAnimGenOfflineControlRigAuthoring::BeginGeneratedPoseEdit(*Sequencer, *Section, Error));
			TestEqual(TEXT("Failed generated pose editing leaves no undo entry"), TransactionBuffer->GetQueueLength(), 0);
			return true;
		}
		if (Parameters == TEXT("GeneratedPoseRollback"))
		{
			UMovieScene* MovieScene = OwnerMovieScene;
			if (!MovieScene)
			{
				AddError(TEXT("Pose rollback requires a Movie Scene."));
				return true;
			}
			const bool bOriginalReadOnly = MovieScene->IsReadOnly();
			const EAutoChangeMode OriginalAutoChangeMode = Sequencer->GetAutoChangeMode();
			ON_SCOPE_EXIT
			{
				MovieScene->SetReadOnly(bOriginalReadOnly);
				Sequencer->SetAutoChangeMode(OriginalAutoChangeMode);
			};
			MovieScene->SetReadOnly(false);
			Sequencer->SetAutoChangeMode(EAutoChangeMode::AutoKey);
			RigSection->SetRange(TRange<FFrameNumber>(0, 400));
			Channels[0]->AddCubicKey(FFrameNumber(0), 17.0f);
			const FMovieSceneFloatChannel Before = *Channels[0];
			TArray<FKeyHandle> BeforeHandles;
			Channels[0]->GetKeys(TRange<FFrameNumber>::All(), nullptr, &BeforeHandles);
			bool bRemovedAfterFirstKey = false;
			const FDelegateHandle TimeChangedHandle = Sequencer->OnGlobalTimeChanged().AddLambda(
				[&Sequencer, Track, RigSection, &bRemovedAfterFirstKey]()
				{
					const FMovieSceneFloatChannel* Channel = RigSection->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0);
					if (!Channel)
					{
						return;
					}
					if (!bRemovedAfterFirstKey && Sequencer->GetLocalTime().Time == FFrameTime(1600) &&
						Channel->GetData().GetTimes().Contains(FFrameNumber(800)))
					{
						bRemovedAfterFirstKey = true;
						Track->UMovieSceneTrack::RemoveSection(*RigSection);
						Track->SetSectionToKey(nullptr);
					}
				});
			AddExpectedMessagePlain(TEXT("KeyAllControlRigControls found no authoring Control Rig section"), ELogVerbosity::Warning);
			FText Error;
			const FFrameNumber Ticks[] = {FFrameNumber(800), FFrameNumber(1600)};
			const bool bKeyed = FAnimGenOfflineControlRigAuthoring::KeyGeneratedPoses(*Sequencer, *Section, Ticks, false, Error);
			Sequencer->OnGlobalTimeChanged().Remove(TimeChangedHandle);
			if (bRemovedAfterFirstKey)
			{
				Track->UMovieSceneTrack::AddSection(*RigSection);
				Channels = RigSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
			}
			TestTrue(TEXT("The failure occurs after the first frame was keyed"), bRemovedAfterFirstKey);
			TestFalse(TEXT("Missing destination rejects the batch"), bKeyed);
			TestFalse(TEXT("A failed batch reports its reason"), Error.IsEmpty());
			TestFalse(TEXT("Failed baking restores Movie Scene editability"), MovieScene->IsReadOnly());
			TestEqual(TEXT("Failed baking preserves AutoKey mode"), Sequencer->GetAutoChangeMode(), EAutoChangeMode::AutoKey);
			if (Channels.IsEmpty() || !Channels[0])
			{
				AddError(TEXT("Pose rollback must restore the keyed control channel."));
				return true;
			}
			TestTrue(TEXT("Failure restores authored channel values and tangents"),
				FMovieSceneFloatChannel::StaticStruct()->CompareScriptStruct(&Before, Channels[0], 0));
			TArray<FKeyHandle> AfterHandles;
			Channels[0]->GetKeys(TRange<FFrameNumber>::All(), nullptr, &AfterHandles);
			TestTrue(TEXT("Failure preserves authored key handles"), BeforeHandles == AfterHandles);
			TestTrue(TEXT("Failure restores the original section range"), RigSection->GetRange() == TRange<FFrameNumber>(0, 400));
			return true;
		}

		if (Parameters == TEXT("GeneratedPoseKeyingIsolation"))
		{
			UMovieScene* MovieScene = OwnerMovieScene;
			UPackage* Package = MovieScene ? MovieScene->GetPackage() : nullptr;
			if (!MovieScene || !Package || !ControlRig->IsA<UFKControlRig>())
			{
				AddError(TEXT("Pose keying isolation requires a Movie Scene and an FK rig."));
				return true;
			}
			const bool bOriginalReadOnly = MovieScene->IsReadOnly();
			const bool bOriginalDirty = Package->IsDirty();
			const EAutoChangeMode OriginalAutoChangeMode = Sequencer->GetAutoChangeMode();
			FDelegateHandle ModifiedHandle;
			ON_SCOPE_EXIT
			{
				ControlRig->ControlModified().Remove(ModifiedHandle);
				MovieScene->SetReadOnly(bOriginalReadOnly);
				Package->SetDirtyFlag(bOriginalDirty);
				Sequencer->SetAutoChangeMode(OriginalAutoChangeMode);
			};
			MovieScene->SetReadOnly(false);
			Sequencer->SetAutoChangeMode(EAutoChangeMode::AutoKey);
			Channels[0]->SetDefault(17.0f);
			Channels[0]->AddCubicKey(FFrameNumber(0), 17.0f);
			const TRange<FFrameNumber> OriginalRange = RigSection->GetRange();
			TArray<FMovieSceneFloatChannel> OriginalChannels;
			OriginalChannels.Reserve(Channels.Num());
			for (const FMovieSceneFloatChannel* Channel : Channels)
			{
				if (!Channel)
				{
					AddError(TEXT("Pose keying isolation requires valid control channels."));
					return true;
				}
				OriginalChannels.Add(*Channel);
			}
			TArray<FKeyHandle> OriginalHandles;
			Channels[0]->GetKeys(TRange<FFrameNumber>::All(), nullptr, &OriginalHandles);
			UMovieSceneControlRigParameterTrack* UnrelatedTrack = DuplicateObject<UMovieSceneControlRigParameterTrack>(Track, MovieScene);
			UControlRig* UnrelatedRig = UnrelatedTrack ? UnrelatedTrack->GetControlRig() : nullptr;
			if (!UnrelatedTrack || !UnrelatedRig || UnrelatedTrack->GetAllSections().IsEmpty())
			{
				AddError(TEXT("Pose keying isolation requires an unrelated rig."));
				return true;
			}
			MovieScene->AddGivenTrack(UnrelatedTrack, Binding);
			UnrelatedTrack->SetEvalDisabled(true);
			UnrelatedRig->SetIsAdditive(true);
			UMovieSceneSection* UnrelatedSection = UnrelatedTrack->GetAllSections()[0];
			FMovieSceneFloatChannel* UnrelatedChannel = UnrelatedSection ? UnrelatedSection->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0) : nullptr;
			if (!UnrelatedSection || !UnrelatedChannel)
			{
				AddError(TEXT("The unrelated rig requires a section and control channel."));
				return true;
			}
			UnrelatedSection->SetRange(TRange<FFrameNumber>(200, 600));
			UnrelatedChannel->SetDefault(29.0f);
			UnrelatedChannel->AddLinearKey(FFrameNumber(400), 37.0f);
			const FMovieSceneFloatChannel UnrelatedBefore = *UnrelatedChannel;
			const TRange<FFrameNumber> UnrelatedRange = UnrelatedSection->GetRange();
			TArray<FKeyHandle> UnrelatedHandles;
			UnrelatedChannel->GetKeys(TRange<FFrameNumber>::All(), nullptr, &UnrelatedHandles);
			std::atomic<int32> NumImportNotifications{0};
			bool bObserveImport = false;
			bool bAllImportsReadOnly = true;
			ModifiedHandle = ControlRig->ControlModified().AddLambda(
				[ControlRig, MovieScene, &Sequencer, &NumImportNotifications, &bObserveImport, &bAllImportsReadOnly]
				(UControlRig* ModifiedRig, FRigControlElement* Control, const FRigControlModifiedContext& Context)
				{
					if (bObserveImport && ModifiedRig == ControlRig && Context.SetKey != EControlRigSetKey::Never)
					{
						NumImportNotifications.fetch_add(1, std::memory_order_relaxed);
						bAllImportsReadOnly &= MovieScene->IsReadOnly() && !Sequencer->IsAllowedToChange();
					}
				});
			Sequencer->ForceEvaluate();
			Package->SetDirtyFlag(false);
			FText Error;
			TArray<FTransform> PoseScratch;
			FControlRigPoseImportState ImportState;
			bObserveImport = true;
			const bool bPreviewed = FAnimGenOfflineControlRigAuthoring::UpdateGeneratedPoseControls(*Sequencer, *Section, PoseScratch, Error, ImportState);
			bObserveImport = false;
			TestTrue(TEXT("Generated preview imports the pose"), bPreviewed);
			TestTrue(TEXT("Preview retains internal control notifications"), NumImportNotifications.load(std::memory_order_relaxed) > 0);
			TestTrue(TEXT("Preview notifications cannot author keys"), bAllImportsReadOnly);
			TestFalse(TEXT("Preview restores Movie Scene editability"), MovieScene->IsReadOnly());
			TestFalse(TEXT("Preview does not dirty the scene"), Package->IsDirty());
			TestEqual(TEXT("Preview preserves AutoKey mode"), Sequencer->GetAutoChangeMode(), EAutoChangeMode::AutoKey);
			Channels = RigSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
			if (Channels.Num() != OriginalChannels.Num())
			{
				AddError(TEXT("Preview must preserve the control channel layout."));
				return true;
			}
			for (int32 ChannelIndex = 0; ChannelIndex < Channels.Num(); ++ChannelIndex)
			{
				if (!Channels[ChannelIndex])
				{
					AddError(TEXT("Preview must preserve every control channel."));
					return true;
				}
				TestTrue(TEXT("Preview preserves all control keys and defaults"),
					FMovieSceneFloatChannel::StaticStruct()->CompareScriptStruct(&OriginalChannels[ChannelIndex], Channels[ChannelIndex], 0));
			}
			TArray<FKeyHandle> CurrentHandles;
			Channels[0]->GetKeys(TRange<FFrameNumber>::All(), nullptr, &CurrentHandles);
			TestTrue(TEXT("Preview preserves key handles"), CurrentHandles == OriginalHandles);
			TestTrue(TEXT("Preview preserves the section range"), RigSection->GetRange() == OriginalRange);
			NumImportNotifications.store(0, std::memory_order_relaxed);
			bAllImportsReadOnly = true;
			bObserveImport = true;
			const FFrameNumber Ticks[] = {FFrameNumber(800), FFrameNumber(1600)};
			const bool bBaked = FAnimGenOfflineControlRigAuthoring::KeyGeneratedPoses(*Sequencer, *Section, Ticks, false, Error);
			bObserveImport = false;
			if (!bBaked)
			{
				AddError(FString::Printf(TEXT("Explicit pose baking failed: %s"), *Error.ToString()));
				return true;
			}
			TestTrue(TEXT("Baking retains internal control notifications"), NumImportNotifications.load(std::memory_order_relaxed) > 0);
			TestTrue(TEXT("Baking suppresses incidental key authoring"), bAllImportsReadOnly);
			TestFalse(TEXT("Baking restores Movie Scene editability"), MovieScene->IsReadOnly());
			TestEqual(TEXT("Baking preserves AutoKey mode"), Sequencer->GetAutoChangeMode(), EAutoChangeMode::AutoKey);
			TArray<FRigControlElement*> Controls;
			TArray<FKeyHandle> SampleHandles;
			int32 NumKeyedChannels = 0;
			FAnimGenOfflineEditorHelpers::VisitAnimatableControlChannels(*RigSection, Controls,
				[this, &Ticks, &SampleHandles, &NumKeyedChannels](FMovieSceneChannel& Channel)
				{
					++NumKeyedChannels;
					for (const FFrameNumber Tick : Ticks)
					{
						SampleHandles.Reset();
						Channel.GetKeys(TRange<FFrameNumber>(Tick, Tick + 1), nullptr, &SampleHandles);
						TestEqual(TEXT("Explicit baking keys each requested pose once"), SampleHandles.Num(), 1);
					}
				});
			TestTrue(TEXT("Explicit baking visits animatable control channels"), NumKeyedChannels > 0);
			Channels = RigSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
			if (Channels.Num() != OriginalChannels.Num())
			{
				AddError(TEXT("Baking must preserve the control channel layout."));
				return true;
			}
			for (int32 ChannelIndex = 0; ChannelIndex < Channels.Num(); ++ChannelIndex)
			{
				if (!Channels[ChannelIndex])
				{
					AddError(TEXT("Baking must preserve every control channel."));
					return true;
				}
				TestTrue(TEXT("Explicit baking preserves control defaults"), Channels[ChannelIndex]->GetDefault() == OriginalChannels[ChannelIndex].GetDefault());
			}
			UnrelatedChannel = UnrelatedSection->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0);
			if (!UnrelatedChannel)
			{
				AddError(TEXT("Pose baking must preserve the unrelated control channel."));
				return true;
			}
			TestTrue(TEXT("Baking preserves unrelated keys and defaults"), FMovieSceneFloatChannel::StaticStruct()->CompareScriptStruct(&UnrelatedBefore, UnrelatedChannel, 0));
			CurrentHandles.Reset();
			UnrelatedChannel->GetKeys(TRange<FFrameNumber>::All(), nullptr, &CurrentHandles);
			TestTrue(TEXT("Baking preserves unrelated key handles"), CurrentHandles == UnrelatedHandles);
			TestTrue(TEXT("Baking preserves the unrelated section range"), UnrelatedSection->GetRange() == UnrelatedRange);
			TestTrue(TEXT("Baking preserves unrelated track evaluation"), UnrelatedTrack->IsEvalDisabled());
			MovieScene->SetReadOnly(true);
			TestFalse(TEXT("An already locked scene rejects keying"), FAnimGenOfflineControlRigAuthoring::KeyGeneratedPoses(*Sequencer, *Section, Ticks, false, Error));
			TestTrue(TEXT("Rejected keying preserves an existing lock"), MovieScene->IsReadOnly());
			TestEqual(TEXT("Rejected keying preserves AutoKey mode"), Sequencer->GetAutoChangeMode(), EAutoChangeMode::AutoKey);
			MovieScene->SetReadOnly(false);
			if (!FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, true))
			{
				AddError(TEXT("Interactive editing must remain available after pose baking."));
				return true;
			}
			const FFrameNumber InteractiveTick(2400);
			TestTrue(TEXT("Interactive editing stays inside the generator section"), Section->GetRange().Contains(InteractiveTick));
			Sequencer->SetLocalTimeDirectly(InteractiveTick);
			Sequencer->ForceEvaluate();
			const FName RootControl = UFKControlRig::GetControlName(SkeletalMesh->GetRefSkeleton().GetBoneName(0), ERigElementType::Bone);
			if (!ControlRig->FindControl(RootControl))
			{
				AddError(TEXT("Interactive keying coverage requires the root control."));
				return true;
			}
			TArray<FFrameNumber> KeyTicks;
			FAnimGenOfflineTargetPoseKeyingDriver::GetControlRigKeyTicks(*Sequencer, Binding, KeyTicks);
			TestFalse(TEXT("Interactive keying starts at an unkeyed pose"), KeyTicks.Contains(InteractiveTick));
			FTransform EditedRoot = ControlRig->GetControlGlobalTransform(RootControl);
			EditedRoot.AddToTranslation(FVector(3.0, 0.0, 0.0));
			ControlRig->SetControlGlobalTransform(RootControl, EditedRoot, true, FRigControlModifiedContext(EControlRigSetKey::DoNotCare), true);
			ControlRig->Evaluate_AnyThread();
			KeyTicks.Reset();
			FAnimGenOfflineTargetPoseKeyingDriver::GetControlRigKeyTicks(*Sequencer, Binding, KeyTicks);
			TestTrue(TEXT("Interactive AutoKey resumes after programmatic import"), KeyTicks.Contains(InteractiveTick));
			return true;
		}
		if (Parameters == TEXT("GeneratedPoseTrajectory"))
		{
			FAnimGenOfflineFrameData Data = Section->GetFrameData();
			TArray<FTransform> Transforms;
			Transforms.Reserve(Data.GetNumFrames());
			for (int32 FrameIndex = 0; FrameIndex < Data.GetNumFrames(); ++FrameIndex)
			{
				Transforms.Emplace(FRotator(0.0, 35.0 * FrameIndex, 0.0), FVector(200.0 * FrameIndex, 75.0 * FrameIndex, 0.0));
			}
			Data.SetTrajectoryTransforms(Transforms);
			Data.SetTrajectoryDrivesActor(true);
			Section->SetFrameData(Data);
			if (!FAnimGenOfflineEditorHelpers::ApplyTrajectoryToActorTransformTrack(*Section, *Sequencer))
			{
				AddError(TEXT("The generated pose fixture requires actor motion."));
				return true;
			}
			Sequencer->SetLocalTimeDirectly(FFrameNumber(1600));
			Sequencer->ForceEvaluate();
		}
		if (Parameters.StartsWith(TEXT("GeneratedPose")))
		{
			UAnimGenOfflinePoseGenerator* CaptureGenerator = Section->GetPoseGenerator();
			if (!CaptureGenerator)
			{
				AddError(TEXT("Generated pose capture requires a pose generator"));
				return true;
			}
			FMovieSceneAudioTriggerChannel* CaptureTargetChannel = CaptureGenerator->GetTargetPoseChannel();
			if (!CaptureTargetChannel)
			{
				AddError(TEXT("Generated pose capture requires a target channel"));
				return true;
			}
			MeshComponent->TickAnimation(0.0f, false);
			MeshComponent->RefreshBoneTransforms();
			const TArray<FTransform> GeneratedPose = MeshComponent->GetComponentSpaceTransforms();
			const AActor* CharacterActor = MeshComponent->GetOwner();
			if (!CharacterActor)
			{
				AddError(TEXT("Generated pose capture requires the character actor."));
				return true;
			}
			const FTransform GeneratedActorTransform = CharacterActor->GetActorTransform();
			const FTransform GeneratedComponentTransform = MeshComponent->GetComponentTransform();
			FText Error;
			const bool bTargetPin = Parameters == TEXT("GeneratedPoseTargetPin") || Parameters == TEXT("GeneratedPoseOffGridPin");
			const FFrameNumber TargetTick(Parameters == TEXT("GeneratedPoseTrajectory") ? 1600 : (Parameters == TEXT("GeneratedPoseOffGridPin") ? 900 : 800));
			bool bCaptured = false;
			if (bTargetPin)
			{
				CaptureTargetChannel->GetData().AddKey(TargetTick, true);
				if (Parameters == TEXT("GeneratedPoseOffGridPin"))
				{
					TestTrue(TEXT("Off-grid target pins the sampled grid frame"),
						KeyControlRigPinsForNewTargetKeys(*Sequencer, *Section, MakeArrayView(&TargetTick, 1)));
				}
				bCaptured = ReconcileTargetPoses(*Sequencer, *Section, ETargetSampleMode::Incremental, false);
				FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, true);
				TArray<FFrameNumber> RigTicks;
				FAnimGenOfflineTargetPoseKeyingDriver::GetControlRigKeyTicks(*Sequencer, Binding, RigTicks);
				TestTrue(TEXT("Target pins the rig at the grid frame"), RigTicks.Contains(FFrameNumber(800)));
				TestFalse(TEXT("Target does not create an off-grid rig key"), RigTicks.Contains(FFrameNumber(900)));
			}
			else
			{
				if (Parameters == TEXT("GeneratedPoseEditMode"))
				{
					TestTrue(TEXT("Enter edit mode before capturing"), FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, true));
				}
				bCaptured = FAnimGenOfflineControlRigAuthoring::AddKeyFromGeneratedPose(*Sequencer, *Section, Error);
			}
			if (!TestTrue(*FString::Printf(TEXT("Capture generated frame: %s"), *Error.ToString()), bCaptured))
			{
				AddError(Error.ToString());
				return true;
			}
			if (Parameters == TEXT("GeneratedPoseTrajectory"))
			{
				const FAnimGenOfflineTargetPoseData& TargetData = Section->GetTargetPoseData();
				const FAnimGenOfflineTargetPoseKeyframe* Keyframe = TargetData.PoseKeyframes.FindByPredicate([TargetTick](const FAnimGenOfflineTargetPoseKeyframe& Candidate)
				{
					return Candidate.KeyTick == TargetTick;
				});
				if (!Keyframe || Keyframe->BonePositions.Num() != GeneratedPose.Num() || Keyframe->BoneRotations.Num() != GeneratedPose.Num())
				{
					AddError(TEXT("The generated pose button must capture every bone at the scrubbed frame."));
					return true;
				}
				TestFalse(TEXT("The scrubbed fixture has moved away from its start"), GeneratedActorTransform.GetLocation().IsNearlyZero());
				TestTrue(TEXT("The target anchor preserves the scrubbed actor transform"), Keyframe->ActorTransform.Equals(GeneratedActorTransform, 0.01));
				TestTrue(TEXT("The target remembers its generated movement anchor"), Keyframe->bAnchorFromGeneratedMotion);
				for (int32 BoneIndex = 0; BoneIndex < GeneratedPose.Num(); ++BoneIndex)
				{
					const FTransform ExpectedTransform = GeneratedPose[BoneIndex] * GeneratedComponentTransform;
					TestTrue(TEXT("Target bones preserve the scrubbed world pose"), FVector(Keyframe->BonePositions[BoneIndex]).Equals(ExpectedTransform.GetLocation(), 0.01));
					TestTrue(TEXT("Target rotations preserve the scrubbed world pose"), FQuat(Keyframe->BoneRotations[BoneIndex]).Equals(ExpectedTransform.GetRotation(), 0.01));
				}
				TestFalse(TEXT("Generated capture preserves view mode"), FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, Binding));
				TestTrue(TEXT("Captured motion target can enter edit mode"), FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, true));
				TestTrue(TEXT("Target reconciles against the authored source"), ReconcileTargetPoses(*Sequencer, *Section, ETargetSampleMode::Full, true));
				const FAnimGenOfflineTargetPoseData& ReconciledData = Section->GetTargetPoseData();
				const FAnimGenOfflineTargetPoseKeyframe* ReconciledKeyframe = ReconciledData.PoseKeyframes.FindByPredicate([TargetTick](const FAnimGenOfflineTargetPoseKeyframe& Candidate)
				{
					return Candidate.KeyTick == TargetTick;
				});
				if (!ReconciledKeyframe || ReconciledKeyframe->BonePositions.Num() != GeneratedPose.Num())
				{
					AddError(TEXT("The captured target must survive authored reconciliation."));
					return true;
				}
				TestTrue(TEXT("Authored reconciliation preserves the generated anchor"), ReconciledKeyframe->ActorTransform.Equals(GeneratedActorTransform, 0.01));
				for (int32 BoneIndex = 0; BoneIndex < GeneratedPose.Num(); ++BoneIndex)
				{
					const FVector ExpectedPosition = (GeneratedPose[BoneIndex] * GeneratedComponentTransform).GetLocation();
					TestTrue(TEXT("Authored reconciliation keeps target bones at the captured location"), FVector(ReconciledKeyframe->BonePositions[BoneIndex]).Equals(ExpectedPosition, 0.01));
				}
				return true;
			}
			TestEqual(TEXT("Capture preserves the current edit/view mode"),
				FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, Binding), bTargetPin || Parameters == TEXT("GeneratedPoseEditMode"));
			{
				const FScopedControlRigPoseSource AuthoringSource(*Sequencer, Binding, EControlRigPoseSource::Authored);
				Sequencer->ForceEvaluate();
				MeshComponent->TickAnimation(0.0f, false);
				MeshComponent->RefreshBoneTransforms();
				const TArray<FTransform>& EditedPose = MeshComponent->GetComponentSpaceTransforms();
				TestEqual(TEXT("Capture preserves bone count"), EditedPose.Num(), GeneratedPose.Num());
				for (int32 BoneIndex = 0; BoneIndex < FMath::Min(EditedPose.Num(), GeneratedPose.Num()); ++BoneIndex)
				{
					TestTrue(*FString::Printf(TEXT("Captured bone %s matches generated pose (%.4f cm, %.4f degrees)"),
						*SkeletalMesh->GetRefSkeleton().GetBoneName(BoneIndex).ToString(),
						FVector::Distance(EditedPose[BoneIndex].GetLocation(), GeneratedPose[BoneIndex].GetLocation()),
						FMath::RadiansToDegrees(EditedPose[BoneIndex].GetRotation().AngularDistance(GeneratedPose[BoneIndex].GetRotation()))),
						EditedPose[BoneIndex].Equals(GeneratedPose[BoneIndex], 0.01f));
				}
			}
			TArray<FFrameNumber> TargetTicks;
			CaptureTargetChannel->GetKeys(TRange<FFrameNumber>::All(), &TargetTicks, nullptr);
			TestTrue(bTargetPin ? TEXT("Test-authored target survives the pin path") : TEXT("Capture creates a target constraint"),
				TargetTicks.Contains(TargetTick));
			if (bTargetPin)
			{
				Channels[0]->AddLinearKey(FFrameNumber(800), 25.0f);
				Sequencer->OnChannelChangedWithTime().Broadcast({FFrameNumber(800)}, nullptr, RigSection);
				TestTrue(TEXT("Editing a grid key recaptures its source target"),
					Section->GetTargetPoseData().PendingRecaptureTicks.Contains(TargetTick.Value));
				return true;
			}
			if (Parameters == TEXT("GeneratedPoseUndo"))
			{
				TestTrue(TEXT("Undo generated pose authoring"), GEditor->UndoTransaction());
				TArray<FFrameNumber> RigTicks;
				FAnimGenOfflineTargetPoseKeyingDriver::GetControlRigKeyTicks(*Sequencer, Binding, RigTicks);
				TestTrue(TEXT("Undo removes the new rig keys"), RigTicks.IsEmpty());
				TestEqual(TEXT("Undo removes the new target key"), GetTargetKeyCount(), 0);
				TestFalse(TEXT("Undo restores generated viewing"), FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, Binding));
				TestTrue(TEXT("Redo generated pose authoring"), GEditor->RedoTransaction());
				FAnimGenOfflineTargetPoseKeyingDriver::GetControlRigKeyTicks(*Sequencer, Binding, RigTicks);
				TestTrue(TEXT("Redo restores the rig pose key"), RigTicks.Contains(FFrameNumber(800)));
				TestFalse(TEXT("Redo preserves generated viewing"), FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, Binding));
				return true;
			}
			TestTrue(TEXT("Captured keys can be edited explicitly"), FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, true));
			const FVector RootBeforeEdit = MeshComponent->GetComponentSpaceTransforms()[0].GetLocation();
			Section->SetNeedsRegenerate(false);
			UControlRig* Rig = Track->GetControlRig();
			if (!Rig)
			{
				AddError(TEXT("Captured pose editing requires a Control Rig instance"));
				return true;
			}
			const FName RootControl = UFKControlRig::GetControlName(SkeletalMesh->GetRefSkeleton().GetBoneName(0), ERigElementType::Bone);
			if (!TestNotNull(TEXT("Editable root control"), Rig->FindControl(RootControl)))
			{
				return true;
			}
			{
				const FScopedTransaction Transaction(FText::FromString(TEXT("Edit captured root pose")));
				FTransform RootTransform = Rig->GetControlGlobalTransform(RootControl);
				RootTransform.AddToTranslation(FVector(0, 0, 10));
				Rig->SetControlGlobalTransform(RootControl, RootTransform, true, FRigControlModifiedContext(EControlRigSetKey::DoNotCare), true);
				Rig->Evaluate_AnyThread();
			}
			FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode();
			TestTrue(TEXT("Editing invalidates the cache"), Section->GetNeedsRegenerate());
			Sequencer->ForceEvaluate();
			MeshComponent->TickAnimation(0.0f, false);
			MeshComponent->RefreshBoneTransforms();
			TestTrue(*FString::Printf(TEXT("The authored rig is not blended with cached output (root delta %s)"),
				*(MeshComponent->GetComponentSpaceTransforms()[0].GetLocation() - RootBeforeEdit).ToString()),
				(MeshComponent->GetComponentSpaceTransforms()[0].GetLocation() - RootBeforeEdit).Equals(FVector(0, 0, 10), 0.01f));
			return true;
		}

		Channels[0]->SetDefault(12.0f);
		Channels[0]->AddCubicKey(FFrameNumber(800), 17.0f);
		Channels[0]->AddLinearKey(FFrameNumber(1600), 29.0f);
		const FMovieSceneFloatChannel Before = *Channels[0];
		TArray<FKeyHandle> BeforeHandles;
		Channels[0]->GetKeys(TRange<FFrameNumber>::All(), nullptr, &BeforeHandles);
		Section->SetNeedsRegenerate(false);
		const uint64 InputSerial = Section->GetInputEditSerial();
		if (Parameters == TEXT("CompletionPreservesUnmanagedRig"))
		{
			UAnimGenOfflineGeneratorTrack* GeneratorTrack = Cast<UAnimGenOfflineGeneratorTrack>(Section->GetOuter());
			TestNotNull(TEXT("Generator track"), GeneratorTrack);
			if (GeneratorTrack == nullptr)
			{
				return true;
			}
			GeneratorTrack->AuthoringControlRigTrack = nullptr;
			ControlRig->SetIsAdditive(true);
			FAnimGenOfflineControlRigAuthoring::CompleteGeneration(*Sequencer, *Section, false, 0);
			FAnimGenOfflineControlRigAuthoring::CompleteGeneration(*Sequencer, *Section, true, 0);
			TestTrue(TEXT("Completion preserves unmanaged rig defaults, values, times, and tangents"),
				FMovieSceneFloatChannel::StaticStruct()->CompareScriptStruct(&Before, Channels[0], 0));
			TArray<FKeyHandle> AfterHandles;
			Channels[0]->GetKeys(TRange<FFrameNumber>::All(), nullptr, &AfterHandles);
			TestTrue(TEXT("Completion preserves unmanaged rig key identities"), BeforeHandles == AfterHandles);
			TestEqual(TEXT("Completion preserves unmanaged rig section count"), Track->GetAllSections().Num(), 1);
			return true;
		}
		TestTrue(TEXT("Enter edit mode"), FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, true));
		const uint64 ModeSerial = FAnimGenOfflineControlRigAuthoring::GetModeSerial(*Sequencer, Binding);
		if (Parameters == TEXT("Completion"))
		{
			FAnimGenOfflineControlRigAuthoring::CompleteGeneration(*Sequencer, *Section, false, ModeSerial);
			TestTrue(TEXT("Background completion keeps editing"), FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, Binding));
			FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, false);
			FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, true);
			FAnimGenOfflineControlRigAuthoring::CompleteGeneration(*Sequencer, *Section, true, ModeSerial);
			TestTrue(TEXT("Stale completion preserves newer mode choice"), FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, Binding));
			FAnimGenOfflineControlRigAuthoring::CompleteGeneration(*Sequencer, *Section, true,
				FAnimGenOfflineControlRigAuthoring::GetModeSerial(*Sequencer, Binding));
			TestFalse(TEXT("Explicit completion views output"), FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, Binding));
		}
		else
		{
			FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, false);
			TestTrue(TEXT("Undo mode switch"), GEditor->UndoTransaction());
			TestTrue(TEXT("Undo unmutes existing track"), FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, Binding));
			TestTrue(TEXT("Redo mode switch"), GEditor->RedoTransaction());
			TestFalse(TEXT("Redo mutes existing track"), FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, Binding));
		}
		TestTrue(TEXT("Switching preserves values, defaults, times, and tangents"),
			FMovieSceneFloatChannel::StaticStruct()->CompareScriptStruct(&Before, Channels[0], 0));
		TArray<FKeyHandle> AfterHandles;
		Channels[0]->GetKeys(TRange<FFrameNumber>::All(), nullptr, &AfterHandles);
		TestTrue(TEXT("Switching preserves key identities"), BeforeHandles == AfterHandles);
		TestEqual(TEXT("Switching does not edit input revision"), Section->GetInputEditSerial(), InputSerial);
		TestFalse(TEXT("Switching does not dirty generated output"), Section->GetNeedsRegenerate());
		return true;
	}));
	return true;
}



// 1. Build manual character controls with a rig, then add a generator and lock the sequence.
// 2. Verify control visibility and disabled actions, then remove the rig and verify no track is recreated.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineManualCharacterControlsTest, "Animation.AnimGenOffline.Core.Sequencer.ManualCharacter.Controls",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineManualCharacterControlsTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	FAnimGenOfflineTestLevelSequence Sequence(TEXT("LS_ManualCharacterControls"));
	const TSharedPtr<ISequencer> Sequencer = Sequence.GetSequencer();
	UMovieScene* MovieScene = Sequence.GetMovieScene();
	if (!Sequencer || !MovieScene)
	{
		AddError(TEXT("A live test sequence is required"));
		return false;
	}
	const FGuid BindingGuid = MovieScene->AddPossessable(TEXT("Manual character"), ASkeletalMeshActor::StaticClass());
	UMovieSceneControlRigParameterTrack* RigTrack = MovieScene->AddTrack<UMovieSceneControlRigParameterTrack>(BindingGuid);
	if (!RigTrack)
	{
		AddError(TEXT("A rig track is required"));
		return false;
	}
	UFKControlRig* Rig = NewObject<UFKControlRig>(RigTrack, NAME_None, RF_Transactional);
	Rig->Initialize();
	RigTrack->CreateControlRigSection(FFrameNumber(0), Rig, true);
	const FMovieSceneBinding* Binding = MovieScene->FindBinding(BindingGuid);
	if (!Binding)
	{
		AddError(TEXT("The manual binding must exist"));
		return false;
	}
	TestEqual(TEXT("Rig alone has no generated animation controls"), BuildManualCharacterControls(*Sequencer, *Binding)->GetChildren()->Num(), 0);
	UAnimGenOfflineGeneratorTrack* GeneratorTrack = MovieScene->AddTrack<UAnimGenOfflineGeneratorTrack>(BindingGuid);
	if (!GeneratorTrack)
	{
		AddError(TEXT("A generated animation track is required"));
		return false;
	}
	UMovieSceneSection* Section = GeneratorTrack->CreateNewSection();
	if (!Section)
	{
		AddError(TEXT("A generated animation section is required"));
		return false;
	}
	GeneratorTrack->UMovieSceneTrack::AddSection(*Section);
	const TSharedRef<SHorizontalBox> Controls = BuildManualCharacterControls(*Sequencer, *Binding);
	TestEqual(TEXT("Manual character exposes both controls"), Controls->GetChildren()->Num(), 2);
	TestNull(TEXT("Building controls does not associate the rig"), FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, BindingGuid));
	TestEqual(TEXT("Existing rig is available"), FAnimGenOfflineControlRigAuthoring::FindAvailableTrack(*Sequencer, BindingGuid), RigTrack);
	MovieScene->SetReadOnly(true);
	const TSharedRef<SHorizontalBox> ReadOnlyControls = BuildManualCharacterControls(*Sequencer, *Binding);
	if (!TestEqual(TEXT("Read only character exposes both disabled controls"), ReadOnlyControls->GetChildren()->Num(), 2))
	{
		return false;
	}
	FSlateAttributeMetaData::UpdateAllAttributes(ReadOnlyControls->GetChildren()->GetChildAt(0).Get(), FSlateAttributeMetaData::EInvalidationPermission::AllowInvalidation);
	FSlateAttributeMetaData::UpdateAllAttributes(ReadOnlyControls->GetChildren()->GetChildAt(1).Get(), FSlateAttributeMetaData::EInvalidationPermission::AllowInvalidation);
	TestFalse(TEXT("Read only mode button is disabled"), ReadOnlyControls->GetChildren()->GetChildAt(0)->IsEnabled());
	TestFalse(TEXT("Read only key button is disabled"), ReadOnlyControls->GetChildren()->GetChildAt(1)->IsEnabled());
	TestFalse(TEXT("Read only mode changes are rejected"), FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, BindingGuid, true));
	TestNull(TEXT("Read only action does not associate the rig"), GeneratorTrack->AuthoringControlRigTrack.Get());
	MovieScene->SetReadOnly(false);
	MovieScene->RemoveTrack(*RigTrack);
	TestEqual(TEXT("Removing the rig hides both controls"), BuildManualCharacterControls(*Sequencer, *Binding)->GetChildren()->Num(), 0);
	TestFalse(TEXT("No rig cannot enter edit mode"), FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, BindingGuid, true));
	TestEqual(TEXT("No rig action does not create a track"), Binding->GetTracks().Num(), 1);
	return true;
}

// 1. Hold an authoring fixture and actor in a latent command, then discard the command.
// 2. Verify sequence closure, actor destruction, and restoration of live update settings.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAbandonedAuthoringCleanupTest, "Animation.AnimGenOffline.Core.Sequencer.ManualCharacter.AbandonedAuthoringCleanup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineAbandonedAuthoringCleanupTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!UserState || !World)
	{
		AddError(TEXT("Authoring cleanup requires editor user state and a world"));
		return false;
	}
	const bool bPreviousLiveUpdate = UserState->IsLiveUpdateEnabled();
	TSharedPtr<FControlRigAuthoringState> State = MakeShared<FControlRigAuthoringState>();
	if (!State->Initialize(*this))
	{
		AddError(TEXT("Authoring cleanup fixture must initialize"));
		return false;
	}
	ASkeletalMeshActor* Actor = World->SpawnActor<ASkeletalMeshActor>();
	if (!Actor)
	{
		AddError(TEXT("Authoring cleanup actor must exist"));
		return false;
	}
	State->ManualActor = Actor;
	const TWeakObjectPtr<ASkeletalMeshActor> WeakActor = Actor;
	const TSharedPtr<FAnimGenOfflineTestLevelSequence> Sequence = State->Sequence;
	{
		FFunctionLatentCommand AbandonedCommand([State]() { return true; });
		State.Reset();
		TestTrue(TEXT("Latent command keeps the sequence open"), Sequence->IsOpen());
	}
	TestFalse(TEXT("Discarded latent command closes the sequence"), Sequence->IsOpen());
	TestFalse(TEXT("Discarded latent command destroys the manual actor"), WeakActor.IsValid());
	TestEqual(TEXT("Discarded latent command restores live update"), UserState->IsLiveUpdateEnabled(), bPreviousLiveUpdate);
	return true;
}

// 1. Adopt a manual character with an FK or asset rig and invoke its mode or pose key action.
// 2. Verify association, keys, and undo and redo, then restore the editor and sequence.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FAnimGenOfflineManualCharacterAuthoringTest, "Animation.AnimGenOffline.Core.Sequencer.ManualCharacter.Authoring",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FAnimGenOfflineManualCharacterAuthoringTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names.Append({TEXT("RigFirst"), TEXT("GeneratorFirst"), TEXT("ComponentRig"), TEXT("GeneratedPoseFirst"), TEXT("MannequinRig"), TEXT("LocalMuteAssociation")});
	Commands = Names;
}

bool FAnimGenOfflineManualCharacterAuthoringTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	const TSharedRef<FControlRigAuthoringState> State = MakeShared<FControlRigAuthoringState>();
	State->Sequence = MakeShared<FAnimGenOfflineTestLevelSequence>(TEXT("LS_ManualCharacterAuthoring"));
	const TSharedPtr<ISequencer> Sequencer = State->Sequence->GetSequencer();
	ULevelSequence* LevelSequence = State->Sequence->GetLevelSequence();
	UMovieScene* MovieScene = State->Sequence->GetMovieScene();
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TestAssetPaths::MannyMesh);
	if (!Sequencer || !LevelSequence || !MovieScene || !World || !Mesh)
	{
		AddError(TEXT("Manual character authoring requires a sequence, editor world, and skeletal mesh"));
		return false;
	}
	FAnimGenOfflineRegistry& Registry = FModuleManager::GetModuleChecked<FAnimGenOfflineModule>("AnimGenOffline").GetRegistry();
	Registry.RegisterPoseGenerator(UAnimGenOfflineRegressionGenerator::StaticClass(), &UAnimGenOfflineRegressionEditor::MakeInstance);
	UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
	if (UserState == nullptr)
	{
		Registry.UnregisterPoseGenerator(UAnimGenOfflineRegressionGenerator::StaticClass());
		AddError(TEXT("Manual character authoring requires editor user state"));
		return false;
	}
	State->bPreviousLiveUpdate = UserState->IsLiveUpdateEnabled();
	State->bPreviousAllowPosingInViewMode = GetDefault<UAnimGenOfflineEditorSettings>()->IsPosingAllowedInViewMode();
	State->bInitialized = true;
	UserState->SetLiveUpdateEnabled(false);
	ASkeletalMeshActor* Actor = World->SpawnActor<ASkeletalMeshActor>();
	if (!Actor)
	{
		AddError(TEXT("The manually placed actor must exist"));
		return false;
	}
	State->ManualActor = Actor;
	USkeletalMeshComponent* MeshComponent = Actor->GetSkeletalMeshComponent();
	if (!MeshComponent)
	{
		AddError(TEXT("The manual actor must have a skeletal mesh component"));
		return false;
	}
	MeshComponent->SetSkeletalMeshAsset(Mesh);
	const FScopedTestMeshLOD MeshLOD(*MeshComponent);
	const FGuid BindingGuid = Sequencer->GetHandleToObject(Actor);
	const FGuid RigBindingGuid = Parameters == TEXT("ComponentRig") ? Sequencer->GetHandleToObject(MeshComponent) : BindingGuid;
	TArray<UMovieSceneControlRigParameterTrack*> AutomaticRigTracks;
	FAnimGenOfflineEditorHelpers::FindControlRigTracksForBinding(*Sequencer, BindingGuid, AutomaticRigTracks);
	for (UMovieSceneControlRigParameterTrack* AutomaticRigTrack : AutomaticRigTracks)
	{
		if (AutomaticRigTrack == nullptr)
		{
			AddError(TEXT("Automatic Control Rig track is unavailable"));
			return false;
		}
		MovieScene->RemoveTrack(*AutomaticRigTrack);
	}
	const FControlRigAssetStrongReference Reference = Parameters == TEXT("MannequinRig")
		? FControlRigAssetStrongReference(FSoftObjectPath(TestAssetPaths::MannequinBodyControlRig).TryLoad())
		: FControlRigAssetStrongReference(TSubclassOf<UControlRig>(UFKControlRig::StaticClass()));
	UMovieSceneControlRigParameterTrack* RigTrack = nullptr;
	if (Parameters == TEXT("RigFirst"))
	{
		RigTrack = UControlRigSequencerEditorLibrary::AddControlRigToBinding(LevelSequence, Reference, RigBindingGuid, nullptr, false, nullptr);
	}
	UAnimGenOfflineGeneratorTrack* GeneratorTrack = MovieScene->AddTrack<UAnimGenOfflineGeneratorTrack>(BindingGuid);
	if (!GeneratorTrack)
	{
		AddError(TEXT("The manually added generator track must exist"));
		return false;
	}
	UAnimGenOfflineGeneratorSection* Section = Cast<UAnimGenOfflineGeneratorSection>(GeneratorTrack->CreateNewSection());
	if (!Section)
	{
		AddError(TEXT("The manually added generator section must exist"));
		return false;
	}
	GeneratorTrack->UMovieSceneTrack::AddSection(*Section);
	Section->SetRange(TRange<FFrameNumber>(0, 2400));
	Section->SetPoseGenerator(NewObject<UAnimGenOfflineRegressionGenerator>(Section), false);
	State->Creation.GeneratorSection = Section;
	if (Parameters != TEXT("RigFirst"))
	{
		const FMovieSceneBinding* Binding = MovieScene->FindBinding(BindingGuid);
		if (!Binding)
		{
			AddError(TEXT("Manual character binding must exist"));
			return false;
		}
		TestEqual(TEXT("Generator without rig has no pose controls"), BuildManualCharacterControls(*Sequencer, *Binding)->GetChildren()->Num(), 0);
		RigTrack = UControlRigSequencerEditorLibrary::AddControlRigToBinding(LevelSequence, Reference, RigBindingGuid, nullptr, false, nullptr);
	}
	if (!RigTrack || RigTrack->GetAllSections().IsEmpty())
	{
		AddError(TEXT("The manually added Control Rig must have a section"));
		return false;
	}
	UControlRig* ManualRig = RigTrack->GetControlRig();
	if (!ManualRig)
	{
		AddError(TEXT("The manual rig instance must exist"));
		return false;
	}
	ManualRig->SetObjectBinding(MakeShared<FControlRigObjectBinding>());
	ManualRig->GetObjectBinding()->BindToObject(MeshComponent);
	ManualRig->GetDataSourceRegistry()->RegisterDataSource(UControlRig::OwnerComponent, MeshComponent);
	if (UFKControlRig* FKRig = Cast<UFKControlRig>(ManualRig))
	{
		FKRig->Initialize();
		FKRig->SetApplyMode(EControlRigFKRigExecuteMode::Replace);
	}
	else
	{
		ManualRig->SetBoneInitialTransformsFromSkeletalMeshComponent(MeshComponent, true);
		ManualRig->RequestConstruction();
		ManualRig->Evaluate_AnyThread();
	}
	UMovieSceneControlRigParameterSection* RigSection = Cast<UMovieSceneControlRigParameterSection>(RigTrack->GetAllSections()[0]);
	if (!RigSection)
	{
		AddError(TEXT("The manual Control Rig section must exist"));
		return false;
	}
	RigSection->RecreateWithThisControlRig(ManualRig, true);
	TArrayView<FMovieSceneFloatChannel*> Channels = RigSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
	if (Channels.IsEmpty() || Channels[0] == nullptr)
	{
		AddError(TEXT("The manually added rig must expose pose channels"));
		return false;
	}
	Channels[0]->SetDefault(7.0f);
	const int32 ExistingKeyIndex = Channels[0]->AddCubicKey(FFrameNumber(0), 12.0f);
	const FKeyHandle ExistingHandle = Channels[0]->GetHandle(ExistingKeyIndex);
	RigTrack->SetEvalDisabled(Parameters == TEXT("GeneratedPoseFirst"));
	GeneratorTrack->SetEvalDisabled(!RigTrack->IsEvalDisabled());
	Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemAdded);
	Sequencer->ForceEvaluate();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State, BindingGuid,
		WeakMovieScene = TWeakObjectPtr<UMovieScene>(MovieScene),
		WeakRigTrack = TWeakObjectPtr<UMovieSceneControlRigParameterTrack>(RigTrack),
		WeakRigSection = TWeakObjectPtr<UMovieSceneControlRigParameterSection>(RigSection),
		WeakGeneratorTrack = TWeakObjectPtr<UAnimGenOfflineGeneratorTrack>(GeneratorTrack),
		StrongMesh = TStrongObjectPtr<USkeletalMesh>(Mesh),
		WeakActor = TWeakObjectPtr<ASkeletalMeshActor>(Actor), WeakWorld = TWeakObjectPtr<UWorld>(World),
		Parameters, ExistingHandle]()
	{
		UMovieScene* MovieScene = WeakMovieScene.Get();
		UMovieSceneControlRigParameterTrack* RigTrack = WeakRigTrack.Get();
		UMovieSceneControlRigParameterSection* RigSection = WeakRigSection.Get();
		UAnimGenOfflineGeneratorTrack* GeneratorTrack = WeakGeneratorTrack.Get();
		USkeletalMesh* Mesh = StrongMesh.Get();
		ASkeletalMeshActor* Actor = WeakActor.Get();
		UWorld* World = WeakWorld.Get();
		const TSharedPtr<ISequencer> Sequencer = State->Sequence->GetSequencer();
		UAnimGenOfflineGeneratorSection* Section = State->Creation.GeneratorSection.Get();
		if (!Sequencer || !Section || !RigSection || !RigTrack || !MovieScene || !GeneratorTrack || !Mesh || !Actor || !World)
		{
			AddError(TEXT("Manual character authoring objects must survive deferred setup"));
			return true;
		}
		USkeletalMeshComponent* MeshComponent = Actor->GetSkeletalMeshComponent();
		if (MeshComponent == nullptr)
		{
			AddError(TEXT("The manual actor mesh must survive deferred setup"));
			return true;
		}
		const FScopedTestMeshLOD MeshLOD(*MeshComponent);
		TArrayView<FMovieSceneFloatChannel*> Channels = RigSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
		if (Channels.IsEmpty() || !Channels[0])
		{
			AddError(TEXT("Manual rig channels must survive deferred setup"));
			return true;
		}
		const FMovieSceneBinding* Binding = MovieScene->FindBinding(BindingGuid);
		if (!Binding)
		{
			AddError(TEXT("The manual character binding must survive adding tracks"));
			return true;
		}
		const TSharedRef<SHorizontalBox> Controls = BuildManualCharacterControls(*Sequencer, *Binding);
		if (!TestEqual(TEXT("Manual character exposes view/edit and keyframe buttons"), Controls->GetChildren()->Num(), 2))
		{
			return true;
		}
		TestNull(TEXT("Rendering buttons leaves the association unset"), FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, BindingGuid));
		if (Parameters == TEXT("LocalMuteAssociation"))
		{
			RigTrack->SetLocalEvalDisabled(true);
			TestFalse(TEXT("Locally muted rigs cannot enter edit mode"),
				FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, BindingGuid, true));
			TestFalse(TEXT("Failed association preserves global rig evaluation"), RigTrack->IsEvalDisabled(false));
			TestTrue(TEXT("Failed association preserves the local mute"), RigTrack->IsLocalEvalDisabled());
			TestNull(TEXT("Failed association leaves the generator unmanaged"), GeneratorTrack->AuthoringControlRigTrack.Get());
			TestTrue(TEXT("Failed association preserves generator evaluation"), GeneratorTrack->IsEvalDisabled(false));
			RigTrack->SetLocalEvalDisabled(false);
			return true;
		}
		const bool bWasEditing = !RigTrack->IsEvalDisabled();
		if (Parameters == TEXT("GeneratedPoseFirst"))
		{
			if (!State->PublishGeneratedPose(*Mesh))
			{
				AddError(TEXT("The manual character needs generated output"));
				return true;
			}
			Sequencer->SetLocalTimeDirectly(FFrameNumber(800));
			Sequencer->ForceEvaluate();
			const TSharedRef<SButton> KeyButton = StaticCastSharedRef<SButton>(Controls->GetChildren()->GetChildAt(1));
			KeyButton->SetClickMethod(EButtonClickMethod::MouseDown);
			const FPointerEvent Click(0, FVector2D::ZeroVector, FVector2D::ZeroVector, TSet<FKey>({EKeys::LeftMouseButton}), EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
			KeyButton->OnMouseButtonDown(FGeometry(), Click);
			UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
			if (!Generator)
			{
				AddError(TEXT("Target capture requires a pose generator"));
				return true;
			}
			FMovieSceneAudioTriggerChannel* TargetChannel = Generator->GetTargetPoseChannel();
			if (!TargetChannel)
			{
				AddError(TEXT("Target capture requires a target channel"));
				return true;
			}
			TestTrue(TEXT("Keyframe click captures a target pose"), TargetChannel->GetNumKeys() > 0);
			TestEqual(TEXT("Keyframe click preserves viewing mode"), FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, BindingGuid), bWasEditing);
		}
		else
		{
			RigTrack->SetLocalEvalDisabled(true);
			const bool bOriginalGeneratorDisabled = GeneratorTrack->IsEvalDisabled();
			TestFalse(TEXT("A muted unmanaged rig rejects Edit before association"), FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, BindingGuid, true));
			TestNull(TEXT("Rejected mode switches leave the rig unmanaged"), FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, BindingGuid));
			TestEqual(TEXT("Rejected mode switches preserve generator evaluation"), GeneratorTrack->IsEvalDisabled(), bOriginalGeneratorDisabled);
			RigTrack->SetLocalEvalDisabled(false);
			const TSharedRef<SCheckBox> ModeButton = StaticCastSharedRef<SCheckBox>(Controls->GetChildren()->GetChildAt(0));
			ModeButton->ToggleCheckedState();
			TestEqual(TEXT("Mode click switches the existing rig"), FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, BindingGuid), !bWasEditing);
			TestEqual(TEXT("Mode click switches generated evaluation"), GeneratorTrack->IsEvalDisabled(), !bWasEditing);
		}
		Channels = RigSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
		if (Channels.IsEmpty() || !Channels[0])
		{
			AddError(TEXT("The rig channel must survive character authoring"));
			return true;
		}
		if (Parameters != TEXT("GeneratedPoseFirst"))
		{
			TestEqual(TEXT("Mode click preserves existing key count"), Channels[0]->GetNumKeys(), 1);
		}
		TestEqual(TEXT("Action associates the existing rig"), FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, BindingGuid), RigTrack);
		TestEqual(TEXT("Action preserves existing default"), Channels[0]->GetDefault().Get(0.0f), 7.0f);
		TestEqual(TEXT("Action preserves existing key handle"), Channels[0]->GetHandle(0), ExistingHandle);
		TArray<UMovieSceneControlRigParameterTrack*> RigTracks;
		FAnimGenOfflineEditorHelpers::FindControlRigTracksForBinding(*Sequencer, BindingGuid, RigTracks);
		TestEqual(TEXT("Action does not create a duplicate rig"), RigTracks.Num(), 1);
		if (GEditor == nullptr)
		{
			AddError(TEXT("Manual character undo and redo require the editor"));
			return true;
		}
		if (!TestTrue(TEXT("Undo manual character action"), GEditor->UndoTransaction()))
		{
			return true;
		}
		Sequencer->ForceEvaluate();
		TestNull(TEXT("Undo removes the new association"), FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, BindingGuid));
		TestEqual(TEXT("Undo restores original mode"), FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, BindingGuid), bWasEditing);
		if (!TestTrue(TEXT("Redo manual character action"), GEditor->RedoTransaction()))
		{
			return true;
		}
		Sequencer->ForceEvaluate();
		TestEqual(TEXT("Redo restores the association"), FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, BindingGuid), RigTrack);
		return true;
	}));
	return true;
}

// 1. Replace the undo buffer and cancel unrelated and active authoring transactions during listener reconciliation.
// 2. Verify deferred user keys survive refreshes and generated pin keys remain excluded.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCancellationReentrancyTest, "Animation.AnimGenOffline.Core.Sequencer.CancellationReentrancy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineCancellationReentrancyTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	FAnimGenOfflineTestLevelSequence Sequence(TEXT("LS_CancellationReentrancy"));
	const TSharedPtr<ISequencer> Sequencer = Sequence.GetSequencer();
	if (!Sequencer || !GEditor)
	{
		AddError(TEXT("Cancellation requires an editor and live Sequencer"));
		return false;
	}
	UMovieScene* MovieScene = Sequence.GetMovieScene();
	if (!MovieScene)
	{
		AddError(TEXT("Cancellation requires a movie scene"));
		return false;
	}
	const FGuid BindingGuid = MovieScene->AddPossessable(TEXT("Cancellation character"), ASkeletalMeshActor::StaticClass());
	UMovieSceneControlRigParameterTrack* RigTrack = MovieScene->AddTrack<UMovieSceneControlRigParameterTrack>(BindingGuid);
	if (!RigTrack)
	{
		AddError(TEXT("Cancellation requires a rig track"));
		return false;
	}
	UControlRig* Rig = NewObject<UControlRig>(RigTrack);
	if (!Rig)
	{
		AddError(TEXT("Cancellation requires a rig"));
		return false;
	}
	Rig->Initialize(false);
	Rig->SetIsAdditive(true);
	URigHierarchy* Hierarchy = Rig->GetHierarchy();
	URigHierarchyController* Controller = Hierarchy ? Hierarchy->GetController(true) : nullptr;
	if (!Controller)
	{
		AddError(TEXT("Cancellation requires a hierarchy controller"));
		return false;
	}
	FRigControlSettings Settings;
	Settings.ControlType = ERigControlType::Float;
	Controller->AddControl(FName("TestValue"), FRigElementKey(), Settings, FRigControlValue::Make<float>(0.0f),
		FTransform::Identity, FTransform::Identity, false, false);
	UMovieSceneControlRigParameterSection* RigSection = Cast<UMovieSceneControlRigParameterSection>(RigTrack->CreateControlRigSection(0, Rig, true));
	if (!RigSection)
	{
		AddError(TEXT("Cancellation requires a rig section"));
		return false;
	}
	FMovieSceneFloatChannel* Channel = RigSection->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0);
	if (!Channel)
	{
		AddError(TEXT("Cancellation requires a control channel"));
		return false;
	}
	FAnimGenOfflineGeneratorEdMode OwnerMode;
	FAnimGenOfflineControlRigPoseListener Listener(OwnerMode);
	FAnimGenOfflineControlRigPoseListener::FSubscribedRig& Entry = Listener.SubscribedRigs.AddDefaulted_GetRef();
	Entry.Sequencer = Sequencer;
	Entry.ControlRig = Rig;
	Entry.AvailableTrack = RigTrack;
	Entry.CharacterBinding = BindingGuid;
	Listener.SnapshotRigSections(*Sequencer, Entry);
	Entry.PendingOverwriteMoves.Add({FFrameNumber(10), FFrameNumber(20)});
	const FObjectKey SectionKey(RigSection);
	const FAnimGenOfflineControlRigPoseListener::FSectionKeySnapshot* Snapshot = Entry.SectionKeySnapshots.Find(SectionKey);
	if (!Snapshot)
	{
		AddError(TEXT("Cancellation requires a recorded rig section snapshot"));
		return false;
	}
	const FGuid OriginalSignature = Snapshot->Signature;
	{
		const TStrongObjectPtr<UTransBuffer> IsolatedTransactions(NewObject<UTransBuffer>());
		UTransBuffer* IsolatedBuffer = IsolatedTransactions.Get();
		if (!IsolatedBuffer)
		{
			AddError(TEXT("Transaction replacement requires an isolated undo buffer"));
			return false;
		}
		IsolatedBuffer->Initialize(1024 * 1024);
		TGuardValue<decltype(GEditor->Trans)> TransactionGuard(GEditor->Trans, IsolatedBuffer);
		Listener.RefreshTransactionBuffer();
		TestEqual(TEXT("The listener follows the current editor transaction buffer"), Listener.TransactionBuffer.Get(), IsolatedBuffer);
	}
	Listener.RefreshTransactionBuffer();
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("Cancel unrelated transaction")));
		Transaction.Cancel();
	}
	TestEqual(TEXT("Unrelated cancellation preserves pending moves"), Entry.PendingOverwriteMoves.Num(), 1);
	Snapshot = Entry.SectionKeySnapshots.Find(SectionKey);
	if (!Snapshot)
	{
		AddError(TEXT("The rig section snapshot must survive the preceding operation"));
		return false;
	}
	TestEqual(TEXT("Unrelated cancellation preserves the snapshot"), Snapshot->Signature, OriginalSignature);
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("Cancel during target key authoring")));
		RigSection->Modify();
		Channel->GetData().AddKey(FFrameNumber(30), FMovieSceneFloatValue(1.0f));
		RigSection->MarkAsChanged();
		TGuardValue<bool> AuthoringGuard(Listener.bAuthoringTargetPoseKeys, true);
		Transaction.Cancel();
		TestTrue(TEXT("Affected authoring cancellation schedules a refresh"), Entry.bPendingCancellation);
		TestEqual(TEXT("Authoring cancellation preserves active iteration state"), Entry.PendingOverwriteMoves.Num(), 1);
	}
	{
		TGuardValue<bool> AuthoringGuard(Listener.bAuthoringTargetPoseKeys, true);
		Listener.RefreshCanceledSnapshots();
		TestTrue(TEXT("Nested refresh keeps cancellation pending during authoring"), Entry.bPendingCancellation);
		TestEqual(TEXT("Nested refresh preserves the outer pass moves"), Entry.PendingOverwriteMoves.Num(), 1);
	}
	Listener.RefreshCanceledSnapshots();
	TestFalse(TEXT("Canceled snapshots are refreshed after authoring"), Entry.bPendingCancellation);
	TestTrue(TEXT("Canceled pending moves are discarded"), Entry.PendingOverwriteMoves.IsEmpty());
	TArray<FRigControlElement*> ControlsScratch;
	TArray<FFrameNumber> KeyTimes;
	TArray<FKeyHandle> KeyHandles;
	TArray<FFrameNumber> NewKeyTicks;
	RigSection->MarkAsChanged();
	Listener.DiffControlRigSectionKeys(*RigSection, Entry.SectionKeySnapshots, ControlsScratch,
		KeyTimes, KeyHandles, &NewKeyTicks, nullptr);
	TestTrue(TEXT("Canceled deferred keys cannot be paired by the next diff"), NewKeyTicks.IsEmpty());
	RigSection->Modify();
	Channel->GetData().AddKey(FFrameNumber(50), FMovieSceneFloatValue(2.0f));
	RigSection->MarkAsChanged();
	Listener.DiffControlRigSectionKeys(*RigSection, Entry.SectionKeySnapshots, ControlsScratch,
		KeyTimes, KeyHandles, nullptr, nullptr, true);
	Snapshot = Entry.SectionKeySnapshots.Find(SectionKey);
	if (!Snapshot)
	{
		AddError(TEXT("The rig section snapshot must survive the preceding operation"));
		return false;
	}
	TestEqual(TEXT("Deferred snapshots retain the current signature"), Snapshot->Signature, RigSection->GetSignature());
	TestEqual(TEXT("The user key remains pending"), Snapshot->DeferredKeyHandles.Num(), 1);
	KeyTimes.Reset();
	Listener.DiffControlRigSectionKeys(*RigSection, Entry.SectionKeySnapshots, ControlsScratch,
		KeyTimes, KeyHandles, &NewKeyTicks, nullptr, true);
	TestTrue(TEXT("Unchanged deferred diffs skip channel enumeration"), KeyTimes.IsEmpty());
	Channel->GetData().AddKey(FFrameNumber(70), FMovieSceneFloatValue(3.0f));
	RigSection->MarkAsChanged();
	Listener.SnapshotRigSections(*Sequencer, Entry, true);
	Snapshot = Entry.SectionKeySnapshots.Find(SectionKey);
	if (!Snapshot)
	{
		AddError(TEXT("The rig section snapshot must survive the preceding operation"));
		return false;
	}
	TestEqual(TEXT("Authoring snapshots preserve only the user deferred key"), Snapshot->DeferredKeyHandles.Num(), 1);
	Channel->GetData().AddKey(FFrameNumber(90), FMovieSceneFloatValue(4.0f));
	RigSection->MarkAsChanged();
	Listener.DiffControlRigSectionKeys(*RigSection, Entry.SectionKeySnapshots, ControlsScratch,
		KeyTimes, KeyHandles, nullptr, nullptr, false, true);
	Snapshot = Entry.SectionKeySnapshots.Find(SectionKey);
	if (!Snapshot)
	{
		AddError(TEXT("A refresh must preserve the rig section snapshot"));
		return false;
	}
	TestEqual(TEXT("Refresh-only passes retain the pending user key"), Snapshot->DeferredKeyHandles.Num(), 1);
	NewKeyTicks.Reset();
	Listener.DiffControlRigSectionKeys(*RigSection, Entry.SectionKeySnapshots, ControlsScratch,
		KeyTimes, KeyHandles, &NewKeyTicks, nullptr);
	TestEqual(TEXT("Finalization pairs only the deferred user key"), NewKeyTicks.Num(), 1);
	if (NewKeyTicks.Num() == 1)
	{
		TestEqual(TEXT("Generated pin handles do not become user target keys"), NewKeyTicks[0], FFrameNumber(50));
	}
	return true;
}

// 1. Poll manual rig controls and cached and uncached lookups among 1024 unrelated bindings.
// 2. Verify mode changes remain visible without creating associations or extra rig sections, then report timings.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineManualCharacterLookupPerformanceTest, "Animation.AnimGenOffline.Core.Sequencer.ManualCharacter.LookupPerformance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::PerfFilter)

bool FAnimGenOfflineManualCharacterLookupPerformanceTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	FAnimGenOfflineTestLevelSequence Sequence(TEXT("LS_ManualCharacterLookupPerformance"));
	const TSharedPtr<ISequencer> Sequencer = Sequence.GetSequencer();
	UMovieScene* MovieScene = Sequence.GetMovieScene();
	if (!Sequencer || !MovieScene)
	{
		AddError(TEXT("A live test sequence is required"));
		return false;
	}
	const FGuid BindingGuid = MovieScene->AddPossessable(TEXT("Manual character"), ASkeletalMeshActor::StaticClass());
	UAnimGenOfflineGeneratorTrack* GeneratorTrack = MovieScene->AddTrack<UAnimGenOfflineGeneratorTrack>(BindingGuid);
	UMovieSceneControlRigParameterTrack* RigTrack = MovieScene->AddTrack<UMovieSceneControlRigParameterTrack>(BindingGuid);
	if (!GeneratorTrack || !RigTrack)
	{
		AddError(TEXT("Generated animation and rig tracks are required"));
		return false;
	}
	UFKControlRig* Rig = NewObject<UFKControlRig>(RigTrack, NAME_None, RF_Transactional);
	Rig->Initialize();
	RigTrack->CreateControlRigSection(FFrameNumber(0), Rig, true);
	for (int32 BindingIndex = 0; BindingIndex < 1024; ++BindingIndex)
	{
		MovieScene->AddPossessable(TEXT("Unrelated character"), ASkeletalMeshActor::StaticClass());
	}
	const FMovieSceneBinding* Binding = MovieScene->FindBinding(BindingGuid);
	if (Binding == nullptr)
	{
		AddError(TEXT("The manual character binding must exist"));
		return false;
	}
	const TSharedRef<SHorizontalBox> Controls = BuildManualCharacterControls(*Sequencer, *Binding);
	if (!TestEqual(TEXT("The manual character has both buttons"), Controls->GetChildren()->Num(), 2))
	{
		return false;
	}
	const TSharedRef<SCheckBox> ModeButton = StaticCastSharedRef<SCheckBox>(Controls->GetChildren()->GetChildAt(0));
	const double StartSeconds = FPlatformTime::Seconds();
	for (int32 QueryIndex = 0; QueryIndex < 4096; ++QueryIndex)
	{
		if (ModeButton->IsChecked())
		{
			AddError(TEXT("Repeated mode polling must preserve the existing rig mode"));
			return false;
		}
	}
	AddInfo(FString::Printf(TEXT("4096 manual rig queries completed in %.3f ms"), (FPlatformTime::Seconds() - StartSeconds) * 1000.0));
	FAnimGenOfflineGeneratorEdMode OwnerMode;
	FAnimGenOfflineControlRigPoseListener Listener(OwnerMode);
	FAnimGenOfflineControlRigPoseListener::FSubscribedRig Entry;
	Entry.AvailableTrack = RigTrack;
	Entry.CharacterBinding = BindingGuid;
	const double CachedStartSeconds = FPlatformTime::Seconds();
	for (int32 QueryIndex = 0; QueryIndex < 4096; ++QueryIndex)
	{
		if (!Listener.IsEditing(Entry, *Sequencer))
		{
			AddError(TEXT("Cached listener polling must observe the existing rig mode"));
			return false;
		}
	}
	const double CachedQuerySeconds = FPlatformTime::Seconds() - CachedStartSeconds;
	const double UncachedStartSeconds = FPlatformTime::Seconds();
	for (int32 QueryIndex = 0; QueryIndex < 4096; ++QueryIndex)
	{
		if (!FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, BindingGuid))
		{
			AddError(TEXT("Existing rig lookup must agree with cached listener polling"));
			return false;
		}
	}
	const double UncachedQuerySeconds = FPlatformTime::Seconds() - UncachedStartSeconds;
	AddInfo(FString::Printf(TEXT("4096 listener queries: cached %.3f ms, uncached %.3f ms"), CachedQuerySeconds * 1000.0, UncachedQuerySeconds * 1000.0));
	RigTrack->SetEvalDisabled(true);
	TestFalse(TEXT("Cached listener polling observes evaluation changes"), Listener.IsEditing(Entry, *Sequencer));
	Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
	TestTrue(TEXT("Cached mode polling observes evaluation changes"), ModeButton->IsChecked());
	TestNull(TEXT("Repeated queries do not persist an association"), GeneratorTrack->AuthoringControlRigTrack.Get());
	TestEqual(TEXT("Repeated queries preserve one rig section"), RigTrack->GetAllSections().Num(), 1);
	return true;
}

// 1. Combine translated hips, a separate root height, and a rotated reference bone basis.
// 2. Verify that the visual target uses hips XY, root Z, basis-corrected facing, and unit scale.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineVisualTargetTransformTest, "Animation.AnimGenOffline.Core.TargetTransforms.VisualPlacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineVisualTargetTransformTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	const FTransform Root(FRotator(0.0, -20.0, 0.0), FVector(0.0, 0.0, 15.0));
	const FQuat ReferenceRotation = FRotator(90.0, 0.0, -90.0).Quaternion();
	const FQuat Facing = FRotator(0.0, 65.0, 0.0).Quaternion();
	const FTransform Hips(Facing * ReferenceRotation, FVector(420.0, -180.0, 115.0));
	const FTransform Target = MakeVisualTargetTransform(Root, Hips, ReferenceRotation);
	TestTrue(TEXT("Target follows visible hips in XY and root height in Z"), Target.GetLocation().Equals(FVector(420.0, -180.0, 15.0), 0.001));
	TestTrue(TEXT("Target facing removes the skeleton's reference bone axes"), Target.GetRotation().Equals(Facing, 0.001));
	TestTrue(TEXT("Target scale is independent of the pose"), Target.GetScale3D().Equals(FVector::OneVector));
	return true;
}

// 1. Rebase two bone transforms between translated, rotated, and scaled component spaces.
// 2. Verify each world transform, reverse the conversion, and verify the original poses and an empty input.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflinePoseImportReferenceSpaceTest, "Animation.AnimGenOffline.Core.ControlRig.PoseImportReferenceSpace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflinePoseImportReferenceSpaceTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	const FTransform SourceComponent(FRotator(10.0, 70.0, -5.0), FVector(350.0, -120.0, 45.0), FVector(2.0));
	const FTransform AuthoringComponent(FRotator(-15.0, -30.0, 10.0), FVector(-40.0, 85.0, 10.0), FVector(0.5));
	TArray<FTransform> Pose = {
		FTransform(FRotator(0.0, 35.0, 0.0), FVector(25.0, 10.0, 0.0)),
		FTransform(FRotator(15.0, -20.0, 30.0), FVector(40.0, -10.0, 95.0))
	};
	const TArray<FTransform> OriginalPose = Pose;
	RebaseControlRigPose(Pose, SourceComponent, AuthoringComponent);
	for (int32 BoneIndex = 0; BoneIndex < Pose.Num(); ++BoneIndex)
	{
		TestTrue(TEXT("Reference-space conversion preserves each bone's world transform"),
			(Pose[BoneIndex] * AuthoringComponent).Equals(OriginalPose[BoneIndex] * SourceComponent, 0.001));
	}
	RebaseControlRigPose(Pose, AuthoringComponent, SourceComponent);
	for (int32 BoneIndex = 0; BoneIndex < Pose.Num(); ++BoneIndex)
	{
		TestTrue(TEXT("Reference-space conversion round trip"), Pose[BoneIndex].Equals(OriginalPose[BoneIndex], 0.001));
	}
	RebaseControlRigPose(MakeArrayView(Pose.GetData(), 0), SourceComponent, AuthoringComponent);
	for (int32 BoneIndex = 0; BoneIndex < Pose.Num(); ++BoneIndex)
	{
		TestTrue(TEXT("An empty rebase writes nothing past its view"), Pose[BoneIndex].Equals(OriginalPose[BoneIndex], 0.001));
	}
	return true;
}

// 1. Load CR_Mannequin_Body with the Manny mesh and CR_Biped with the UEFN Mannequin mesh, two rigs with limb FK and IK modes.
// 2. Build a pose with lowered clavicles, bent and twisted arms and legs, and a bent spine from each reference pose.
// 3. Run every rig twice, once from its default control values and once with every bool control inverted, initial values included.
//    Expect the rig to have bool controls to invert. Each run starts from an empty fit of its own, so nothing an earlier import
//    learned about the rig carries over.
// 4. Import the reference pose, reset the bones to the reference pose and evaluate the rig, as the mesh does in edit mode.
//    Expect every checked bone in the mesh and in the rig hierarchy. The error of each checked bone is the floor of the rig, such
//    as a calf the rig aims at the foot instead of following it.
//    Expect every floor within 0.1 cm and 1 degree, and the inverted initial bool values to survive the construction.
// 5. Import the bent pose the same way, and expect the solved spine, clavicle, arm, hand, leg and foot bones to land on the pose
//    within 0.1 cm and 0.2 degrees of the floor of the rig.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflinePoseImportFitTest, "Animation.AnimGenOffline.Core.ControlRig.PoseImportFit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflinePoseImportFitTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	struct FRigFixture
	{
		const TCHAR* MeshPath;
		const TCHAR* RigPath;
	};
	const FRigFixture Fixtures[] =
	{
		{Tests::TestAssetPaths::MannyMesh, Tests::TestAssetPaths::MannequinBodyControlRig},
		{Tests::TestAssetPaths::UEFNMannequinMesh, Tests::TestAssetPaths::BipedControlRig}
	};
	struct FBoneBend
	{
		const TCHAR* BoneName;
		FVector Axis;
		double Degrees;
	};
	const FBoneBend Bends[] =
	{
		{TEXT("spine_02"), FVector::RightVector, 12.0},
		{TEXT("clavicle_l"), FVector::ForwardVector, -18.0},
		{TEXT("clavicle_r"), FVector::ForwardVector, 18.0},
		{TEXT("upperarm_l"), FVector(0.3, 0.2, 1.0), 35.0},
		{TEXT("upperarm_r"), FVector(-0.3, 0.2, 1.0), -35.0},
		{TEXT("lowerarm_l"), FVector::UpVector, 45.0},
		{TEXT("lowerarm_r"), FVector::UpVector, -40.0},
		{TEXT("hand_l"), FVector::ForwardVector, 25.0},
		{TEXT("hand_r"), FVector::ForwardVector, -20.0},
		{TEXT("thigh_l"), FVector(0.1, 0.0, 1.0), 25.0},
		{TEXT("thigh_r"), FVector(-0.1, 0.0, 1.0), -15.0},
		{TEXT("calf_l"), FVector::UpVector, -35.0},
		{TEXT("calf_r"), FVector::UpVector, -20.0},
		{TEXT("foot_l"), FVector::RightVector, 15.0}
	};
	const TCHAR* const CheckedBoneNames[] =
	{
		TEXT("pelvis"), TEXT("spine_02"), TEXT("spine_05"), TEXT("head"), TEXT("clavicle_l"), TEXT("clavicle_r"), TEXT("upperarm_l"),
		TEXT("upperarm_r"), TEXT("lowerarm_l"), TEXT("lowerarm_r"), TEXT("hand_l"), TEXT("hand_r"), TEXT("thigh_l"), TEXT("thigh_r"),
		TEXT("calf_l"), TEXT("calf_r"), TEXT("foot_l"), TEXT("foot_r")
	};
	const int32 NumCheckedBones = UE_ARRAY_COUNT(CheckedBoneNames);
	for (const FRigFixture& Fixture : Fixtures)
	{
		TStrongObjectPtr<USkeletalMesh> Mesh(LoadObject<USkeletalMesh>(nullptr, Fixture.MeshPath));
		const FControlRigAssetStrongReference Reference(FSoftObjectPath(Fixture.RigPath).TryLoad());
		if (!TestTrue(FString::Printf(TEXT("%s and its mesh load"), Fixture.RigPath), Mesh.IsValid() && Reference.IsValid()) || !Mesh)
		{
			return false;
		}
		const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
		TArray<FTransform> ReferencePose = Skeleton.GetRefBonePose();
		TArray<FTransform> Pose = ReferencePose;
		for (const FBoneBend& Bend : Bends)
		{
			const int32 BoneIndex = Skeleton.FindBoneIndex(Bend.BoneName);
			if (!TestTrue(FString::Printf(TEXT("%s has bone %s"), Fixture.MeshPath, Bend.BoneName), BoneIndex != INDEX_NONE))
			{
				return false;
			}
			Pose[BoneIndex].ConcatenateRotation(FQuat(Bend.Axis.GetSafeNormal(), FMath::DegreesToRadians(Bend.Degrees)));
		}
		for (int32 BoneIndex = 1; BoneIndex < Pose.Num(); ++BoneIndex)
		{
			ReferencePose[BoneIndex] = ReferencePose[BoneIndex] * ReferencePose[Skeleton.GetParentIndex(BoneIndex)];
			Pose[BoneIndex] = Pose[BoneIndex] * Pose[Skeleton.GetParentIndex(BoneIndex)];
		}
		for (const bool bInvertBools : {false, true})
		{
			TStrongObjectPtr<UControlRig> Rig(Reference.CreateInstance(GetTransientPackage()));
			if (!Rig)
			{
				AddError(FString::Printf(TEXT("%s requires a Control Rig instance"), Fixture.RigPath));
				return false;
			}
			Rig->Initialize();
			Rig->Evaluate_AnyThread();
			URigHierarchy* Hierarchy = Rig->GetHierarchy();
			if (!Hierarchy)
			{
				AddError(FString::Printf(TEXT("%s requires an initialized hierarchy"), Fixture.RigPath));
				return false;
			}
			URigHierarchy& RigHierarchy = *Hierarchy;
			TMap<FName, bool> InvertedInitialValues;
			if (bInvertBools)
			{
				for (FRigControlElement* Control : RigHierarchy.GetControlElements())
				{
					if (Control && RigHierarchy.GetControlSettingsTopology(Control).ControlType == ERigControlType::Bool)
					{
						// The import runs construction, which resets the controls to their initial values, so both values flip.
						const bool bValue = RigHierarchy.GetControlValue(Control, ERigControlValueType::Current).Get<bool>();
						RigHierarchy.SetControlValue(Control, FRigControlValue::Make<bool>(!bValue), ERigControlValueType::Initial);
						RigHierarchy.SetControlValue(Control, FRigControlValue::Make<bool>(!bValue), ERigControlValueType::Current);
						InvertedInitialValues.Add(Control->GetFName(), !bValue);
					}
				}
				TestTrue(FString::Printf(TEXT("%s has bool controls to invert"), Fixture.RigPath), !InvertedInitialValues.IsEmpty());
			}
			// Imports a pose, solves it from the reference pose like Sequencer, and reads the position and rotation error per checked bone.
			FControlRigPoseFit PoseFit;
			const auto ImportAndMeasure = [this, &Fixture, &Rig, &Mesh, &RigHierarchy, &Skeleton, &CheckedBoneNames, NumCheckedBones, &PoseFit](
				TConstArrayView<FTransform> TargetPose, TArray<FVector2D>& OutErrors)
			{
				OutErrors.Init(FVector2D(-1.0, -1.0), NumCheckedBones);
				FText Error;
				if (!TestTrue(FString::Printf(TEXT("%s imports the pose"), Fixture.RigPath), ApplyControlRigPose(*Rig, *Mesh, TargetPose, Error, nullptr, &PoseFit)))
				{
					AddError(Error.ToString());
					return false;
				}
				RigHierarchy.ResetPoseToInitial(ERigElementType::Bone);
				Rig->Evaluate_AnyThread();
				for (int32 CheckedIndex = 0; CheckedIndex < NumCheckedBones; ++CheckedIndex)
				{
					const int32 BoneIndex = Skeleton.FindBoneIndex(CheckedBoneNames[CheckedIndex]);
					const FRigElementKey BoneKey(CheckedBoneNames[CheckedIndex], ERigElementType::Bone);
					if (!TestTrue(FString::Printf(TEXT("%s and its mesh have bone %s"), Fixture.RigPath, CheckedBoneNames[CheckedIndex]),
						BoneIndex != INDEX_NONE && RigHierarchy.Contains(BoneKey)))
					{
						continue;
					}
					const FTransform Solved = RigHierarchy.GetGlobalTransform(BoneKey);
					OutErrors[CheckedIndex].X = FVector::Dist(Solved.GetTranslation(), TargetPose[BoneIndex].GetTranslation());
					OutErrors[CheckedIndex].Y = FMath::RadiansToDegrees(Solved.GetRotation().AngularDistance(TargetPose[BoneIndex].GetRotation()));
				}
				return true;
			};
			TArray<FVector2D> FloorErrors;
			TArray<FVector2D> PoseErrors;
			if (!ImportAndMeasure(ReferencePose, FloorErrors))
			{
				return false;
			}
			int32 NumInvertedInitialValues = 0;
			for (const TPair<FName, bool>& InvertedValue : InvertedInitialValues)
			{
				const FRigControlElement* Control = Rig->FindControl(InvertedValue.Key);
				NumInvertedInitialValues += Control && RigHierarchy.GetControlValue(Control->GetKey(), ERigControlValueType::Initial).Get<bool>() == InvertedValue.Value ? 1 : 0;
			}
			TestEqual(FString::Printf(TEXT("%s keeps the inverted initial bool values through construction"), Fixture.RigPath),
				NumInvertedInitialValues, InvertedInitialValues.Num());
			if (!ImportAndMeasure(Pose, PoseErrors))
			{
				return false;
			}
			for (int32 CheckedIndex = 0; CheckedIndex < NumCheckedBones; ++CheckedIndex)
			{
				if (PoseErrors[CheckedIndex].X < 0.0)
				{
					continue;
				}
				TestTrue(FString::Printf(TEXT("%s %s reproduces the reference pose closely (%.4f cm, %.4f degrees, inverted bools %d)"),
					Fixture.RigPath, CheckedBoneNames[CheckedIndex], FloorErrors[CheckedIndex].X, FloorErrors[CheckedIndex].Y, bInvertBools ? 1 : 0),
					FloorErrors[CheckedIndex].X <= 0.1 && FloorErrors[CheckedIndex].Y <= 1.0);
				TestTrue(FString::Printf(TEXT("%s %s lands on the pose (%.4f cm, %.4f degrees, floor %.4f cm, %.4f degrees, inverted bools %d)"),
					Fixture.RigPath, CheckedBoneNames[CheckedIndex], PoseErrors[CheckedIndex].X, PoseErrors[CheckedIndex].Y,
					FloorErrors[CheckedIndex].X, FloorErrors[CheckedIndex].Y, bInvertBools ? 1 : 0),
					PoseErrors[CheckedIndex].X <= FloorErrors[CheckedIndex].X + 0.1 && PoseErrors[CheckedIndex].Y <= FloorErrors[CheckedIndex].Y + 0.2);
			}
		}
	}
	return true;
}

// 1. Load CR_Mannequin_Body with the Manny mesh and build a pose with a bent spine, arms and legs from the reference pose.
// 2. Create a rig, read the values of the bool and enum controls the fit searches, and import the pose with an empty fit of
//    its own. Expect the fit to hold modes, to record fewer modes than the rig has such controls, to record the state of
//    every such control, and each mode it records to differ from the value the rig had before the import, since a discrete
//    control the fit did not move is not its choice. Whether the fit moves any control depends on the rig, so the test does
//    not require a recorded mode.
// 3. Invert each searched bool control the fit does not record, current and initial value, as Sequencer gives a rig another
//    key at another frame. Evaluate the rig and leave out the controls its forward solve writes back. Import the pose again
//    with the same fit. Expect the rig to have such controls, each of them to keep its inverted value unless the fit now
//    records it with the value the rig holds, at least one of them to keep its inverted value, and the recorded state of
//    each to be the value the rig holds after the import, since the fit searched again for the new state.
// 4. Create a second rig and give it a fit as a search cut short by its budget leaves it, with modes, the current state of
//    the rig and a residual no pose reaches, but without probed followers. Fit the pose into the rig with every bone
//    measured. Expect a single backward solve, so the fit took the state as known and ran no mode search, the fit to have
//    probed followers, unless the pose already lands within 0.011 cm so that nothing needs a correction, and a probe to
//    find at least one follower in the rig.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflinePoseImportFitCacheTest, "Animation.AnimGenOffline.Core.ControlRig.PoseImportFitCache",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflinePoseImportFitCacheTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	TStrongObjectPtr<USkeletalMesh> Mesh(LoadObject<USkeletalMesh>(nullptr, Tests::TestAssetPaths::MannyMesh));
	const FControlRigAssetStrongReference Reference(FSoftObjectPath(Tests::TestAssetPaths::MannequinBodyControlRig).TryLoad());
	if (!TestTrue(TEXT("The Manny mesh and its body rig load"), Mesh.IsValid() && Reference.IsValid()) || !Mesh)
	{
		return false;
	}
	struct FBoneBend
	{
		const TCHAR* BoneName;
		FVector Axis;
		double Degrees;
	};
	const FBoneBend Bends[] =
	{
		{TEXT("spine_02"), FVector::RightVector, 12.0},
		{TEXT("upperarm_l"), FVector(0.3, 0.2, 1.0), 35.0},
		{TEXT("lowerarm_l"), FVector::UpVector, 45.0},
		{TEXT("lowerarm_r"), FVector::UpVector, -40.0},
		{TEXT("thigh_l"), FVector(0.1, 0.0, 1.0), 25.0},
		{TEXT("calf_l"), FVector::UpVector, -35.0},
		{TEXT("calf_r"), FVector::UpVector, -20.0}
	};
	const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
	const int32 NumBones = Skeleton.GetNum();
	TArray<FTransform> Pose = Skeleton.GetRefBonePose();
	if (!TestTrue(TEXT("The mesh has bones"), NumBones > 0 && Pose.Num() == NumBones))
	{
		return false;
	}
	for (const FBoneBend& Bend : Bends)
	{
		const int32 BoneIndex = Skeleton.FindBoneIndex(Bend.BoneName);
		if (!TestTrue(FString::Printf(TEXT("The mesh has bone %s"), Bend.BoneName), BoneIndex != INDEX_NONE))
		{
			return false;
		}
		Pose[BoneIndex].ConcatenateRotation(FQuat(Bend.Axis.GetSafeNormal(), FMath::DegreesToRadians(Bend.Degrees)));
	}
	for (int32 BoneIndex = 1; BoneIndex < NumBones; ++BoneIndex)
	{
		Pose[BoneIndex] = Pose[BoneIndex] * Pose[Skeleton.GetParentIndex(BoneIndex)];
	}

	TStrongObjectPtr<UControlRig> Rig(Reference.CreateInstance(GetTransientPackage()));
	if (!Rig)
	{
		AddError(TEXT("The fit cache test requires a Control Rig instance"));
		return false;
	}
	Rig->Initialize();
	Rig->Evaluate_AnyThread();
	URigHierarchy* Hierarchy = Rig->GetHierarchy();
	if (!Hierarchy)
	{
		AddError(TEXT("The fit cache test requires a rig hierarchy"));
		return false;
	}
	const auto IsSameDiscreteValue = [Hierarchy](const FRigControlElement& Control, const FRigControlValue& First, const FRigControlValue& Second)
	{
		return Hierarchy->GetControlSettingsTopology(&Control).ControlType == ERigControlType::Bool ? First.Get<bool>() == Second.Get<bool>()
			: First.Get<int32>() == Second.Get<int32>();
	};

	// The discrete controls the fit searches, an animated bool or an animated integer with an enum.
	const auto IsFittedDiscreteControl = [](const FControlSettingsTopology& Settings)
	{
		return !Settings.bIsTransientControl && (Settings.AnimationType == ERigControlAnimationType::AnimationControl ||
			Settings.AnimationType == ERigControlAnimationType::AnimationChannel) && (Settings.ControlType == ERigControlType::Bool ||
			(Settings.ControlType == ERigControlType::Integer && Settings.ControlEnum != nullptr));
	};
	TMap<FName, FRigControlValue> ValuesBeforeImport;
	for (const FRigControlElement* Control : Hierarchy->GetControlElements())
	{
		if (Control != nullptr && IsFittedDiscreteControl(Hierarchy->GetControlSettingsTopology(Control)))
		{
			ValuesBeforeImport.Add(Control->GetFName(), Hierarchy->GetControlValue(Control->GetKey(), ERigControlValueType::Current));
		}
	}
	FControlRigPoseFit Fit;
	FText Error;
	if (!TestTrue(TEXT("The first import succeeds"), ApplyControlRigPose(*Rig, *Mesh, Pose, Error, nullptr, &Fit)))
	{
		AddError(Error.ToString());
		return false;
	}
	TestTrue(TEXT("The first import leaves modes in the fit"), Fit.bHasModes);
	TestTrue(FString::Printf(TEXT("The fit records fewer modes (%d) than the rig has discrete controls (%d)"), Fit.Modes.Num(), ValuesBeforeImport.Num()),
		!ValuesBeforeImport.IsEmpty() && Fit.Modes.Num() < ValuesBeforeImport.Num());
	TestEqual(TEXT("The fit records the state of every discrete control"), Fit.DiscreteState.Num(), ValuesBeforeImport.Num());
	for (const FControlRigPoseFitMode& Mode : Fit.Modes)
	{
		const FRigControlElement* Control = Rig->FindControl(Mode.ControlName);
		const FRigControlValue* ValueBeforeImport = ValuesBeforeImport.Find(Mode.ControlName);
		if (!TestTrue(FString::Printf(TEXT("Mode %s names a discrete control of the rig"), *Mode.ControlName.ToString()),
			Control != nullptr && ValueBeforeImport != nullptr) || !Control || !ValueBeforeImport)
		{
			continue;
		}
		TestFalse(FString::Printf(TEXT("The fit records mode %s since it moved the control"), *Mode.ControlName.ToString()),
			IsSameDiscreteValue(*Control, Mode.Value, *ValueBeforeImport));
	}

	// Sequencer can give the rig other values at another frame for every bool control the fit did not choose.
	TMap<FName, bool> InvertedValues;
	for (FRigControlElement* Control : Hierarchy->GetControlElements())
	{
		if (Control == nullptr)
		{
			continue;
		}
		const FControlSettingsTopology& Settings = Hierarchy->GetControlSettingsTopology(Control);
		if (Settings.ControlType != ERigControlType::Bool || !IsFittedDiscreteControl(Settings))
		{
			continue;
		}
		const FName ControlName = Control->GetFName();
		if (Fit.Modes.ContainsByPredicate([ControlName](const FControlRigPoseFitMode& Mode) { return Mode.ControlName == ControlName; }))
		{
			continue;
		}
		const bool bInverted = !Hierarchy->GetControlValue(Control, ERigControlValueType::Current).Get<bool>();
		Hierarchy->SetControlValue(Control, FRigControlValue::Make<bool>(bInverted), ERigControlValueType::Initial);
		Hierarchy->SetControlValue(Control, FRigControlValue::Make<bool>(bInverted), ERigControlValueType::Current);
		InvertedValues.Add(ControlName, bInverted);
	}

	// A bool control the forward solve writes itself is the rig's choice and not a value Sequencer gives, so it is not checked.
	Rig->Evaluate_AnyThread();
	for (auto InvertedIterator = InvertedValues.CreateIterator(); InvertedIterator; ++InvertedIterator)
	{
		const FRigControlElement* Control = Rig->FindControl(InvertedIterator.Key());
		if (Control == nullptr || Hierarchy->GetControlValue(Control->GetKey(), ERigControlValueType::Current).Get<bool>() != InvertedIterator.Value())
		{
			InvertedIterator.RemoveCurrent();
		}
	}
	TestTrue(TEXT("The rig has bool controls the fit does not record and the forward solve does not write"), !InvertedValues.IsEmpty());
	if (!TestTrue(TEXT("The second import succeeds"), ApplyControlRigPose(*Rig, *Mesh, Pose, Error, nullptr, &Fit)))
	{
		AddError(Error.ToString());
		return false;
	}
	int32 NumKeptValues = 0;
	for (const TPair<FName, bool>& InvertedValue : InvertedValues)
	{
		const FName ControlName = InvertedValue.Key;
		const FRigControlElement* Control = Rig->FindControl(ControlName);
		if (!TestTrue(FString::Printf(TEXT("The rig keeps control %s"), *ControlName.ToString()), Control != nullptr) || !Control)
		{
			continue;
		}
		const bool bValue = Hierarchy->GetControlValue(Control->GetKey(), ERigControlValueType::Current).Get<bool>();
		const FControlRigPoseFitMode* Mode = Fit.Modes.FindByPredicate([ControlName](const FControlRigPoseFitMode& Candidate) { return Candidate.ControlName == ControlName; });
		NumKeptValues += bValue == InvertedValue.Value ? 1 : 0;
		TestTrue(FString::Printf(TEXT("%s keeps the value the rig was given unless the fit chooses another"), *ControlName.ToString()),
			bValue == InvertedValue.Value || (Mode != nullptr && Mode->Value.Get<bool>() == bValue));
	}
	TestTrue(FString::Printf(TEXT("Some inverted controls keep the value the rig was given (%d of %d)"), NumKeptValues, InvertedValues.Num()),
		NumKeptValues > 0);
	for (const TPair<FName, bool>& InvertedValue : InvertedValues)
	{
		const FName ControlName = InvertedValue.Key;
		const FRigControlElement* Control = Rig->FindControl(ControlName);
		const FControlRigPoseFitMode* State = Fit.DiscreteState.FindByPredicate([ControlName](const FControlRigPoseFitMode& Candidate) { return Candidate.ControlName == ControlName; });
		if (!TestTrue(FString::Printf(TEXT("The recorded state lists control %s"), *ControlName.ToString()), Control != nullptr && State != nullptr) ||
			!Control || !State)
		{
			continue;
		}
		TestTrue(FString::Printf(TEXT("The fit records the value %s holds after the import"), *ControlName.ToString()),
			IsSameDiscreteValue(*Control, State->Value, Hierarchy->GetControlValue(Control->GetKey(), ERigControlValueType::Current)));
	}

	TStrongObjectPtr<UControlRig> CutShortRig(Reference.CreateInstance(GetTransientPackage()));
	if (!CutShortRig)
	{
		AddError(TEXT("The fit cache test requires a second Control Rig instance"));
		return false;
	}
	CutShortRig->Initialize();
	CutShortRig->Evaluate_AnyThread();
	URigHierarchy* CutShortHierarchy = CutShortRig->GetHierarchy();
	if (!CutShortHierarchy)
	{
		AddError(TEXT("The fit cache test requires a second rig hierarchy"));
		return false;
	}
	TArray<FControlRigPoseFitBone> FitBones;
	FitBones.Reserve(NumBones);
	for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
	{
		const int32 RigBoneIndex = CutShortHierarchy->GetIndex(FRigElementKey(Skeleton.GetBoneName(BoneIndex), ERigElementType::Bone));
		if (RigBoneIndex == INDEX_NONE)
		{
			continue;
		}
		const int32 ParentIndex = Skeleton.GetParentIndex(BoneIndex);
		const FTransform LocalTransform = ParentIndex == INDEX_NONE ? Pose[BoneIndex] : Pose[BoneIndex].GetRelativeTransform(Pose[ParentIndex]);
		FitBones.Add({RigBoneIndex, LocalTransform, Pose[BoneIndex], true});
	}
	if (!TestTrue(TEXT("The rig has bones of the mesh"), !FitBones.IsEmpty()))
	{
		return false;
	}
	FControlRigPoseFit CutShortFit;
	CutShortFit.bHasModes = true;
	CutShortFit.Residual = 1.0e6;
	for (const FRigControlElement* Control : CutShortHierarchy->GetControlElements())
	{
		if (Control != nullptr && IsFittedDiscreteControl(CutShortHierarchy->GetControlSettingsTopology(Control)))
		{
			CutShortFit.DiscreteState.Add({Control->GetFName(), CutShortHierarchy->GetControlValue(Control->GetKey(), ERigControlValueType::Current)});
		}
	}
	const FControlRigPoseFitResult CutShortResult = FitControlRigPose(*CutShortRig, *CutShortHierarchy, FitBones, CutShortFit);
	TestEqual(TEXT("The fit takes the seeded state as known and runs no mode search"), CutShortResult.NumBackwardSolves, 1);
	TestTrue(FString::Printf(TEXT("An import after a fit cut short by its budget probes the followers (%.4f cm)"), CutShortResult.MaxError),
		CutShortFit.bFollowersProbed || CutShortResult.MaxError <= 0.011);
	TestTrue(TEXT("The probe finds followers in the rig"), !CutShortFit.bFollowersProbed || !CutShortFit.Followers.IsEmpty());
	return true;
}

// 1. Create a CR_Biped rig, which is built on the UEFN Mannequin, and bind it to a component with the Manny mesh.
// 2. Initialize the rig the way Sequencer does when its track starts to evaluate.
// 3. Call UseBoundMeshRestPose and expect it to act, and the rest transforms of the clavicle, neck and upper arm controls to sit
//    on the rest transforms of their Manny bones within 0.1 cm.
// 4. Call it again and expect it to do nothing, since the rig was not initialized in between.
// 5. Initialize and evaluate the rig again, since a rig reports its initialization when it next evaluates, and expect the
//    next call to act again. An unbound rig and an FK rig are left alone.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineBoundMeshRestPoseTest, "Animation.AnimGenOffline.Core.ControlRig.BoundMeshRestPose",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineBoundMeshRestPoseTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	TStrongObjectPtr<USkeletalMesh> Mesh(LoadObject<USkeletalMesh>(nullptr, Tests::TestAssetPaths::MannyMesh));
	const FControlRigAssetStrongReference Reference(FSoftObjectPath(Tests::TestAssetPaths::BipedControlRig).TryLoad());
	if (!TestTrue(TEXT("The Manny mesh and the biped rig load"), Mesh.IsValid() && Reference.IsValid()) || !Mesh)
	{
		return false;
	}
	TStrongObjectPtr<USkeletalMeshComponent> MeshComponent(NewObject<USkeletalMeshComponent>());
	TStrongObjectPtr<UControlRig> Rig(Reference.CreateInstance(GetTransientPackage()));
	if (!MeshComponent || !Rig)
	{
		AddError(TEXT("The rest pose test requires a mesh component and a Control Rig instance"));
		return false;
	}
	MeshComponent->SetSkeletalMeshAsset(Mesh.Get());
	TestFalse(TEXT("An unbound rig is left alone"), FAnimGenOfflineControlRigAuthoring::UseBoundMeshRestPose(*Rig));
	const TSharedRef<FControlRigObjectBinding> Binding = MakeShared<FControlRigObjectBinding>();
	Binding->BindToObject(MeshComponent.Get());
	Rig->SetObjectBinding(Binding);

	// This is how Sequencer initializes a rig it binds, see UMovieSceneControlRigParameterEvaluatorSystem.
	Rig->Initialize();
	Rig->RequestInit();
	Rig->SetBoneInitialTransformsFromSkeletalMeshComponent(MeshComponent.Get(), true);
	Rig->Evaluate_AnyThread();
	TestTrue(TEXT("The first call after an initialization sets the bones of the mesh"), FAnimGenOfflineControlRigAuthoring::UseBoundMeshRestPose(*Rig));
	URigHierarchy* Hierarchy = Rig->GetHierarchy();
	if (!Hierarchy)
	{
		AddError(TEXT("The rest pose test requires an initialized hierarchy"));
		return false;
	}
	struct FControlBone
	{
		const TCHAR* ControlName;
		const TCHAR* BoneName;
	};
	const FControlBone ControlBones[] =
	{
		{TEXT("clavicle_l_ctrl"), TEXT("clavicle_l")},
		{TEXT("clavicle_r_ctrl"), TEXT("clavicle_r")},
		{TEXT("neck_01_ctrl"), TEXT("neck_01")},
		{TEXT("upperarm_l_fk_ctrl"), TEXT("upperarm_l")}
	};
	const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
	for (const FControlBone& ControlBone : ControlBones)
	{
		const FRigElementKey ControlKey(ControlBone.ControlName, ERigElementType::Control);
		const int32 BoneIndex = Skeleton.FindBoneIndex(ControlBone.BoneName);
		if (!TestTrue(FString::Printf(TEXT("The rig has control %s and the mesh has bone %s"), ControlBone.ControlName, ControlBone.BoneName),
			Hierarchy->Contains(ControlKey) && BoneIndex != INDEX_NONE))
		{
			continue;
		}
		const FVector ControlRest = Hierarchy->GetGlobalTransform(ControlKey, true).GetTranslation();
		const FVector BoneRest = FAnimationRuntime::GetComponentSpaceTransformRefPose(Skeleton, BoneIndex).GetTranslation();
		TestTrue(FString::Printf(TEXT("%s rests on %s of the mesh (%.3f cm apart)"), ControlBone.ControlName, ControlBone.BoneName,
			FVector::Dist(ControlRest, BoneRest)), FVector::Dist(ControlRest, BoneRest) <= 0.1);
	}
	TestFalse(TEXT("A second call without an initialization in between does nothing"), FAnimGenOfflineControlRigAuthoring::UseBoundMeshRestPose(*Rig));
	Rig->Initialize();
	Rig->Evaluate_AnyThread();
	TestTrue(TEXT("A call after another initialization acts again"), FAnimGenOfflineControlRigAuthoring::UseBoundMeshRestPose(*Rig));
	TStrongObjectPtr<UFKControlRig> FKRig(NewObject<UFKControlRig>());
	if (!FKRig)
	{
		AddError(TEXT("The rest pose test requires an FK rig"));
		return false;
	}
	const TSharedRef<FControlRigObjectBinding> FKBinding = MakeShared<FControlRigObjectBinding>();
	FKBinding->BindToObject(MeshComponent.Get());
	FKRig->SetObjectBinding(FKBinding);
	TestFalse(TEXT("An FK rig is left alone"), FAnimGenOfflineControlRigAuthoring::UseBoundMeshRestPose(*FKRig));
	return true;
}

// 1. Add Manny through the regression generator with CR_Biped, a rig built on the UEFN Mannequin, as its authoring rig.
// 2. Enter edit mode, which makes Sequencer bind and initialize the rig, and expect the rest transforms of the clavicle, neck
//    and upper arm controls on the rest transforms of their Manny bones within 0.1 cm.
// 3. Leave edit mode and enter it again, and expect the controls on their bones, since Sequencer initializes the rig on each bind.
// 4. Cleanup: the fixture closes the sequence and the generator rig override is restored.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineEditModeRigRestPoseTest, "Animation.AnimGenOffline.Core.ControlRig.EditModeRigRestPose",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineEditModeRigRestPoseTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	UAnimGenOfflineRegressionGenerator* Defaults = GetMutableDefault<UAnimGenOfflineRegressionGenerator>();
	if (!Defaults)
	{
		AddError(TEXT("The edit mode rest pose test requires the shared regression generator"));
		return false;
	}
	const FSoftObjectPath OriginalRigPath = Defaults->TestControlRigAssetPath;
	Defaults->TestControlRigAssetPath = FSoftObjectPath(TestAssetPaths::BipedControlRig);
	ON_SCOPE_EXIT
	{
		Defaults->TestControlRigAssetPath = OriginalRigPath;
	};
	FControlRigAuthoringState State;
	if (!TestTrue(TEXT("Create Manny with the biped rig"), State.Initialize(*this, true)) || !State.Sequence)
	{
		return false;
	}
	const TSharedPtr<ISequencer> Sequencer = State.Sequence->GetSequencer();
	UAnimGenOfflineGeneratorSection* Section = State.Creation.GeneratorSection.Get();
	if (!Sequencer || !Section)
	{
		AddError(TEXT("The edit mode rest pose test requires a live Sequencer and a generator section"));
		return false;
	}
	const FGuid Binding = State.Creation.MainActorBinding;
	struct FControlBone
	{
		const TCHAR* ControlName;
		const TCHAR* BoneName;
	};
	static const FControlBone ControlBones[] =
	{
		{TEXT("clavicle_l_ctrl"), TEXT("clavicle_l")},
		{TEXT("clavicle_r_ctrl"), TEXT("clavicle_r")},
		{TEXT("neck_01_ctrl"), TEXT("neck_01")},
		{TEXT("upperarm_l_fk_ctrl"), TEXT("upperarm_l")}
	};

	// Returns the largest distance in cm between the rest of a control and the rest of its Manny bone, or a negative value.
	const auto MeasureControls = [this, &Sequencer, Section, &Binding](UControlRig*& OutRig, USkeletalMeshComponent*& OutMeshComponent)
	{
		OutMeshComponent = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(Section, *Sequencer);
		UMovieSceneControlRigParameterTrack* Track = FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, Binding);
		OutRig = Track ? Track->GetControlRig() : nullptr;
		URigHierarchy* Hierarchy = OutRig ? OutRig->GetHierarchy() : nullptr;
		const USkeletalMesh* Mesh = OutMeshComponent ? OutMeshComponent->GetSkeletalMeshAsset() : nullptr;
		if (!Hierarchy || !Mesh)
		{
			AddError(TEXT("The character needs its authoring rig and its mesh"));
			return -1.0;
		}
		const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
		double MaxDistance = 0.0;
		for (const FControlBone& ControlBone : ControlBones)
		{
			const FRigElementKey ControlKey(ControlBone.ControlName, ERigElementType::Control);
			const int32 BoneIndex = Skeleton.FindBoneIndex(ControlBone.BoneName);
			if (!Hierarchy->Contains(ControlKey) || BoneIndex == INDEX_NONE)
			{
				AddError(FString::Printf(TEXT("The rig needs control %s and the mesh needs bone %s"), ControlBone.ControlName, ControlBone.BoneName));
				return -1.0;
			}
			MaxDistance = FMath::Max(MaxDistance, FVector::Dist(Hierarchy->GetGlobalTransform(ControlKey, true).GetTranslation(),
				FAnimationRuntime::GetComponentSpaceTransformRefPose(Skeleton, BoneIndex).GetTranslation()));
		}
		return MaxDistance;
	};
	UControlRig* Rig = nullptr;
	USkeletalMeshComponent* MeshComponent = nullptr;
	for (int32 EntryIndex = 0; EntryIndex < 2; ++EntryIndex)
	{
		if (!TestTrue(TEXT("Edit mode starts"), FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, true)))
		{
			return false;
		}
		const double EditDistance = MeasureControls(Rig, MeshComponent);
		if (EditDistance < 0.0 || !Rig || !MeshComponent)
		{
			return false;
		}
		TestTrue(FString::Printf(TEXT("Entry %d into edit mode leaves the controls on the bones of the character (%.3f cm)"), EntryIndex, EditDistance),
			EditDistance <= 0.1);
		TestTrue(TEXT("View mode starts"), FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Binding, false));
	}
	return true;
}

// 1. Create a CR_Mannequin_Body rig for the Manny mesh and build a pose with a bent spine, arms and legs whose root bone sits
//    200 cm from the origin.
// 2. Import the pose, then solve the control values the import found once more directly, as any caller of a rig can. A solve
//    writes the global transform of a bone and leaves its local transform to be derived when it is read.
// 3. Let the engine set up a bone mapping for the rig, as an animation node does before its first evaluation, and expect a bone
//    more than 1 cm from where the solve left it. This proves the fixture shows what the import guards against. If the engine
//    starts to derive the transforms itself this step fails, and the import no longer has to derive them.
// 4. Import the pose again, which ends by deriving the local and the global transform of each element, set up a new bone
//    mapping and expect each bone within 0.01 cm of where the import left it.
// 5. Cleanup: the bone mapping is unlinked from the rig before the test ends.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflinePoseImportBoneMappingTest, "Animation.AnimGenOffline.Core.ControlRig.PoseImportBoneMapping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflinePoseImportBoneMappingTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	TStrongObjectPtr<USkeletalMesh> Mesh(LoadObject<USkeletalMesh>(nullptr, Tests::TestAssetPaths::MannyMesh));
	const FControlRigAssetStrongReference Reference(FSoftObjectPath(Tests::TestAssetPaths::MannequinBodyControlRig).TryLoad());
	if (!TestTrue(TEXT("The Manny mesh and its body rig load"), Mesh.IsValid() && Reference.IsValid()) || !Mesh)
	{
		return false;
	}
	TStrongObjectPtr<UControlRig> Rig(Reference.CreateInstance(GetTransientPackage()));
	if (!Rig)
	{
		AddError(TEXT("The bone mapping test requires a Control Rig instance"));
		return false;
	}
	Rig->Initialize();
	Rig->Evaluate_AnyThread();
	URigHierarchy* Hierarchy = Rig->GetHierarchy();
	if (!Hierarchy)
	{
		AddError(TEXT("The bone mapping test requires a rig hierarchy"));
		return false;
	}
	struct FBoneBend
	{
		const TCHAR* BoneName;
		FVector Axis;
		double Degrees;
	};
	const FBoneBend Bends[] =
	{
		{TEXT("spine_02"), FVector::RightVector, 12.0},
		{TEXT("clavicle_l"), FVector::ForwardVector, -18.0},
		{TEXT("upperarm_l"), FVector(0.3, 0.2, 1.0), 35.0},
		{TEXT("upperarm_r"), FVector(-0.3, 0.2, 1.0), -35.0},
		{TEXT("lowerarm_l"), FVector::UpVector, 45.0},
		{TEXT("thigh_l"), FVector(0.1, 0.0, 1.0), 25.0},
		{TEXT("calf_l"), FVector::UpVector, -35.0}
	};
	const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
	const int32 NumBones = Skeleton.GetNum();
	TArray<FTransform> LocalPose = Skeleton.GetRefBonePose();
	if (!TestTrue(TEXT("The mesh has bones"), NumBones > 0 && LocalPose.Num() == NumBones))
	{
		return false;
	}
	for (const FBoneBend& Bend : Bends)
	{
		const int32 BoneIndex = Skeleton.FindBoneIndex(Bend.BoneName);
		if (!TestTrue(FString::Printf(TEXT("The mesh has bone %s"), Bend.BoneName), BoneIndex != INDEX_NONE))
		{
			return false;
		}
		LocalPose[BoneIndex].ConcatenateRotation(FQuat(Bend.Axis.GetSafeNormal(), FMath::DegreesToRadians(Bend.Degrees)));
	}
	LocalPose[0].AddToTranslation(FVector(0.0, 200.0, 0.0));
	TArray<FTransform> Pose;
	Pose.SetNumUninitialized(NumBones);
	TArray<FBoneIndexType> RequiredBones;
	RequiredBones.Reserve(NumBones);
	TArray<int32> RigBoneIndices;
	RigBoneIndices.Reserve(NumBones);
	for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
	{
		const int32 ParentIndex = Skeleton.GetParentIndex(BoneIndex);
		Pose[BoneIndex] = ParentIndex == INDEX_NONE ? LocalPose[BoneIndex] : LocalPose[BoneIndex] * Pose[ParentIndex];
		RequiredBones.Add(static_cast<FBoneIndexType>(BoneIndex));
		const int32 RigBoneIndex = Hierarchy->GetIndex(FRigElementKey(Skeleton.GetBoneName(BoneIndex), ERigElementType::Bone));
		if (RigBoneIndex != INDEX_NONE)
		{
			RigBoneIndices.Add(RigBoneIndex);
		}
	}
	if (!TestTrue(TEXT("The rig has bones of the mesh"), !RigBoneIndices.IsEmpty()))
	{
		return false;
	}
	const FBoneContainer BoneContainer(RequiredBones, UE::Anim::FCurveFilterSettings(), *Mesh);
	IConsoleVariable* PoseAdapterVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("ControlRig.EnableAnimNodePerformanceOptimizations"));
	if (!PoseAdapterVariable)
	{
		AddError(TEXT("The bone mapping test requires the console variable that turns the pose adapter of a bone mapping on"));
		return false;
	}
	TArray<FVector> SolvedPositions;
	SolvedPositions.SetNumUninitialized(RigBoneIndices.Num());
	const auto ReadBonePositions = [Hierarchy, &RigBoneIndices](TArray<FVector>& OutPositions)
	{
		for (int32 PositionIndex = 0; PositionIndex < RigBoneIndices.Num(); ++PositionIndex)
		{
			OutPositions[PositionIndex] = Hierarchy->GetGlobalTransform(RigBoneIndices[PositionIndex]).GetTranslation();
		}
	};

	// Sets up a bone mapping the way an animation node does, and returns how far that moved a bone at most.
	const auto MapBones = [this, Hierarchy, &Rig, &BoneContainer, &RigBoneIndices, &SolvedPositions](FControlRigHierarchyMappings& Mappings)
	{
		// A mapping reads this console variable when it is initialized, so the pose adapter is on for that call alone. A temporary
		// override outranks the settings and leaves the earlier value and its priority once the scope ends.
		{
			const FScopedCVar<int32> PoseAdapterOverride(TEXT("ControlRig.EnableAnimNodePerformanceOptimizations"), 1);
			Mappings.InitializeInstance();
		}
		TestTrue(TEXT("The bone mapping uses a pose adapter"), Mappings.IsPoseAdapterEnabled());
		Mappings.UpdateInputOutputMappingIfRequired(Rig.Get(), Hierarchy, BoneContainer, TArray<FBoneReference>(), TArray<FBoneReference>(),
			TWeakObjectPtr<UNodeMappingContainer>(), false, true);
		double MaxDistance = 0.0;
		for (int32 PositionIndex = 0; PositionIndex < RigBoneIndices.Num(); ++PositionIndex)
		{
			MaxDistance = FMath::Max(MaxDistance,
				FVector::Dist(Hierarchy->GetGlobalTransform(RigBoneIndices[PositionIndex]).GetTranslation(), SolvedPositions[PositionIndex]));
		}
		return MaxDistance;
	};
	ON_SCOPE_EXIT
	{
		Hierarchy->UnlinkPoseAdapter();
	};
	FText Error;
	FControlRigPoseFit FirstFit;
	if (!TestTrue(TEXT("The first import succeeds"), ApplyControlRigPose(*Rig, *Mesh, Pose, Error, nullptr, &FirstFit)))
	{
		return false;
	}
	Hierarchy->ResetPoseToInitial(ERigElementType::Bone);
	Rig->Evaluate_AnyThread();
	ReadBonePositions(SolvedPositions);
	FControlRigHierarchyMappings UnresolvedMappings;
	const double UnresolvedDistance = MapBones(UnresolvedMappings);
	TestTrue(FString::Printf(TEXT("A bone mapping set up after a plain solve moves a bone (%.3f cm)"), UnresolvedDistance), UnresolvedDistance > 1.0);
	Hierarchy->UnlinkPoseAdapter();
	FControlRigPoseFit SecondFit;
	if (!TestTrue(TEXT("The second import succeeds"), ApplyControlRigPose(*Rig, *Mesh, Pose, Error, nullptr, &SecondFit)))
	{
		return false;
	}
	ReadBonePositions(SolvedPositions);
	FControlRigHierarchyMappings ResolvedMappings;
	const double ResolvedDistance = MapBones(ResolvedMappings);
	TestTrue(FString::Printf(TEXT("A bone mapping set up after an import leaves each bone in place (%.4f cm)"), ResolvedDistance), ResolvedDistance <= 0.01);
	return true;
}

// 1. Import a Manny pose translated far from the origin and verify finite output despite float control precision loss.
// 2. Repeat the import after selecting a control and verify the selection is preserved.
// 3. Reject mismatched bone counts and rigs without backward solve, with a diagnostic for invalid input.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflinePoseImportPrecisionTest, "Animation.AnimGenOffline.Core.ControlRig.PoseImportPrecision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflinePoseImportPrecisionTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	TStrongObjectPtr<USkeletalMesh> Mesh(LoadObject<USkeletalMesh>(nullptr,
		Tests::TestAssetPaths::MannyMesh));
	const FControlRigAssetStrongReference Reference(FSoftObjectPath(Tests::TestAssetPaths::MannequinBodyControlRig).TryLoad());
	if (!TestTrue(TEXT("Manny mesh and rig load"), Mesh.IsValid() && Reference.IsValid()) || !Mesh)
	{
		return false;
	}
	TStrongObjectPtr<UControlRig> Rig(Reference.CreateInstance(GetTransientPackage()));
	if (!Rig)
	{
		AddError(TEXT("Pose precision requires a Control Rig instance"));
		return false;
	}
	Rig->Initialize();
	const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
	TArray<FTransform> Pose = Skeleton.GetRefBonePose();
	Pose[0].AddToTranslation(FVector(200000.006, 0.0, 0.0));
	for (int32 BoneIndex = 1; BoneIndex < Pose.Num(); ++BoneIndex)
	{
		Pose[BoneIndex] = Pose[BoneIndex] * Pose[Skeleton.GetParentIndex(BoneIndex)];
	}
	FText Error;
	if (!TestTrue(TEXT("Finite poses survive control-value precision loss"), ApplyControlRigPose(*Rig, *Mesh, Pose, Error)))
	{
		AddError(Error.ToString());
		return false;
	}
	URigHierarchy* Hierarchy = Rig->GetHierarchy();
	if (!Hierarchy)
	{
		AddError(TEXT("Pose precision requires an initialized hierarchy"));
		return false;
	}
	const FRigElementKey RootKey(Skeleton.GetBoneName(0), ERigElementType::Bone);
	const FTransform ActualRoot = Hierarchy->GetGlobalTransform(RootKey);
	TestFalse(TEXT("The regression fixture exceeds the old exact-match tolerance"), ActualRoot.Equals(Pose[0], 0.001));
	TestTrue(TEXT("Root precision loss remains submillimeter"), ActualRoot.GetLocation().Equals(Pose[0].GetLocation(), 0.1));
	const TArray<FRigControlElement*>& Controls = Hierarchy->GetControlElements();
	if (Controls.IsEmpty() || !Controls[0])
	{
		AddError(TEXT("Pose precision requires a selectable control"));
		return false;
	}
	const FName SelectedControl = Controls[0]->GetFName();
	Rig->SelectControl(SelectedControl, true);
	TestTrue(TEXT("Select a control before importing poses"), Rig->IsControlSelected(SelectedControl));
	if (!ApplyControlRigPose(*Rig, *Mesh, Pose, Error))
	{
		AddError(Error.ToString());
		return false;
	}
	TestTrue(TEXT("Pose import preserves the selected control"), Rig->IsControlSelected(SelectedControl));
	TestFalse(TEXT("Mismatched bone counts are rejected"), ApplyControlRigPose(*Rig, *Mesh, {}, Error));
	TestFalse(TEXT("Invalid pose reports a reason"), Error.IsEmpty());
	TStrongObjectPtr<UControlRig> UnsupportedRig(NewObject<UControlRig>());
	UnsupportedRig->Initialize();
	TestFalse(TEXT("Rigs without backward solve are rejected"), ApplyControlRigPose(*UnsupportedRig, *Mesh, Pose, Error));
	return true;
}

// 1. Import the same poses into a cached rig and a fresh rig and compare their bones and controls.
// 2. Verify that warm imports preserve selection and avoid construction.
// 3. Request reconstruction, change hierarchy or binding, and try invalid input to verify cache invalidation and recovery.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflinePoseImportReuseTest, "Animation.AnimGenOffline.Core.ControlRig.PoseImportReuse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflinePoseImportReuseTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	TStrongObjectPtr<USkeletalMesh> Mesh(LoadObject<USkeletalMesh>(nullptr,
		Tests::TestAssetPaths::MannyMesh));
	const FControlRigAssetStrongReference Reference(FSoftObjectPath(Tests::TestAssetPaths::MannequinBodyControlRig).TryLoad());
	if (!TestTrue(TEXT("Pose reuse fixtures load"), Mesh.IsValid() && Reference.IsValid()) || !Mesh)
	{
		return false;
	}
	TStrongObjectPtr<UControlRig> ReusedRig(Reference.CreateInstance(GetTransientPackage()));
	TStrongObjectPtr<UControlRig> FreshRig(Reference.CreateInstance(GetTransientPackage()));
	if (!ReusedRig || !FreshRig)
	{
		AddError(TEXT("Pose reuse requires both Control Rig instances"));
		return false;
	}
	ReusedRig->Initialize();
	FreshRig->Initialize();
	FThreadSafeCounter NumConstructions;
	const FDelegateHandle ConstructionHandle = ReusedRig->OnPostConstruction_AnyThread().AddLambda(
		[&NumConstructions](UControlRig*, const FName&) { NumConstructions.Increment(); });
	ON_SCOPE_EXIT
	{
		ReusedRig->OnPostConstruction_AnyThread().Remove(ConstructionHandle);
	};
	const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
	TArray<FTransform> Pose;
	Pose.Reserve(Skeleton.GetNum());
	FControlRigPoseImportState ImportState;
	FText Error;
	FName SelectedControl;
	int32 NumInitialConstructions = 0;
	for (int32 SampleIndex = 0; SampleIndex < 4; ++SampleIndex)
	{
		Pose = Skeleton.GetRefBonePose();
		Pose[0].AddToTranslation(FVector(25.0 * SampleIndex, 0.0, 5.0 * SampleIndex));
		Pose[1].ConcatenateRotation(FQuat(FVector::UpVector, 0.1 * SampleIndex));
		for (int32 BoneIndex = 1; BoneIndex < Pose.Num(); ++BoneIndex)
		{
			Pose[BoneIndex] = Pose[BoneIndex] * Pose[Skeleton.GetParentIndex(BoneIndex)];
		}
		if (!TestTrue(TEXT("Cached pose import succeeds"), ApplyControlRigPose(*ReusedRig, *Mesh, Pose, Error, &ImportState)) ||
			!TestTrue(TEXT("Fresh pose import succeeds"), ApplyControlRigPose(*FreshRig, *Mesh, Pose, Error)))
		{
			AddError(Error.ToString());
			return false;
		}
		TestTrue(TEXT("Successful import initializes the cache"), ImportState.IsValid(*ReusedRig, *Mesh));
		URigHierarchy* ReusedHierarchy = ReusedRig->GetHierarchy();
		URigHierarchy* FreshHierarchy = FreshRig->GetHierarchy();
		if (!ReusedHierarchy || !FreshHierarchy)
		{
			AddError(TEXT("Pose reuse comparisons require both initialized hierarchies"));
			return false;
		}
		const TArray<FRigControlElement*>& Controls = ReusedHierarchy->GetControlElements();
		bool bBonesMatch = true;
		for (int32 BoneIndex = 0; BoneIndex < Pose.Num(); ++BoneIndex)
		{
			const FRigElementKey BoneKey(Skeleton.GetBoneName(BoneIndex), ERigElementType::Bone);
			if (ReusedHierarchy->GetIndex(BoneKey) != INDEX_NONE)
			{
				bBonesMatch &= ReusedHierarchy->GetGlobalTransform(BoneKey).Equals(FreshHierarchy->GetGlobalTransform(BoneKey), 0.01);
			}
		}
		TestTrue(TEXT("Warm imports match reconstructed rig bones"), bBonesMatch);
		bool bControlsMatch = true;
		for (const FRigControlElement* Control : Controls)
		{
			if (!Control)
			{
				AddError(TEXT("Pose reuse requires valid hierarchy controls"));
				return false;
			}
			bControlsMatch &= ReusedRig->GetControlGlobalTransform(Control->GetFName()).Equals(FreshRig->GetControlGlobalTransform(Control->GetFName()), 0.01);
		}
		TestTrue(TEXT("Warm imports match reconstructed rig controls"), bControlsMatch);
		if (SampleIndex == 0)
		{
			NumInitialConstructions = NumConstructions.GetValue();
			if (Controls.IsEmpty() || !Controls[0])
			{
				AddError(TEXT("Pose reuse requires a selectable control"));
				return false;
			}
			SelectedControl = Controls[0]->GetFName();
			ReusedRig->SelectControl(SelectedControl, true);
		}
		TestTrue(TEXT("Cached import preserves selection"), ReusedRig->IsControlSelected(SelectedControl));
	}
	TestTrue(TEXT("Initial import constructs the rig"), NumInitialConstructions > 0);
	TestEqual(TEXT("Warm imports do not reconstruct the rig"), NumConstructions.GetValue(), NumInitialConstructions);
	ReusedRig->RequestConstruction();
	TestFalse(TEXT("Construction request invalidates import state"), ImportState.IsValid(*ReusedRig, *Mesh));
	TestTrue(TEXT("Requested reconstruction imports successfully"), ApplyControlRigPose(*ReusedRig, *Mesh, Pose, Error, &ImportState));
	TestTrue(TEXT("Requested reconstruction runs"), NumConstructions.GetValue() > NumInitialConstructions);
	const int32 NumRequestedConstructions = NumConstructions.GetValue();
	TestTrue(TEXT("Reconstructed rig imports successfully"), ApplyControlRigPose(*ReusedRig, *Mesh, Pose, Error, &ImportState));
	TestEqual(TEXT("Reconstructed rig restores the cache"), NumConstructions.GetValue(), NumRequestedConstructions);
	URigHierarchy* ReconstructedHierarchy = ReusedRig->GetHierarchy();
	URigHierarchyController* ReconstructedController = ReconstructedHierarchy ? ReconstructedHierarchy->GetController() : nullptr;
	if (!ReconstructedHierarchy || !ReconstructedController)
	{
		AddError(TEXT("Pose reuse topology changes require a hierarchy controller"));
		return false;
	}
	ReconstructedController->AddNull(TEXT("PreviewTestNull"), FRigElementKey(), FTransform::Identity);
	TestFalse(TEXT("Hierarchy topology changes invalidate import state"), ImportState.IsValid(*ReusedRig, *Mesh));
	TestTrue(TEXT("Changed hierarchy imports successfully"), ApplyControlRigPose(*ReusedRig, *Mesh, Pose, Error, &ImportState));
	TStrongObjectPtr<USkeletalMeshComponent> MeshComponent(NewObject<USkeletalMeshComponent>());
	MeshComponent->SetSkeletalMeshAsset(Mesh.Get());
	ReusedRig->SetObjectBinding(MakeShared<FControlRigObjectBinding>());
	const TSharedPtr<IControlRigObjectBinding> ReusedBinding = ReusedRig->GetObjectBinding();
	if (!ReusedBinding)
	{
		AddError(TEXT("Pose reuse requires an object binding"));
		return false;
	}
	ReusedBinding->BindToObject(MeshComponent.Get());
	TestFalse(TEXT("Binding changes invalidate import state"), ImportState.IsValid(*ReusedRig, *Mesh));
	TestTrue(TEXT("Rebound rig imports successfully"), ApplyControlRigPose(*ReusedRig, *Mesh, Pose, Error, &ImportState));
	TestFalse(TEXT("Another rig cannot reuse the import state"), ImportState.IsValid(*FreshRig, *Mesh));
	TestFalse(TEXT("Invalid cached import fails"), ApplyControlRigPose(*ReusedRig, *Mesh, {}, Error, &ImportState));
	TestFalse(TEXT("Failed import invalidates the cache"), ImportState.IsValid(*ReusedRig, *Mesh));
	return true;
}


// 1. Import articulated mannequin poses into paired asset and FK rigs and count forward solves.
// 2. Compare every control against the full solve and count the forward solves of an explicit refresh. The asset rig solves
//    twice, once for the pose and once to confirm that solving again from its controls leaves the pose unchanged. The FK rig
//    has one control per bone and solves once.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflinePoseImportPreviewTest, "Animation.AnimGenOffline.Core.ControlRig.PoseImportPreview",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflinePoseImportPreviewTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	TStrongObjectPtr<USkeletalMesh> Mesh(LoadObject<USkeletalMesh>(nullptr,
		Tests::TestAssetPaths::MannyMesh));
	if (!Mesh)
	{
		AddError(TEXT("Manny preview mesh did not load"));
		return false;
	}
	const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
	if (Skeleton.GetNum() < 2)
	{
		AddError(TEXT("Manny preview mesh needs root and pelvis bones"));
		return false;
	}
	TStrongObjectPtr<USkeletalMeshComponent> BindingMesh(NewObject<USkeletalMeshComponent>());
	USkeletalMeshComponent* BindingComponent = BindingMesh.Get();
	if (!BindingComponent)
	{
		AddError(TEXT("The FK preview mesh component could not be created"));
		return false;
	}
	BindingComponent->SetSkeletalMeshAsset(Mesh.Get());
	for (const TCHAR* RigPath : {Tests::TestAssetPaths::MannequinBodyControlRig, TEXT("FK")})
	{
		TStrongObjectPtr<UControlRig> PreviewRig;
		TStrongObjectPtr<UControlRig> FullRig;
		if (FCString::Strcmp(RigPath, TEXT("FK")) == 0)
		{
			UFKControlRig* PreviewFK = NewObject<UFKControlRig>();
			UFKControlRig* FullFK = NewObject<UFKControlRig>();
			if (!PreviewFK || !FullFK)
			{
				AddError(TEXT("FK preview rigs could not be created"));
				return false;
			}
			PreviewFK->SetApplyMode(EControlRigFKRigExecuteMode::Replace);
			FullFK->SetApplyMode(EControlRigFKRigExecuteMode::Replace);
			PreviewRig.Reset(PreviewFK);
			FullRig.Reset(FullFK);
			for (UControlRig* Rig : {PreviewRig.Get(), FullRig.Get()})
			{
				if (!Rig)
				{
					AddError(TEXT("FK preview rigs could not be created"));
					return false;
				}
				const TSharedRef<FControlRigObjectBinding> Binding = MakeShared<FControlRigObjectBinding>();
				Binding->BindToObject(BindingComponent);
				Rig->SetObjectBinding(Binding);
			}
		}
		else
		{
			const FControlRigAssetStrongReference Reference(FSoftObjectPath(RigPath).TryLoad());
			if (!Reference.IsValid())
			{
				AddError(FString::Printf(TEXT("Preview rig did not load: %s"), RigPath));
				return false;
			}
			PreviewRig.Reset(Reference.CreateInstance(GetTransientPackage()));
			FullRig.Reset(Reference.CreateInstance(GetTransientPackage()));
		}
		if (!PreviewRig || !FullRig)
		{
			AddError(TEXT("Preview comparison rigs could not be created"));
			return false;
		}
		PreviewRig->Initialize();
		FullRig->Initialize();
		FControlRigPoseImportState PreviewImportState;
		FControlRigPoseImportState FullImportState;
		FThreadSafeCounter NumPreviewSolves;
		const FDelegateHandle ExecutedHandle = PreviewRig->OnExecuted_AnyThread().AddLambda(
			[&NumPreviewSolves](URigVMHost*, const FName& EventName)
			{
				if (EventName == FRigUnit_BeginExecution::EventName)
				{
					NumPreviewSolves.Increment();
				}
			});
		ON_SCOPE_EXIT
		{
			PreviewRig->OnExecuted_AnyThread().Remove(ExecutedHandle);
		};
		TArray<FTransform> Pose;
		Pose.Reserve(Skeleton.GetNum());
		for (int32 SampleIndex = 0; SampleIndex < 4; ++SampleIndex)
		{
			Pose = Skeleton.GetRefBonePose();
			Pose[0].AddToTranslation(FVector(25.0 * SampleIndex, 0.0, 5.0 * SampleIndex));
			Pose[1].ConcatenateRotation(FQuat(FVector::UpVector, 0.1 * SampleIndex));
			const FName ArticulatedBoneNames[] = {FName("spine_02"), FName("upperarm_l"), FName("lowerarm_r"), FName("thigh_l"), FName("calf_r")};
			for (FName BoneName : ArticulatedBoneNames)
			{
				const int32 BoneIndex = Skeleton.FindBoneIndex(BoneName);
				if (BoneIndex == INDEX_NONE)
				{
					AddError(FString::Printf(TEXT("Manny preview bone did not load: %s"), *BoneName.ToString()));
					return false;
				}
				Pose[BoneIndex].ConcatenateRotation(FQuat(FVector::RightVector, 0.15 * SampleIndex));
			}
			for (int32 BoneIndex = 1; BoneIndex < Pose.Num(); ++BoneIndex)
			{
				Pose[BoneIndex] = Pose[BoneIndex] * Pose[Skeleton.GetParentIndex(BoneIndex)];
			}
			NumPreviewSolves.Reset();
			FText Error;
			if (!ApplyControlRigPose(*PreviewRig, *Mesh, Pose, Error, &PreviewImportState) ||
				!ApplyControlRigPose(*FullRig, *Mesh, Pose, Error, &FullImportState))
			{
				AddError(Error.ToString());
				return false;
			}
			TestTrue(TEXT("Preview imports retain Forward Solve for complete control state"), NumPreviewSolves.GetValue() > 0);
			URigHierarchy* PreviewHierarchy = PreviewRig->GetHierarchy();
			if (!PreviewHierarchy || !FullRig->GetHierarchy())
			{
				AddError(TEXT("Preview comparison rigs need initialized hierarchies"));
				return false;
			}
			for (const FRigControlElement* Control : PreviewHierarchy->GetControlElements())
			{
				if (Control == nullptr)
				{
					AddError(TEXT("Preview hierarchy contains a null control"));
					return false;
				}
				TestTrue(FString::Printf(TEXT("%s sample %d control %s matches the full solve"), RigPath, SampleIndex, *Control->GetFName().ToString()),
					PreviewRig->GetControlGlobalTransform(Control->GetFName()).Equals(FullRig->GetControlGlobalTransform(Control->GetFName()), 0.01));
			}
			if (SampleIndex == 3)
			{
				NumPreviewSolves.Reset();
				if (!ApplyControlRigPose(*PreviewRig, *Mesh, Pose, Error, &PreviewImportState))
				{
					AddError(Error.ToString());
					return false;
				}
				TestEqual(TEXT("An explicit refresh solves forward for the pose and, on a fitted rig, once more to confirm it settled"),
					NumPreviewSolves.GetValue(), PreviewRig->IsA<UFKControlRig>() ? 1 : 2);
			}
		}
	}
	return true;
}

// 1. Build a reference skeleton and a rig hierarchy with shared imported bones, extra branches, and a user bone.
// 2. Verify extra branches are compatible, then reject conflicting parents, inserted helpers, and detached shared children.
// 3. Restore compatible parents and verify the diagnostic clears, then reject hierarchies without shared imported bones.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineRigExtraBonesCompatibilityTest,
	"Animation.AnimGenOffline.Core.ControlRig.HierarchyCompatibility.ExtraBones",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineRigExtraBonesCompatibilityTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	FReferenceSkeleton Skeleton;
	{
		FReferenceSkeletonModifier Modifier(Skeleton, nullptr);
		Modifier.Add(FMeshBoneInfo("RootJoint", TEXT("RootJoint"), INDEX_NONE), FTransform::Identity);
		Modifier.Add(FMeshBoneInfo("BodyJoint", TEXT("BodyJoint"), 0), FTransform::Identity);
		Modifier.Add(FMeshBoneInfo("TipJoint", TEXT("TipJoint"), 1), FTransform::Identity);
		Modifier.Add(FMeshBoneInfo("MeshOnlyJoint", TEXT("MeshOnlyJoint"), 1), FTransform::Identity);
	}
	TStrongObjectPtr<URigHierarchy> HierarchyGuard(NewObject<URigHierarchy>());
	URigHierarchy* Hierarchy = HierarchyGuard.Get();
	if (!Hierarchy)
	{
		AddError(TEXT("The compatibility fixture requires a hierarchy"));
		return false;
	}
	URigHierarchyController* Controller = Hierarchy->GetController(true);
	if (!Controller)
	{
		AddError(TEXT("The compatibility fixture requires a hierarchy controller"));
		return false;
	}
	const FRigElementKey Root = Controller->AddBone("RootJoint", {}, FTransform::Identity, true, ERigBoneType::Imported);
	const FRigElementKey Body = Controller->AddBone("BodyJoint", Root, FTransform::Identity, true, ERigBoneType::Imported);
	const FRigElementKey Tip = Controller->AddBone("TipJoint", Body, FTransform::Identity, true, ERigBoneType::Imported);
	const FRigElementKey Helper = Controller->AddBone("RigOnlyJoint", Root, FTransform::Identity, true, ERigBoneType::Imported);
	Controller->AddBone("RigOnlyChild", Helper, FTransform::Identity, true, ERigBoneType::Imported);
	Controller->AddBone("UserOnlyJoint", Body, FTransform::Identity);
	FText Error;
	TestTrue(TEXT("Extra mesh and imported rig branches are compatible"), IsRigHierarchyCompatible(*Hierarchy, Skeleton, Error));
	TestTrue(TEXT("Compatible hierarchies have no error"), Error.IsEmpty());
	if (!Controller->SetParent(Tip, Root))
	{
		AddError(TEXT("The fixture could not change the shared bone parent"));
		return false;
	}
	TestFalse(TEXT("Conflicting shared parents are rejected"), IsRigHierarchyCompatible(*Hierarchy, Skeleton, Error));
	TestTrue(TEXT("The error identifies the conflicting shared bone"), Error.ToString().Contains(TEXT("TipJoint")));
	Controller->SetParent(Tip, Body);
	Controller->RemoveAllParents(Helper);
	Controller->SetParent(Root, Helper);
	TestFalse(TEXT("A mesh root parented to a rig helper is rejected"), IsRigHierarchyCompatible(*Hierarchy, Skeleton, Error));
	Controller->RemoveAllParents(Root);
	Controller->SetParent(Tip, Helper);
	TestFalse(TEXT("Rig helpers inserted in shared parent chains are rejected"), IsRigHierarchyCompatible(*Hierarchy, Skeleton, Error));
	Controller->SetParent(Tip, Body);
	Controller->RemoveAllParents(Body);
	TestFalse(TEXT("A shared child detached from its mesh parent is rejected"), IsRigHierarchyCompatible(*Hierarchy, Skeleton, Error));
	Controller->SetParent(Body, Root);
	TestTrue(TEXT("Restoring compatible parents clears the diagnostic"), IsRigHierarchyCompatible(*Hierarchy, Skeleton, Error) && Error.IsEmpty());
	Hierarchy->Reset();
	Controller->AddBone("UnrelatedRoot", {}, FTransform::Identity, true, ERigBoneType::Imported);
	TestFalse(TEXT("A rig without shared imported bones is rejected"), IsRigHierarchyCompatible(*Hierarchy, Skeleton, Error));
	TestFalse(TEXT("Missing overlap has a diagnostic"), Error.IsEmpty());
	Controller->AddBone("RootJoint", {}, FTransform::Identity);
	TestFalse(TEXT("A user bone alone does not establish imported skeleton compatibility"), IsRigHierarchyCompatible(*Hierarchy, Skeleton, Error));
	return true;
}

// 1. Build a temporary rig from the bundled mannequin hierarchy with imported bones absent from Manny.
// 2. Verify compatibility, Backwards Solve, and character rig binding, then release the fixtures.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineMannyExtraBonesCompatibilityTest,
	"Animation.AnimGenOffline.Core.ControlRig.HierarchyCompatibility.MannyExtraImportedBones",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineMannyExtraBonesCompatibilityTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	TStrongObjectPtr<USkeletalMesh> MeshGuard(LoadObject<USkeletalMesh>(nullptr, TestAssetPaths::MannyMesh));
	USkeletalMesh* Mesh = MeshGuard.Get();
	if (!Mesh || Mesh->GetRefSkeleton().GetNum() == 0)
	{
		AddError(TEXT("The integration fixture requires the bundled Manny mesh"));
		return false;
	}
	const TStrongObjectPtr<UControlRigRuntimeAsset> RigGuard(CreateRuntimeRigFixture(*Mesh, GetTransientPackage()));
	UControlRigRuntimeAsset* Rig = RigGuard.Get();
	if (!Rig)
	{
		AddError(TEXT("Could not create the transient mannequin rig"));
		return false;
	}
	URigHierarchy* Hierarchy = Rig->GetHierarchy();
	if (!Hierarchy)
	{
		AddError(TEXT("The mannequin rig requires a hierarchy"));
		return false;
	}
	URigHierarchyController* Controller = Hierarchy->GetController(true);
	UControlRigEditorAsset* EditorAsset = Cast<UControlRigEditorAsset>(Rig->GetEditorAsset());
	if (!Controller || !EditorAsset)
	{
		AddError(TEXT("The mannequin rig requires its hierarchy controller and editor asset"));
		return false;
	}
	const FRigElementKey RootBone(Mesh->GetRefSkeleton().GetBoneName(0), ERigElementType::Bone);
	const FRigElementKey ExtraBone = Controller->AddBone("AnimGenTestExtraImportedBone", RootBone,
		FTransform::Identity, true, ERigBoneType::Imported);
	const FRigElementKey ExtraChild = Controller->AddBone("AnimGenTestExtraImportedChild", ExtraBone,
		FTransform::Identity, true, ERigBoneType::Imported);
	if (!Hierarchy->Contains(RootBone) || !ExtraBone.IsValid() || !ExtraChild.IsValid())
	{
		AddError(TEXT("Could not add the extra imported bone branch"));
		return false;
	}
	EditorAsset->RecompileVM();
	const FSoftObjectPath RigPath(Rig);
	const FControlRigAssetStrongReference Reference(Rig);
	const URigHierarchy* CompiledHierarchy = Reference.GetDefaultHierarchy();
	if (!CompiledHierarchy)
	{
		AddError(TEXT("The compiled fixture requires a default hierarchy"));
		return false;
	}
	int32 NumExtraImportedBones = 0;
	for (const FRigBoneElement* Bone : CompiledHierarchy->GetBoneElements())
	{
		if (Bone && Bone->BoneType == ERigBoneType::Imported && Mesh->GetRefSkeleton().FindBoneIndex(Bone->GetKey().Name) == INDEX_NONE)
		{
			++NumExtraImportedBones;
		}
	}
	TestTrue(TEXT("The fixture contains extra imported bones absent from Manny"), NumExtraImportedBones >= 2);
	FText Error;
	if (!TestTrue(TEXT("Manny accepts the extra imported bone branch"), FAnimGenOfflineControlRigAuthoring::ValidateRigForMesh(RigPath, *Mesh, Error)))
	{
		AddError(Error.ToString());
		return false;
	}
	TestTrue(TEXT("The fixture supports Backwards Solve"), Reference.GetSupportedEvents().Contains(FRigUnit_InverseExecution::EventName));
	FAnimGenOfflineTestLevelSequence Sequence(TEXT("LS_ExtraRigBonesCharacter"));
	if (!Sequence.IsOpen())
	{
		AddError(TEXT("Add Character requires a live sequence"));
		return false;
	}
	FAnimGenOfflineAddCharacterOptions Options;
	Options.SkeletalMeshPath = FSoftObjectPath(TestAssetPaths::MannyMesh);
	Options.RigSelection = EAnimGenOfflineRigSelection::Explicit;
	Options.ControlRigAssetPath = RigPath;
	Options.bCreateSpline = false;
	Options.bAddTransformTrack = false;
	Options.bSetupLayeredControlRig = true;
	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Creation;
	if (!TestTrue(TEXT("Add Character accepts Manny with extra imported rig bones"), FAnimGenOfflineMenuActions::AddCharacter(Options, Creation)))
	{
		return false;
	}
	const TSharedPtr<ISequencer> Sequencer = Sequence.GetSequencer();
	if (!Sequencer)
	{
		AddError(TEXT("The created character requires a live Sequencer"));
		return false;
	}
	FString RigError;
	TestTrue(TEXT("The requested fixture rig is bound to the character"),
		FAnimGenOfflineCharacterChecks::CheckControlRig(*Sequencer, Creation.MainActorBinding, true, RigPath, RigError));
	if (!RigError.IsEmpty())
	{
		AddError(RigError);
	}
	return true;
}

namespace UE::AnimGenOffline
{
	// 1. Save editor user state and create a temporary mesh, rig assets, and the Add Character dialog.
	// 2. Verify FK fallback without compatible rigs and reject a generator recommendation for a different skeleton.
	// 3. Register one and then two matching rigs and verify automatic selection, ambiguity warnings, and dialog availability.
	// 4. Check empty, valid, invalid, and FK selections, then verify the native generator mesh resolves its recommended rig.
	// 5. Remove temporary registry entries, destroy the dialog, and restore editor user state and configuration.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAutomaticRigSelectionTest,
		"Animation.AnimGenOffline.Core.Character.AutomaticRigSelection",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineAutomaticRigSelectionTest::RunTest(const FString& Parameters)
	{
		AddExpectedMessagePlain(TEXT("URigVMEditorAsset::PostRename called without pre-rename paths set. Function identifiers will not be updated. This is expected only if the rename was not initiated through URigVMRuntimeAsset."), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 2);

		UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
		if (!UserState)
		{
			AddError(TEXT("Automatic rig selection requires editor user state."));
			return false;
		}
		TArray<uint8> SavedUserState;
		FObjectWriter Snapshot(UserState, SavedUserState, false, false, false);
		ON_SCOPE_EXIT
		{
			FObjectReader Restore(UserState, SavedUserState);
			UserState->SaveConfig();
		};
		UserState->SetLastCharacterSettings(FAnimGenOfflineCharacterSettings());
		UserState->SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode::SkeletalMesh);
		const TStrongObjectPtr<USkeletalMesh> SourceMeshGuard(LoadObject<USkeletalMesh>(nullptr, Tests::TestAssetPaths::MannyMesh));
		USkeletalMesh* SourceMesh = SourceMeshGuard.Get();
		if (!SourceMesh)
		{
			AddError(TEXT("Automatic rig selection requires the mannequin mesh"));
			return false;
		}
		const TStrongObjectPtr<UControlRigRuntimeAsset> SourceRigGuard(Tests::CreateRuntimeRigFixture(*SourceMesh, GetTransientPackage()));
		UControlRigRuntimeAsset* SourceRig = SourceRigGuard.Get();
		const FSoftObjectPath SourceRigPath(SourceRig);
		if (!SourceMesh || !SourceRig)
		{
			AddError(TEXT("Automatic rig selection requires the mannequin mesh and its backward solve rig."));
			return false;
		}
		const TStrongObjectPtr<UPackage> PackageGuard(CreatePackage(*(TEXT("/Temp/AutomaticRigSelection_") + FGuid::NewGuid().ToString(EGuidFormats::Digits))));
		UPackage* Package = PackageGuard.Get();
		if (!Package)
		{
			return false;
		}
		const TStrongObjectPtr<USkeletalMesh> MeshGuard(DuplicateObject<USkeletalMesh>(SourceMesh, Package, "SelectionMesh"));
		USkeletalMesh* Mesh = MeshGuard.Get();
		if (!Mesh)
		{
			return false;
		}
		Mesh->SetSkeleton(NewObject<USkeleton>(Package, "SelectionSkeleton"));
		Mesh->SetFlags(RF_Public);
		FAssetRegistryModule::AssetCreated(Mesh);
		ON_SCOPE_EXIT
		{
			FAssetRegistryModule::AssetDeleted(Mesh);
		};
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog);
		ON_SCOPE_EXIT
		{
			FSlateApplication::Get().RequestDestroyWindow(Dialog);
		};
		Dialog->SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode::SkeletalMesh);
		Dialog->Options.bSetupLayeredControlRig = true;
		Dialog->Options.RigSelection = EAnimGenOfflineRigSelection::Auto;
		Dialog->ConfiguredGeneratorClass.Reset();
		Dialog->SelectCharacterAsset(FAssetData(Mesh));
		IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		const auto ReportRigFailure = [this, &AssetRegistry, &Dialog](const FSoftObjectPath& RigPath, USkeletalMesh& TargetMesh)
		{
			FText ValidationError;
			if (!FAnimGenOfflineControlRigAuthoring::ValidateRigForMesh(RigPath, TargetMesh, ValidationError))
			{
				AddError(FString::Printf(TEXT("Rig validation failed for %s on %s: %s"),
					*RigPath.ToString(), *TargetMesh.GetPathName(), *ValidationError.ToString()));
			}
			const FAssetData RigAsset = AssetRegistry.GetAssetByObjectPath(RigPath);
			AddError(FString::Printf(TEXT("Selection status: %s. Asset metadata: valid %s, class %s, PreviewSkeletalMesh %s, PreviewSkeleton %s, SourceHierarchyImport %s."),
				*Dialog->CharacterRigStatus.ToString(), RigAsset.IsValid() ? TEXT("true") : TEXT("false"), *RigAsset.AssetClassPath.ToString(),
				*RigAsset.GetTagValueRef<FString>("PreviewSkeletalMesh"), *RigAsset.GetTagValueRef<FString>("PreviewSkeleton"),
				*RigAsset.GetTagValueRef<FString>("SourceHierarchyImport")));
		};
		TestTrue(TEXT("Auto permits a basic fallback when no compatible rig exists"), Dialog->bCharacterRigResolved && Dialog->ResolvedControlRigAssetPath.IsNull());
		TestTrue(TEXT("The fallback is visible as FK bone controls"), Dialog->CharacterRigStatus.ToString().Contains(TEXT("FK bone controls")));
		UClass* GeneratorClass = UAnimGenOfflineRegressionGenerator::StaticClass();
		if (!GeneratorClass)
		{
			AddError(TEXT("The automatic selection fixture requires the shared regression generator."));
			return false;
		}
		UAnimGenOfflineRegressionGenerator* Defaults = GetMutableDefault<UAnimGenOfflineRegressionGenerator>();
		if (!Defaults)
		{
			return false;
		}
		const FSoftObjectPath OriginalRigPath = Defaults->TestControlRigAssetPath;
		Defaults->TestControlRigAssetPath = SourceRigPath;
		ON_SCOPE_EXIT
		{
			Defaults->TestControlRigAssetPath = OriginalRigPath;
		};
		Dialog->ConfiguredGeneratorClass = FSoftClassPath(GeneratorClass);
		Dialog->RefreshCharacterRigSelection();
		TestTrue(TEXT("A generator rig does not override a mesh with a different skeleton"), Dialog->bCharacterRigResolved && Dialog->ResolvedControlRigAssetPath.IsNull());
		const TStrongObjectPtr<UControlRigRuntimeAsset> FirstGuard(DuplicateObject<UControlRigRuntimeAsset>(SourceRig, Package, "FirstCharacterRig"));
		UControlRigRuntimeAsset* First = FirstGuard.Get();
		if (!First)
		{
			return false;
		}
		First->SetPreviewSkeletalMesh(Mesh);
		First->SetFlags(RF_Public);
		FAssetRegistryModule::AssetCreated(First);
		ON_SCOPE_EXIT
		{
			FAssetRegistryModule::AssetDeleted(First);
		};
		Dialog->RefreshCharacterRigSelection();
		if (!TestTrue(TEXT("Auto discovers the sole exact mesh rig"), Dialog->bCharacterRigResolved && Dialog->ResolvedControlRigAssetPath == FSoftObjectPath(First)))
		{
			ReportRigFailure(FSoftObjectPath(First), *Mesh);
		}
		TestTrue(TEXT("The resolved character rig is visible"), Dialog->CharacterRigStatus.ToString().Contains(TEXT("FirstCharacterRig")));
		const TStrongObjectPtr<UControlRigRuntimeAsset> SecondGuard(DuplicateObject<UControlRigRuntimeAsset>(SourceRig, Package, "SecondCharacterRig"));
		UControlRigRuntimeAsset* Second = SecondGuard.Get();
		if (!Second)
		{
			return false;
		}
		Second->SetPreviewSkeletalMesh(Mesh);
		Second->SetFlags(RF_Public);
		FAssetRegistryModule::AssetCreated(Second);
		ON_SCOPE_EXIT
		{
			FAssetRegistryModule::AssetDeleted(Second);
		};
		Dialog->RefreshCharacterRigSelection();
		TestFalse(TEXT("Two exact matches require a choice instead of silently choosing FK"), Dialog->bCharacterRigResolved);
		TestEqual(TEXT("Both compatible choices are available in the dialog"), Dialog->CompatibleControlRigAssets.Num(), 2);
		TestTrue(TEXT("Ambiguity explains how to choose a rig"), Dialog->CharacterRigStatus.ToString().Contains(TEXT("Control Rig menu")));
		TestTrue(TEXT("Ambiguous compatible rigs are warnings"), Dialog->GetCharacterRigStatusSeverity() == SAnimGenOfflineAddCharacterDialog::ECharacterRigStatusSeverity::Warning);
		TestTrue(TEXT("Ambiguity appears in the warning field"), Dialog->GetCharacterWarningText().ToString().Contains(TEXT("Control Rig menu")));
		TestTrue(TEXT("Ambiguity does not appear in the error field"), Dialog->GetCharacterValidationError().IsEmpty());
		TestTrue(TEXT("A usable mesh enables Add Character despite rig ambiguity"), Dialog->IsOkEnabled());
		TestTrue(TEXT("Rig ambiguity hides validation success"), Dialog->GetValidationSuccessVisibility() == EVisibility::Collapsed);
		Dialog->Options.RigSelection = EAnimGenOfflineRigSelection::Explicit;
		Dialog->Options.ControlRigAssetPath.Reset();
		Dialog->RefreshCharacterRigSelection();
		TestFalse(TEXT("An empty explicit selection still requires a rig choice"), Dialog->bCharacterRigResolved);
		TestTrue(TEXT("An empty explicit selection is informational"), Dialog->GetCharacterRigStatusSeverity() == SAnimGenOfflineAddCharacterDialog::ECharacterRigStatusSeverity::Information);
		TestTrue(TEXT("The required selection appears in the rig status"), Dialog->CharacterRigStatus.ToString().Contains(TEXT("Select a Control Rig asset")));
		TestTrue(TEXT("An empty explicit selection is not an error"), Dialog->GetCharacterValidationError().IsEmpty());
		TestTrue(TEXT("An empty explicit selection is not a warning"), Dialog->GetCharacterWarningText().IsEmpty());
		TestTrue(TEXT("A usable mesh enables Add Character without an explicit rig selection"), Dialog->IsOkEnabled());
		TestTrue(TEXT("Missing rig selection hides validation success"), Dialog->GetValidationSuccessVisibility() == EVisibility::Collapsed);
		Dialog->Options.RigSelection = EAnimGenOfflineRigSelection::Explicit;
		Dialog->Options.ControlRigAssetPath = FSoftObjectPath(Second);
		Dialog->RefreshCharacterRigSelection();
		if (!TestTrue(TEXT("An explicit choice resolves the ambiguity"), Dialog->bCharacterRigResolved && Dialog->ResolvedControlRigAssetPath == FSoftObjectPath(Second)))
		{
			ReportRigFailure(FSoftObjectPath(Second), *Mesh);
		}
		Dialog->Options.ControlRigAssetPath = FSoftObjectPath(Mesh);
		Dialog->RefreshCharacterRigSelection();
		TestTrue(TEXT("A selected asset that is not a valid rig remains an error"), Dialog->GetCharacterRigStatusSeverity() == SAnimGenOfflineAddCharacterDialog::ECharacterRigStatusSeverity::Error);
		TestFalse(TEXT("Invalid rig diagnostics remain in the error field"), Dialog->GetCharacterValidationError().IsEmpty());
		TestTrue(TEXT("Invalid rigs are not demoted to warnings"), Dialog->GetCharacterWarningText().IsEmpty());
		Dialog->Options.ControlRigAssetPath = FSoftObjectPath(Second);
		Dialog->RefreshCharacterRigSelection();
		TestTrue(TEXT("Selecting a valid rig clears the previous error"), Dialog->GetCharacterValidationError().IsEmpty());
		Dialog->Options.RigSelection = EAnimGenOfflineRigSelection::FK;
		Dialog->RefreshCharacterRigSelection();
		TestTrue(TEXT("Explicit FK remains available"), Dialog->bCharacterRigResolved && Dialog->ResolvedControlRigAssetPath.IsNull());
		Dialog->Options.RigSelection = EAnimGenOfflineRigSelection::Auto;
		Dialog->SelectCharacterAsset(FAssetData(SourceMesh));
		if (!TestTrue(TEXT("The generator's native mesh resolves its recommended rig"), Dialog->bCharacterRigResolved && Dialog->ResolvedControlRigAssetPath == SourceRigPath))
		{
			ReportRigFailure(SourceRigPath, *SourceMesh);
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineControlRigShutdownTest,
	"Animation.AnimGenOffline.Core.Sequencer.ControlRigAuthoring.ListenerShutdown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineControlRigShutdownTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;

	FEditorModeTools& ModeTools = GLevelEditorModeTools();
	const bool bWasControlRigModeActive = ModeTools.IsModeActive(FControlRigEditMode::ModeName);
	ModeTools.ActivateMode(FControlRigEditMode::ModeName);
	ON_SCOPE_EXIT
	{
		if (!bWasControlRigModeActive)
		{
			ModeTools.DeactivateMode(FControlRigEditMode::ModeName);
		}
	};
	if (FAnimGenOfflineControlRigPoseListener::GetControlRigEditMode() == nullptr)
	{
		AddError(TEXT("Control Rig mode must be active before testing shutdown lookup"));
		return false;
	}

	const TStrongObjectPtr<UControlRig> ControlRig(NewObject<UControlRig>());
	UControlRig* Rig = ControlRig.Get();
	if (Rig == nullptr)
	{
		AddError(TEXT("Could not create the transient Control Rig"));
		return false;
	}

	FAnimGenOfflineGeneratorEdMode OwnerMode;
	FAnimGenOfflineControlRigPoseListener Listener(OwnerMode);
	Listener.SubscribedRigs.AddDefaulted_GetRef().ControlRig = Rig;

	{
		TGuardValue<bool> ExitPurgeGuard(GExitPurge, true);
		TestNull(TEXT("Final garbage collection does not access the global mode manager"),
			FAnimGenOfflineControlRigPoseListener::GetControlRigEditMode());
		Listener.UpdateGeneratedPoses();
		Listener.RemoveSubscriptions(nullptr);
		TestTrue(TEXT("Rig subscriptions are removed during shutdown"), Listener.SubscribedRigs.IsEmpty());
	}

	return true;
}

#endif
