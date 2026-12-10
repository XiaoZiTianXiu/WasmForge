// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/AnimGenOfflineRegressionFixtures.h"
#include "AnimGenOfflineMovementSource.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflineSplineActor.h"
#include "AnimGenOfflineStraightTrajectoryGenerator.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "AnimGenOfflineEditorSettings.h"
#include "Engine/SkeletalMesh.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "GameFramework/Actor.h"
#include "AnimGenOfflineEdMode.h"
#include "EditorModeManager.h"
#include "AnimGenOfflineGenerationManager.h"
#include "AnimGenOfflineAnimationCacheManager.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineMenuActions.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineRegistry.h"
#include "Tests/AnimGenOfflineTestFixtures.h"
#include "AnimGenOfflineWorkerProcess.h"
#include "Animation/AnimSequence.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Curves/CurveFloat.h"
#include "ControlRig.h"
#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "HAL/PlatformTime.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateNoResource.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Input/HittestGrid.h"
#include "Layout/Children.h"
#include "Layout/Geometry.h"
#include "Layout/SlateRect.h"
#include "Internationalization/TextLocalizationManager.h"
#include "Misc/ScopeExit.h"
#include "Rendering/DrawElementTypes.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateLayoutTransform.h"
#include "Styling/WidgetStyle.h"
#include "Types/PaintArgs.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "ISequencer.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "Misc/AutomationTest.h"
#include "MovieScene.h"
#include "MovieSceneSection.h"
#include "MovieSceneTrack.h"
#include "Retargeter/IKRetargeter.h"
#include "Rigs/FKControlRig.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyController.h"
#include "Rigs/RigHierarchyElements.h"
#include "SAnimGenOfflineAddCharacterDialog.h"
#include "ScopedTransaction.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "Tests/AutomationCommon.h"
#include "UObject/ObjectKey.h"
#include "UObject/Package.h"
#include "MVVM/Extensions/ITrackExtension.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "MVVM/ViewModels/CategoryModel.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "UObject/UnrealType.h"
#include "Evaluation/Blending/MovieSceneBlendType.h"
#include "UObject/GarbageCollection.h"

namespace UE::AnimGenOffline::Tests
{
	struct FGenerationRegressionState
	{
		TSharedPtr<FAnimGenOfflineTestLevelSequence> Sequence;
		FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Creation;
		FAnimGenOfflineGenerationManager Manager;
		FAnimGenOfflineWorkerProcess* Worker = nullptr;
		TStrongObjectPtr<UAnimGenOfflineRegressionEditor> Editor;
		bool bPreviousLiveUpdate = false;
		bool bLiveUpdateOverridden = false;
		bool bSuppressed = false;
		double StartTime = FPlatformTime::Seconds();
		int32 Phase = 0;
		int32 NumTrackValueChanges = 0;
		int32 NumCompletedRetargetGenerations = 0;
		TWeakObjectPtr<UAnimSequence> PreviousAnimation;

		// Identity of the animation recorded in PreviousAnimation, still comparable once that object is collected.
		FObjectKey PreviousAnimationKey;
		TArray<FMovieSceneFloatChannel> SavedRigChannels;
		TArray<TArray<FKeyHandle>> SavedRigKeyHandles;
		FDelegateHandle MovieSceneDataChangedHandle;

		~FGenerationRegressionState()
		{
			Manager.Shutdown();
			if (Worker)
			{
				Worker->Shutdown();
			}
			if (Sequence)
			{
				if (const TSharedPtr<ISequencer> Sequencer = Sequence->GetSequencer())
				{
					Sequencer->OnMovieSceneDataChanged().Remove(MovieSceneDataChangedHandle);
				}
				Sequence->Close();
			}
			if (GEditor)
			{
				GEditor->ResetTransaction(FText::FromString(TEXT("Generation regression test teardown")));
			}
			FAnimGenOfflineRegistry& Registry = FModuleManager::GetModuleChecked<FAnimGenOfflineModule>("AnimGenOffline").GetRegistry();
			if (Editor)
			{
				Registry.RemovePoseGeneratorEditorInstance(Editor->GetPoseGenerator());
			}
			Registry.UnregisterPoseGenerator(UAnimGenOfflineRegressionGenerator::StaticClass());
			FAnimGenOfflineGenerationManager* ModuleManager = FAnimGenOfflineModule::GetGenerationManager();
			if (bSuppressed && ModuleManager)
			{
				ModuleManager->PopAutoGenerateSuppression();
			}
			if (bLiveUpdateOverridden)
			{
				GetMutableDefault<UAnimGenOfflineEditorUserState>()->SetLiveUpdateEnabled(bPreviousLiveUpdate);
			}
		}

		bool Initialize(FAutomationTestBase& Test, bool bCreateRig = false, bool bCreateSpline = false)
		{
			FAnimGenOfflineGenerationManager* ModuleManager = FAnimGenOfflineModule::GetGenerationManager();
			if (!Test.TestNotNull(TEXT("The generation manager exists"), ModuleManager) || !ModuleManager)
			{
				return false;
			}
			ModuleManager->PushAutoGenerateSuppression();
			bSuppressed = true;
			UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
			bPreviousLiveUpdate = UserState->IsLiveUpdateEnabled();
			bLiveUpdateOverridden = true;
			UserState->SetLiveUpdateEnabled(false);
			FAnimGenOfflineRegistry& Registry = FModuleManager::GetModuleChecked<FAnimGenOfflineModule>("AnimGenOffline").GetRegistry();
			Registry.RegisterPoseGenerator(UAnimGenOfflineRegressionGenerator::StaticClass(), &UAnimGenOfflineRegressionEditor::MakeInstance);
			Sequence = MakeShared<FAnimGenOfflineTestLevelSequence>(TEXT("LS_GenerationRegression"));
			if (!Test.TestTrue(TEXT("Dedicated sequence is open"), Sequence->IsOpen()))
			{
				return false;
			}
			MovieSceneDataChangedHandle = Sequence->GetSequencer()->OnMovieSceneDataChanged().AddLambda(
				[this](EMovieSceneDataChangeType DataChangeType)
				{
					if (DataChangeType == EMovieSceneDataChangeType::TrackValueChanged)
					{
						++NumTrackValueChanges;
					}
				});
			FAnimGenOfflineAddCharacterOptions Options;
			Options.PoseGeneratorClass = UAnimGenOfflineRegressionGenerator::StaticClass();
			Options.SkeletalMeshPath = GetDefault<UAnimGenOfflineRegressionGenerator>()->GetGenerationSkeletalMeshPath();
			Options.ControlRigAssetPath = GetDefault<UAnimGenOfflineRegressionGenerator>()->GetControlRigAssetPath();
			Options.bCreateSpline = bCreateSpline;
			Options.bAddTransformTrack = true;
			Options.bSetupLayeredControlRig = bCreateRig;
			if (!Test.TestTrue(TEXT("Plugin character created"), FAnimGenOfflineMenuActions::AddCharacter(Options, Creation)) ||
				!Test.TestTrue(TEXT("Plugin character output is valid"), Creation.IsValid()))
			{
				return false;
			}
			Creation.GeneratorSection->SetRange(TRange<FFrameNumber>(0, 2400));
			Editor.Reset(CastChecked<UAnimGenOfflineRegressionEditor>(Registry.GetOrCreatePoseGeneratorEditor(Creation.GeneratorSection->GetPoseGenerator())));
			FAnimGenOfflineWorkerLaunchConfig Config;
			Editor->GetInferenceWorkerConfig(Config.WorkerScriptPath, Config.ExtraPythonPaths);
			FAnimGenOfflineWorkerPool* WorkerPool = FAnimGenOfflineModule::GetWorkerPool();
			if (!Test.TestNotNull(TEXT("Module worker pool exists"), WorkerPool))
			{
				return false;
			}
			Worker = WorkerPool->FindOrAddWorker(Config);
			if (!Test.TestNotNull(TEXT("Deterministic test worker was created"), Worker))
			{
				return false;
			}
			Worker->Shutdown();
			return true;
		}
	};

	// Undoes the last generation of Section and checks that undo brings back the section without animation and outdated.
	static bool TestGenerationUndoRestoresState(FAutomationTestBase& Test, UAnimGenOfflineGeneratorSection& Section, const FString& Context)
	{
		FAnimGenOfflineAnimationCacheManager* CacheManager = FAnimGenOfflineModule::GetAnimationCacheManager();
		if (GEditor == nullptr || GEditor->Trans == nullptr || CacheManager == nullptr)
		{
			Test.AddError(FString::Printf(TEXT("%s: the editor transaction buffer and the animation cache manager are required."), *Context));
			return false;
		}
		if (!Test.TestEqual(FString::Printf(TEXT("%s: the last transaction is the generation"), *Context),
			GEditor->Trans->GetUndoContext(false).Title.ToString(), FString(TEXT("Generate Animation"))))
		{
			return false;
		}
		if (!Test.TestTrue(FString::Printf(TEXT("%s: the generation can be undone"), *Context), GEditor->UndoTransaction()))
		{
			return false;
		}
		CacheManager->Tick();
		Test.TestFalse(FString::Printf(TEXT("%s: the cache restore after undo has run"), *Context), CacheManager->IsRestorePending(&Section));
		Test.TestFalse(FString::Printf(TEXT("%s: undo removes the generated frame data"), *Context), Section.GetFrameData().IsValid());
		Test.TestTrue(FString::Printf(TEXT("%s: undo restores the outdated state the section had before the generation"), *Context),
			Section.GetNeedsRegenerate());
		return true;
	}

	// Redoes the undone generation of Section and checks that redo brings back the generated animation up to date.
	static void TestGenerationRedoRestoresState(FAutomationTestBase& Test, UAnimGenOfflineGeneratorSection& Section, const FString& Context)
	{
		FAnimGenOfflineAnimationCacheManager* CacheManager = FAnimGenOfflineModule::GetAnimationCacheManager();
		if (GEditor == nullptr || CacheManager == nullptr)
		{
			Test.AddError(FString::Printf(TEXT("%s: the editor and the animation cache manager are required."), *Context));
			return;
		}
		if (!Test.TestTrue(FString::Printf(TEXT("%s: the generation can be redone"), *Context), GEditor->RedoTransaction()))
		{
			return;
		}
		CacheManager->Tick();
		Test.TestFalse(FString::Printf(TEXT("%s: the cache restore after redo has run"), *Context), CacheManager->IsRestorePending(&Section));
		Test.TestTrue(FString::Printf(TEXT("%s: redo restores the generated frame data"), *Context), Section.GetFrameData().IsValid());
		Test.TestFalse(FString::Printf(TEXT("%s: redo restores the up to date state of the generation"), *Context),
			Section.GetNeedsRegenerate());
	}

	// Overrides one entry of the live localization table and restores it on destruction, so a test can
	// observe what the editor does with a translated display string.
	struct FScopedLiveTableDisplayString
	{
		FString Namespace;
		FString Key;
		FString SourceString;
		FString OriginalDisplayString;

		FScopedLiveTableDisplayString(const FString& InNamespace, const FString& InKey,
			const FString& InSourceString, const FString& InDisplayString)
			: Namespace(InNamespace)
			, Key(InKey)
			, SourceString(InSourceString)
		{
			FText OriginalText;
			const bool bHadOriginalText = FText::FindTextInLiveTable_Advanced(
				FTextKey(*Namespace), FTextKey(*Key), OriginalText, &SourceString);
			OriginalDisplayString = bHadOriginalText ? OriginalText.ToString() : SourceString;
			FTextLocalizationManager::Get().AddOrUpdateDisplayStringInLiveTable(
				Namespace, Key, InDisplayString, &SourceString);
		}

		~FScopedLiveTableDisplayString()
		{
			FTextLocalizationManager::Get().AddOrUpdateDisplayStringInLiveTable(
				Namespace, Key, OriginalDisplayString, &SourceString);
		}
	};
}

// 1. Translate Sequencer's transform Location group in the live localization table and rebuild the character's outliner group.
// 2. Verify the plugin expands the group through its translated text while the hardcoded English label expands nothing.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineCategoryGroupLocalizationRegression340877Test,
	"Animation.AnimGenOffline.Core.Sequencer.CategoryGroupLocalization.Regression340877",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineCategoryGroupLocalizationRegression340877Test::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	using namespace UE::Sequencer;
	struct FCategoryGroupLocalizationState
	{
		FGenerationRegressionState Generation;

		// Sequencer derives a category group's identity from its localized group label, so translating the engine's
		// transform group is what puts a non-English category group in the outliner.
		FScopedLiveTableDisplayString LocalizedLocationGroup{TEXT("MovieSceneTransformSection"), TEXT("Location"),
			TEXT("Location"), TEXT("Localized Location")};

		// The translated group text as the transform section publishes it, which is what the plugin has to match.
		FText LocalizedGroupText;
		TWeakObjectPtr<UMovieScene3DTransformTrack> TransformTrack;
	};
	const TSharedRef<FCategoryGroupLocalizationState> State = MakeShared<FCategoryGroupLocalizationState>();
	if (!State->Generation.Initialize(*this))
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			const TSharedPtr<ISequencer> Sequencer = State->Generation.Sequence->GetSequencer();
			UMovieScene* MovieScene = State->Generation.Sequence->GetMovieScene();
			if (!Sequencer.IsValid() || !MovieScene)
			{
				AddError(TEXT("Category group localization fixture lost its sequence."));
				return true;
			}
			if (State->Generation.Phase == 0)
			{
				UMovieScene3DTransformTrack* TransformTrack =
					MovieScene->FindTrack<UMovieScene3DTransformTrack>(State->Generation.Creation.MainActorBinding);
				if (!TestNotNull(TEXT("The character has a transform track"), TransformTrack) ||
					!TestTrue(TEXT("The character's transform track has a section"), !TransformTrack->GetAllSections().IsEmpty()))
				{
					return true;
				}
				State->TransformTrack = TransformTrack;
				UMovieSceneSection* TransformSection = TransformTrack->GetAllSections()[0];
				if (!TestNotNull(TEXT("The character's transform section exists"), TransformSection))
				{
					return true;
				}

				// The section caches its channel metadata, so the translated label only reaches the outliner after a rebuild.
				TransformSection->InvalidateChannelProxy();
				for (const FMovieSceneChannelMetaData& ChannelMetaData :
					TransformSection->GetChannelProxy().GetMetaData<FMovieSceneDoubleChannel>())
				{
					if (ChannelMetaData.Group.ToString() == TEXT("Localized Location"))
					{
						State->LocalizedGroupText = ChannelMetaData.Group;
						break;
					}
				}
				if (!TestFalse(TEXT("The translated group text reaches the transform channel metadata"),
					State->LocalizedGroupText.IsEmpty()))
				{
					return true;
				}
				Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
				State->Generation.Phase = 1;
				return false;
			}

			const TSharedPtr<FSequencerEditorViewModel> ViewModel = Sequencer->GetViewModel();
			if (!TestTrue(TEXT("Sequencer exposes its editor view model"), ViewModel.IsValid()))
			{
				return true;
			}
			const FViewModelPtr RootModel = ViewModel->GetRootModel();
			if (!TestTrue(TEXT("Sequencer exposes its outliner view models"), RootModel.IsValid()))
			{
				return true;
			}
			TViewModelPtr<FCategoryGroupModel> LocalizedGroup;
			for (TViewModelPtr<FCategoryGroupModel> CategoryGroup : RootModel->GetDescendantsOfType<FCategoryGroupModel>())
			{
				const TViewModelPtr<ITrackExtension> OwningTrack = CategoryGroup->FindAncestorOfType<ITrackExtension>();
				if (OwningTrack && OwningTrack->GetTrack() == State->TransformTrack.Get() &&
					CategoryGroup->GetCategoryName() == FName(TEXT("Localized Location")))
				{
					LocalizedGroup = CategoryGroup;
					break;
				}
			}
			if (!LocalizedGroup)
			{
				if (FPlatformTime::Seconds() - State->Generation.StartTime > 30.0)
				{
					AddError(TEXT("The outliner never rebuilt a category group for the translated label."));
					return true;
				}
				return false;
			}
			TestFalse(TEXT("The translated category group label differs from hardcoded English"),
				LocalizedGroup->GetLabel().EqualTo(FText::FromString(TEXT("Location"))));

			LocalizedGroup->SetExpansion(false);
			FAnimGenOfflineEditorHelpers::SetCategoryGroupExpansionInOutliner(
				*Sequencer, State->Generation.Creation.MainActorBinding, FText::FromString(TEXT("Location")), true);
			TestFalse(TEXT("A hardcoded English label cannot expand a translated category group"), LocalizedGroup->IsExpanded());
			FAnimGenOfflineEditorHelpers::SetCategoryGroupExpansionInOutliner(
				*Sequencer, State->Generation.Creation.MainActorBinding, State->LocalizedGroupText, true);
			TestTrue(TEXT("The translated group text expands the category group"), LocalizedGroup->IsExpanded());
			FAnimGenOfflineEditorHelpers::SetCategoryGroupExpansionInOutliner(
				*Sequencer, State->Generation.Creation.MainActorBinding, State->LocalizedGroupText, false);
			TestFalse(TEXT("The translated group text collapses the category group"), LocalizedGroup->IsExpanded());
			return true;
		}));
	return true;
}

