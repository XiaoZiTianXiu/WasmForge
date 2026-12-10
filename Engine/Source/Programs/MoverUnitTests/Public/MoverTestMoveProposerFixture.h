// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MoveForwardMode.h"
#include "MoverDataModelTypes.h"
#include "MoverSimulation.h"
#include "MoverSimulationTypes.h"
#include "MoverTestBackendLiaison.h"
#include "MoverTestInstancedModifiers.h"
#include "MoverTestObject.h"
#include "UObject/UObjectGlobals.h"

namespace UE::Mover::Test
{
	inline const FName CoastModeName(TEXT("Coast"));

	/**
	 * A test object in UMoveForwardMode, with UCoastMode also available and UTestVelocityModifier registered on its simulation, for
	 * tests of modifiers that propose moves.
	 */
	struct FMoveProposerTestFixture
	{
		explicit FMoveProposerTestFixture(const FRotator& InitialRotation = FRotator::ZeroRotator)
		{
			TestObject = NewObject<UMoverTestObject>();
			TestObject->AddToRoot();
			TestObject->SetRotation(InitialRotation);
			TestObject->MovementModes.Add(CoastModeName, NewObject<UCoastMode>(TestObject));

			Liaison = NewObject<UMoverTestBackendLiaison>();
			Liaison->AddToRoot();
			Liaison->Initialize(TestObject);

			Simulation = TestObject->GetSimulation();
			if (Simulation)
			{
				Simulation->RegisterModifierLogicObject(NewObject<UTestVelocityModifier>(GetTransientPackage()));
			}
		}

		~FMoveProposerTestFixture()
		{
			Liaison->Uninitialize();
			Liaison->RemoveFromRoot();
			Liaison->MarkAsGarbage();
			TestObject->RemoveFromRoot();
			TestObject->MarkAsGarbage();
		}

		FMoverInstanceHandle QueueModifier(UClass* LogicClass, const TSharedPtr<FMovementModifierInstancedData>& Data) const
		{
			return TestObject->QueueInstancedMovementModifier(FQueueInstancedMovementModifierParams(LogicClass, Data));
		}

		FMoverInstanceHandle QueueVelocity(const FVector& Velocity, double DurationMs, EMoveMixMode MixMode = EMoveMixMode::AdditiveVelocity, uint8 Priority = 0) const
		{
			TSharedPtr<FTestVelocityModifierData> Data = MakeShared<FTestVelocityModifierData>();
			Data->Velocity = Velocity;
			Data->DurationMs = DurationMs;
			Data->MixMode = MixMode;
			Data->Priority = Priority;
			return QueueModifier(UTestVelocityModifier::StaticClass(), Data);
		}

		/** Switches to UCoastMode, so velocity set before the mode's move persists. */
		void StartCoasting() const
		{
			TestObject->QueueModeChange({ CoastModeName, /*bShouldReenter*/ false });
			Liaison->Tick(0.1f);
		}

		const FMoverDefaultSyncState& LastDefaultSyncState() const
		{
			const FMoverDefaultSyncState* SyncState = TestObject->LastSyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
			check(SyncState);
			return *SyncState;
		}

		FVector LastVelocity() const { return LastDefaultSyncState().GetVelocity_WorldSpace(); }
		FVector LastLocation() const { return LastDefaultSyncState().GetLocation_WorldSpace(); }
		FRotator LastOrientation() const { return LastDefaultSyncState().GetOrientation_WorldSpace(); }

		/** The data of the active modifier with this handle, assumed to be of type T, or null if it isn't active. */
		template<typename T>
		const T* FindActiveData(const FMoverInstanceHandle& Handle) const
		{
			const FMovementModifierInstance* Modifier = TestObject->LastSyncState.InstancedMovementModifiers.FindActiveModifier(Handle);
			return Modifier ? static_cast<const T*>(Modifier->GetData()) : nullptr;
		}

		bool IsActive(const FMoverInstanceHandle& Handle) const
		{
			return TestObject->LastSyncState.InstancedMovementModifiers.FindActiveModifier(Handle) != nullptr;
		}

		UMoverTestObject* TestObject = nullptr;
		UMoverTestBackendLiaison* Liaison = nullptr;
		UMoverSimulation* Simulation = nullptr;
	};
}
