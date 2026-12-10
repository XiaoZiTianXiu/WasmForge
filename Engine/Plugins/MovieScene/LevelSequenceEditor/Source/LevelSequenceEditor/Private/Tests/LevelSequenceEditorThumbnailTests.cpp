// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelSequenceEditorSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Editor.h"
#include "GameFramework/Actor.h"
#include "ISequencer.h"
#include "ISequencerSection.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "LevelSequenceEditorTestScriptCall.h"
#include "Misc/AutomationTest.h"
#include "Misc/FrameNumber.h"
#include "Misc/Guid.h"
#include "MVVM/SectionModelStorageExtension.h"
#include "MVVM/ViewModels/SectionModel.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "MovieScene.h"
#include "MovieSceneObjectBindingID.h"
#include "MovieSceneSection.h"
#include "MovieSceneSignedObject.h"
#include "MovieSceneTrack.h"
#include "Sections/MovieSceneCameraCutSection.h"
#include "Sections/MovieSceneSubSection.h"
#include "SequencerSectionPainter.h"
#include "Templates/SharedPointer.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneCameraCutTrack.h"
#include "Tracks/MovieSceneCinematicShotTrack.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace UE::LevelSequenceEditor::Tests
{

/**
 * A level sequence opened in Sequencer for the fixture's lifetime, with a camera cut section and a shot section, which
 * draw thumbnails, a possessable's transform section, which does not, and a camera cut section in the shot's child sequence,
 * which Sequencer does not show while the root is focused.
 */
struct FOpenThumbnailSequence
{
	FOpenThumbnailSequence()
	{
		const FString FolderPath = FString::Printf(TEXT("/Game/Automation/LevelSequenceEditorThumbnails/%s"), *FGuid::NewGuid().ToString());
		Package.Reset(CreatePackage(*(FolderPath + TEXT("/Sequence"))));
		ChildPackage.Reset(CreatePackage(*(FolderPath + TEXT("/Child"))));
		Sequence.Reset(NewObject<ULevelSequence>(Package.Get(), TEXT("Sequence"), RF_Public | RF_Standalone | RF_Transactional));
		Sequence->Initialize();
		Child.Reset(NewObject<ULevelSequence>(ChildPackage.Get(), TEXT("Child"), RF_Public | RF_Standalone | RF_Transactional));
		Child->Initialize();

		UMovieScene* const MovieScene = Sequence->GetMovieScene();
		UMovieScene* const ChildMovieScene = Child->GetMovieScene();
		const int32 Duration = MovieScene->GetTickResolution().AsFrameNumber(4.0).Value;
		MovieScene->SetPlaybackRange(FFrameNumber(0), Duration);
		ChildMovieScene->SetPlaybackRange(FFrameNumber(0), Duration);

		CameraCutSection = AddCameraCut(*MovieScene);
		ChildCameraCutSection = AddCameraCut(*ChildMovieScene);
		UMovieSceneCinematicShotTrack* const ShotTrack = MovieScene->AddTrack<UMovieSceneCinematicShotTrack>();
		ShotSection = ShotTrack->AddSequence(Child.Get(), FFrameNumber(0), Duration);
		const FGuid Guid = MovieScene->AddPossessable(TEXT("Moved"), AActor::StaticClass());
		UMovieScene3DTransformTrack* const TransformTrack = MovieScene->AddTrack<UMovieScene3DTransformTrack>(Guid);
		TransformSection = TransformTrack->CreateNewSection();
		TransformTrack->AddSection(*TransformSection);
		Package->SetDirtyFlag(false);
		ChildPackage->SetDirtyFlag(false);

		bOpened = ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Sequence.Get());
	}

	~FOpenThumbnailSequence()
	{
		if (bOpened)
		{
			ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
		}

		Sequence->ClearFlags(RF_Public | RF_Standalone);
		Child->ClearFlags(RF_Public | RF_Standalone);
		Package->SetDirtyFlag(false);
		ChildPackage->SetDirtyFlag(false);
	}

	/** Adds a camera cut track to InMovieScene with one section, bound to no camera, spanning its playback range */
	static UMovieSceneCameraCutSection* AddCameraCut(UMovieScene& InMovieScene)
	{
		UMovieSceneCameraCutTrack* const Track = CastChecked<UMovieSceneCameraCutTrack>(InMovieScene.AddCameraCutTrack(UMovieSceneCameraCutTrack::StaticClass()));
		return Track->AddNewCameraCut(FMovieSceneObjectBindingID(), FFrameNumber(0));
	}

	TStrongObjectPtr<UPackage> Package;
	TStrongObjectPtr<UPackage> ChildPackage;
	TStrongObjectPtr<ULevelSequence> Sequence;
	TStrongObjectPtr<ULevelSequence> Child;
	UMovieSceneCameraCutSection* CameraCutSection = nullptr;
	UMovieSceneCameraCutSection* ChildCameraCutSection = nullptr;
	UMovieSceneSubSection* ShotSection = nullptr;
	UMovieSceneSection* TransformSection = nullptr;
	bool bOpened = false;
};

/** Calls RefreshThumbnails on InSubsystem with InSections through a script frame and returns the errors it raised */
static FString RefreshThumbnailsFromScript(ULevelSequenceEditorSubsystem& InSubsystem, const TArray<UMovieSceneSection*>& InSections)
{
	FScriptCall Call(&InSubsystem, TEXT("RefreshThumbnails"));
	Call.Param<TArray<UMovieSceneSection*>>(TEXT("Sections")) = InSections;
	return Call.CallAndCaptureErrors();
}

