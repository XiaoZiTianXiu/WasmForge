// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MoverDataModelTypes.h"
#include "MoverSimulationTypes.h"
#include "DefaultMovementSet/CharacterMoverSimulationTypes.h"
#include "Misc/OutputDevice.h"

#include <atomic>

class AActor;
class UBaseMovementMode;
class UBoxComponent;
class UCapsuleComponent;
class UEngine;
class UMoveForwardMode;
class UMoverComponent;
class UMoverTestObjectSimulation;
class UPhysicalMaterial;
class UWorld;
class UWalkingMode;

namespace UE::Mover::Test
{
	/** Initializes the physics backend once for this process. */
	bool EnsureGamePhysInitialized();

	/** Shuts down the physics backend if initialization succeeded. */
	void ShutdownGamePhys();

	enum class EFallingModeKind : uint8
	{
		Sync,
		Async,
	};

	const TCHAR* LexToString(EFallingModeKind ModeKind);

	/** Counts matching log messages from one category at or above the requested verbosity. */
	class FMoverLogCounter : public FOutputDevice
	{
	public:
		FMoverLogCounter(FName Category, ELogVerbosity::Type MinimumVerbosity, const TCHAR* MessageSubstring = nullptr);
		virtual ~FMoverLogCounter() override;

		virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) override;
		virtual bool CanBeUsedOnAnyThread() const override;
		virtual bool CanBeUsedOnMultipleThreads() const override;

		int32 Get() const;

	private:
		FName CategoryName;
		ELogVerbosity::Type MinimumVerbosity;
		FString MessageSubstring;
		mutable std::atomic<int32> Count = 0;
	};

	/** A physics-backed simulation fixture for sync and async falling-mode tests. */
	class FMoverPhysicsTestWorld
	{
	public:
		FMoverPhysicsTestWorld();
		~FMoverPhysicsTestWorld();

		bool IsValid() const;
		UBoxComponent* AddBlockingBox(const FVector& Center, const FVector& Extent, const FRotator& Rotation = FRotator::ZeroRotator);
		void AddFallingCharacter(EFallingModeKind ModeKind, const FVector& Location, const FVector& InitialVelocity, bool bUseWalkingGroundMode = false);
		void SetCancelVerticalSpeedOnLanding(bool bCancelVerticalSpeed);
		FVector SimulateFallingModeStep(float DeltaSeconds, FName& OutNextModeName, float& OutRemainingMs);
		void Tick(float DeltaSeconds = 1.0f / 30.0f, float GroundModeInput = 0.0f, const FVector& FallingMoveIntent = FVector::ZeroVector);

		FVector GetLocation() const;
		FVector GetVelocity() const;
		FName GetMovementMode() const;
		float GetGroundModeSpeed() const;
		const FMoverDefaultSyncState& GetDefaultSyncState() const;
		FHitResult SweepCharacter(const FVector& Delta) const;
		const FLandedEventData* FindLanding() const;
		bool ChangedFromFallingToWalking() const;

		template<typename EventType>
		TArray<const EventType*> GetLastEventsOfType() const
		{
			TArray<const EventType*> FoundEvents;
			for (const TSharedPtr<FMoverSimulationEventData>& Event : LastEvents)
			{
				if (const EventType* TypedEvent = Event.IsValid() ? Event->CastTo<EventType>() : nullptr)
				{
					FoundEvents.Add(TypedEvent);
				}
			}
			return FoundEvents;
		}

	private:
		UWorld* World = nullptr;
		AActor* CharacterActor = nullptr;
		UCapsuleComponent* Capsule = nullptr;
		UMoverComponent* MoverComp = nullptr;
		UBaseMovementMode* FallingMode = nullptr;
		UMoveForwardMode* GroundMode = nullptr;
		UWalkingMode* WalkingMode = nullptr;
		UMoverTestObjectSimulation* Simulation = nullptr;
		FMoverSyncState SyncState;
		FMoverAuxStateContext AuxState;
		FMoverTimeStep TimeStep;
		TArray<TSharedPtr<FMoverSimulationEventData>> LastEvents;
		UEngine* PreviousEngine = nullptr;
		UEngine* TestEngine = nullptr;
		UPhysicalMaterial* PreviousDefaultPhysMaterial = nullptr;
		UPhysicalMaterial* TestPhysMaterial = nullptr;
	};
}
