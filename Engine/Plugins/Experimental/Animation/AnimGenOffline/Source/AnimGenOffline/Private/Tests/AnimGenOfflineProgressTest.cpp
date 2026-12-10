// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineGenerationManager.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineGeneratorTrackEditor.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineMovementSource.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineRegistry.h"
#include "Tests/AnimGenOfflineDrawSplineTest.h"
#include "Tests/AnimGenOfflineRegressionFixtures.h"
#include "AnimGenOfflineProgressSmoothing.h"
#include "Engine/SkeletalMesh.h"
#include "ISequencer.h"
#include "ISequencerModule.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "Sections/MovieSceneSubSection.h"
#include "SimpleView/SequencerSimpleViewExtender.h"
#include "Tracks/MovieSceneSubTrack.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SWidget.h"

// 1. Feed timed worker reports into the smoother and verify bounded prediction and monotonic progress between reports.
// 2. Change the job and phase, submit out-of-range values, and reset idle state to verify clamping and prediction reset.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineProgressSmoothingTest, "Animation.AnimGenOffline.Core.Progress.Smoothing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineProgressSmoothingTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	FAnimGenOfflineProgressSmoothing Smoothing;
	TestEqual(TEXT("First report is shown directly"), Smoothing.Update(0.1f, 1, 0.0), 0.1f);
	TestEqual(TEXT("No prediction before a second report"), Smoothing.Update(0.1f, 1, 1.0), 0.1f);
	TestEqual(TEXT("Second report advances progress"), Smoothing.Update(0.2f, 1, 1.0), 0.2f);
	TestEqual(TEXT("Progress advances between reports"), Smoothing.Update(0.2f, 1, 1.5), 0.25f);
	TestEqual(TEXT("Prediction cannot lead by more than one step"), Smoothing.Update(0.2f, 1, 20.0), 0.3f);
	TestEqual(TEXT("Late reports do not move the bar backward"), Smoothing.Update(0.25f, 1, 21.0), 0.3f);
	TestEqual(TEXT("A new job resets prediction even at the same progress"), Smoothing.Update(0.25f, 2, 22.0), 0.25f);
	TestEqual(TEXT("Phase progress can restart"), Smoothing.Update(0.0f, 2, 23.0), 0.0f);
	TestEqual(TEXT("Reports clamp at completion"), Smoothing.Update(1.5f, 2, 24.0), 1.0f);
	TestEqual(TEXT("Reports clamp at zero"), Smoothing.Update(-0.5f, 2, 25.0), 0.0f);
	Smoothing.Reset();
	TestEqual(TEXT("Idle resets the displayed value"), Smoothing.Update(0.4f, 2, 26.0), 0.4f);
	TestEqual(TEXT("Idle resets the prediction rate"), Smoothing.Update(0.4f, 2, 100.0), 0.4f);
	return true;
}