/** A section interface that counts the thumbnail refreshes dispatched to it, standing in for a thumbnail section's view */
class FCountingThumbnailSection : public ISequencerSection
{
public:
	explicit FCountingThumbnailSection(UMovieSceneSection* const InSection)
		: Section(InSection)
	{
	}

	virtual UMovieSceneSection* GetSectionObject() override
	{
		return Section;
	}

	virtual int32 OnPaintSection(FSequencerSectionPainter& InPainter) const override
	{
		return InPainter.LayerId;
	}

	virtual bool HasThumbnails() const override
	{
		return true;
	}

	virtual void RefreshThumbnails() override
	{
		++RefreshCount;
	}

	UMovieSceneSection* const Section;
	int32 RefreshCount = 0;
};

} // namespace UE::LevelSequenceEditor::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorThumbnailTests,
	"AI.Sequencer.LevelSequenceEditorTools.Thumbnails",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLevelSequenceEditorThumbnailTests::RunTest(const FString& Parameters)
{
	using namespace UE::LevelSequenceEditor::Tests;

	ULevelSequenceEditorSubsystem* const Subsystem = GEditor ? GEditor->GetEditorSubsystem<ULevelSequenceEditorSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Level sequence editor subsystem"), Subsystem) || !Subsystem)
	{
		return false;
	}

	const FOpenThumbnailSequence Fixture;
	if (!TestTrue(TEXT("The fixture sequence is open in Sequencer"), Fixture.bOpened))
	{
		return false;
	}

	TestTrue(TEXT("RefreshThumbnails accepts the camera cut and shot sections"),
		RefreshThumbnailsFromScript(*Subsystem, { Fixture.CameraCutSection, Fixture.ShotSection }).IsEmpty());
	TestTrue(TEXT("RefreshThumbnails accepts no sections"), RefreshThumbnailsFromScript(*Subsystem, {}).IsEmpty());
	TestTrue(TEXT("RefreshThumbnails rejects a null section"),
		RefreshThumbnailsFromScript(*Subsystem, { Fixture.CameraCutSection, nullptr }).Contains(TEXT("section 1 is null")));
	TestTrue(TEXT("RefreshThumbnails rejects a section without thumbnails"),
		RefreshThumbnailsFromScript(*Subsystem, { Fixture.TransformSection }).Contains(TEXT("has no thumbnails")));
	TestTrue(TEXT("RefreshThumbnails rejects a section the Sequencer does not show"),
		RefreshThumbnailsFromScript(*Subsystem, { Fixture.ChildCameraCutSection }).Contains(TEXT("does not show")));

	// A section added while the Sequencer is open gets its section model at the deferred change flush, which RefreshThumbnails
	// runs itself, so a model registered for the new section beforehand is the one the Sequencer attaches and dispatches to
	using namespace UE::Sequencer;
	const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
	FSectionModelStorageExtension* const SectionModels = Sequencer->GetViewModel()->GetRootModel()->CastDynamic<FSectionModelStorageExtension>();
	if (!TestNotNull(TEXT("The Sequencer's section models"), SectionModels))
	{
		return false;
	}

	UMovieSceneTrack* const TransformTrack = Fixture.TransformSection->GetTypedOuter<UMovieSceneTrack>();
	TransformTrack->Modify();
	UMovieSceneSection* const AddedSection = TransformTrack->CreateNewSection();
	TransformTrack->AddSection(*AddedSection);
	const TSharedRef<FCountingThumbnailSection> Counting = MakeShared<FCountingThumbnailSection>(AddedSection);
	const TSharedPtr<FSectionModel> CountingModel = SectionModels->CreateModelForSection(AddedSection, Counting);
	TestFalse(TEXT("The added section's model is not attached before the flush"), CountingModel->GetParent().IsValid());
	TestTrue(TEXT("RefreshThumbnails rejects a list before redrawing any of it"),
		RefreshThumbnailsFromScript(*Subsystem, { AddedSection, Fixture.TransformSection }).Contains(TEXT("has no thumbnails")));
	TestEqual(TEXT("A rejected list redraws nothing"), Counting->RefreshCount, 0);
	TestTrue(TEXT("RefreshThumbnails accepts the added section"), RefreshThumbnailsFromScript(*Subsystem, { AddedSection }).IsEmpty());
	TestEqual(TEXT("The added section's thumbnails are refreshed once"), Counting->RefreshCount, 1);
	TestTrue(TEXT("The flush attached the added section's model"), CountingModel->GetParent().IsValid());

	// Inside an explicit defer scope, which an open transaction holds, the change waits for the scope to end instead, and the
	// forced flush still attaches the model
	{
		const UE::MovieScene::FScopedSignedObjectModifyDefer DeferScope;
		TransformTrack->Modify();
		UMovieSceneSection* const DeferredSection = TransformTrack->CreateNewSection();
		TransformTrack->AddSection(*DeferredSection);
		const TSharedRef<FCountingThumbnailSection> DeferredCounting = MakeShared<FCountingThumbnailSection>(DeferredSection);
		const TSharedPtr<FSectionModel> DeferredModel = SectionModels->CreateModelForSection(DeferredSection, DeferredCounting);
		TestFalse(TEXT("The deferred section's model is not attached before the flush"), DeferredModel->GetParent().IsValid());
		TestTrue(TEXT("RefreshThumbnails accepts a section added inside a defer scope"),
			RefreshThumbnailsFromScript(*Subsystem, { DeferredSection }).IsEmpty());
		TestEqual(TEXT("The deferred section's thumbnails are refreshed once"), DeferredCounting->RefreshCount, 1);
		TestTrue(TEXT("The forced flush attached the deferred section's model"), DeferredModel->GetParent().IsValid());
	}

	return true;
}

#endif