// 1. Create an isolated character with the deterministic regression generator and worker, with a managed rig keyed at frame 800 for BatchCoalesced, BatchCoalescedModeChange, PersistentControlRig, QueuedModeChange, CancelAfterDone, StaleInput and FailedBake.
// 2. Request generation, or for BatchCoalesced and BatchCoalescedModeChange a batch that a single request replaces, and wait for the worker to finish. QueuedModeChange and BatchCoalescedModeChange leave and enter rig editing again while the request is queued.
// 3. CancelAfterDone, ClearAfterDone, CancelAllAfterDone, StaleInput and DeletedSection discard the done result, and expect no finalize and an empty section. ClosedSequencer closes Sequencer and expects no finalize and an idle manager.
// 4. CancelAfterWorkerError cancels after a worker error and expects no finalize and no frame data. SupersededRequest requests twice after completion and expects only the replacement to finalize.
// 5. FailedBake and FailedBakePreservesPrevious give the section an invalid retargeter after the worker finishes and expect one failed finalize. FailedBake expects an empty section that stays outdated, FailedBakePreservesPrevious expects the earlier variation and its motion to remain.
// 6. Success and every other case that commits its result, apart from AsyncRetarget, expect three published frames, the first output sample and an up to date section. With a managed rig every case expects unchanged rig channels, defaults and key handles, and only PersistentControlRig and BatchCoalesced end in view mode.
// 7. GenerationUndoRedo undoes to empty frame data and no cache, then redoes to compressed output without inference. UndoRestoresOutdatedState undoes and redoes with edit tracking suppressed and again with it active, expecting undo to restore the empty outdated section and redo the up to date animation.
// 8. VariationsAndUndo commits two variations, switches to the second, collects the retired animation, and expects undo and redo to restore the variation and rebuild the cache without inference.
// 9. AsyncRetarget publishes 150 frames through background retargeting onto another mesh, repeats with 151 frames, and expects a new compressed animation and the release of the old one.
// 10. Export checks the batch export skip reasons, exports under /Temp and expects the middle frame root motion. The fixture shuts down the worker, closes the sequence, resets the undo history, unregisters the generator and restores Live Updates.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FAnimGenOfflineGenerationLifecycleTest, "Animation.AnimGenOffline.Core.Generation.Lifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FAnimGenOfflineGenerationLifecycleTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {TEXT("BatchCoalesced"), TEXT("BatchCoalescedModeChange"), TEXT("Success"), TEXT("PersistentControlRig"), TEXT("QueuedModeChange"), TEXT("GenerationUndoRedo"), TEXT("UndoRestoresOutdatedState"), TEXT("AsyncRetarget"), TEXT("CancelAfterWorkerError"), TEXT("CancelAfterDone"), TEXT("ClearAfterDone"),
		TEXT("CancelAllAfterDone"), TEXT("StaleInput"), TEXT("DeletedSection"), TEXT("ClosedSequencer"),
		TEXT("SupersededRequest"), TEXT("VariationsAndUndo"), TEXT("Export"), TEXT("FailedBake"), TEXT("FailedBakePreservesPrevious")};
	Commands = Names;
}

