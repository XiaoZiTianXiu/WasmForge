// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoverTestPhysicsWorld.h"

#include "MoverTestObjectSimulation.h"
#include "MoverTestTypes.h"
#include "MoverComponent.h"
#include "MoverLog.h"
#include "DefaultMovementSet/CharacterMoverSimulationTypes.h"
#include "DefaultMovementSet/Modes/AsyncFallingMode.h"
#include "DefaultMovementSet/Modes/FallingMode.h"
#include "DefaultMovementSet/Modes/WalkingMode.h"
#include "MoveForwardMode.h"

#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameEngine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/WorldSettings.h"
#include "Logging/LogScopedVerbosityOverride.h"
#include "Misc/PackageName.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicsPublic.h"
#include "Serialization/AsyncLoading2.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::Mover::Test
{
	namespace
	{
		constexpr float CapsuleRadius = 34.0f;
		constexpr float CapsuleHalfHeight = 88.0f;
		const FVector Gravity(0.0, 0.0, -980.0);

		bool bGamePhysInitializationAttempted = false;
		bool bGamePhysInitialized = false;
	}

	bool EnsureGamePhysInitialized()
	{
		if (!bGamePhysInitializationAttempted)
		{
			bGamePhysInitialized = InitGamePhys();
			bGamePhysInitializationAttempted = true;
		}

		return bGamePhysInitialized;
	}

	void ShutdownGamePhys()
	{
		if (bGamePhysInitialized)
		{
			TermGamePhys();
			bGamePhysInitialized = false;
		}
	}

	const TCHAR* LexToString(const EFallingModeKind ModeKind)
	{
		switch (ModeKind)
		{
		case EFallingModeKind::Sync:
			return TEXT("UFallingMode");
		case EFallingModeKind::Async:
			return TEXT("UAsyncFallingMode");
		default:
			checkNoEntry();
			return TEXT("Unknown");
		}
	}

	FMoverLogCounter::FMoverLogCounter(const FName InCategory, const ELogVerbosity::Type InMinimumVerbosity, const TCHAR* InMessageSubstring)
		: CategoryName(InCategory)
		, MinimumVerbosity(InMinimumVerbosity)
		, MessageSubstring(InMessageSubstring != nullptr ? InMessageSubstring : TEXT(""))
	{
		GLog->AddOutputDevice(this);
	}

	FMoverLogCounter::~FMoverLogCounter()
	{
		GLog->RemoveOutputDevice(this);
	}

	void FMoverLogCounter::Serialize(const TCHAR* Message, const ELogVerbosity::Type Verbosity, const FName& Category)
	{
		const uint8 MessageVerbosity = static_cast<uint8>(Verbosity & ELogVerbosity::VerbosityMask);
		const uint8 RequestedVerbosity = static_cast<uint8>(MinimumVerbosity & ELogVerbosity::VerbosityMask);
		if (Category == CategoryName && MessageVerbosity <= RequestedVerbosity &&
			(MessageSubstring.IsEmpty() || FCString::Strstr(Message, *MessageSubstring) != nullptr))
		{
			++Count;
		}
	}

	bool FMoverLogCounter::CanBeUsedOnAnyThread() const
	{
		return true;
	}

	bool FMoverLogCounter::CanBeUsedOnMultipleThreads() const
	{
		return true;
	}

	int32 FMoverLogCounter::Get() const
	{
		GLog->Flush();
		return Count.load();
	}

	FMoverPhysicsTestWorld::FMoverPhysicsTestWorld()
	{
		if (!EnsureGamePhysInitialized())
		{
			return;
		}

		// Bodies resolve their physical material through the engine's default, and world creation needs the engine's world
		// settings class. There's no engine in this program, so stand one in for the duration of the test.
		PreviousEngine = GEngine;
		if (GEngine == nullptr)
		{
			TestEngine = NewObject<UGameEngine>(GetTransientPackage(), NAME_None, RF_Transient);
			TestEngine->AddToRoot();
			// Normally resolved from config by UEngine::InitializeObjectReferences, which this program never runs
			TestEngine->WorldSettingsClass = AWorldSettings::StaticClass();
			GEngine = TestEngine;
		}
		PreviousDefaultPhysMaterial = GEngine->DefaultPhysMaterial;
		if (GEngine->DefaultPhysMaterial == nullptr)
		{
			TestPhysMaterial = NewObject<UPhysicalMaterial>(GetTransientPackage(), NAME_None, RF_Transient);
			TestPhysMaterial->AddToRoot();
			GEngine->DefaultPhysMaterial = TestPhysMaterial;
		}

		// Skip the render scene: it isn't needed for collision queries. That also skips the physics scene, which is created below.
		FWorldInitializationValues InitializationValues;
		InitializationValues.InitializeScenes(false)
			.AllowAudioPlayback(false)
			.RequiresHitProxies(false)
			.CreatePhysicsScene(false)
			.CreateNavigation(false)
			.CreateAISystem(false)
			.ShouldSimulatePhysics(false)
			.EnableTraceCollision(true)
			.SetTransactional(false)
			.CreateFXSystem(false)
			.CreateWorldPartition(false);

		{
			// World subsystems from plugins the Mover depends on (e.g. Water) try to load content this program doesn't have
			LOG_SCOPE_VERBOSITY_OVERRIDE(LogPackageName, ELogVerbosity::Fatal);
			LOG_SCOPE_VERBOSITY_OVERRIDE(LogStreaming, ELogVerbosity::Fatal);
			LOG_SCOPE_VERBOSITY_OVERRIDE(LogUObjectGlobals, ELogVerbosity::Fatal);
			World = UWorld::CreateWorld(EWorldType::Game, /*bInformEngineOfWorld*/ false, TEXT("MoverPhysicsTestWorld"), nullptr, /*bAddToRoot*/ true, ERHIFeatureLevel::Num, &InitializationValues);
		}

		if (World != nullptr)
		{
			World->CreatePhysicsScene(World->GetWorldSettings());
		}
	}

	FMoverPhysicsTestWorld::~FMoverPhysicsTestWorld()
	{
		if (Simulation != nullptr)
		{
			Simulation->Uninit();
			Simulation->MarkAsGarbage();
		}

		if (World != nullptr)
		{
			World->DestroyWorld(/*bInformEngineOfWorld*/ false);
			// UWorld otherwise keeps its physics scene until FinishDestroy, so each test case's scene would live until the next GC
			World->ReleasePhysicsScene();
			World->RemoveFromRoot();
		}

		if (TestPhysMaterial != nullptr)
		{
			GEngine->DefaultPhysMaterial = PreviousDefaultPhysMaterial;
			TestPhysMaterial->RemoveFromRoot();
			TestPhysMaterial->MarkAsGarbage();
		}

		if (TestEngine != nullptr)
		{
			GEngine = PreviousEngine;
			TestEngine->RemoveFromRoot();
			TestEngine->MarkAsGarbage();
		}
	}

	bool FMoverPhysicsTestWorld::IsValid() const
	{
		return World != nullptr && World->GetPhysicsScene() != nullptr;
	}

	UBoxComponent* FMoverPhysicsTestWorld::AddBlockingBox(const FVector& Center, const FVector& Extent, const FRotator& Rotation)
	{
		AActor* BoxActor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity);
		REQUIRE(BoxActor != nullptr);

		UBoxComponent* Box = NewObject<UBoxComponent>(BoxActor, TEXT("Box"));
		Box->SetMobility(EComponentMobility::Static);
		Box->SetBoxExtent(Extent, /*bUpdateOverlaps*/ false);
		Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Box->SetCollisionObjectType(ECC_WorldStatic);
		Box->SetCollisionResponseToAllChannels(ECR_Block);
		Box->SetWorldLocation(Center);
		Box->SetWorldRotation(Rotation);
		BoxActor->SetRootComponent(Box);
		Box->RegisterComponent();

		return Box;
	}

	void FMoverPhysicsTestWorld::AddFallingCharacter(const EFallingModeKind ModeKind, const FVector& Location, const FVector& InitialVelocity, const bool bUseWalkingGroundMode)
	{
		CharacterActor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform(Location));
		REQUIRE(CharacterActor != nullptr);

		Capsule = NewObject<UCapsuleComponent>(CharacterActor, TEXT("Capsule"));
		Capsule->InitCapsuleSize(CapsuleRadius, CapsuleHalfHeight);
		Capsule->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Capsule->SetCollisionObjectType(ECC_Pawn);
		Capsule->SetCollisionResponseToAllChannels(ECR_Block);
		Capsule->SetWorldLocation(Location);
		CharacterActor->SetRootComponent(Capsule);
		Capsule->RegisterComponent();

		MoverComp = NewObject<UMoverComponent>(CharacterActor, TEXT("MoverComponent"));
		switch (ModeKind)
		{
		case EFallingModeKind::Sync:
			FallingMode = NewObject<UFallingMode>(MoverComp, TEXT("FallingMode"));
			break;
		case EFallingModeKind::Async:
			FallingMode = NewObject<UAsyncFallingMode>(MoverComp, TEXT("AsyncFallingMode"));
			break;
		default:
			checkNoEntry();
			return;
		}

		// The stand-in ground mode exposes a known speed in hit-time tests; refund tests can use the real walking mode.
		if (bUseWalkingGroundMode)
		{
			WalkingMode = NewObject<UWalkingMode>(MoverComp, TEXT("WalkingMode"));
			MoverComp->MovementModes.Add(DefaultModeNames::Walking, WalkingMode);
		}
		else
		{
			GroundMode = NewObject<UMoveForwardMode>(MoverComp, TEXT("GroundMode"));
			MoverComp->MovementModes.Add(DefaultModeNames::Walking, GroundMode);
		}
		MoverComp->MovementModes.Add(DefaultModeNames::Falling, FallingMode);
		MoverComp->StartingMovementMode = DefaultModeNames::Falling;
		MoverComp->SetGravityOverride(true, Gravity);
		// Registering creates the shared settings the modes need and picks up the capsule as the updated component
		MoverComp->RegisterComponent();
		REQUIRE(MoverComp->GetUpdatedComponent() == Capsule);

		Simulation = NewObject<UMoverTestObjectSimulation>(GetTransientPackage(), NAME_None, RF_Transient);
		MoverComp->SetSimulation(*Simulation);

		UMoverTestObjectSimulation::FInitParams Params;
		Params.World = World;
		Params.SimulationOwner = MoverComp;
		Params.InitialLocation = Location;
		Params.InitialRotation = FRotator::ZeroRotator;
		Params.InitialVelocity = InitialVelocity;
		Params.ModesToRegister = MoverComp->MovementModes;
		Params.StartingMovementMode = DefaultModeNames::Falling;
		Simulation->Init(Params);
		Simulation->InitializeSimulationState(SyncState, AuxState);

		TimeStep = FMoverTimeStep();
		TimeStep.ServerFrame = 0;
		TimeStep.BaseSimTimeMs = 0.0;
	}

	void FMoverPhysicsTestWorld::SetCancelVerticalSpeedOnLanding(const bool bCancelVerticalSpeed)
	{
		if (UFallingMode* SyncFallingMode = Cast<UFallingMode>(FallingMode))
		{
			SyncFallingMode->bCancelVerticalSpeedOnLanding = bCancelVerticalSpeed;
		}
		else if (UAsyncFallingMode* AsyncFallingMode = Cast<UAsyncFallingMode>(FallingMode))
		{
			AsyncFallingMode->bCancelVerticalSpeedOnLanding = bCancelVerticalSpeed;
		}
	}

	FVector FMoverPhysicsTestWorld::SimulateFallingModeStep(const float DeltaSeconds, FName& OutNextModeName, float& OutRemainingMs)
	{
		FMoverTickStartData StartData;
		StartData.SyncState = SyncState;
		StartData.AuxState = AuxState;
		StartData.InputCmd.InputCollection.FindOrAddMutableDataByType<FTestMoveInputs>();
		StartData.InputCmd.InputCollection.FindOrAddMutableDataByType<FCharacterDefaultInputs>();

		FSimulationTickParams Params;
		Params.SimContext.Simulation = Simulation;
		Params.SimContext.SimulationOwner = MoverComp;
		Params.SimBlackboard = MoverComp->GetSimBlackboard_Mutable();
		Params.StartState = StartData;
		Params.TimeStep = TimeStep;
		Params.TimeStep.StepMs = DeltaSeconds * 1000.0f;
		FallingMode->GenerateMove(Params.SimContext, StartData, Params.TimeStep, Params.ProposedMove);

		FMoverTickEndData EndData;
		EndData.InitForNewFrame();
		EndData.SyncState = SyncState;
		EndData.AuxState = AuxState;
		FallingMode->SimulationTick(Params, EndData);
		OutNextModeName = EndData.MovementEndState.NextModeName;
		OutRemainingMs = EndData.MovementEndState.RemainingMs;

		const FMoverDefaultSyncState* ResultSyncState = EndData.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
		REQUIRE(ResultSyncState != nullptr);
		return ResultSyncState->GetVelocity_WorldSpace();
	}

	void FMoverPhysicsTestWorld::Tick(const float DeltaSeconds, const float GroundModeInput, const FVector& FallingMoveIntent)
	{
		FMoverTickStartData StartData;
		StartData.SyncState = SyncState;
		StartData.AuxState = AuxState;
		StartData.InputCmd.InputCollection.FindOrAddMutableDataByType<FTestMoveInputs>().WantsToMovePct = GroundModeInput;
		FCharacterDefaultInputs& CharacterInputs = StartData.InputCmd.InputCollection.FindOrAddMutableDataByType<FCharacterDefaultInputs>();
		if (!FallingMoveIntent.IsZero())
		{
			CharacterInputs.SetMoveInput(EMoveInputType::DirectionalIntent, FallingMoveIntent);
		}

		TimeStep.StepMs = DeltaSeconds * 1000.0f;

		FMoverTickEndData EndData;
		EndData.InitForNewFrame();
		Simulation->SimulationTick(TimeStep, StartData, EndData);
		LastEvents = Simulation->ConsumeEvents();

		SyncState = EndData.SyncState;
		AuxState = EndData.AuxState;

		++TimeStep.ServerFrame;
		TimeStep.BaseSimTimeMs += TimeStep.StepMs;
	}

	FVector FMoverPhysicsTestWorld::GetLocation() const
	{
		return GetDefaultSyncState().GetLocation_WorldSpace();
	}

	FVector FMoverPhysicsTestWorld::GetVelocity() const
	{
		return GetDefaultSyncState().GetVelocity_WorldSpace();
	}

	FName FMoverPhysicsTestWorld::GetMovementMode() const
	{
		return SyncState.MovementMode;
	}

	float FMoverPhysicsTestWorld::GetGroundModeSpeed() const
	{
		check(GroundMode != nullptr);
		return GroundMode->Speed;
	}

	const FMoverDefaultSyncState& FMoverPhysicsTestWorld::GetDefaultSyncState() const
	{
		const FMoverDefaultSyncState* DefaultSyncState = SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
		REQUIRE(DefaultSyncState != nullptr);
		return *DefaultSyncState;
	}

	FHitResult FMoverPhysicsTestWorld::SweepCharacter(const FVector& Delta) const
	{
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(MoverFallingModeTests), /*bTraceComplex*/ false, CharacterActor);
		const FMoverDefaultSyncState& DefaultSyncState = GetDefaultSyncState();
		const FVector Start = DefaultSyncState.GetLocation_WorldSpace();
		const FQuat Orientation = DefaultSyncState.GetOrientation_WorldSpace().Quaternion();
		FHitResult Hit;
		World->SweepSingleByChannel(Hit, Start, Start + Delta, Orientation, ECC_Pawn, Capsule->GetCollisionShape(), QueryParams);
		return Hit;
	}

	const FLandedEventData* FMoverPhysicsTestWorld::FindLanding() const
	{
		const TArray<const FLandedEventData*> Landings = GetLastEventsOfType<FLandedEventData>();
		return Landings.Num() == 1 ? Landings[0] : nullptr;
	}

	bool FMoverPhysicsTestWorld::ChangedFromFallingToWalking() const
	{
		const TArray<const FMovementModeChangedEventData*> ModeChanges = GetLastEventsOfType<FMovementModeChangedEventData>();
		return ModeChanges.ContainsByPredicate([](const FMovementModeChangedEventData* Change)
			{
				return Change->PreviousModeName == DefaultModeNames::Falling && Change->NewModeName == DefaultModeNames::Walking;
			});
	}
}
