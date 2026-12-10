// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifyQueue.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimTypes.h"
#include "AnimInstanceUninitializeTestTypes.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"
#include "GameMapsSettings.h"
#include "Misc/AutomationTest.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

namespace UE::Anim::Tests::Private
{
	/**
	 * A game world that has begun play, holding one actor whose skeletal mesh component is playing a montage. Records
	 * what the anim instance tells gameplay when it is uninitialized.
	 */
	struct FPlayingMontageWorld
	{
		UWorld* World = nullptr;
		AActor* Actor = nullptr;
		UAnimInstance* AnimInstance = nullptr;
		UAnimMontage* Montage = nullptr;

		/** Outlives the world, so its count can be read after the world is destroyed. */
		TStrongObjectPtr<UAnimInstanceUninitializeTestListener> Listener;
		bool bBlendingOutFired = false;

		bool Create(FAutomationTestBase& Test)
		{
			USkeletalMesh* SkeletalMesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/Tutorial/SubEditors/TutorialAssets/Character/TutorialTPP.TutorialTPP"));
			UAnimSequence* Sequence = LoadObject<UAnimSequence>(nullptr, TEXT("/Engine/Tutorial/SubEditors/TutorialAssets/Character/Tutorial_Idle.Tutorial_Idle"));
			if (!Test.TestNotNull(TEXT("skeletal mesh asset loaded"), SkeletalMesh) || !Test.TestNotNull(TEXT("anim sequence asset loaded"), Sequence))
			{
				return false;
			}

			World = UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld*/ false);
			World->AddToRoot();
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			World->InitializeActorsForPlay(FURL());
			World->GetWorldSettings()->NotifyBeginPlay();

			Actor = World->SpawnActor<AActor>();
			USkeletalMeshComponent* MeshComponent = NewObject<USkeletalMeshComponent>(Actor, TEXT("Mesh"));
			MeshComponent->SetAnimationMode(EAnimationMode::AnimationSingleNode);
			MeshComponent->SetSkeletalMesh(SkeletalMesh);
			Actor->SetRootComponent(MeshComponent);
			MeshComponent->RegisterComponent();

			AnimInstance = MeshComponent->GetAnimInstance();
			if (!AnimInstance)
			{
				Test.AddError(TEXT("anim instance was not created"));
				return false;
			}

			Montage = UAnimMontage::CreateSlotAnimationAsDynamicMontage(Sequence, FName("DefaultSlot"));
			const bool bMontagePlaying = Montage && AnimInstance->Montage_Play(Montage) > 0.f;

			const bool bActorInPlay = Test.TestTrue(TEXT("actor has begun play"), Actor->HasActorBegunPlay());
			if (!Test.TestTrue(TEXT("montage playing"), bMontagePlaying) || !bActorInPlay)
			{
				return false;
			}

			// Gameplay commonly destroys its owner from a montage handler (death abilities, one-shot actors), which is
			// what re-enters component unregistration during teardown. These only record the call, so a regression
			// fails a test instead of asserting.
			FOnMontageBlendingOutStarted BlendingOutDelegate = FOnMontageBlendingOutStarted::CreateLambda([this](UAnimMontage*, bool)
				{
					bBlendingOutFired = true;
				});
			AnimInstance->Montage_SetBlendingOutDelegate(BlendingOutDelegate, Montage);

			Listener.Reset(NewObject<UAnimInstanceUninitializeTestListener>());
			AnimInstance->OnAllMontageInstancesEnded.AddDynamic(Listener.Get(), &UAnimInstanceUninitializeTestListener::HandleAllMontageInstancesEnded);

			// Make the anim instance treat a counting notify state as active, so uninitializing it has one to end.
			UAnimInstanceUninitializeTestNotifyState::NotifyEndCount = 0;
			FAnimNotifyEvent NotifyEvent;
			NotifyEvent.NotifyStateClass = NewObject<UAnimInstanceUninitializeTestNotifyState>(Montage);
			AnimInstance->ActiveAnimNotifyState.Add(NotifyEvent);
			AnimInstance->ActiveAnimNotifyEventReference.AddDefaulted();
			return true;
		}