bool FAnimGenOfflineGenerationLifecycleTest::RunTest(const FString& Parameters)
{
	if (Parameters == TEXT("Export"))
	{
		AddExpectedMessage(TEXT("EnsureDependenciesAreLoaded: \\[ConditionalPostLoad Dependency\\] /Temp/AnimGenOfflineTests/RegressionExport\\.RegressionExport:AssetImportData"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	}

	using namespace UE::AnimGenOffline;
	using namespace Tests;
	if (Parameters == TEXT("CancelAfterWorkerError"))
	{
		AddExpectedMessagePlain(TEXT("Worker failed after cancellation was requested: Deterministic test worker error."), ELogVerbosity::Warning);
	}
	if (Parameters.StartsWith(TEXT("FailedBake")))
	{
		// Only the specific reason is expected, so a second generic error for the same failure fails the test.
		AddExpectedError(TEXT("does not accept 'SKM_Manny' on its source side."),
			EAutomationExpectedErrorFlags::Contains, 1);
	}
	const TSharedRef<FGenerationRegressionState> State = MakeShared<FGenerationRegressionState>();
	if (!State->Initialize(*this, Parameters.StartsWith(TEXT("BatchCoalesced")) || Parameters == TEXT("PersistentControlRig") || Parameters == TEXT("QueuedModeChange") || Parameters == TEXT("CancelAfterDone") || Parameters == TEXT("StaleInput") || Parameters == TEXT("FailedBake")))
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State, Parameters]()
		{
			if (FPlatformTime::Seconds() - State->StartTime > 60.0)
			{
				AddError(TEXT("Generation regression exceeded its 60 second deadline."));
				return true;
			}
			UAnimGenOfflineGeneratorSection* Section = State->Creation.GeneratorSection.Get();
			TSharedPtr<ISequencer> Sequencer = State->Sequence->GetSequencer();
			if (!Section || !Sequencer)
			{
				AddError(TEXT("Generation fixture lost its sequence."));
				return true;
			}
			if (State->Phase == 4 || State->Phase == 5)
			{
				// The editor arms nothing for a few frames after a suppression scope, which a cache restore opens too, so wait those out first.
				const FAnimGenOfflineGenerationManager* ModuleManager = FAnimGenOfflineModule::GetGenerationManager();
				if (ModuleManager != nullptr && ModuleManager->IsAutoGenerateSuppressed())
				{
					return false;
				}
				if (!TestTrue(TEXT("The editor mode that tracks edits is active"),
					GLevelEditorModeTools().IsModeActive(FAnimGenOfflineGeneratorEdMode::EM_AnimGenOfflineGenerator)))
				{
					return true;
				}
				if (State->Phase == 4)
				{
					State->Phase = 5;
					return !TestGenerationUndoRestoresState(*this, *Section, TEXT("With edit tracking"));
				}
				TestGenerationRedoRestoresState(*this, *Section, TEXT("With edit tracking"));
				return true;
			}
			if (State->Phase == 3)
			{
				const int32 NumTrackValueChangesBeforeCommit = State->NumTrackValueChanges;
				State->Manager.Tick();
				if (State->Manager.IsBusy())
				{
					return false;
				}

				TestTrue(TEXT("Retarget completion notifies Sequencer synchronously"),
					State->NumTrackValueChanges > NumTrackValueChangesBeforeCommit);

				UAnimSequence* AnimSequence = Section->GetAnimSequence();
				if (!TestNotNull(TEXT("Compressed animation remains available"), AnimSequence))
				{
					return true;
				}
				TestFalse(TEXT("Retarget completion returns current compression"), AnimSequence->IsCompressedDataOutOfDate());
				if (State->NumCompletedRetargetGenerations > 0)
				{
					TestTrue(TEXT("The animation published by the first retarget was recorded"),
						State->PreviousAnimationKey != FObjectKey());
					TestTrue(TEXT("Retarget completion swaps the animation object"),
						FObjectKey(AnimSequence) != State->PreviousAnimationKey);
				}

				FTransform FirstRootTransform;
				FTransform SecondRootTransform;
				constexpr int32 RootBoneIndex = 0;
				FAnimExtractContext FirstFrameContext(AnimSequence->GetTimeAtFrame(0));
				FAnimExtractContext SecondFrameContext(AnimSequence->GetTimeAtFrame(1));
				AnimSequence->GetBoneTransform(
					FirstRootTransform, FSkeletonPoseBoneIndex(RootBoneIndex), FirstFrameContext, false);
				AnimSequence->GetBoneTransform(
					SecondRootTransform, FSkeletonPoseBoneIndex(RootBoneIndex), SecondFrameContext, false);
				TestFalse(
					TEXT("Retarget completion immediately exposes compressed generated motion"),
					FirstRootTransform.Equals(SecondRootTransform));
				if (Parameters == TEXT("AsyncRetarget") && State->NumCompletedRetargetGenerations == 0)
				{
					++State->NumCompletedRetargetGenerations;
					State->PreviousAnimation = AnimSequence;
					State->PreviousAnimationKey = FObjectKey(AnimSequence);
					UAnimGenOfflineRegressionGenerator* Generator =
						CastChecked<UAnimGenOfflineRegressionGenerator>(Section->GetPoseGenerator());
					Generator->NumTestFrames = 151;
					State->Manager.RequestRegenerate(Section, Sequencer, false);
					State->Manager.Tick();
					TestTrue(TEXT("A repeated request starts after compression completes"), State->Manager.IsBusy());
					State->Phase = 1;
					return false;
				}

				TestEqual(TEXT("Repeated retarget generation replaces the frame data"),
					Section->GetFrameData().GetNumFrames(), 151);
				Sequencer->ForceEvaluate();
				CollectGarbage(RF_NoFlags);
				TestFalse(TEXT("Sequencer releases the superseded animation after evaluation"), State->PreviousAnimation.IsValid());
				TestNotNull(TEXT("Sequencer retains the replacement animation"), Section->GetAnimSequence());
				return true;
			}
			const bool bPreservePrevious = Parameters == TEXT("FailedBakePreservesPrevious");
			if (State->Phase == 0)
			{
				if (Parameters == TEXT("AsyncRetarget"))
				{
					USkeletalMesh* TargetMesh = LoadObject<USkeletalMesh>(
						nullptr,
						TestAssetPaths::UEFNMannequinMesh);
					AActor* MainActor = State->Creation.MainActor.Get();
					if (!TestNotNull(TEXT("Character actor exists"), MainActor))
					{
						return true;
					}
					USkeletalMeshComponent* SkeletalMeshComponent = MainActor->FindComponentByClass<USkeletalMeshComponent>();
					if (!TestNotNull(TEXT("Retarget target mesh"), TargetMesh) ||
						!TestNotNull(TEXT("Character skeletal mesh component"), SkeletalMeshComponent))
					{
						return true;
					}
					SkeletalMeshComponent->SetSkeletalMesh(TargetMesh);
				}
				UAnimGenOfflineRegressionGenerator* Generator = CastChecked<UAnimGenOfflineRegressionGenerator>(Section->GetPoseGenerator());
				Generator->WorkerMode = Parameters == TEXT("CancelAfterWorkerError") ? TEXT("error") : TEXT("success");
				Generator->NumTestFrames = Parameters == TEXT("AsyncRetarget") ? 150 : 3;
				Generator->NumTestVariations = Parameters == TEXT("VariationsAndUndo") ? 2 : 1;
				if (bPreservePrevious)
				{
					TArray<FAnimGenOfflineGeneratedVariation> ExistingVariations;
					FAnimGenOfflineGeneratedVariation& Existing = ExistingVariations.AddDefaulted_GetRef();
					Existing.FrameData = FAnimGenOfflineFrameData(3, {FName("root")}, FFrameRate(30, 1));
					for (int32 FrameIndex = 0; FrameIndex < 3; ++FrameIndex)
					{
						Existing.FrameData.SetBoneTransform(FrameIndex, 0, FTransform(FVector(99.0, 0.0, 0.0)));
					}
					Section->SetGeneratedVariations(MoveTemp(ExistingVariations), 0);
				}
				UMovieSceneControlRigParameterTrack* RigTrack = FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, Section->GetBindingGuid());
				if ((Parameters.StartsWith(TEXT("BatchCoalesced")) || Parameters == TEXT("PersistentControlRig") || Parameters == TEXT("QueuedModeChange")) &&
					!TestNotNull(TEXT("Managed rig is required for preservation"), RigTrack))
				{
					return true;
				}
				if (RigTrack)
				{
					if (!TestTrue(TEXT("Enter edit mode before authoring"), FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Section->GetBindingGuid(), true)))
					{
						return true;
					}
					Sequencer->SetLocalTimeDirectly(FFrameNumber(800));
					if (!TestTrue(TEXT("Author keys before generation"), FAnimGenOfflineEditorHelpers::KeyAllControlRigControls(*Sequencer, Section->GetBindingGuid(), FFrameNumber(800))))
					{
						return true;
					}
					Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
					Sequencer->ForceEvaluate();
					if (!TestTrue(TEXT("Managed rig track has a section to snapshot"), !RigTrack->GetAllSections().IsEmpty()))
					{
						return true;
					}
					UMovieSceneSection* RigSection = RigTrack->GetAllSections()[0];
					if (!TestNotNull(TEXT("Managed rig section exists"), RigSection))
					{
						return true;
					}
					bool bHasAuthoredKeys = false;
					for (FMovieSceneFloatChannel* Channel : RigSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>())
					{
						bHasAuthoredKeys |= Channel->GetData().GetTimes().Contains(FFrameNumber(800));
						State->SavedRigChannels.Add(*Channel);
						Channel->GetKeys(TRange<FFrameNumber>::All(), nullptr, &State->SavedRigKeyHandles.AddDefaulted_GetRef());
					}
					if (!TestTrue(TEXT("Preservation snapshot contains authored keys at frame 800"), bHasAuthoredKeys))
					{
						return true;
					}
				}
				if (Parameters.StartsWith(TEXT("BatchCoalesced")))
				{
					State->Manager.RequestGenerateBatch({Section}, Sequencer, 0, 0, 0,
						TRange<FFrameNumber>::Empty(), FPlatformTime::Seconds());
				}
				else
				{
					if (Parameters == TEXT("UndoRestoresOutdatedState"))
					{
						TestTrue(TEXT("A new section starts outdated"), Section->GetNeedsRegenerate());
					}
					State->Manager.RequestRegenerate(Section, Sequencer, bPreservePrevious || Parameters == TEXT("GenerationUndoRedo") || Parameters == TEXT("UndoRestoresOutdatedState") || Parameters == TEXT("PersistentControlRig") || Parameters == TEXT("QueuedModeChange"));
				}
				if (Parameters == TEXT("QueuedModeChange") || Parameters == TEXT("BatchCoalescedModeChange"))
				{
					FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Section->GetBindingGuid(), false);
					FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, Section->GetBindingGuid(), true);
				}
				if (Parameters.StartsWith(TEXT("BatchCoalesced")))
				{
					State->Manager.RequestRegenerate(Section, Sequencer, false);
				}
				State->Manager.Tick();
				State->Editor.Reset(CastChecked<UAnimGenOfflineRegressionEditor>(FAnimGenOfflineModule::GetOrCreatePoseGeneratorEditor(Section->GetPoseGenerator())));
				TestTrue(TEXT("Request starts"), State->Manager.IsBusy());
				State->Phase = 1;
				return false;
			}
			State->Worker->Poll();
			if (State->Worker->GetStatus() == FAnimGenOfflineWorkerProcess::EStatus::Running)
			{
				return false;
			}
			if (Parameters == TEXT("CancelAfterWorkerError"))
			{
				TestTrue(TEXT("Worker published an error"), State->Worker->GetStatus() == FAnimGenOfflineWorkerProcess::EStatus::Error);
				State->Manager.CancelActive();
				State->Manager.Tick();
				TestFalse(TEXT("Canceled error leaves the manager idle"), State->Manager.IsBusy());
				TestEqual(TEXT("Canceled error never finalizes"), State->Editor->NumFinalized, 0);
				TestFalse(TEXT("Canceled error commits no animation"), Section->GetFrameData().IsValid());
				return true;
			}
			if (!TestTrue(TEXT("Fake worker published success"), State->Worker->GetStatus() == FAnimGenOfflineWorkerProcess::EStatus::Done))
			{
				return true;
			}
			if (State->Phase == 1)
			{
				if (Parameters == TEXT("CancelAfterDone"))
				{
					State->Manager.CancelActive();
				}
				else if (Parameters == TEXT("ClearAfterDone"))
				{
					State->Manager.CancelRequestsFor(Section);
					FAnimGenOfflineEditorHelpers::ClearAnimation(*Section);
				}
				else if (Parameters == TEXT("CancelAllAfterDone"))
				{
					State->Manager.CancelAll();
				}
				else if (Parameters == TEXT("StaleInput"))
				{
					Section->SetNeedsRegenerate(true);
				}
				else if (Parameters == TEXT("DeletedSection"))
				{
					UMovieSceneTrack* OwningTrack = Section->GetTypedOuter<UMovieSceneTrack>();
					if (!TestNotNull(TEXT("Generated Animation track owns the section"), OwningTrack))
					{
						return true;
					}
					OwningTrack->RemoveSection(*Section);
				}
				else if (Parameters == TEXT("ClosedSequencer"))
				{
					UAnimGenOfflineRegressionGenerator* Generator = CastChecked<UAnimGenOfflineRegressionGenerator>(Section->GetPoseGenerator());
					State->Sequence->Close();
					Sequencer.Reset();
					State->Manager.Tick();
					TestEqual(TEXT("Closing Sequencer discards the result"), Generator->NumFinalized, 0);
					TestFalse(TEXT("Closed Sequencer cannot keep the manager busy"), State->Manager.IsBusy());
					return true;
				}
				else if (Parameters == TEXT("SupersededRequest"))
				{
					State->Manager.RequestRegenerate(Section, Sequencer, false);
					State->Manager.RequestRegenerate(Section, Sequencer, false);
					State->Manager.Tick();
					TestEqual(TEXT("Superseded result was never finalized"), CastChecked<UAnimGenOfflineRegressionGenerator>(Section->GetPoseGenerator())->NumFinalized, 0);
					TestTrue(TEXT("One replacement is running"), State->Manager.IsBusy());
					State->Phase = 2;
					return false;
				}
				else if (Parameters.StartsWith(TEXT("FailedBake")))
				{
					Section->GetRetargeter() = NewObject<UIKRetargeter>();
				}
			}
			State->Manager.Tick();
			if (Parameters == TEXT("AsyncRetarget"))
			{
				TestTrue(TEXT("Retarget work remains active after the inference tick returns"), State->Manager.IsBusy());
				State->Phase = 3;
				return false;
			}
			TestFalse(TEXT("Manager settles after terminal result"), State->Manager.IsBusy());
			if (!State->SavedRigChannels.IsEmpty())
			{
				UMovieSceneControlRigParameterTrack* RigTrack = FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, Section->GetBindingGuid());
				if (!TestNotNull(TEXT("The managed rig track survives generation"), RigTrack) ||
					!TestTrue(TEXT("The managed rig track keeps a section"), !RigTrack->GetAllSections().IsEmpty()))
				{
					return true;
				}
				UMovieSceneSection* PreservedRigSection = RigTrack->GetAllSections()[0];
				if (!TestNotNull(TEXT("The managed rig section survives generation"), PreservedRigSection))
				{
					return true;
				}
				const TArrayView<FMovieSceneFloatChannel*> Channels = PreservedRigSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
				TestEqual(TEXT("Generation preserves rig channel count"), Channels.Num(), State->SavedRigChannels.Num());
				for (int32 ChannelIndex = 0; ChannelIndex < FMath::Min(Channels.Num(), State->SavedRigChannels.Num()); ++ChannelIndex)
				{
					const FMovieSceneFloatChannel& Before = State->SavedRigChannels[ChannelIndex];
					FMovieSceneFloatChannel& After = *Channels[ChannelIndex];
					const TMovieSceneChannelData<const FMovieSceneFloatValue> BeforeData = Before.GetData();
					const TMovieSceneChannelData<FMovieSceneFloatValue> AfterData = After.GetData();
					bool bPreserved = Before.GetDefault() == After.GetDefault() && Before.GetNumKeys() == After.GetNumKeys();
					for (int32 KeyIndex = 0; bPreserved && KeyIndex < Before.GetNumKeys(); ++KeyIndex)
					{
						bPreserved = BeforeData.GetTimes()[KeyIndex] == AfterData.GetTimes()[KeyIndex] &&
							FMovieSceneFloatValue::StaticStruct()->CompareScriptStruct(&BeforeData.GetValues()[KeyIndex], &AfterData.GetValues()[KeyIndex], 0);
					}
					TArray<FKeyHandle> Handles;
					After.GetKeys(TRange<FFrameNumber>::All(), nullptr, &Handles);
					bPreserved &= State->SavedRigKeyHandles[ChannelIndex] == Handles;
					if (!bPreserved)
					{
						AddError(FString::Printf(TEXT("Generation changed authored data in channel %d: keys %d -> %d, default %f -> %f, first value %f -> %f"), ChannelIndex,
							Before.GetNumKeys(), After.GetNumKeys(), Before.GetDefault().Get(0.0f), After.GetDefault().Get(0.0f),
							Before.GetNumKeys() ? BeforeData.GetValues()[0].Value : 0.0f, After.GetNumKeys() ? AfterData.GetValues()[0].Value : 0.0f));
						break;
					}
				}
				TestEqual(TEXT("Only successful explicit generation enters view mode"), RigTrack->IsEvalDisabled(), Parameters == TEXT("PersistentControlRig") || Parameters == TEXT("BatchCoalesced"));
			}

			const bool bDiscarded = Parameters.StartsWith(TEXT("Cancel")) || Parameters == TEXT("ClearAfterDone") || Parameters == TEXT("StaleInput") || Parameters == TEXT("DeletedSection");
			TestEqual(TEXT("Only accepted results reach finalize"), CastChecked<UAnimGenOfflineRegressionGenerator>(Section->GetPoseGenerator())->NumFinalized, bDiscarded ? 0 : Parameters == TEXT("VariationsAndUndo") ? 2 : 1);
			if (bPreservePrevious)
			{
				TestEqual(TEXT("Preparation failure preserves the previous variation"), Section->GetNumGeneratedVariations(), 1);
				if (TestTrue(TEXT("Preparation failure preserves valid frame data"), Section->GetFrameData().IsValid()))
				{
					TestEqual(TEXT("Preparation failure preserves previous motion"), Section->GetFrameData().GetTransformForBone(0, 0).GetLocation().X, 99.0);
				}
				return true;
			}
			if (bDiscarded || Parameters.StartsWith(TEXT("FailedBake")))
			{
				TestEqual(TEXT("A discarded request leaves the section at its initial variation count of zero"), Section->GetNumGeneratedVariations(), 0);
				TestFalse(TEXT("A discarded request leaves the section's initially empty frame data"), Section->GetFrameData().IsValid());
				if (Parameters.StartsWith(TEXT("FailedBake")))
				{
					TestTrue(TEXT("A failed bake remains eligible for regeneration"), Section->GetNeedsRegenerate());
				}
				return true;
			}
			TestTrue(TEXT("Successful generation contains frame data"), Section->GetFrameData().IsValid());
			TestEqual(TEXT("Frame count"), Section->GetFrameData().GetNumFrames(), 3);
			TestEqual(TEXT("First output sample reached the section"), Section->GetFrameData().GetTransformForBone(0, 0).GetLocation().X, 1.0);
			TestFalse(TEXT("Successful generation clears outdated state"), Section->GetNeedsRegenerate());
			if (Parameters == TEXT("UndoRestoresOutdatedState"))
			{
				// The fixture suppresses the edit tracking of the editor, as the frames right after a generation do.
				// The second round pops that suppression so the undo listeners of the editor run as for a user.
				Sequencer->SetPlaybackStatus(EMovieScenePlayerStatus::Stopped);
				if (TestGenerationUndoRestoresState(*this, *Section, TEXT("With suppressed edit tracking")))
				{
					TestGenerationRedoRestoresState(*this, *Section, TEXT("With suppressed edit tracking"));
				}
				FAnimGenOfflineGenerationManager* ModuleManager = FAnimGenOfflineModule::GetGenerationManager();
				if (State->bSuppressed && ModuleManager != nullptr)
				{
					ModuleManager->PopAutoGenerateSuppression();
					State->bSuppressed = false;
				}
				State->Phase = 4;
				return false;
			}
			if (Parameters == TEXT("VariationsAndUndo"))
			{
				TestEqual(TEXT("Both variations committed"), Section->GetNumGeneratedVariations(), 2);
				TWeakObjectPtr<UAnimSequence> RetiredAnimation = Section->GetAnimSequence();
				FAnimGenOfflineEditorHelpers::SetActiveVariation(*Sequencer, *Section, 1);
				TestEqual(TEXT("Second variation selection"), Section->GetActiveVariationIndex(), 1);
				TestEqual(TEXT("Second variation's data"), Section->GetFrameData().GetTransformForBone(0, 0).GetLocation().X, 4.0);
				Sequencer->ForceEvaluate();
				CollectGarbage(RF_NoFlags, true);
				TestNull(TEXT("Old animation is destroyed while its undo transaction remains"), RetiredAnimation.GetEvenIfUnreachable());

				// Returns MAX_dbl while no animation is published, so the callers' comparisons fail on a missing cache.
				const auto SamplePublishedRoot = [Section]()
				{
					UAnimSequence* PublishedAnimation = Section->GetAnimSequence();
					if (!PublishedAnimation)
					{
						return MAX_dbl;
					}
					FTransform RootTransform;
					FAnimExtractContext ExtractContext(0.0);
					PublishedAnimation->GetBoneTransform(RootTransform, FSkeletonPoseBoneIndex(0), ExtractContext, false);
					return RootTransform.GetLocation().X;
				};
				TestTrue(TEXT("Variation switch can be undone after full purge"), FAnimGenOfflineTargetPoseKeyingDriver::Undo());
				TestEqual(TEXT("Undo restores selected variation"), Section->GetActiveVariationIndex(), 0);
				TestEqual(TEXT("Undo restores source animation data after full purge"),
					Section->GetFrameData().GetTransformForBone(0, 0).GetLocation().X, 1.0);
				AddInfo(FString::Printf(TEXT("After Undo before rebake: source root %.1f, published root %.1f."),
					Section->GetFrameData().GetTransformForBone(0, 0).GetLocation().X, SamplePublishedRoot()));
				RetiredAnimation = Section->GetAnimSequence();
				FAnimGenOfflineAnimationCacheManager* CacheManager = FAnimGenOfflineModule::GetAnimationCacheManager();
				const int32 NumFinalizedBeforeRestore = State->Editor->NumFinalized;
				TestTrue(TEXT("Undo queues automatic cache restoration"), CacheManager->IsRestorePending(Section));
				CacheManager->Tick();
				TestFalse(TEXT("The maintenance tick completes undo restoration"), CacheManager->IsRestorePending(Section));
				TestEqual(TEXT("Undo restoration does not run inference"), State->Editor->NumFinalized, NumFinalizedBeforeRestore);
				CollectGarbage(RF_NoFlags, true);
				TestNull(TEXT("Undo rebake releases the superseded animation"), RetiredAnimation.GetEvenIfUnreachable());
				TestTrue(TEXT("Undo rebake restores compressed motion"), FMath::IsNearlyEqual(SamplePublishedRoot(), 1.0));

				TestTrue(TEXT("Cache rebuilding preserves the redo transaction"), GEditor->RedoTransaction());
				TestEqual(TEXT("Redo restores selected variation"), Section->GetActiveVariationIndex(), 1);
				TestEqual(TEXT("Redo restores source animation data after full purge"),
					Section->GetFrameData().GetTransformForBone(0, 0).GetLocation().X, 4.0);
				AddInfo(FString::Printf(TEXT("After Redo before rebake: source root %.1f, published root %.1f."),
					Section->GetFrameData().GetTransformForBone(0, 0).GetLocation().X, SamplePublishedRoot()));
				TestTrue(TEXT("Redo queues automatic cache restoration"), CacheManager->IsRestorePending(Section));
				CacheManager->Tick();
				TestFalse(TEXT("The maintenance tick completes redo restoration"), CacheManager->IsRestorePending(Section));
				TestEqual(TEXT("Redo restoration does not run inference"), State->Editor->NumFinalized, NumFinalizedBeforeRestore);
				TestTrue(TEXT("Redo rebake restores compressed motion"), FMath::IsNearlyEqual(SamplePublishedRoot(), 4.0));
			}
			if (Parameters == TEXT("GenerationUndoRedo"))
			{
				Sequencer->SetPlaybackStatus(EMovieScenePlayerStatus::Stopped);
				FAnimGenOfflineAnimationCacheManager* CacheManager = FAnimGenOfflineModule::GetAnimationCacheManager();
				const int32 NumFinalizedBeforeRestore = State->Editor->NumFinalized;
				TestTrue(TEXT("Generation can be undone"), GEditor->UndoTransaction());
				CacheManager->Tick();
				TestFalse(TEXT("Undo restores empty frame data"), Section->GetFrameData().IsValid());
				TestNull(TEXT("Undo of first generation clears the published cache"), Section->GetAnimSequence());
				TestTrue(TEXT("Clearing the cache preserves redo"), GEditor->RedoTransaction());
				CacheManager->Tick();
				TestTrue(TEXT("Redo restores generated frame data"), Section->GetFrameData().IsValid());
				if (TestNotNull(TEXT("Redo automatically rebuilds the published cache"), Section->GetAnimSequence()))
				{
					TestFalse(TEXT("Redo publishes compressed animation"), Section->GetAnimSequence()->IsCompressedDataOutOfDate());
				}
				TestEqual(TEXT("Generation undo and redo do not rerun inference"), State->Editor->NumFinalized, NumFinalizedBeforeRestore);
			}
			if (Parameters == TEXT("Export"))
			{
				const FString ExportPath = TEXT("/Temp/AnimGenOfflineTests/RegressionExport.RegressionExport");
				TestTrue(TEXT("A generated section without an output asset is skipped for that reason"),
					FAnimGenOfflineEditorHelpers::GetBatchExportSkipReason(*Section) == EAnimGenOfflineBatchExportSkipReason::NoOutputAsset);
				Section->SetExportOutputAssetPath(FSoftObjectPath(ExportPath));
				TestTrue(TEXT("A section with an output asset is batch exported"),
					FAnimGenOfflineEditorHelpers::GetBatchExportSkipReason(*Section) == EAnimGenOfflineBatchExportSkipReason::None);
				Section->SetIncludeInBatchExport(false);
				TestTrue(TEXT("An excluded section is skipped as excluded"),
					FAnimGenOfflineEditorHelpers::GetBatchExportSkipReason(*Section) == EAnimGenOfflineBatchExportSkipReason::ExcludedFromBatchExport);
				Section->SetIncludeInBatchExport(true);
				Section->SetStartAtOrigin(false);
				if (TestTrue(TEXT("Animation export succeeds"), FAnimGenOfflineEditorHelpers::ExportAnimationSequence(*Section)))
				{
					UAnimSequence* Exported = FindObject<UAnimSequence>(nullptr, *ExportPath);
					if (TestNotNull(TEXT("Export created the requested animation"), Exported))
					{
						TestFalse(TEXT("Export returns current compressed data"), Exported->IsCompressedDataOutOfDate());
						FAnimGenOfflineFrameData Imported;
						Imported.InitFromAnimSequence(Exported, FFrameRate(30, 1));
						TestTrue(TEXT("Exported animation can be sampled"), Imported.IsValid());
						if (Imported.IsValid())
						{
							TestTrue(TEXT("Export preserves middle-frame root motion"), Imported.GetTransformForBone(1, 0).GetLocation().Equals(FVector(2, 0, 0), 0.01));
						}
						Exported->ClearFlags(RF_Public | RF_Standalone);
						Exported->GetPackage()->SetDirtyFlag(false);
					}
				}
			}
			return true;
		}));
	return true;
}

