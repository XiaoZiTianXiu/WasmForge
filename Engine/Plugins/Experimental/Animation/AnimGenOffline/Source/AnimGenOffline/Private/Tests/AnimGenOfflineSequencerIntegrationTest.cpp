// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineActorTransformSources.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineRegistry.h"
#include "Tests/AnimGenOfflineRegressionFixtures.h"
#include "Tests/AnimGenOfflineTestFixtures.h"
#include "Tests/AutomationCommon.h"
#include "LevelSequence.h"
#include "ScopedTransaction.h"
#include "Animation/SkeletalMeshActor.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "CameraRig_Rail.h"
#include "CineCameraRigRail.h"
#include "Components/SplineComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "MovieScene.h"
#include "PreviewScene.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Templates/Casts.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

// 1. Create managed authoring and generated transform tracks plus an unrelated muted track with distinct trajectory preferences.
// 2. Mute managed sources and verify their trajectories are suppressed while the unrelated track stays untouched.
// 3. Repeat updates, duplicate the MovieScene, and unmute the copy to verify saved preferences restore independently.
// 4. Switch which source is muted and change preferences while muted, verifying the latest authored choices survive restoration.
// 5. Remove the transform section, last generator section, generator track, and character binding in separate checks.
// 6. Verify each removal restores saved preferences and repeated updates after binding removal remain safe.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineTrajectoryVisibilityTest, "Animation.AnimGenOffline.Core.Sequencer.TrajectoryVisibility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineTrajectoryVisibilityTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;

	TStrongObjectPtr<UMovieScene> MovieScene(NewObject<UMovieScene>());
	const FGuid Binding = MovieScene->AddPossessable(TEXT("Character"), AActor::StaticClass());
	UAnimGenOfflineGeneratorTrack* Sources = MovieScene->AddTrack<UAnimGenOfflineGeneratorTrack>(Binding);
	Sources->UMovieSceneTrack::AddSection(*Sources->CreateNewSection());
	UMovieScene3DTransformTrack* AuthoringTrack = MovieScene->AddTrack<UMovieScene3DTransformTrack>(Binding);
	UMovieScene3DTransformTrack* GeneratedTrack = NewObject<UMovieScene3DTransformTrack>(MovieScene.Get());
	TestTrue(TEXT("Add generated track"), MovieScene->AddGivenTrack(GeneratedTrack, Binding));
	Sources->AuthoringTransformTrack = AuthoringTrack;
	Sources->GeneratedTransformTrack = GeneratedTrack;

	const auto AddTransformSection = [](UMovieScene3DTransformTrack& Track, EShow3DTrajectory Visibility)
	{
		UMovieScene3DTransformSection* Section = CastChecked<UMovieScene3DTransformSection>(Track.CreateNewSection());
		Section->SetShow3DTrajectory(Visibility);
		Track.UMovieSceneTrack::AddSection(*Section);
		return Section;
	};
	const EShow3DTrajectory Preferences[] = {
		EShow3DTrajectory::EST_Always, EShow3DTrajectory::EST_OnlyWhenSelected, EShow3DTrajectory::EST_Never
	};
	for (EShow3DTrajectory Preference : Preferences)
	{
		AddTransformSection(*AuthoringTrack, Preference);
	}
	UMovieScene3DTransformSection* GeneratedSection = AddTransformSection(*GeneratedTrack, EShow3DTrajectory::EST_Always);
	const FGuid OtherBinding = MovieScene->AddPossessable(TEXT("OtherCharacter"), AActor::StaticClass());
	UMovieScene3DTransformTrack* OtherTrack = MovieScene->AddTrack<UMovieScene3DTransformTrack>(OtherBinding);
	UMovieScene3DTransformSection* OtherSection = AddTransformSection(*OtherTrack, EShow3DTrajectory::EST_Always);
	OtherTrack->SetEvalDisabled(true);

	AuthoringTrack->SetEvalDisabled(true);
	UpdateActorTransformTrajectoryVisibility(*Sources);
	for (UMovieSceneSection* Section : AuthoringTrack->GetAllSections())
	{
		TestEqual(TEXT("Muted authored trajectory stays hidden"),
			CastChecked<UMovieScene3DTransformSection>(Section)->GetShow3DTrajectory(), EShow3DTrajectory::EST_Never);
	}
	TestEqual(TEXT("Active generated trajectory keeps its preference"), GeneratedSection->GetShow3DTrajectory(), EShow3DTrajectory::EST_Always);
	TestEqual(TEXT("Unrelated muted track keeps its preference"), OtherSection->GetShow3DTrajectory(), EShow3DTrajectory::EST_Always);
	UpdateActorTransformTrajectoryVisibility(*Sources);
	TestEqual(TEXT("Repeated updates retain only overridden preferences"), Sources->SuppressedTrajectorySettings.Num(), 2);

	TStrongObjectPtr<UMovieScene> Duplicate(DuplicateObject<UMovieScene>(MovieScene.Get(), GetTransientPackage()));
	UAnimGenOfflineGeneratorTrack* DuplicateSources = FindActorTransformSources(Duplicate.Get(), Binding);
	if (!TestNotNull(TEXT("Duplicate retains source associations"), DuplicateSources))
	{
		return false;
	}
	DuplicateSources->AuthoringTransformTrack->SetEvalDisabled(false);
	UpdateActorTransformTrajectoryVisibility(*DuplicateSources);
	for (int32 SectionIndex = 0; SectionIndex < UE_ARRAY_COUNT(Preferences); ++SectionIndex)
	{
		TestEqual(TEXT("Duplicate restores each authored preference"),
			CastChecked<UMovieScene3DTransformSection>(DuplicateSources->AuthoringTransformTrack->GetAllSections()[SectionIndex])->GetShow3DTrajectory(),
			Preferences[SectionIndex]);
	}
	TestEqual(TEXT("Duplicate restoration leaves original hidden"),
		CastChecked<UMovieScene3DTransformSection>(AuthoringTrack->GetAllSections()[0])->GetShow3DTrajectory(), EShow3DTrajectory::EST_Never);

	AuthoringTrack->SetEvalDisabled(false);
	GeneratedTrack->SetEvalDisabled(true);
	UpdateActorTransformTrajectoryVisibility(*Sources);
	for (int32 SectionIndex = 0; SectionIndex < UE_ARRAY_COUNT(Preferences); ++SectionIndex)
	{
		TestEqual(TEXT("Unmuting restores each authored preference"),
			CastChecked<UMovieScene3DTransformSection>(AuthoringTrack->GetAllSections()[SectionIndex])->GetShow3DTrajectory(), Preferences[SectionIndex]);
	}
	TestEqual(TEXT("Muted generated trajectory stays hidden"), GeneratedSection->GetShow3DTrajectory(), EShow3DTrajectory::EST_Never);
	GeneratedSection->SetShow3DTrajectory(EShow3DTrajectory::EST_OnlyWhenSelected);
	UpdateActorTransformTrajectoryVisibility(*Sources);
	TestEqual(TEXT("Preference changes while muted remain hidden"), GeneratedSection->GetShow3DTrajectory(), EShow3DTrajectory::EST_Never);
	GeneratedTrack->UMovieSceneTrack::RemoveSection(*GeneratedSection);
	UpdateActorTransformTrajectoryVisibility(*Sources);
	TestEqual(TEXT("Removed section recovers its latest preference"), GeneratedSection->GetShow3DTrajectory(), EShow3DTrajectory::EST_OnlyWhenSelected);
	TestTrue(TEXT("Removed section releases saved preference"), Sources->SuppressedTrajectorySettings.IsEmpty());

	GeneratedTrack->UMovieSceneTrack::AddSection(*GeneratedSection);
	UpdateActorTransformTrajectoryVisibility(*Sources);
	Sources->UMovieSceneTrack::RemoveSection(*Sources->GetAllSections()[0]);
	UpdateActorTransformTrajectoryVisibility(*Sources);
	TestEqual(TEXT("Removing the final generator section restores trajectories"), GeneratedSection->GetShow3DTrajectory(), EShow3DTrajectory::EST_OnlyWhenSelected);
	Sources->UMovieSceneTrack::AddSection(*Sources->CreateNewSection());
	UpdateActorTransformTrajectoryVisibility(*Sources);
	TestTrue(TEXT("Remove generator track"), MovieScene->RemoveTrack(*Sources));
	UpdateActorTransformTrajectoryVisibility(*Sources);
	TestEqual(TEXT("Removing generator track restores trajectories"), GeneratedSection->GetShow3DTrajectory(), EShow3DTrajectory::EST_OnlyWhenSelected);
	TestTrue(TEXT("Removed generator track releases saved preferences"), Sources->SuppressedTrajectorySettings.IsEmpty());
	TestTrue(TEXT("Restore generator track for binding removal"), MovieScene->AddGivenTrack(Sources, Binding));
	UpdateActorTransformTrajectoryVisibility(*Sources);
	TestEqual(TEXT("Muted trajectory is suppressed before binding removal"), GeneratedSection->GetShow3DTrajectory(), EShow3DTrajectory::EST_Never);
	TestTrue(TEXT("Remove character binding"), MovieScene->RemovePossessable(Binding));
	TestNull(TEXT("Removed character binding is unavailable"), MovieScene->FindBinding(Binding));
	UpdateActorTransformTrajectoryVisibility(*Sources);
	TestEqual(TEXT("Removing the binding restores trajectories"), GeneratedSection->GetShow3DTrajectory(), EShow3DTrajectory::EST_OnlyWhenSelected);
	TestTrue(TEXT("Removed binding releases saved preferences"), Sources->SuppressedTrajectorySettings.IsEmpty());
	UpdateActorTransformTrajectoryVisibility(*Sources);
	TestTrue(TEXT("Repeated updates without a binding leave preferences restored"), Sources->SuppressedTrajectorySettings.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineClosedSequenceMemoryTest, "Animation.AnimGenOffline.Core.Tests.Memory.ClosedSequence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineClosedSequenceMemoryTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline::Tests;

	if (!IsUnattendedTestEditor())
	{
		AddWarning(TEXT("Undo history reclamation requires an unattended test editor."));
		return true;
	}
	const TSharedRef<UE::AnimGenOffline::FAnimGenOfflineRegistry> Registry = MakeShared<UE::AnimGenOffline::FAnimGenOfflineRegistry>();
	Registry->RegisterPoseGenerator(UAnimGenOfflineRegressionGenerator::StaticClass(), &UAnimGenOfflineRegressionEditor::MakeInstance);
	TWeakObjectPtr<UAnimGenOfflinePoseGeneratorEditor> RetiredEditor;
	TWeakObjectPtr<UAnimGenOfflineRegressionGenerator> RetiredGenerator;
	TWeakObjectPtr<ULevelSequence> RetiredSequence;
	TWeakObjectPtr<UMovieScene> RetiredMovieScene;
	{
		FAnimGenOfflineTestLevelSequence Sequence(TEXT("LS_TestMemoryCleanup"));
		ULevelSequence* LevelSequence = Sequence.GetLevelSequence();
		UMovieScene* MovieScene = Sequence.GetMovieScene();
		if (!LevelSequence || !MovieScene)
		{
			AddError(TEXT("The test sequence and movie scene must exist."));
			return false;
		}
		const TStrongObjectPtr<UAnimGenOfflineRegressionGenerator> Generator(NewObject<UAnimGenOfflineRegressionGenerator>(MovieScene));
		UAnimGenOfflineRegressionGenerator* GeneratorObject = Generator.Get();
		if (!GeneratorObject)
		{
			AddError(TEXT("Memory reclamation requires a generator."));
			return false;
		}
		RetiredGenerator = GeneratorObject;
		RetiredEditor = Registry->GetOrCreatePoseGeneratorEditor(GeneratorObject);
		if (!RetiredEditor.IsValid())
		{
			AddError(TEXT("Memory reclamation requires a generator editor."));
			return false;
		}
		TestTrue(TEXT("Cleanup with a live generator completes"), ReleaseTestMemory());
		TestNotNull(TEXT("Live generators retain their editor"), RetiredEditor.GetEvenIfUnreachable());
		TestEqual(TEXT("Live generators reuse their editor"), Registry->GetOrCreatePoseGeneratorEditor(GeneratorObject), RetiredEditor.Get());
		const TStrongObjectPtr<UAnimGenOfflineRegressionGenerator> Duplicate(DuplicateObject<UAnimGenOfflineRegressionGenerator>(GeneratorObject, GetTransientPackage()));
		if (!Duplicate)
		{
			AddError(TEXT("Memory reclamation requires a duplicated generator."));
			return false;
		}
		TestNull(TEXT("Duplicated generators start without an editor instance"), Registry->FindPoseGeneratorEditor(Duplicate.Get()));
		RetiredSequence = LevelSequence;
		RetiredMovieScene = MovieScene;
		{
			const FScopedTransaction Transaction(NSLOCTEXT("AnimGenOfflineTests", "MemoryTransaction", "Test sequence edit"));
			MovieScene->Modify();
			MovieScene->SetPlaybackRange(0, 100);
		}
		Sequence.Close();
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Registry, RetiredEditor, RetiredGenerator, RetiredSequence, RetiredMovieScene]()
	{
		const TStrongObjectPtr<UObject> ReferencedObject(NewObject<UMovieScene>(GetTransientPackage(), NAME_None, RF_Standalone));
		const TWeakObjectPtr<UObject> UnreferencedObject(NewObject<UMovieScene>(GetTransientPackage(), NAME_None, RF_Standalone));
		const TWeakObjectPtr<UObject> PreservedObject(ReferencedObject.Get());
		UObject* ReferencedFixture = ReferencedObject.Get();
		if (!ReferencedFixture || !UnreferencedObject.IsValid())
		{
			AddError(TEXT("Memory reclamation requires two standalone fixture objects."));
			return true;
		}
		TestTrue(TEXT("Ordinary test cleanup completes"), ReleaseTestMemory());
		TestNull(TEXT("Closed generators are destroyed while the registry stays alive"), RetiredGenerator.GetEvenIfUnreachable());
		TestNull(TEXT("Closed generator editors are destroyed"), RetiredEditor.GetEvenIfUnreachable());
		TestNull(TEXT("Closed test sequence is fully destroyed"), RetiredSequence.GetEvenIfUnreachable());
		TestNull(TEXT("Transactional test data is fully destroyed"), RetiredMovieScene.GetEvenIfUnreachable());
		TestNotNull(TEXT("Ordinary cleanup retains standalone assets"), UnreferencedObject.GetEvenIfUnreachable());
		TestTrue(TEXT("Explicit asset cleanup completes"), ReleaseTestMemory(true));
		TestNull(TEXT("Unreferenced standalone assets are destroyed"), UnreferencedObject.GetEvenIfUnreachable());
		TestNotNull(TEXT("Strongly referenced assets remain alive"), PreservedObject.GetEvenIfUnreachable());
		ReferencedFixture->ClearFlags(RF_Standalone);
		Registry->UnregisterPoseGenerator(UAnimGenOfflineRegressionGenerator::StaticClass());
		return true;
	}));
	return true;
}