		void Destroy()
		{
			if (World)
			{
				if (World->HasBegunPlay())
				{
					World->EndPlay(EEndPlayReason::Quit);
				}
				World->DestroyWorld(/*bInformEngineOfWorld*/ false);
				GEngine->DestroyWorldContext(World);
				World->RemoveFromRoot();
				World = nullptr;
				CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimInstanceUninitializeOnWorldTeardownTest
	, "System.Engine.Animation.AnimInstance.UninitializeOnWorldTeardownSkipsMontageEvents"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimInstanceUninitializeOnWorldTeardownTest::RunTest(const FString& Parameters)
{
	UE::Anim::Tests::Private::FPlayingMontageWorld Fixture;
	if (Fixture.Create(*this))
	{
		// Same order as UEditorEngine::TeardownPlaySession.
		Fixture.World->BeginTearingDown();
		Fixture.World->EndPlay(EEndPlayReason::EndPlayInEditor);
		Fixture.Destroy();

		TestFalse(TEXT("BlendingOut delegate fired during world teardown"), Fixture.bBlendingOutFired);
		TestEqual(TEXT("OnAllMontageInstancesEnded broadcasts during world teardown"), Fixture.Listener->AllMontageInstancesEndedCount, 0);

		// Notify states release what they hold in NotifyEnd, so they are still ended.
		TestEqual(TEXT("NotifyEnd calls during world teardown"), UAnimInstanceUninitializeTestNotifyState::NotifyEndCount, 1);
	}

	Fixture.Destroy();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimInstanceUninitializeWhileInPlayTest
	, "System.Engine.Animation.AnimInstance.UninitializeInTearingDownWorldKeepsMontageEventsForActorsInPlay"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimInstanceUninitializeWhileInPlayTest::RunTest(const FString& Parameters)
{
	UE::Anim::Tests::Private::FPlayingMontageWorld Fixture;
	if (Fixture.Create(*this))
	{
		// Only actors that have ended play are silenced. One that is unregistered while still in play may live on, so it
		// still needs to hear that its montage stopped.
		Fixture.World->BeginTearingDown();
		Fixture.Actor->UnregisterAllComponents();

		TestTrue(TEXT("BlendingOut delegate fired for an actor still in play"), Fixture.bBlendingOutFired);
		TestEqual(TEXT("OnAllMontageInstancesEnded broadcasts for an actor still in play"), Fixture.Listener->AllMontageInstancesEndedCount, 1);
	}

	Fixture.Destroy();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimInstanceUninitializeDuringSeamlessTravelTest
	, "System.Engine.Animation.AnimInstance.UninitializeDuringSeamlessTravelKeepsMontageEvents"
	, EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimInstanceUninitializeDuringSeamlessTravelTest::RunTest(const FString& Parameters)
{
	UE::Anim::Tests::Private::FPlayingMontageWorld Fixture;
	if (Fixture.Create(*this))
	{
		// With no transition map the handler makes an empty transition world on the spot, so nothing is loaded.
		TGuardValue<FSoftObjectPath> TransitionMapGuard(GetMutableDefault<UGameMapsSettings>()->TransitionMap, FSoftObjectPath());
		FSeamlessTravelHandler& TravelHandler = GEngine->SeamlessTravelHandlerForWorld(Fixture.World);
		TravelHandler.StartTravel(Fixture.World, FURL(nullptr, TEXT("/Engine/Maps/Entry"), TRAVEL_Absolute));
		UWorld* TransitionWorld = const_cast<UWorld*>(TravelHandler.GetLoadedWorld());

		if (TestTrue(TEXT("seamless travel in transition"), TravelHandler.IsInTransition()))
		{
			// Seamless travel ends play on the actors it leaves behind in the old world, while others travel on. A
			// listener on one that travels, such as an ability owned by a player state, must still hear that the montage
			// stopped.
			Fixture.World->BeginTearingDown();
			Fixture.Actor->RouteEndPlay(EEndPlayReason::LevelTransition);
			Fixture.Actor->UnregisterAllComponents();

			TestTrue(TEXT("BlendingOut delegate fired for an actor left behind by seamless travel"), Fixture.bBlendingOutFired);
			TestEqual(TEXT("OnAllMontageInstancesEnded broadcasts for an actor left behind by seamless travel"), Fixture.Listener->AllMontageInstancesEndedCount, 1);
			TestEqual(TEXT("NotifyEnd calls for an actor left behind by seamless travel"), UAnimInstanceUninitializeTestNotifyState::NotifyEndCount, 1);
		}

		// Cancelling only releases the transition world, so tear it down here before it is collected.
		TravelHandler.CancelTravel();
		if (TransitionWorld)
		{
			TransitionWorld->DestroyWorld(/*bInformEngineOfWorld*/ false);
		}

		Fixture.World->EndPlay(EEndPlayReason::LevelTransition);
	}

	Fixture.Destroy();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