// Validate deterministic worker output, cancellation, crash recovery, and warm reuse with a 60 second deadline.
// Verify pool shutdown and relaunch return exact frame and variation counts without stale output bytes.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FAnimGenOfflineWorkerProtocolTest, "Animation.AnimGenOffline.Core.Worker.Protocol",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FAnimGenOfflineWorkerProtocolTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {TEXT("success"), TEXT("bad_names"), TEXT("bad_frames"), TEXT("stale_frames"), TEXT("zero_frames"),
		TEXT("bad_variations"), TEXT("bad_json"), TEXT("crash"), TEXT("cancel")};
	Commands = Names;
}

bool FAnimGenOfflineWorkerProtocolTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	FAnimGenOfflineWorkerLaunchConfig Config;
	const UAnimGenOfflineRegressionEditor* Editor = GetDefault<UAnimGenOfflineRegressionEditor>();
	Editor->GetInferenceWorkerConfig(Config.WorkerScriptPath, Config.ExtraPythonPaths);
	TestEqual(TEXT("Worker initialization has a distinct phase"),
		Editor->GetGenerationPhaseText(FAnimGenOfflineWorkerProcess::InitializingStatusCode).ToString(),
		FString(TEXT("Initializing...")));
	const TSharedRef<FAnimGenOfflineWorkerPool> WorkerPool = MakeShared<FAnimGenOfflineWorkerPool>();
	FAnimGenOfflineWorkerProcess* Worker = WorkerPool->FindOrAddWorker(Config);
	if (!Worker)
	{
		AddError(TEXT("Worker pool could not create the deterministic worker."));
		return false;
	}
	FAnimGenOfflineInferenceInput Input;
	Input.NumFramesToGenerate = 3;
	Input.ModelFrameRate = 30;
	Input.NumVariations = 2;
	Input.MovementSource = EAnimGenOfflineMovementSource::GeneratedAnimation;
	Input.StringParams.Add(TEXT("test_mode"), Parameters);
	if (Parameters != TEXT("success") && Parameters != TEXT("cancel"))
	{
		AddExpectedError(TEXT("FAnimGenOfflineWorkerProcess -"), EAutomationExpectedErrorFlags::Contains, 1);
	}
	if (!TestTrue(TEXT("Worker starts"), Worker->Submit(Config, Input)))
	{
		return false;
	}
	TestEqual(TEXT("Cold worker reports initialization"),
		Worker->GetStatusCode(), FAnimGenOfflineWorkerProcess::InitializingStatusCode);
	if (Parameters == TEXT("cancel"))
	{
		Worker->Cancel();
	}
	const double StartTime = FPlatformTime::Seconds();
	const TSharedRef<int32> Phase = MakeShared<int32>(0);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, WorkerPool, Worker, Config, Parameters, StartTime, Phase]()
		{
			Worker->Poll();
			if (FPlatformTime::Seconds() - StartTime > 60.0)
			{
				AddError(TEXT("Worker protocol test timed out."));
				Worker->Shutdown();
				return true;
			}
			if (Worker->GetStatus() == FAnimGenOfflineWorkerProcess::EStatus::Running)
			{
				return false;
			}
			if (*Phase == 0)
			{
				TestNotEqual(TEXT("Worker leaves initialization after startup"),
					Worker->GetStatusCode(), FAnimGenOfflineWorkerProcess::InitializingStatusCode);
				if (Parameters == TEXT("crash"))
				{
					TestTrue(TEXT("Process death is detected"), Worker->GetStatus() == FAnimGenOfflineWorkerProcess::EStatus::Error);
				}
				else if (Parameters == TEXT("cancel"))
				{
					TestTrue(TEXT("Cooperative cancellation completes"), Worker->GetStatus() == FAnimGenOfflineWorkerProcess::EStatus::Cancelled);
				}
				else
				{
					FAnimGenOfflineInferenceOutput Output;
					const bool bReadOutput = Worker->ReadOutput(Output);
					TestEqual(TEXT("Only valid output is accepted"), bReadOutput, Parameters == TEXT("success"));
					if (Parameters == TEXT("success") && bReadOutput)
					{
						TestEqual(TEXT("Both variation blocks are read"), Output.PositionValues.Num(), 18);
						const FAnimGenOfflineInferenceOutput SecondVariation = Output.MakeVariationOutput(1);
						if (TestEqual(TEXT("Second variation contains all positions"), SecondVariation.PositionValues.Num(), 9))
						{
							TestEqual(TEXT("Second variation starts at correct offset"), SecondVariation.PositionValues[0], 4.0f);
						}
					}
				}
				Worker->Acknowledge();
				if (Parameters == TEXT("success"))
				{
					WorkerPool->ShutdownAll();
					WorkerPool->ShutdownAll();
					TestTrue(TEXT("Pool shutdown preserves reusable worker addresses"), WorkerPool->FindOrAddWorker(Config) == Worker);
					TestEqual(TEXT("Pool shutdown releases worker shared memory"), Worker->GetStatus(), FAnimGenOfflineWorkerProcess::EStatus::Idle);
				}
				FAnimGenOfflineInferenceInput Next;
				Next.NumFramesToGenerate = 1;
				Next.ModelFrameRate = 30;
				Next.MovementSource = EAnimGenOfflineMovementSource::GeneratedAnimation;
				Next.StringParams.Add(TEXT("test_mode"), TEXT("success"));
				if (!TestTrue(TEXT("Worker can serve a smaller subsequent request"), Worker->Submit(Config, Next)))
				{
					return true;
				}
				TestEqual(TEXT("Only a relaunched worker reports initialization"),
					Worker->GetStatusCode() == FAnimGenOfflineWorkerProcess::InitializingStatusCode,
					Parameters == TEXT("crash") || Parameters == TEXT("success"));
				*Phase = 1;
				return false;
			}
			FAnimGenOfflineInferenceOutput Output;
			if (TestTrue(TEXT("Subsequent output is valid"), Worker->ReadOutput(Output)))
			{
				TestEqual(TEXT("No stale frames returned"), Output.NumFrames, 1);
				TestEqual(TEXT("No stale variation bytes returned"), Output.PositionValues.Num(), 3);
			}
			Worker->Acknowledge();
			Worker->Shutdown();
			return true;
		}));
	return true;
}

// 1. Start the deterministic worker in a private worker pool and wait for its successful result.
// 2. Simulate a slow process exit and shut the worker down, then expect it exiting with no model, no shared memory and no status phase.
// 3. Submit again and expect the request to join the exiting process, relaunch it and report initialization.
// 4. After the second result simulate the slow exit again and expect polling alone to reap the process and leave the worker idle.
// 5. Shut the worker down. The private pool goes with the latent command.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineWorkerSlowExitTest, "Animation.AnimGenOffline.Core.Worker.SlowExit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineWorkerSlowExitTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	FAnimGenOfflineWorkerLaunchConfig Config;
	GetDefault<UAnimGenOfflineRegressionEditor>()->GetInferenceWorkerConfig(Config.WorkerScriptPath, Config.ExtraPythonPaths);
	const TSharedRef<FAnimGenOfflineWorkerPool> WorkerPool = MakeShared<FAnimGenOfflineWorkerPool>();
	FAnimGenOfflineWorkerProcess* Worker = WorkerPool->FindOrAddWorker(Config);
	if (!Worker)
	{
		AddError(TEXT("Worker pool could not create the deterministic worker."));
		return false;
	}
	FAnimGenOfflineInferenceInput Input;
	Input.NumFramesToGenerate = 1;
	Input.ModelFrameRate = 30;
	Input.MovementSource = EAnimGenOfflineMovementSource::GeneratedAnimation;
	Input.StringParams.Add(TEXT("test_mode"), TEXT("success"));
	if (!TestTrue(TEXT("Worker starts"), Worker->Submit(Config, Input)))
	{
		return false;
	}
	const double StartTime = FPlatformTime::Seconds();
	const TSharedRef<int32> Phase = MakeShared<int32>(0);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, WorkerPool, Worker, Config, Input, StartTime, Phase]()
		{
			Worker->Poll();
			if (FPlatformTime::Seconds() - StartTime > 60.0)
			{
				AddError(TEXT("Worker slow exit test timed out."));
				Worker->Shutdown();
				return true;
			}
			if (Worker->GetStatus() == FAnimGenOfflineWorkerProcess::EStatus::Running)
			{
				return false;
			}
			if (*Phase == 2)
			{
				// The worker was only asked to exit, so nothing but this poll can have reaped it.
				if (Worker->IsExitPendingForTest())
				{
					return false;
				}
				TestEqual(TEXT("A reaped worker stays idle"), Worker->GetStatus(), FAnimGenOfflineWorkerProcess::EStatus::Idle);
				Worker->Shutdown();
				return true;
			}

			FAnimGenOfflineInferenceOutput Output;
			TestTrue(TEXT("Worker output is valid"), Worker->ReadOutput(Output));

			// The finished result stays unacknowledged, so only released shared memory can make the status read idle.
			Worker->SimulateSlowExitForTest();
			Worker->Shutdown();
			TestTrue(TEXT("The worker is left exiting"), Worker->IsExitPendingForTest());
			TestTrue(TEXT("An exiting worker says that it is exiting"), Worker->IsExiting());
			TestTrue(TEXT("An exiting worker holds no model"), Worker->GetModelState() == FAnimGenOfflineWorkerProcess::EModelState::NotLoaded);
			TestEqual(TEXT("An exiting worker holds no shared memory"), Worker->GetStatus(), FAnimGenOfflineWorkerProcess::EStatus::Idle);
			TestEqual(TEXT("An exiting worker reports no phase"), Worker->GetStatusCode(), 0);
			if (*Phase == 0)
			{
				if (!TestTrue(TEXT("A request joins the exiting worker and relaunches"), Worker->Submit(Config, Input)))
				{
					return true;
				}
				TestFalse(TEXT("The joined worker is no longer exiting"), Worker->IsExitPendingForTest());
				TestFalse(TEXT("The joined worker does not say that it is exiting"), Worker->IsExiting());
				TestEqual(TEXT("The relaunched worker reports initialization"),
					Worker->GetStatusCode(), FAnimGenOfflineWorkerProcess::InitializingStatusCode);
			}
			++(*Phase);
			return false;
		}));
	return true;
}


namespace UE::AnimGenOffline::Tests
{
	static int32 CountVisibleNotificationProgressBars(const TSharedRef<SWidget>& Widget);

	static void FindNotificationProgressBars(const TSharedRef<SWidget>& Widget, TArray<TSharedRef<SProgressBar>>& OutProgressBars)
	{
		if (Widget->GetType() == FName("SProgressBar"))
		{
			OutProgressBars.Add(StaticCastSharedRef<SProgressBar>(Widget));
			return;
		}
		if (FChildren* Children = Widget->GetChildren())
		{
			for (int32 ChildIndex = 0; ChildIndex < Children->Num(); ++ChildIndex)
			{
				FindNotificationProgressBars(Children->GetChildAt(ChildIndex), OutProgressBars);
			}
		}
	}

	static float MeasureProgressBarFill(const TSharedRef<SProgressBar>& ProgressBar)
	{
		static const FSlateColorBrush FillBrush(FLinearColor::White);
		static const FSlateNoResource BackgroundBrush;
		const FVector2f BarSize(320.0f, 6.0f);
		const TSharedRef<SWindow> Window = SNew(SWindow).ClientSize(BarSize);
		ProgressBar->SetFillImage(&FillBrush);
		ProgressBar->SetBackgroundImage(&BackgroundBrush);
		ProgressBar->SetBarFillStyle(EProgressBarFillStyle::Scale);
		FHittestGrid HitTestGrid;
		HitTestGrid.SetHittestArea(FVector2f::ZeroVector, BarSize);
		const FPaintArgs PaintArgs(nullptr, HitTestGrid, FVector2f::ZeroVector, 0.0, 0.0f);
		const FGeometry Geometry = FGeometry::MakeRoot(BarSize, FSlateLayoutTransform());
		FSlateWindowElementList DrawElements(Window);
		ProgressBar->SlatePrepass(1.0f);
		ProgressBar->Paint(PaintArgs, Geometry, FSlateRect(0.0f, 0.0f, BarSize.X, BarSize.Y),
			DrawElements, 0, FWidgetStyle(), true);
		const FSlateDrawElementArray<FSlateBoxElement>& Boxes =
			DrawElements.GetUncachedDrawElements().Get<static_cast<uint8>(EElementType::ET_Box)>();
		if (Boxes.IsEmpty())
		{
			return 0.0f;
		}
		return Boxes.Last().GetLocalSize().X / BarSize.X;
	}
}