// 1. Attach a character to a child rail mounted on a parent rail, then change both rails without ticking them.
// 2. Update the attach parent rails and verify that ticking the rails again, parent first, leaves the character in place.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineNestedRailUpdateTest, "Animation.AnimGenOffline.Core.Sequencer.NestedRailUpdateOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineNestedRailUpdateTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;

	FPreviewScene PreviewScene(FPreviewScene::ConstructionValues().SetEditor(true).ShouldSimulatePhysics(false));
	UWorld* World = PreviewScene.GetWorld();
	if (!World)
	{
		AddError(TEXT("The nested rail fixture requires an editor world."));
		return false;
	}
	ACameraRig_Rail* ParentRail = World->SpawnActor<ACameraRig_Rail>();
	ACineCameraRigRail* ChildRail = World->SpawnActor<ACineCameraRigRail>();
	ASkeletalMeshActor* Character = World->SpawnActor<ASkeletalMeshActor>();
	if (!ParentRail || !ChildRail || !Character)
	{
		AddError(TEXT("The nested rail fixture actors could not be spawned."));
		return false;
	}
	USplineComponent* ParentSpline = ParentRail->GetRailSplineComponent();
	if (!ParentSpline || ParentSpline->GetNumberOfSplinePoints() < 2)
	{
		AddError(TEXT("The nested rail fixture requires a parent rail spline with two points."));
		return false;
	}
	ChildRail->AttachToActor(ParentRail, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	Character->AttachToActor(ChildRail, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	ParentRail->Tick(0.0f);
	ChildRail->Tick(0.0f);

	// The parent mount turns with its rail while the child mount keeps the X of its own actor.
	// The child mount therefore lands elsewhere when the child ticks before its parent has turned it.
	ParentSpline->SetLocationAtSplinePoint(1, FVector(0.0, 500.0, 0.0), ESplineCoordinateSpace::Local);
	ParentRail->bLockOrientationToRail = true;
	ParentRail->CurrentPositionOnRail = 0.5f;
	ChildRail->bUseAbsolutePosition = false;
	ChildRail->bLockOrientationToRail = false;
	ChildRail->bAttachLocationX = false;
	ChildRail->CurrentPositionOnRail = 1.0f;

	FAnimGenOfflineEditorHelpers::UpdateAttachParentRails(*Character);
	const FVector UpdatedLocation = Character->GetActorLocation();
	TestFalse(TEXT("The parent rail turns the child rail"), ChildRail->GetActorQuat().IsIdentity(UE_KINDA_SMALL_NUMBER));
	TestFalse(TEXT("The child rail carries the character along its turned spline"),
		UpdatedLocation.Equals(ChildRail->GetActorLocation(), 1.0));

	ParentRail->Tick(0.0f);
	ChildRail->Tick(0.0f);
	TestTrue(TEXT("A parent first tick has nothing left to correct"), Character->GetActorLocation().Equals(UpdatedLocation, 0.01));
	return true;
}

#endif