// 1. Simulate queued, running, canceled, and completed jobs in owning and unrelated Sequencers, including subsequence focus.
// 2. Verify load, text encoding, inference, and retarget progress ranges, with text encoding sharing the inference range.
// 3. Verify progress visibility only for the active owning scope.
// 4. Check that the registered timeline overlay is clipped, ignores input, and takes no layout space.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineProgressScopeTest, "Animation.AnimGenOffline.Core.Progress.SequencerScope",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineProgressScopeTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	TStrongObjectPtr<ULevelSequence> Sequence(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transient));
	TStrongObjectPtr<ULevelSequence> SubSequence(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transient));
	Sequence->Initialize();
	SubSequence->Initialize();
	UMovieScene* RootMovieScene = Sequence->GetMovieScene();
	UMovieScene* SubMovieScene = SubSequence->GetMovieScene();
	if (!TestNotNull(TEXT("Root movie scene"), RootMovieScene) || !TestNotNull(TEXT("Subsequence movie scene"), SubMovieScene))
	{
		return false;
	}
	RootMovieScene->SetPlaybackRange(0, 24000);
	SubMovieScene->SetPlaybackRange(0, 24000);
	UMovieSceneSubTrack* SubTrack = RootMovieScene->AddTrack<UMovieSceneSubTrack>();
	if (!TestNotNull(TEXT("Subsequence track"), SubTrack))
	{
		return false;
	}
	UMovieSceneSubSection* SubSection = SubTrack->AddSequence(SubSequence.Get(), 0, 24000);
	if (!TestNotNull(TEXT("Subsequence section"), SubSection))
	{
		return false;
	}
	TStrongObjectPtr<UAnimGenOfflineGeneratorSection> Section(NewObject<UAnimGenOfflineGeneratorSection>(RootMovieScene));
	TStrongObjectPtr<UAnimGenOfflineGeneratorSection> NestedSection(NewObject<UAnimGenOfflineGeneratorSection>(SubMovieScene));
	ISequencerModule& SequencerModule = FModuleManager::LoadModuleChecked<ISequencerModule>("Sequencer");
	FSequencerInitParams InitParams;
	InitParams.RootSequence = Sequence.Get();
	InitParams.ViewParams.UniqueName = "AnimGenOfflineProgressTest";
	const TSharedRef<ISequencer> Sequencer = SequencerModule.CreateSequencer(InitParams);
	const TSharedRef<ISequencer> OtherSequencer = SequencerModule.CreateSequencer(InitParams);
	ON_SCOPE_EXIT
	{
		OtherSequencer->Close();
		Sequencer->Close();
	};

	FAnimGenOfflineGenerationManager Manager;
	TestEqual(TEXT("Completed inference reserves progress for retargeting"),
		Manager.MapInferenceProgress(1.0f), 0.9f);
	TestEqual(TEXT("A model load can fill its progress bar"),
		Manager.MapWorkerProgress(1.0f, EAnimGenOfflineGenerationStage::LoadingModel), 1.0f);
	TestEqual(TEXT("Normal worker generation reserves progress for retargeting"),
		Manager.MapWorkerProgress(1.0f, EAnimGenOfflineGenerationStage::Generating), Manager.MapInferenceProgress(1.0f));
	TestEqual(TEXT("Text encoding shares the inference range with generation"),
		Manager.MapWorkerProgress(0.5f, EAnimGenOfflineGenerationStage::EncodingText),
		Manager.MapWorkerProgress(0.5f, EAnimGenOfflineGenerationStage::Generating));
	TestEqual(TEXT("Retargeting starts where inference ends"),
		Manager.MapRetargetProgress(0.0f), Manager.MapInferenceProgress(1.0f));
	TestEqual(TEXT("Completed retargeting fills the progress bar"),
		Manager.MapRetargetProgress(1.0f), 1.0f);
	TestFalse(TEXT("Idle manager has no timeline progress"), Manager.GetProgressForSequencer(*Sequencer).IsSet());
	Manager.PendingQueue.AddDefaulted_GetRef().Section = Section.Get();
	TestFalse(TEXT("Queued work does not animate the timeline"), Manager.GetProgressForSequencer(*Sequencer).IsSet());
	Manager.PendingQueue.Reset();
	Manager.State = FAnimGenOfflineGenerationManager::EState::Running;
	Manager.ActiveSection = Section.Get();
	Manager.ActiveSequencer = Sequencer;
	Manager.ActiveJobSerial = 7;
	const TOptional<FAnimGenOfflineGenerationManager::FProgressSnapshot> Snapshot = Manager.GetProgressForSequencer(*Sequencer);
	if (!TestTrue(TEXT("Owning Sequencer sees active work"), Snapshot.IsSet()))
	{
		return false;
	}
	TestTrue(TEXT("Snapshot identifies the section"), Snapshot->Section.Get() == Section.Get());
	TestEqual(TEXT("Snapshot preserves the job serial"), Snapshot->JobSerial, uint64(7));
	TestEqual(TEXT("A worker that is not ready shows zero"), Snapshot->Progress, 0.0f);
	TestFalse(TEXT("Another window on the same sequence sees no progress"), Manager.GetProgressForSequencer(*OtherSequencer).IsSet());
	Manager.bActiveCancellationRequested = true;
	TestFalse(TEXT("Cancellation hides progress immediately"), Manager.GetProgressForSequencer(*Sequencer).IsSet());
	Manager.bActiveCancellationRequested = false;

	Sequencer->FocusSequenceInstance(*SubSection);
	TestFalse(TEXT("Root progress stays hidden while focused on a subsequence"), Manager.GetProgressForSequencer(*Sequencer).IsSet());
	Manager.ActiveSection = NestedSection.Get();
	TestTrue(TEXT("Focused subsequence generation is visible"), Manager.GetProgressForSequencer(*Sequencer).IsSet());
	Manager.ActiveSection.Reset();
	TestFalse(TEXT("Missing section clears progress"), Manager.GetProgressForSequencer(*Sequencer).IsSet());
	Manager.ActiveSection = NestedSection.Get();
	Manager.ActiveSequencer.Reset();
	TestFalse(TEXT("Missing owner clears progress"), Manager.GetProgressForSequencer(*Sequencer).IsSet());
	Manager.ActiveSequencer = Sequencer;
	Manager.State = FAnimGenOfflineGenerationManager::EState::Idle;
	TestFalse(TEXT("Completion or failure clears progress"), Manager.GetProgressForSequencer(*Sequencer).IsSet());
	Manager.ClearActive();

	FAnimGenOfflineGenerationManager* ModuleManager = FAnimGenOfflineModule::GetGenerationManager();
	if (ModuleManager == nullptr)
	{
		AddError(TEXT("Section title checks require the generation manager"));
		return false;
	}
	if (ModuleManager->IsBusy())
	{
		AddError(TEXT("Section title checks require an idle generation manager"));
		return false;
	}
	{
		FAnimGenOfflineRegistry& Registry = FModuleManager::GetModuleChecked<FAnimGenOfflineModule>("AnimGenOffline").GetRegistry();
		Registry.RegisterPoseGenerator(UAnimGenOfflineDrawSplineTestGenerator::StaticClass(), &UAnimGenOfflineRegressionEditor::MakeInstance);
		ON_SCOPE_EXIT
		{
			Registry.RemovePoseGeneratorEditorInstance(Section->GetPoseGenerator());
			Registry.UnregisterPoseGenerator(UAnimGenOfflineDrawSplineTestGenerator::StaticClass());
			ModuleManager->ClearActive();
			ModuleManager->State = FAnimGenOfflineGenerationManager::EState::Idle;
		};
		UAnimGenOfflineDrawSplineTestGenerator* Generator = NewObject<UAnimGenOfflineDrawSplineTestGenerator>(Section.Get());
		Section->SetPoseGenerator(Generator, false);
		const FString GeneratorTitle = Generator->GetClass()->GetDisplayNameText().ToString();
		ModuleManager->State = FAnimGenOfflineGenerationManager::EState::Retargeting;
		ModuleManager->ActiveSection = Section.Get();
		const TSharedRef<FAnimGenOfflineGeneratorSectionEditor> SectionEditor = MakeShared<FAnimGenOfflineGeneratorSectionEditor>(*Section.Get());
		TestEqual(TEXT("Generation status follows Sequencer movement mode"), SectionEditor->GetSectionTitle().ToString(),
			GeneratorTitle + TEXT(" - Movement: Sequencer - Retargeting animation"));
		Generator->SetMovementSource(EAnimGenOfflineMovementSource::GeneratedAnimation);
		TestEqual(TEXT("Generation status follows generated movement mode"), SectionEditor->GetSectionTitle().ToString(),
			GeneratorTitle + TEXT(" - Movement: Generated Animation - Retargeting animation"));
		ModuleManager->ActiveSection = NestedSection.Get();
		TestEqual(TEXT("Another section's generation adds no status"), SectionEditor->GetSectionTitle().ToString(),
			GeneratorTitle + TEXT(" - Movement: Generated Animation"));
		ModuleManager->ClearActive();
		ModuleManager->State = FAnimGenOfflineGenerationManager::EState::Idle;
		TestEqual(TEXT("Completed generation removes its status"), SectionEditor->GetSectionTitle().ToString(),
			GeneratorTitle + TEXT(" - Movement: Generated Animation"));
	}

	bool bFoundOverlay = false;
	for (const FOnCreateSimpleViewOverlayWidget& Factory : UE::Sequencer::SimpleView::FSequencerSimpleViewExtender::GetRegisteredOverlayWidgets())
	{
		if (!Factory.IsBound())
		{
			continue;
		}
		const TSharedPtr<SWidget> Widget = Factory.Execute(Sequencer);
		if (Widget.IsValid() && Widget->GetType() == FName("SAnimGenOfflineSimpleViewProgress"))
		{
			bFoundOverlay = true;
			TestTrue(TEXT("Overlay never intercepts input"), Widget->GetVisibility() == EVisibility::HitTestInvisible);
			TestTrue(TEXT("Overlay is clipped to the timeline"), Widget->GetClipping() == EWidgetClipping::ClipToBounds);
			Widget->SlatePrepass();
			TestTrue(TEXT("Overlay does not change timeline layout"), Widget->GetDesiredSize().IsNearlyZero());
		}
	}
	TestTrue(TEXT("Module registers the Simple view progress overlay"), bFoundOverlay);
	return true;
}

#endif