// Exercise accounting for duplicate, superseded, canceled, and successful jobs, plus suppression grace.
// Verify the notification paints both progress bars at full width on successful completion.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineBatchAccountingTest, "Animation.AnimGenOffline.Core.Generation.BatchAccounting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineBatchAccountingTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;
	TStrongObjectPtr<UAnimGenOfflineGeneratorSection> Section(NewObject<UAnimGenOfflineGeneratorSection>());
	Section->SetPoseGenerator(NewObject<UAnimGenOfflineRegressionGenerator>(Section.Get()), false);
	FAnimGenOfflineGenerationManager Manager;
	FSlateNotificationManager& Notifications = FSlateNotificationManager::Get();
	const bool bAllowedNotifications = Notifications.AreNotificationsAllowed();
	Notifications.SetAllowNotifications(true);
	ON_SCOPE_EXIT
	{
		Manager.Shutdown();
		Notifications.SetAllowNotifications(bAllowedNotifications);
	};
	Manager.PushAutoGenerateSuppression();
	Manager.PushAutoGenerateSuppression();
	Manager.PopAutoGenerateSuppression();
	TestTrue(TEXT("A nested suppression scope still reports a generated-data change"), Manager.IsChangingGeneratedData());
	Manager.PopAutoGenerateSuppression();
	TestFalse(TEXT("Closing every suppression scope ends the generated-data change"), Manager.IsChangingGeneratedData());
	TestTrue(TEXT("Automatic regeneration still observes refresh grace"), Manager.IsAutoGenerateSuppressed());

	// Unbalanced pops must not drive the count negative, or the next real scope would not register at all.
	Manager.PopAutoGenerateSuppression();
	Manager.PopAutoGenerateSuppression();
	TestFalse(TEXT("Surplus pops leave no generated-data change"), Manager.IsChangingGeneratedData());
	Manager.PushAutoGenerateSuppression();
	TestTrue(TEXT("A scope after surplus pops still reports a generated-data change"), Manager.IsChangingGeneratedData());
	Manager.PopAutoGenerateSuppression();
	TStrongObjectPtr<UAnimGenOfflineGeneratorSection> BlockedSection(NewObject<UAnimGenOfflineGeneratorSection>());
	UAnimGenOfflineRegressionGenerator* BlockedGenerator = NewObject<UAnimGenOfflineRegressionGenerator>(BlockedSection.Get());
	BlockedGenerator->bTestWarning = true;
	BlockedGenerator->bBlockGeneration = true;
	BlockedSection->SetPoseGenerator(BlockedGenerator, false);
	Manager.RequestGenerateBatch({BlockedSection.Get(), Section.Get(), Section.Get()}, {}, 0, 0, 0,
		TRange<FFrameNumber>::Empty(), FPlatformTime::Seconds());
	if (!TestEqual(TEXT("Duplicate batch inputs queue once"), Manager.PendingQueue.Num(), 1))
	{
		return false;
	}
	const TSharedPtr<FAnimGenOfflineGenerationManager::FBatchState> FirstBatch = Manager.PendingQueue[0].Batch;
	if (!FirstBatch || !FirstBatch->ProgressNotification)
	{
		AddError(TEXT("The first batch needs a progress notification."));
		return false;
	}
	const TSharedPtr<SNotificationItem> FirstNotification = FirstBatch->ProgressNotification;
	TestEqual(TEXT("Duplicate batch inputs count once"), FirstBatch->NumTotal, 1);
	Manager.RequestRegenerate(Section.Get(), {}, false);
	TestTrue(TEXT("Coalesced edit preserves batch membership"), Manager.PendingQueue[0].Batch == FirstBatch);
	Manager.RequestGenerateBatch({Section.Get()}, {}, 0, 0, 0,
		TRange<FFrameNumber>::Empty(), FPlatformTime::Seconds());
	TestEqual(TEXT("Superseded batch has no remaining jobs"), FirstBatch->NumRemaining, 0);
	TestEqual(TEXT("Superseded job is removed from old total"), FirstBatch->NumTotal, 0);
	TestEqual(TEXT("Superseded generation does not show successful completion"), FirstNotification->GetCompletionState(), SNotificationItem::CS_None);
	const TSharedPtr<FAnimGenOfflineGenerationManager::FBatchState> SecondBatch = Manager.PendingQueue[0].Batch;
	if (!SecondBatch || !SecondBatch->ProgressNotification)
	{
		AddError(TEXT("The second batch needs a progress notification."));
		return false;
	}
	const TSharedPtr<SNotificationItem> SecondNotification = SecondBatch->ProgressNotification;
	Manager.CancelRequestsFor(Section.Get());
	TestEqual(TEXT("Cancellation closes new batch once"), SecondBatch->NumRemaining, 0);
	Manager.CancelRequestsFor(Section.Get());
	TestEqual(TEXT("Repeated cancellation cannot double count"), SecondBatch->NumRemaining, 0);
	TestFalse(TEXT("Canceled batch leaves manager idle"), Manager.IsBusy());
	TestEqual(TEXT("Canceled generation does not show successful completion"), SecondNotification->GetCompletionState(), SNotificationItem::CS_None);
	for (int32 NumJobs = 1; NumJobs <= 2; ++NumJobs)
	{
		Manager.RequestGenerateBatch({Section.Get()}, {}, NumJobs - 1, NumJobs - 1, 0,
			TRange<FFrameNumber>::Empty(), FPlatformTime::Seconds());
		if (Manager.PendingQueue.Num() != 1)
		{
			AddError(TEXT("The completion test needs one remaining job."));
			return false;
		}
		const TSharedPtr<FAnimGenOfflineGenerationManager::FBatchState> CompletedBatch = Manager.PendingQueue[0].Batch;
		if (!CompletedBatch)
		{
			AddError(TEXT("The queued job needs a batch."));
			return false;
		}
		const TSharedPtr<SNotificationItem> CompletionNotification = CompletedBatch->ProgressNotification;
		if (!CompletionNotification)
		{
			AddError(TEXT("The completing batch needs a progress notification."));
			return false;
		}
		TArray<TSharedRef<SProgressBar>> ProgressBars;
		ProgressBars.Reserve(2);
		FindNotificationProgressBars(CompletionNotification.ToSharedRef(), ProgressBars);
		TestEqual(TEXT("The batch notification owns total and current progress bars"), ProgressBars.Num(), 2);
		const float LastReportedProgress = NumJobs == 1 ? 0.8f : 0.97f;
		for (const TSharedRef<SProgressBar>& ProgressBar : ProgressBars)
		{
			ProgressBar->SetPercent(0.0f);
			TestEqual(TEXT("An empty progress bar has no painted fill"), MeasureProgressBarFill(ProgressBar), 0.0f);
			ProgressBar->SetPercent(LastReportedProgress);
			TestEqual(TEXT("The bar paints its last reported progress before completion"),
				MeasureProgressBarFill(ProgressBar), LastReportedProgress);
		}
		if (ProgressBars.Num() != 2)
		{
			return false;
		}
		const TSharedPtr<SWidget> CurrentProgressContainer = ProgressBars.Last()->GetParentWidget();
		if (!CurrentProgressContainer)
		{
			AddError(TEXT("The current progress bar needs its visibility container."));
			return false;
		}
		CurrentProgressContainer->SetVisibility(EVisibility::Collapsed);
		TestEqual(TEXT("Initialization hides the current progress bar"),
			CountVisibleNotificationProgressBars(CompletionNotification.ToSharedRef()), NumJobs - 1);
		Manager.PendingQueue.Reset();
		Manager.AccountBatchJobFinished(CompletedBatch, true, TRange<FFrameNumber>::Empty());
		TestEqual(TEXT("Completion makes the appropriate progress bars visible"),
			CountVisibleNotificationProgressBars(CompletionNotification.ToSharedRef()), NumJobs);
		TestEqual(TEXT("The final successful job completes its progress notification"),
			CompletionNotification->GetCompletionState(), SNotificationItem::CS_Success);
		for (const TSharedRef<SProgressBar>& ProgressBar : ProgressBars)
		{
			TestEqual(TEXT("Successful completion paints the progress bar at full width before fadeout"),
				MeasureProgressBarFill(ProgressBar), 1.0f);
		}
	}
	Manager.RequestGenerateBatch({Section.Get()}, {}, 1, 1, 0, TRange<FFrameNumber>::Empty(), FPlatformTime::Seconds());
	if (Manager.PendingQueue.Num() != 1)
	{
		AddError(TEXT("The partially completed batch needs one remaining job."));
		return false;
	}
	const TSharedPtr<FAnimGenOfflineGenerationManager::FBatchState> CanceledRemainderBatch = Manager.PendingQueue[0].Batch;
	if (!CanceledRemainderBatch || !CanceledRemainderBatch->ProgressNotification)
	{
		AddError(TEXT("The partially completed batch needs its notification."));
		return false;
	}
	const TSharedPtr<SNotificationItem> CanceledRemainderNotification = CanceledRemainderBatch->ProgressNotification;
	Manager.CancelRequestsFor(Section.Get());
	TestEqual(TEXT("Canceling the remaining job does not complete its progress"),
		CanceledRemainderNotification->GetCompletionState(), SNotificationItem::CS_None);
	TestEqual(TEXT("Cancellation retains the earlier successful result"), CanceledRemainderBatch->NumSucceeded, 1);
	const TStrongObjectPtr<UAnimGenOfflineGeneratorSection> RemainingSection(NewObject<UAnimGenOfflineGeneratorSection>());
	if (!RemainingSection)
	{
		AddError(TEXT("The cancellation ordering check needs a second section."));
		return false;
	}
	RemainingSection->SetPoseGenerator(NewObject<UAnimGenOfflineRegressionGenerator>(RemainingSection.Get()), false);
	Manager.RequestGenerateBatch({Section.Get(), RemainingSection.Get()}, {}, 0, 0, 0,
		TRange<FFrameNumber>::Empty(), FPlatformTime::Seconds());
	if (Manager.PendingQueue.Num() != 2)
	{
		AddError(TEXT("The cancellation ordering check needs two queued jobs."));
		return false;
	}
	const TSharedPtr<FAnimGenOfflineGenerationManager::FBatchState> PartiallyCanceledBatch = Manager.PendingQueue[0].Batch;
	if (!PartiallyCanceledBatch || !PartiallyCanceledBatch->ProgressNotification)
	{
		AddError(TEXT("The partially canceled batch needs a notification."));
		return false;
	}
	const TSharedPtr<SNotificationItem> PartiallyCanceledNotification = PartiallyCanceledBatch->ProgressNotification;
	Manager.CancelRequestsFor(Section.Get());
	Manager.PendingQueue.Reset();
	Manager.AccountBatchJobFinished(PartiallyCanceledBatch, true, TRange<FFrameNumber>::Empty());
	TestEqual(TEXT("A final success does not mark an earlier canceled batch successful"),
		PartiallyCanceledNotification->GetCompletionState(), SNotificationItem::CS_None);
	TestEqual(TEXT("A partially canceled batch retains its successful result"), PartiallyCanceledBatch->NumSucceeded, 1);
	Manager.Shutdown();

	// The grace window has to expire on its own, otherwise edit-driven auto-generate would stay disabled for good.
	const TSharedRef<FAnimGenOfflineGenerationManager> GraceManager = MakeShared<FAnimGenOfflineGenerationManager>();
	GraceManager->PushAutoGenerateSuppression();
	GraceManager->PopAutoGenerateSuppression();
	TestTrue(TEXT("The refresh grace opens when the last suppression scope closes"), GraceManager->IsAutoGenerateSuppressed());
	const uint64 GraceEndFrame = GFrameCounter + FAnimGenOfflineGenerationManager::SuppressionGraceFrames;
	const double GraceStartTime = FPlatformTime::Seconds();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, GraceManager, GraceEndFrame, GraceStartTime]()
		{
			if (FPlatformTime::Seconds() - GraceStartTime > 10.0)
			{
				AddError(TEXT("The refresh grace window never reached its frame budget."));
				GraceManager->Shutdown();
				return true;
			}
			if (GFrameCounter <= GraceEndFrame)
			{
				TestTrue(TEXT("The refresh grace holds for its whole frame budget"), GraceManager->IsAutoGenerateSuppressed());
				return false;
			}
			TestFalse(TEXT("The refresh grace expires once its frame budget elapses"), GraceManager->IsAutoGenerateSuppressed());
			GraceManager->Shutdown();
			return true;
		}));
	return true;
}

// 1. Require AnimGenOfflineWorkloadTests and start a persistent deterministic worker without model inference.
// 2. MaximumOutput submits two requests of 512 frames and eight variations. RepeatedRequests submits 32 three frame requests.
// 3. Verify each response's frame count, variation count, and position buffer size and the warm worker's acceptance of the next request.
// 4. Verify the complete workload drains within 60 seconds.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FAnimGenOfflineWorkerWorkloadTest, "Animation.AnimGenOffline.Core.Worker.Workload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::PerfFilter)

void FAnimGenOfflineWorkerWorkloadTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	if (FParse::Param(FCommandLine::Get(), TEXT("AnimGenOfflineWorkloadTests")))
	{
		Names = {TEXT("MaximumOutput"), TEXT("RepeatedRequests")};
		Commands = Names;
	}
}

bool FAnimGenOfflineWorkerWorkloadTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	FAnimGenOfflineWorkerLaunchConfig Config;
	GetDefault<UAnimGenOfflineRegressionEditor>()->GetInferenceWorkerConfig(Config.WorkerScriptPath, Config.ExtraPythonPaths);
	const TSharedRef<FAnimGenOfflineWorkerProcess> Worker = MakeShared<FAnimGenOfflineWorkerProcess>(Config.WorkerScriptPath);
	FAnimGenOfflineInferenceInput Input;
	Input.NumFramesToGenerate = Parameters == TEXT("MaximumOutput") ? 512 : 3;
	Input.NumVariations = Parameters == TEXT("MaximumOutput") ? 8 : 1;
	Input.ModelFrameRate = 30;
	Input.MovementSource = EAnimGenOfflineMovementSource::GeneratedAnimation;
	const int32 NumRequests = Parameters == TEXT("MaximumOutput") ? 2 : 32;
	const TSharedRef<int32> NumCompleted = MakeShared<int32>(0);
	const double StartTime = FPlatformTime::Seconds();
	if (!TestTrue(TEXT("Workload starts"), Worker->Submit(Config, Input)))
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Worker, Config, Input, NumRequests, NumCompleted, StartTime]()
		{
			Worker->Poll();
			if (FPlatformTime::Seconds() - StartTime > 60.0)
			{
				AddError(TEXT("Workload failed to drain within 60 seconds."));
				Worker->Shutdown();
				return true;
			}
			if (Worker->GetStatus() == FAnimGenOfflineWorkerProcess::EStatus::Running)
			{
				return false;
			}
			FAnimGenOfflineInferenceOutput Output;
			if (!TestTrue(TEXT("Workload output is valid"), Worker->ReadOutput(Output)))
			{
				Worker->Shutdown();
				return true;
			}
			TestEqual(TEXT("Frame budget remains exact"), Output.NumFrames, Input.NumFramesToGenerate);
			TestEqual(TEXT("Variation budget remains exact"), Output.NumVariations, Input.NumVariations);
			TestEqual(TEXT("Output storage is bounded by current request"), Output.PositionValues.Num(), Input.NumFramesToGenerate * Input.NumVariations * 3);
			Worker->Acknowledge();
			if (++*NumCompleted == NumRequests)
			{
				AddInfo(FString::Printf(TEXT("Completed %d requests in %.3f seconds."), NumRequests, FPlatformTime::Seconds() - StartTime));
				Worker->Shutdown();
				return true;
			}
			if (!TestTrue(TEXT("Warm worker accepts the next request"), Worker->Submit(Config, Input)))
			{
				Worker->Shutdown();
				return true;
			}
			return false;
		}));
	return true;
}


