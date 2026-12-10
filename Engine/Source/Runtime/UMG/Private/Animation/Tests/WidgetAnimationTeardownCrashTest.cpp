// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"

#include "Animation/UMGSequenceTickManager.h"
#include "Animation/WidgetAnimation.h"
#include "Animation/WidgetAnimationBinding.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "WidgetAnimationTeardownTestWidget.h"

#include "MovieScene.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Sections/MovieSceneFloatSection.h"
#include "Tracks/MovieSceneFloatTrack.h"

#include "EntitySystem/EntityAllocationIterator.h"
#include "EntitySystem/MovieSceneEntityManager.h"
#include "EntitySystem/MovieSceneEntitySystemLinker.h"

#if WITH_DEV_AUTOMATION_TESTS

// Plays a real widget animation so it imports entities into the shared linker, then releases its
// animation data while the entity manager is locked down. Releasing runs through
// UUserWidget::DisableAnimations -> FWidgetAnimationState::RemoveEvaluationData, which unlinks the
// animation's entities. The test confirms that unlink is skipped while the manager cannot change
// structure, leaving the manager intact.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWidgetAnimationTeardownCrashTest,
		"System.Engine.UMG.WidgetAnimationTeardownDuringEvaluation",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWidgetAnimationTeardownCrashTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene;

	// A user widget that owns a widget animation, ticked by the global UMG tick manager.
	TStrongObjectPtr<UWidgetAnimationTeardownTestWidget> UserWidget(NewObject<UWidgetAnimationTeardownTestWidget>(GetTransientPackage()));
	UserWidget->WidgetTree = NewObject<UWidgetTree>(UserWidget.Get(), TEXT("WidgetTree"));
	UserWidget->AnimationTickManager = UUMGSequenceTickManager::Get(UserWidget.Get());
	UTEST_NOT_NULL(TEXT("Tick manager exists"), UserWidget->AnimationTickManager.Get());

	// A minimal animation that drives the widget's own RenderOpacity, so playing it imports entities.
	TStrongObjectPtr<UWidgetAnimation> Animation(NewObject<UWidgetAnimation>(UserWidget.Get(), TEXT("TestAnim")));
	UMovieScene* MovieScene = NewObject<UMovieScene>(Animation.Get(), TEXT("MovieScene"));
	Animation->MovieScene = MovieScene;
	MovieScene->SetPlaybackRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(1000)));

	const FGuid PossessableGuid = MovieScene->AddPossessable(TEXT("Root"), UUserWidget::StaticClass());

	UMovieSceneFloatTrack* Track = MovieScene->AddTrack<UMovieSceneFloatTrack>(PossessableGuid);
	UTEST_NOT_NULL(TEXT("Float track created"), Track);
	Track->SetPropertyNameAndPath(TEXT("RenderOpacity"), TEXT("RenderOpacity"));

	UMovieSceneFloatSection* Section = Cast<UMovieSceneFloatSection>(Track->CreateNewSection());
	UTEST_NOT_NULL(TEXT("Float section created"), Section);
	Section->SetRange(TRange<FFrameNumber>::All());
	FMovieSceneFloatChannel& Channel = Section->GetChannel();
	Channel.SetDefault(1.0f);
	Channel.AddConstantKey(FFrameNumber(0), 1.0f);
	Channel.AddConstantKey(FFrameNumber(1000), 0.0f);
	Track->AddSection(*Section);

	FWidgetAnimationBinding Binding;
	Binding.WidgetName = UserWidget->GetFName();
	Binding.AnimationGuid = PossessableGuid;
	Binding.bIsRootWidget = true;
	Animation->AnimationBindings.Add(Binding);

	// Play and evaluate once so the animation imports its entities into the shared linker.
	UserWidget->PlayAnimation(Animation.Get());
	UserWidget->AnimationTickManager->ForceFlush();
	UTEST_TRUE(TEXT("Animation is playing after flush"), UserWidget->IsAnyAnimationPlaying());

	UMovieSceneEntitySystemLinker* Linker = UserWidget->AnimationTickManager->GetLinker();
	UTEST_NOT_NULL(TEXT("Linker exists"), Linker);

	// The entity count drives the assertions below, so the teardown's effect is observable and the test
	// fails loudly rather than passing vacuously if nothing was imported.
	const auto CountEntities = [](FEntityManager& Manager) -> int32
	{
		FEntityComponentFilter Filter;
		int32 Count = 0;
		for (const FEntityAllocation* Allocation : Manager.Iterate(&Filter))
		{
			Count += Allocation->Num();
		}
		return Count;
	};
	const int32 ImportedEntityCount = CountEntities(Linker->EntityManager);
	UTEST_TRUE(TEXT("Animation imported entities into the linker"), ImportedEntityCount > 0);

	// A teardown while the manager is locked must skip the unlink, leaving the entities untouched.
	Linker->EntityManager.LockDown();
	UserWidget->ReleaseAnimationData();
	Linker->EntityManager.ReleaseLockDown();
	UTEST_EQUAL(TEXT("Locked teardown left the entities untouched"), CountEntities(Linker->EntityManager), ImportedEntityCount);

	// Once the manager is idle the teardown proceeds and the animation's entities are released.
	UserWidget->ReleaseAnimationData();
	UserWidget->TearDownAllAnimations();
	UserWidget->AnimationTickManager->ForceFlush();
	UTEST_TRUE(TEXT("Idle teardown released the entities"), CountEntities(Linker->EntityManager) < ImportedEntityCount);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