// 1. Configure advisory and blocking warnings on a controllable generator and check tooltip text and generation eligibility.
// 2. Repeat UI queries and verify cached analysis reuse, then edit an already dirty section and verify refreshed analysis.
// 3. Mark generated data current and verify blocking input warnings remain, then correct the input and verify eligibility returns.
// 4. Remove the generator and verify warnings clear while generation remains disabled.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineWarningCacheTest, "Animation.AnimGenOffline.Core.Generation.Warnings.Cache",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineWarningCacheTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UAnimGenOfflineGeneratorSection> Section(NewObject<UAnimGenOfflineGeneratorSection>());
	UAnimGenOfflineRegressionGenerator* Generator = NewObject<UAnimGenOfflineRegressionGenerator>(Section.Get());
	Section->SetPoseGenerator(Generator, false);
	TestTrue(TEXT("A generator without warnings can generate"), Section->CanGenerateAnimation());
	Generator->bTestWarning = true;
	Section->SetNeedsRegenerate(true);
	TestEqual(TEXT("An advisory warning is registered"), Section->GetGenerationWarnings().Num(), 1);
	TestTrue(TEXT("Advisory warnings allow generation"), Section->CanGenerateAnimation());
	TestFalse(TEXT("A warning has tooltip text"), Section->GetGenerationWarningText().IsEmpty());
	const int32 NumAnalyses = Generator->NumWarningAnalyses;
	for (int32 QueryIndex = 0; QueryIndex < 10; ++QueryIndex)
	{
		Section->CanGenerateAnimation();
		Section->GetGenerationWarnings();
		Section->GetGenerationWarningText();
	}
	TestEqual(TEXT("UI queries reuse the warning cache"), Generator->NumWarningAnalyses, NumAnalyses);
	Generator->bBlockGeneration = true;
	Section->SetNeedsRegenerate(true);
	TestEqual(TEXT("Another edit while dirty refreshes warnings"), Generator->NumWarningAnalyses, NumAnalyses + 1);
	TestFalse(TEXT("A blocking warning prevents generation"), Section->CanGenerateAnimation());
	Section->SetNeedsRegenerate(false);
	TestFalse(TEXT("Changing the generated state does not dismiss input warnings"), Section->CanGenerateAnimation());
	Generator->bTestWarning = false;
	Section->SetNeedsRegenerate(true);
	TestTrue(TEXT("Correcting the input restores generation"), Section->CanGenerateAnimation());
	TestTrue(TEXT("Correcting the input removes tooltip text"), Section->GetGenerationWarningText().IsEmpty());
	Section->SetPoseGenerator(nullptr, false);
	TestTrue(TEXT("Removing the generator removes warnings"), Section->GetGenerationWarnings().IsEmpty());
	TestFalse(TEXT("A missing generator cannot generate"), Section->CanGenerateAnimation());
	return true;
}

// 1. Create a real Sequencer character with a controllable warning generator.
// 2. BlockedRequest rejects both queue submission and direct generation before inference.
// 3. QueuedInputChanged and BatchInputChanged queue advisory inputs individually or in a batch, then make them blocking before ticking.
// 4. Verify every case leaves the manager idle with no finalized output and a worker that was never launched.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FAnimGenOfflineWarningQueueTest, "Animation.AnimGenOffline.Core.Generation.Warnings.Queue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FAnimGenOfflineWarningQueueTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {TEXT("BlockedRequest"), TEXT("QueuedInputChanged"), TEXT("BatchInputChanged")};
	Commands = Names;
}

bool FAnimGenOfflineWarningQueueTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	FGenerationRegressionState State;
	if (!State.Initialize(*this))
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* Section = State.Creation.GeneratorSection.Get();
	if (!TestNotNull(TEXT("The fixture created a generator section"), Section))
	{
		return false;
	}
	UAnimGenOfflineRegressionGenerator* Generator = CastChecked<UAnimGenOfflineRegressionGenerator>(Section->GetPoseGenerator());
	Generator->bTestWarning = true;
	const TSharedPtr<ISequencer> Sequencer = State.Sequence->GetSequencer();
	if (!TestTrue(TEXT("The fixture sequence has a Sequencer"), Sequencer.IsValid()))
	{
		return false;
	}
	if (Parameters == TEXT("BlockedRequest"))
	{
		Generator->bBlockGeneration = true;
		State.Manager.RequestRegenerate(Section, Sequencer, true);
		TestFalse(TEXT("Blocked input never enters the queue"), State.Manager.IsGeneratingFor(Section));
		TestFalse(TEXT("Direct generation cannot bypass blocking warnings"), State.Editor->Generate(*Sequencer));
	}
	else
	{
		if (Parameters == TEXT("BatchInputChanged"))
		{
			State.Manager.RequestGenerateBatch({Section}, Sequencer, 0, 0, 0, TRange<FFrameNumber>::Empty(), FPlatformTime::Seconds());
		}
		else
		{
			State.Manager.RequestRegenerate(Section, Sequencer, false);
		}
		TestTrue(TEXT("An advisory warning can be queued"), State.Manager.IsGeneratingFor(Section));
		Generator->bBlockGeneration = true;
		Section->SetNeedsRegenerate(true);
	}
	State.Manager.Tick();
	TestFalse(TEXT("Blocked requests drain without starting inference"), State.Manager.IsBusy());
	TestEqual(TEXT("Blocked requests never finalize"), Generator->NumFinalized, 0);
	TestTrue(TEXT("No worker was launched"), State.Worker->GetStatus() == FAnimGenOfflineWorkerProcess::EStatus::Idle);
	return true;
}


namespace UE::AnimGenOffline::Tests
{
	struct FSplitChannelCaptureFixture
	{
		TStrongObjectPtr<UMovieSceneControlRigParameterTrack> Track{NewObject<UMovieSceneControlRigParameterTrack>()};
		TArray<UMovieSceneControlRigParameterSection*> Sections;

		FSplitChannelCaptureFixture()
		{
			UControlRig* ControlRig = NewObject<UControlRig>(Track.Get());
			ControlRig->Initialize(false);
			ControlRig->SetIsAdditive(true);
			FRigControlSettings ControlSettings;
			ControlSettings.ControlType = ERigControlType::Float;
			ControlRig->GetHierarchy()->GetController(true)->AddControl(FName("TestValue"), FRigElementKey(),
				ControlSettings, FRigControlValue::Make<float>(0.0f), FTransform::Identity, FTransform::Identity, false, false);
			Sections.Reserve(3);
			for (int32 SectionIndex = 0; SectionIndex < 3; ++SectionIndex)
			{
				UMovieSceneControlRigParameterSection* Section = CastChecked<UMovieSceneControlRigParameterSection>(
					Track->CreateControlRigSection(FFrameNumber(SectionIndex * 100), ControlRig, true));
				Section->SetBlendType(EMovieSceneBlendType::Absolute);
				Section->SetRange(TRange<FFrameNumber>(SectionIndex * 100, (SectionIndex + 1) * 100));
				const TArrayView<FMovieSceneFloatChannel*> Channels = Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
				for (int32 ChannelIndex = 0; ChannelIndex < Channels.Num(); ++ChannelIndex)
				{
					Channels[ChannelIndex]->SetDefault(static_cast<float>(SectionIndex * 10 + ChannelIndex));
				}
				Sections.Add(Section);
			}
		}
	};
}

// 1. Capture unsorted and duplicate ticks spanning three base rig slices and verify the values from each slice.
// 2. Repeat unchanged capture, edit a later slice, and force recapture to verify cache reuse and invalidation.
// 3. Capture an empty tick list and verify that stale slices are removed.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineSplitChannelCaptureTest, "Animation.AnimGenOffline.Core.Data.SplitChannelCapture",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineSplitChannelCaptureTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	FSplitChannelCaptureFixture Fixture;
	const TArray<UMovieSceneControlRigParameterTrack*> Tracks = {Fixture.Track.Get()};
	const TArray<FFrameNumber> Ticks = {250, 0, 100, 99, 199, 200, 250};
	FControlRigChannelValues Values;
	TestTrue(TEXT("First capture runs"), FAnimGenOfflineEditorHelpers::CaptureControlRigChannelValues(Tracks, Ticks, false, Values));
	TestEqual(TEXT("Every resolved base slice is captured exactly once"), Values.Sections.Num(), 3);
	for (const FFrameNumber Tick : Ticks)
	{
		const int32 SectionIndex = Tick.Value / 100;
		int32 RowIndex = INDEX_NONE;
		const FControlRigChannelValues::FSectionValues* Row = Values.FindRow(*Fixture.Sections[SectionIndex], Tick, RowIndex);
		if (!Row)
		{
			AddError(FString::Printf(TEXT("No pre-edit row for slice %d at tick %d."), SectionIndex, Tick.Value));
			continue;
		}
		TestTrue(TEXT("Captured slice has float channels"), Row->NumChannels > 0);
		for (int32 ChannelIndex = 0; ChannelIndex < Row->NumChannels; ++ChannelIndex)
		{
			const int32 ValueIndex = RowIndex * Row->NumChannels + ChannelIndex;
			TestTrue(TEXT("Snapshot channel is evaluable"), Row->HasValue[ValueIndex]);
			TestEqual(TEXT("Snapshot uses the matching slice"), Row->Values[ValueIndex], static_cast<float>(SectionIndex * 10 + ChannelIndex));
		}
	}
	const float* CachedStorage = Values.Sections[2].Values.GetData();
	TestFalse(TEXT("Unchanged slices reuse the capture"), FAnimGenOfflineEditorHelpers::CaptureControlRigChannelValues(Tracks, Ticks, false, Values));
	TestTrue(TEXT("Cache hits retain channel storage"), Values.Sections[2].Values.GetData() == CachedStorage);
	Fixture.Sections[1]->MarkAsChanged();
	TestTrue(TEXT("A change outside the first tick's slice invalidates the capture"),
		FAnimGenOfflineEditorHelpers::CaptureControlRigChannelValues(Tracks, Ticks, false, Values));
	TestTrue(TEXT("Forced capture refreshes unchanged slices"), FAnimGenOfflineEditorHelpers::CaptureControlRigChannelValues(Tracks, Ticks, true, Values));
	TestTrue(TEXT("Empty ticks clear an existing capture"), FAnimGenOfflineEditorHelpers::CaptureControlRigChannelValues(Tracks, {}, false, Values));
	TestTrue(TEXT("No stale slices remain"), Values.Sections.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineControlRigSectionSelectionTest, "Animation.AnimGenOffline.Core.Data.ControlRigSectionSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineControlRigSectionSelectionTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	const TStrongObjectPtr<UMovieSceneControlRigParameterTrack> Track(NewObject<UMovieSceneControlRigParameterTrack>());
	UMovieSceneControlRigParameterTrack* ControlRigTrack = Track.Get();
	if (!ControlRigTrack)
	{
		AddError(TEXT("The Control Rig track could not be created."));
		return false;
	}
	UControlRig* ControlRig = NewObject<UControlRig>(ControlRigTrack);
	ControlRig->Initialize(false);
	ControlRig->SetIsAdditive(true);
	URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
	if (!Hierarchy)
	{
		AddError(TEXT("The Control Rig hierarchy must exist."));
		return false;
	}
	URigHierarchyController* HierarchyController = Hierarchy->GetController(true);
	if (!HierarchyController)
	{
		AddError(TEXT("The hierarchy controller must exist."));
		return false;
	}
	FRigControlSettings ControlSettings;
	ControlSettings.ControlType = ERigControlType::Float;
	HierarchyController->AddControl(FName("TestValue"), FRigElementKey(), ControlSettings,
		FRigControlValue::Make<float>(0.0f), FTransform::Identity, FTransform::Identity, false, false);
	UMovieSceneControlRigParameterSection* BaseSection = Cast<UMovieSceneControlRigParameterSection>(
		ControlRigTrack->CreateControlRigSection(FFrameNumber(0), ControlRig, true));
	UMovieSceneControlRigParameterSection* LayerSection = Cast<UMovieSceneControlRigParameterSection>(
		ControlRigTrack->CreateControlRigSection(FFrameNumber(0), ControlRig, true));
	if (!BaseSection || !LayerSection)
	{
		AddError(TEXT("Both Control Rig sections must exist."));
		return false;
	}
	BaseSection->SetBlendType(EMovieSceneBlendType::Absolute);
	BaseSection->SetRowIndex(0);
	BaseSection->SetRange(TRange<FFrameNumber>(0, 100));
	LayerSection->SetBlendType(EMovieSceneBlendType::Additive);
	LayerSection->SetRowIndex(1);
	LayerSection->SetRange(TRange<FFrameNumber>(0, 100));
	ControlRigTrack->SetSectionToKey(LayerSection);
	const TArray<UMovieSceneControlRigParameterTrack*> Tracks = {ControlRigTrack};
	const TArray<FFrameNumber> Ticks = {50};
	FControlRigChannelValues Values;
	const auto CaptureSection = [this, &Tracks, &Ticks, &Values](const TCHAR* Description,
		UMovieSceneControlRigParameterSection* ExpectedSection)
	{
		FAnimGenOfflineEditorHelpers::CaptureControlRigChannelValues(Tracks, Ticks, true, Values);
		if (!TestEqual(Description, Values.Sections.Num(), ExpectedSection ? 1 : 0))
		{
			return;
		}
		if (ExpectedSection)
		{
			TestTrue(Description, Values.Sections[0].Section.Get() == ExpectedSection);
		}
	};
	CaptureSection(TEXT("The selected active layer is captured"), LayerSection);
	FAnimGenOfflineEditorHelpers::CaptureControlRigChannelValues(Tracks, Ticks, true, Values, true);
	if (!TestEqual(TEXT("Base capture resolves one pin destination"), Values.Sections.Num(), 1))
	{
		return false;
	}
	TestTrue(TEXT("Base capture ignores the selected additive layer"), Values.Sections[0].Section.Get() == BaseSection);
	const FStructProperty* BlendProperty = FindFProperty<FStructProperty>(BaseSection->GetClass(), FName("BlendType"));
	if (!BlendProperty)
	{
		AddError(TEXT("The section blend type property must exist"));
		return false;
	}
	FOptionalMovieSceneBlendType* BlendType = BlendProperty->ContainerPtrToValuePtr<FOptionalMovieSceneBlendType>(BaseSection);
	if (!BlendType)
	{
		AddError(TEXT("The section blend type storage must exist"));
		return false;
	}
	*BlendType = FOptionalMovieSceneBlendType();
	TestFalse(TEXT("The legacy section has an unset blend type"), BaseSection->GetBlendType().IsValid());
	FAnimGenOfflineEditorHelpers::CaptureControlRigChannelValues(Tracks, Ticks, true, Values, true);
	if (!TestEqual(TEXT("Unset blend types still resolve a base pin destination"), Values.Sections.Num(), 1))
	{
		return false;
	}
	TestTrue(TEXT("Unset blend capture chooses the base section"), Values.Sections[0].Section.Get() == BaseSection);
	BaseSection->SetBlendType(EMovieSceneBlendType::Absolute);
	LayerSection->SetIsActive(false);
	CaptureSection(TEXT("An inactive selected layer falls back to the base section"), BaseSection);
	LayerSection->SetIsActive(true);
	ControlRigTrack->SetRowEvalDisabled(true, LayerSection->GetRowIndex());
	CaptureSection(TEXT("A muted selected layer falls back to the base section"), BaseSection);
	ControlRigTrack->SetRowEvalDisabled(false, LayerSection->GetRowIndex());
	LayerSection->SetIsLocked(true);
	CaptureSection(TEXT("A locked selected layer falls back to the base section"), BaseSection);
	BaseSection->SetIsActive(false);
	CaptureSection(TEXT("No section is selected when all candidates are unavailable"), nullptr);
	LayerSection->SetIsLocked(false);
	ControlRigTrack->SetEvalDisabled(true);
	CaptureSection(TEXT("Generated preview mode still permits authoring section selection"), LayerSection);
	return true;
}

// 1. Split a character's base rig into three slices and capture their channel values before editing.
// 2. Stamp evaluated hold keys across the slices and verify that every slice uses its pre-edit values.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineSplitChannelStampTest, "Animation.AnimGenOffline.Core.Sequencer.SplitChannelStamps",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineSplitChannelStampTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	const TSharedRef<FGenerationRegressionState> State = MakeShared<FGenerationRegressionState>();
	if (!State->Initialize(*this, true))
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			const TSharedPtr<ISequencer> Sequencer = State->Sequence->GetSequencer();
			const UMovieScene* MovieScene = State->Sequence->GetMovieScene();
			if (!TestTrue(TEXT("The fixture sequence keeps its Sequencer"), Sequencer.IsValid()) ||
				!TestNotNull(TEXT("The fixture sequence has a movie scene"), MovieScene))
			{
				return true;
			}
			const FFrameRate TickResolution = MovieScene->GetTickResolution();
			TArray<UMovieSceneControlRigParameterTrack*> Tracks;
			FAnimGenOfflineEditorHelpers::FindControlRigTracksForBinding(*Sequencer, State->Creation.MainActorBinding, Tracks);
			for (UMovieSceneControlRigParameterTrack* Track : Tracks)
			{
				if (!Track->GetControlRig() || !FAnimGenOfflineControlRigAuthoring::IsManagedTrack(Track) || Track->GetAllSections().IsEmpty())
				{
					continue;
				}
				TestFalse(TEXT("Authoring rig uses absolute evaluation"), Track->GetControlRig()->IsAdditive());
				UMovieSceneSection* Original = Track->GetAllSections()[0];
				Original->SetRange(TRange<FFrameNumber>(-1600, 4800));
				UMovieSceneSection* Middle = Original->SplitSection(FQualifiedFrameTime(FFrameNumber(0), TickResolution), false);
				if (!TestNotNull(TEXT("Manual section split succeeds"), Middle) ||
					!TestNotNull(TEXT("Manual suffix split succeeds"), Middle->SplitSection(FQualifiedFrameTime(FFrameNumber(2400), TickResolution), false)))
				{
					return true;
				}
				TArray<UMovieSceneControlRigParameterSection*> BaseSlices;
				BaseSlices.Reserve(Track->GetAllSections().Num());
				for (UMovieSceneSection* Section : Track->GetAllSections())
				{
					if (Section->GetBlendType() == EMovieSceneBlendType::Absolute)
					{
						BaseSlices.Add(CastChecked<UMovieSceneControlRigParameterSection>(Section));
					}
				}
				if (!TestEqual(TEXT("Manual editing creates three base slices"), BaseSlices.Num(), 3))
				{
					return true;
				}
				for (int32 SliceIndex = 0; SliceIndex < BaseSlices.Num(); ++SliceIndex)
				{
					BaseSlices[SliceIndex]->RemoveAllKeys(true);
					const TArrayView<FMovieSceneFloatChannel*> Channels = BaseSlices[SliceIndex]->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
					for (int32 ChannelIndex = 0; ChannelIndex < Channels.Num(); ++ChannelIndex)
					{
						Channels[ChannelIndex]->SetDefault(static_cast<float>(SliceIndex * 10 + ChannelIndex));
					}
				}
				UMovieSceneControlRigParameterSection* Layer = Cast<UMovieSceneControlRigParameterSection>(
					Track->CreateControlRigSection(FFrameNumber(0), Track->GetControlRig(), true));
				if (!Layer)
				{
					AddError(TEXT("The selected additive layer must exist"));
					return true;
				}
				Layer->SetBlendType(EMovieSceneBlendType::Additive);
				Layer->SetRowIndex(1);
				Layer->SetRange(TRange<FFrameNumber>(-1600, 4800));
				Track->SetSectionToKey(Layer);
				const TArray<FFrameNumber> Ticks = {-400, 800, 2800};
				const TArray<UMovieSceneControlRigParameterTrack*> CaptureTracks = {Track};
				FControlRigChannelValues Snapshot;
				FAnimGenOfflineEditorHelpers::CaptureControlRigChannelValues(CaptureTracks, Ticks, true, Snapshot, true);
				TestEqual(TEXT("Each authored slice has a pre-edit snapshot"), Snapshot.Sections.Num(), 3);
				for (UMovieSceneControlRigParameterSection* Slice : BaseSlices)
				{
					for (FMovieSceneFloatChannel* Channel : Slice->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>())
					{
						Channel->SetDefault(9999.0f);
					}
				}
				TestTrue(TEXT("Hold keys are written across all slices"), FAnimGenOfflineEditorHelpers::KeyAllControlRigControlsAtEvaluatedTimes(
					*Sequencer, State->Creation.MainActorBinding, Ticks, &Snapshot));
				bool bAllValuesPreserved = true;
				for (int32 SliceIndex = 0; SliceIndex < BaseSlices.Num(); ++SliceIndex)
				{
					const TArrayView<FMovieSceneFloatChannel*> Channels = BaseSlices[SliceIndex]->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
					int32 NumVerifiedChannels = 0;
					for (const FFrameNumber Tick : Ticks)
					{
						if (!BaseSlices[SliceIndex]->GetRange().Contains(Tick))
						{
							continue;
						}
						for (int32 ChannelIndex = 0; ChannelIndex < Channels.Num(); ++ChannelIndex)
						{
							if (Channels[ChannelIndex]->GetNumKeys() == 0)
							{
								continue;
							}
							float Value = 0.0f;
							bAllValuesPreserved &= Channels[ChannelIndex]->Evaluate(Tick, Value) &&
								FMath::IsNearlyEqual(Value, static_cast<float>(SliceIndex * 10 + ChannelIndex));
							++NumVerifiedChannels;
						}
					}
					TestTrue(TEXT("Every base slice receives checked hold keys"), NumVerifiedChannels > 0);
				}
				TestTrue(TEXT("Neighbor stamps use pre-edit values instead of edited live defaults"), bAllValuesPreserved);
				for (const FMovieSceneFloatChannel* Channel : Layer->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>())
				{
					if (Channel)
					{
						TestEqual(TEXT("Neighbor stamps leave the selected additive layer unkeyed"), Channel->GetNumKeys(), 0);
					}
				}
				return true;
			}
			if (FPlatformTime::Seconds() - State->StartTime > 20.0)
			{
				AddError(TEXT("Split-channel stamp fixture did not initialize its authoring rig."));
				return true;
			}
			return false;
		}));
	return true;
}

// 1. Mark a section's generated data current, close and reopen its sequence, and tick the generator edit mode.
// 2. Verify that opening does not mark the section outdated and that the fixture restores the Live Update setting.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineSequenceOpenRegenerationTest, "Animation.AnimGenOffline.Core.Sequencer.OpenDoesNotRegenerate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineSequenceOpenRegenerationTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	struct FSequenceOpenState
	{
		FGenerationRegressionState Generation;
		TStrongObjectPtr<ULevelSequence> ReopenedLevelSequence;
	};
	const TSharedRef<FSequenceOpenState> State = MakeShared<FSequenceOpenState>();
	const bool bExpectedLiveUpdate = GetDefault<UAnimGenOfflineEditorUserState>()->IsLiveUpdateEnabled();
	if (!State->Generation.Initialize(*this))
	{
		return false;
	}
	FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
	Manager->PopAutoGenerateSuppression();
	State->Generation.bSuppressed = false;
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			UAnimGenOfflineGeneratorSection* Section = State->Generation.Creation.GeneratorSection.Get();
			if (!Section || FPlatformTime::Seconds() - State->Generation.StartTime > 30.0)
			{
				AddError(TEXT("Sequence open fixture expired or timed out."));
				return true;
			}

			FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
			if (State->Generation.Phase == 0)
			{
				if (Manager->IsAutoGenerateSuppressed())
				{
					return false;
				}
				Section->SetNeedsRegenerate(false);
				State->ReopenedLevelSequence.Reset(State->Generation.Sequence->GetLevelSequence());
				State->Generation.Sequence->Close();
				ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(State->ReopenedLevelSequence.Get());
				State->Generation.Phase = 1;
				return false;
			}

			const TSharedPtr<ISequencer> Sequencer = FAnimGenOfflineEditorHelpers::GetLevelEditorSequencer();
			if (!Sequencer.IsValid() || Manager->IsAutoGenerateSuppressed())
			{
				return false;
			}
			if (!TestTrue(TEXT("Generator mode ticks after reopening the sequence"), FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode()))
			{
				return true;
			}
			const TArray<FFrameNumber> ChangedFrames;
			Sequencer->OnChannelChangedWithTime().Broadcast(ChangedFrames, nullptr, Section);
			TestFalse(TEXT("Opening the sequence preserves current generation state"), Section->GetNeedsRegenerate());
			return true;
		}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, bExpectedLiveUpdate]()
		{
			TestEqual(TEXT("The fixture restores the Live Update setting"),
				GetDefault<UAnimGenOfflineEditorUserState>()->IsLiveUpdateEnabled(), bExpectedLiveUpdate);
			return true;
		}));
	return true;
}

// 1. Create a character on a spline rail with authored placement, unlocked rail orientation and a yaw default of minus 90 degrees on its transform track.
// 2. Generate a straight trajectory and expect the rail flags set, the relative transform reset and the yaw default moved to 0, as the spline points give the rotation.
// 3. Undo and expect the original rail flags, placement and yaw default back. The fixture closes the sequence, resets the undo history and restores Live Updates.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineTrajectoryUndoTest, "Animation.AnimGenOffline.Core.Generation.TrajectoryUndoRestoresActorMotion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineTrajectoryUndoTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	const TSharedRef<FGenerationRegressionState> State = MakeShared<FGenerationRegressionState>();
	if (!State->Initialize(*this, false, true))
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			UAnimGenOfflineGeneratorSection* Section = State->Creation.GeneratorSection.Get();
			AAnimGenOfflineSplineActor* Rail = State->Creation.SplineActor.Get();
			AActor* Actor = State->Creation.MainActor.Get();
			const TSharedPtr<ISequencer> Sequencer = State->Sequence->GetSequencer();
			if (!TestNotNull(TEXT("Rail exists"), Rail) || !TestNotNull(TEXT("Character exists"), Actor) ||
				!TestNotNull(TEXT("Generator section exists"), Section) || !TestTrue(TEXT("Sequencer exists"), Sequencer.IsValid()))
			{
				return true;
			}
			const USceneComponent* RootComponent = Actor->GetRootComponent();
			if (!TestNotNull(TEXT("Character root component exists"), RootComponent))
			{
				return true;
			}
			Rail->bLockOrientationToRail = false;
			Rail->bUsePointRotation = false;
			const FTransform OriginalTransform(FVector(25.0, 35.0, 45.0));
			Actor->SetActorRelativeTransform(OriginalTransform);

			// A rail that follows its tangent turns the character against it with the rotation defaults of its transform track.
			// The channel is looked up again for every read, as undo can rebuild the channel proxy of the section.
			UMovieScene* MovieScene = Section ? Section->GetMovieScene() : nullptr;
			const UMovieScene3DTransformTrack* TransformTrack = MovieScene && Section
				? FAnimGenOfflineHelpers::FindTrackForBinding<UMovieScene3DTransformTrack>(MovieScene, Section->GetBindingGuid()) : nullptr;
			UMovieSceneSection* TransformSection = TransformTrack && !TransformTrack->GetAllSections().IsEmpty() ? TransformTrack->GetAllSections()[0] : nullptr;
			const auto FindYawChannel = [TransformSection]() -> FMovieSceneDoubleChannel*
				{
					constexpr int32 YawChannelIndex = 5;
					if (!TransformSection)
					{
						return nullptr;
					}
					const TArrayView<FMovieSceneDoubleChannel*> Channels = TransformSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
					return Channels.IsValidIndex(YawChannelIndex) ? Channels[YawChannelIndex] : nullptr;
				};
			const auto GetYawDefault = [&FindYawChannel]()
				{
					const FMovieSceneDoubleChannel* YawChannel = FindYawChannel();
					return YawChannel && YawChannel->GetDefault().IsSet() ? YawChannel->GetDefault().GetValue() : TNumericLimits<double>::Lowest();
				};
			FMovieSceneDoubleChannel* YawChannel = FindYawChannel();
			if (!YawChannel)
			{
				AddError(TEXT("The character has no transform track with a yaw channel."));
				return true;
			}
			YawChannel->SetDefault(-90.0);

			UAnimGenOfflineStraightTrajectoryGenerator* TrajectoryGenerator = NewObject<UAnimGenOfflineStraightTrajectoryGenerator>(Section);
			Section->SetTrajectoryGenerator(TrajectoryGenerator, false);
			FAnimGenOfflineEditorHelpers::GenerateTrajectoryWithNotification(*Sequencer, *Section);
			TestTrue(TEXT("Trajectory generation sets rail flags"), Rail->bLockOrientationToRail && Rail->bUsePointRotation);
			TestTrue(TEXT("Trajectory generation resets character transform"), RootComponent->GetRelativeTransform().Equals(FTransform::Identity));
			TestEqual(TEXT("The spline points give the rotation, so the turn against the tangent leaves the transform track"), GetYawDefault(), 0.0);
			if (TestTrue(TEXT("Trajectory generation is undoable"), FAnimGenOfflineTargetPoseKeyingDriver::Undo()))
			{
				TestFalse(TEXT("Undo restores orientation lock"), Rail->bLockOrientationToRail);
				TestFalse(TEXT("Undo restores point rotation"), Rail->bUsePointRotation);
				TestTrue(TEXT("Undo restores character relative transform"), RootComponent->GetRelativeTransform().Equals(OriginalTransform));
				TestEqual(TEXT("Undo restores the turn on the transform track"), GetYawDefault(), -90.0);
			}
			return true;
		}));
	return true;
}


// 1. Create a character with the regression fixture, end the generation suppression of the fixture, wait until auto generation is no longer suppressed and expect the generator edit mode to tick.
// 2. Transact a curve object inside a new FK Control Rig on the skeletal mesh component, as a post process Anim Blueprint makes while a read samples it, and expect the section to stay current.
// 3. Transact a curve object directly inside the component and expect the section to be outdated.
// 4. Mark the section current, transact a move of the component and expect the section to be outdated.
// 5. Reset the undo history. The fixture closes the sequence, resets the undo history and restores Live Updates.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineEvaluationObjectTransactionTest, "Animation.AnimGenOffline.Core.Sequencer.EvaluationObjectsDoNotOutdate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineEvaluationObjectTransactionTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	const TSharedRef<FGenerationRegressionState> State = MakeShared<FGenerationRegressionState>();
	if (!State->Initialize(*this))
	{
		return false;
	}
	FAnimGenOfflineGenerationManager* SuppressingManager = FAnimGenOfflineModule::GetGenerationManager();
	if (!TestNotNull(TEXT("The generation manager exists"), SuppressingManager) || !SuppressingManager)
	{
		return false;
	}
	SuppressingManager->PopAutoGenerateSuppression();
	State->bSuppressed = false;
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State]()
		{
			UAnimGenOfflineGeneratorSection* Section = State->Creation.GeneratorSection.Get();
			AActor* Actor = State->Creation.MainActor.Get();
			if (!Section || !Actor || FPlatformTime::Seconds() - State->StartTime > 30.0)
			{
				AddError(TEXT("The evaluation object fixture expired or timed out."));
				return true;
			}
			const FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
			if (!Manager || Manager->IsAutoGenerateSuppressed())
			{
				return false;
			}
			if (!TestTrue(TEXT("Generator mode ticks"), FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode()))
			{
				return true;
			}
			USkeletalMeshComponent* MeshComponent = Actor->FindComponentByClass<USkeletalMeshComponent>();
			if (!TestNotNull(TEXT("The character has a skeletal mesh component"), MeshComponent) || !MeshComponent)
			{
				return true;
			}
			// A transaction only reports objects whose data changed, so every object gets a real change.
			UFKControlRig* EvaluationRig = NewObject<UFKControlRig>(MeshComponent, NAME_None, RF_Transactional);
			UCurveFloat* RigObject = EvaluationRig ? NewObject<UCurveFloat>(EvaluationRig, NAME_None, RF_Transactional) : nullptr;
			UCurveFloat* ComponentObject = NewObject<UCurveFloat>(MeshComponent, NAME_None, RF_Transactional);
			if (!RigObject || !ComponentObject)
			{
				AddError(TEXT("The objects inside the character could not be created."));
				return true;
			}
			MeshComponent->SetFlags(RF_Transactional);
			Section->SetNeedsRegenerate(false);
			{
				const FScopedTransaction Transaction(FText::FromString(TEXT("Evaluation rig object test")));
				RigObject->Modify();
				RigObject->FloatCurve.AddKey(0.0f, 1.0f);
			}
			TestFalse(TEXT("An object inside a Control Rig of the character leaves the animation current"), Section->GetNeedsRegenerate());
			{
				const FScopedTransaction Transaction(FText::FromString(TEXT("Component object test")));
				ComponentObject->Modify();
				ComponentObject->FloatCurve.AddKey(0.0f, 1.0f);
			}
			TestTrue(TEXT("Other data inside a component of the character, such as spline point data, outdates the animation"), Section->GetNeedsRegenerate());
			Section->SetNeedsRegenerate(false);
			{
				const FScopedTransaction Transaction(FText::FromString(TEXT("Character component test")));
				MeshComponent->Modify();
				MeshComponent->SetRelativeLocation(MeshComponent->GetRelativeLocation() + FVector(1.0, 0.0, 0.0));
			}
			TestTrue(TEXT("A change of a component of the character outdates the animation"), Section->GetNeedsRegenerate());
			if (GEditor)
			{
				GEditor->ResetTransaction(FText::FromString(TEXT("Evaluation object test teardown")));
			}
			return true;
		}));
	return true;
}

namespace UE::AnimGenOffline::Tests
{
	// True when the widget or any of its descendants is a text block showing Text.
	static bool DoesWidgetSubtreeShowText(const TSharedRef<SWidget>& RootWidget, const FString& Text)
	{
		TArray<TSharedRef<SWidget>> PendingWidgets;
		PendingWidgets.Reserve(64);
		PendingWidgets.Add(RootWidget);
		while (!PendingWidgets.IsEmpty())
		{
			const TSharedRef<SWidget> Widget = PendingWidgets.Pop(EAllowShrinking::No);
			if (Widget->GetType() == FName("STextBlock") &&
				StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString() == Text)
			{
				return true;
			}
			FChildren* Children = Widget->GetChildren();
			if (!Children)
			{
				continue;
			}
			for (int32 ChildIndex = 0; ChildIndex < Children->Num(); ++ChildIndex)
			{
				PendingWidgets.Add(Children->GetChildAt(ChildIndex));
			}
		}
		return false;
	}

	// The notifications currently on screen that show Text, so a test can measure the toasts its own action raised.
	static void FindNotificationItemsShowingText(const FString& Text, TArray<TSharedRef<SNotificationItem>>& OutItems)
	{
		TArray<TSharedRef<SWindow>> NotificationWindows;
		FSlateNotificationManager::Get().GetWindows(NotificationWindows);
		TArray<TSharedRef<SWidget>> PendingWidgets;
		PendingWidgets.Reserve(128);
		for (const TSharedRef<SWindow>& Window : NotificationWindows)
		{
			PendingWidgets.Add(Window->GetContent());
		}
		while (!PendingWidgets.IsEmpty())
		{
			const TSharedRef<SWidget> Widget = PendingWidgets.Pop(EAllowShrinking::No);
			if (Widget->GetType() == FName("SNotificationItemImpl") ||
				Widget->GetType() == FName("SNotificationItemExternalImpl"))
			{
				if (DoesWidgetSubtreeShowText(Widget, Text))
				{
					OutItems.Add(StaticCastSharedRef<SNotificationItem>(Widget));
				}
				continue;
			}
			FChildren* Children = Widget->GetChildren();
			if (!Children)
			{
				continue;
			}
			for (int32 ChildIndex = 0; ChildIndex < Children->Num(); ++ChildIndex)
			{
				PendingWidgets.Add(Children->GetChildAt(ChildIndex));
			}
		}
	}
}

// 1. Request Generate All with an outdated section whose input has a blocking warning.
// 2. Verify one added blocking notification, preservation of the outdated state, and no running worker.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineBlockedBatchNotificationTest, "Animation.AnimGenOffline.Core.Generation.BlockedBatchShowsNotification",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineBlockedBatchNotificationTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	const TSharedRef<FGenerationRegressionState> State = MakeShared<FGenerationRegressionState>();
	if (!State->Initialize(*this))
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* BlockedSection = State->Creation.GeneratorSection.Get();
	if (!TestNotNull(TEXT("The fixture created a generator section"), BlockedSection))
	{
		return false;
	}
	const TSharedPtr<ISequencer> Sequencer = State->Sequence->GetSequencer();
	if (!TestTrue(TEXT("The fixture sequence has a Sequencer"), Sequencer.IsValid()))
	{
		return false;
	}
	UAnimGenOfflineRegressionGenerator* Generator = CastChecked<UAnimGenOfflineRegressionGenerator>(BlockedSection->GetPoseGenerator());
	Generator->bTestWarning = true;
	Generator->bBlockGeneration = true;
	BlockedSection->SetNeedsRegenerate(true);
	TStrongObjectPtr<UAnimGenOfflineGeneratorSection> CurrentSection(
		NewObject<UAnimGenOfflineGeneratorSection>(BlockedSection->GetOuter()));
	CurrentSection->SetNeedsRegenerate(false);
	FSlateNotificationManager& Notifications = FSlateNotificationManager::Get();
	const bool bAllowedNotifications = Notifications.AreNotificationsAllowed();
	ON_SCOPE_EXIT
	{
		Notifications.SetAllowNotifications(bAllowedNotifications);
	};
	Notifications.SetAllowNotifications(true);

	const FString BlockedNotificationText(TEXT("Some animations cannot be generated"));
	TArray<TSharedRef<SNotificationItem>> NotificationsBefore;
	FindNotificationItemsShowingText(BlockedNotificationText, NotificationsBefore);
	UAnimGenOfflineGeneratorSection* Sections[] = {CurrentSection.Get(), BlockedSection};
	FAnimGenOfflineEditorHelpers::GenerateAnimations(*Sequencer, Sections);
	TArray<TSharedRef<SNotificationItem>> NotificationsAfter;
	FindNotificationItemsShowingText(BlockedNotificationText, NotificationsAfter);

	// The batch toast is fire and forget, so dismiss whatever this test raised instead of leaking it into later tests.
	ON_SCOPE_EXIT
	{
		for (const TSharedRef<SNotificationItem>& Notification : NotificationsAfter)
		{
			if (!NotificationsBefore.Contains(Notification))
			{
				Notification->SetFadeOutDuration(0.0f);
				Notification->Fadeout();
			}
		}
	};
	TestEqual(TEXT("Blocked stale section raises one more blocking notification instead of an all current success"),
		NotificationsAfter.Num(), NotificationsBefore.Num() + 1);
	TestTrue(TEXT("Blocked section remains outdated"), BlockedSection->GetNeedsRegenerate());
	TestFalse(TEXT("Blocked batch starts no worker"), State->Worker->GetStatus() == FAnimGenOfflineWorkerProcess::EStatus::Running);
	return true;
}


namespace UE::AnimGenOffline::Tests
{
	static int32 CountVisibleNotificationProgressBars(const TSharedRef<SWidget>& Widget)
	{
		if (!Widget->GetVisibility().IsVisible())
		{
			return 0;
		}
		int32 NumProgressBars = Widget->GetType() == FName("SProgressBar") ? 1 : 0;
		if (FChildren* Children = Widget->GetChildren())
		{
			for (int32 ChildIndex = 0; ChildIndex < Children->Num(); ++ChildIndex)
			{
				NumProgressBars += CountVisibleNotificationProgressBars(Children->GetChildAt(ChildIndex));
			}
		}
		return NumProgressBars;
	}
}

// 1. Create an isolated character and a cold deterministic worker configured to cancel without model inference.
// 2. Invoke toolbar Generate All, Generate on an outdated section, or Generate on an already current section.
// 3. Verify the request queues within half a second, then tick the worker into its initialization phase.
// 4. Verify a notification displays Initializing... with no visible progress bars during cold initialization.
// 5. Cancel the job and verify the manager drains within the 30 second deadline.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FAnimGenOfflineExplicitGenerationInitializationTest,
	"Animation.AnimGenOffline.Core.Generation.ExplicitGenerationInitialization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FAnimGenOfflineExplicitGenerationInitializationTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {TEXT("Toolbar"), TEXT("OutdatedSection"), TEXT("CurrentSection")};
	Commands = Names;
}

bool FAnimGenOfflineExplicitGenerationInitializationTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	const TSharedRef<FGenerationRegressionState> State = MakeShared<FGenerationRegressionState>();
	if (!State->Initialize(*this))
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* Section = State->Creation.GeneratorSection.Get();
	const TSharedPtr<ISequencer> Sequencer = State->Sequence->GetSequencer();
	FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
	if (!TestNotNull(TEXT("Generation manager exists"), Manager) ||
		!TestFalse(TEXT("Generation manager starts idle"), Manager->IsBusy()))
	{
		return false;
	}
	Section->SetNeedsRegenerate(Parameters != TEXT("CurrentSection"));
	CastChecked<UAnimGenOfflineRegressionGenerator>(Section->GetPoseGenerator())->WorkerMode = TEXT("cancel");
	FSlateNotificationManager& Notifications = FSlateNotificationManager::Get();
	const bool bAllowedNotifications = Notifications.AreNotificationsAllowed();
	Notifications.SetAllowNotifications(true);
	ON_SCOPE_EXIT
	{
		Notifications.SetAllowNotifications(bAllowedNotifications);
	};
	const FString NotificationTitle(TEXT("Generating animation"));
	TArray<TSharedRef<SNotificationItem>> NotificationsBefore;
	FindNotificationItemsShowingText(NotificationTitle, NotificationsBefore);
	const double RequestStartTime = FPlatformTime::Seconds();
	if (Parameters == TEXT("Toolbar"))
	{
		FAnimGenOfflineEditorHelpers::ExecuteGenerateAllAnimationsCommand(*Sequencer);
	}
	else
	{
		FAnimGenOfflineEditorHelpers::GenerateAnimation(*Sequencer, *Section);
	}
	TestTrue(TEXT("Explicit generation returns promptly"), FPlatformTime::Seconds() - RequestStartTime < 0.5);
	TestTrue(TEXT("Explicit generation queues even a current section"), Manager->IsBusy());
	Manager->Tick();
	TestEqual(TEXT("Cold worker starts in initialization"), State->Worker->GetStatusCode(),
		FAnimGenOfflineWorkerProcess::InitializingStatusCode);
	Manager->Tick();
	TArray<TSharedRef<SNotificationItem>> NotificationsAfter;
	FindNotificationItemsShowingText(NotificationTitle, NotificationsAfter);
	TestEqual(TEXT("Explicit generation creates the toolbar notification"), NotificationsAfter.Num(), NotificationsBefore.Num() + 1);
	for (const TSharedRef<SNotificationItem>& Notification : NotificationsAfter)
	{
		if (NotificationsBefore.Contains(Notification))
		{
			continue;
		}
		TestTrue(TEXT("Notification displays the initializing phase"),
			DoesWidgetSubtreeShowText(Notification, TEXT("Initializing...")));
		TestEqual(TEXT("Initialization hides all progress bars"), CountVisibleNotificationProgressBars(Notification), 0);
		Notification->SetFadeOutDuration(0.0f);
	}
	Manager->CancelRequestsFor(Section);
	const double CancelStartTime = FPlatformTime::Seconds();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, State, CancelStartTime]()
		{
			FAnimGenOfflineGenerationManager* GenerationManager = FAnimGenOfflineModule::GetGenerationManager();
			GenerationManager->Tick();
			if (!GenerationManager->IsBusy())
			{
				return true;
			}
			if (FPlatformTime::Seconds() - CancelStartTime > 30.0)
			{
				AddError(TEXT("Initialization notification test cancellation timed out."));
				State->Worker->Shutdown();
				GenerationManager->Tick();
				return true;
			}
			return false;
		}));
	return true;
}

#endif
