// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassCharacterProcessors.h"

#include "GameFramework/Character.h"
#include "Iris/ReplicationSystem/ReplicationSystem.h"
#include "MassActorSubsystem.h"
#include "MassCharacterClientConfig.h"
#include "MassCharacterCVarRegistry.h"
#include "MassCharacterFragments.h"
#include "MassCharacterGridFilter.h"
#include "MassCharacterSubsystem.h"
#include "MassCommonFragments.h"
#include "MassExecutionContext.h"
#include "MassMovementFragments.h"
#include "MassReplicationFragments.h"
#include "MassReplicationSubsystem.h"
#include "MassCharacterAnimationHandler.h"
#include "MassCharacterVisualizationHandler.h"
#include "MassCharacterSignificanceHandlers.h"
#include "MassRepresentationAnimationProcessor.h"
#include "MassRepresentationFragments.h"
#include "MassSkinnedMeshRepresentationTypes.h"

#include "Net/Iris/ReplicationSystem/EngineReplicationBridge.h"
#include "Net/Iris/ReplicationSystem/ReplicationSystemUtil.h"

namespace UE::MassCharacters::Private
{
	// Drops the per-entity ISKM instance owned by Representation from the representation
	// subsystem. Safe to call when no instance is live; does nothing in that case.
	static void RemoveSkinnedMeshInstance(UMassRepresentationSubsystem& RepresentationSubsystem,
		FMassEntityHandle EntityHandle, const FMassRepresentationFragment& Representation, float LODSignificance)
	{
		if (Representation.CurrentRepresentation != EMassRepresentationType::SkinnedMeshInstance
			|| !Representation.SkinnedMeshDescHandle.IsValid())
		{
			return;
		}

		FMassInstancedSkinnedMeshInfoArrayView SkinnedMeshInfos = RepresentationSubsystem.GetMutableInstancedSkinnedMeshInfos();
		const int32 SkinnedMeshInfoIndex = Representation.SkinnedMeshDescHandle.ToIndex();
		if (SkinnedMeshInfos.IsValidIndex(SkinnedMeshInfoIndex))
		{
			SkinnedMeshInfos[SkinnedMeshInfoIndex].RemoveInstance(EntityHandle, LODSignificance);
		}
	}
}

UMassCharacterSmoothReplicationTransformProcessor::UMassCharacterSmoothReplicationTransformProcessor()
	: EntityQuery(*this)
{
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::Client | EProcessorExecutionFlags::Standalone);
	
	bAutoRegisterWithProcessingPhases = true;

	ProcessingPhase = EMassProcessingPhase::PrePhysics;

	ExecutionOrder.ExecuteInGroup = UE::Mass::ProcessorGroupNames::CharacterInterpolation;
}

void UMassCharacterSmoothReplicationTransformProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FMassVelocityFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FMassCharacterReplicatedTransformFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FMassNetworkIDFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddConstSharedRequirement<FMassCharacterInterpolationParameters>();
	EntityQuery.AddSubsystemRequirement<UMassCharacterSubsystem>(EMassFragmentAccess::ReadOnly);
}

void UMassCharacterSmoothReplicationTransformProcessor::Execute(FMassEntityManager& InEntityManager, FMassExecutionContext& Context)
{
	EntityQuery.ForEachEntityChunk(Context, [this](FMassExecutionContext& Context)
	{
		const UMassCharacterSubsystem* CharacterSubsystem = Context.GetSubsystem<UMassCharacterSubsystem>();
		if (!ensure(CharacterSubsystem))
		{
			return;
		}
		const TArrayView<FTransformFragment> TransformList = Context.GetMutableFragmentView<FTransformFragment>();
		const TConstArrayView<FMassVelocityFragment> VelocityList = Context.GetFragmentView<FMassVelocityFragment>();
		const TConstArrayView<FMassNetworkIDFragment> NetIDList = Context.GetFragmentView<FMassNetworkIDFragment>();
		const TArrayView<FMassCharacterReplicatedTransformFragment> InterpolatedTransformList = Context.GetMutableFragmentView<FMassCharacterReplicatedTransformFragment>();
		const FMassCharacterInterpolationParameters& InterpolationParameters = Context.GetConstSharedFragment<FMassCharacterInterpolationParameters>();

		for (FMassExecutionContext::FEntityIterator EntityIt = Context.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			FTransformFragment& TransformFragment = TransformList[EntityIt];
			const FMassVelocityFragment& VelocityFragment = VelocityList[EntityIt];
			const FMassNetworkIDFragment& NetIDFragment = NetIDList[EntityIt];
			FMassCharacterReplicatedTransformFragment& InterpolatedTransformFragment = InterpolatedTransformList[EntityIt];
			const FTransform& RawTransform = FTransform(FQuat::MakeFromEuler(FVector(0.f, 0.f, InterpolatedTransformFragment.ReplicatedYaw)), InterpolatedTransformFragment.ReplicatedLocation);
			FTransform& InterpolatedTransform = TransformFragment.GetMutableTransform();
			// If this is the first time we're running for this entity, just copy transforms
			if (InterpolatedTransform.Equals(FTransform::Identity))
			{
				InterpolatedTransform = RawTransform;
				continue;
			}

			// If there's a Pawn spawned for this entity, copy its transform
			if (CharacterSubsystem->IsPawnVisualizationEnabledForEntity(NetIDFragment.NetID))
			{
				InterpolatedTransform = CharacterSubsystem->GetSpawnedPawnTransformForEntity(NetIDFragment.NetID);
				continue;
			}

			/*
			 * Character Movement Interpolation algorithm
			 * 1 - Maintain extrapolated location taking into account last received velocity
			 * 2 - Override extrapolated location when receiving new authoritative location
			 * 3 - Maintain exponential-interpolated location chasing current extrapolated location
			 * 4 - Maintain final visible location chasing interpolated location with up to 110% of last received non zero speed
			 * 5 - Interpolate rotation towards actual movement performed this frame
			 *
			 * TODO:
			 * - Handle Grounding/Jumping/Falling (will need to replicate IsGrounded state)
			 */

			// Update last move speed
			float MoveSpeedSquared = VelocityFragment.Value.SizeSquared2D();
			if (MoveSpeedSquared > 1.f && FMath::Abs(MoveSpeedSquared - FMath::Square(InterpolatedTransformFragment.LastMoveSpeed)) > 1.f)
			{
				InterpolatedTransformFragment.LastMoveSpeed = FMath::Sqrt(MoveSpeedSquared);
			}

			// Extrapolate movement over passed DeltaTimeSeconds
			InterpolatedTransformFragment.ExtrapolatedLocation += VelocityFragment.Value * Context.GetDeltaTimeSeconds();

			// Interpolate target location
			const float DistanceToTarget = FVector::Dist2D(InterpolatedTransformFragment.TargetInterpolatedLocation,
				InterpolatedTransformFragment.ExtrapolatedLocation);
			const float WeightedConvergenceSpeed = InterpolationParameters.ExtrapolatedPositionLerpSpeed * DistanceToTarget;
			
			if (WeightedConvergenceSpeed < InterpolatedTransformFragment.LastMoveSpeed)
			{
				// Interpolate linearly when we're close (to avoid very slowly approaching target when character is idle)
				InterpolatedTransformFragment.TargetInterpolatedLocation = FMath::VInterpConstantTo(
					InterpolatedTransformFragment.TargetInterpolatedLocation,
					InterpolatedTransformFragment.ExtrapolatedLocation,
					Context.GetDeltaTimeSeconds(), InterpolatedTransformFragment.LastMoveSpeed);

				// TODO: deceleration?
			}
			else
			{
				InterpolatedTransformFragment.TargetInterpolatedLocation = FMath::VInterpTo(
					InterpolatedTransformFragment.TargetInterpolatedLocation,
					InterpolatedTransformFragment.ExtrapolatedLocation,
					Context.GetDeltaTimeSeconds(), InterpolationParameters.ExtrapolatedPositionLerpSpeed);
			}
			
			// Move towards target location
			FVector InterpolatedLocation = FMath::VInterpConstantTo(InterpolatedTransform.GetLocation(),
				InterpolatedTransformFragment.TargetInterpolatedLocation, Context.GetDeltaTimeSeconds(),
				InterpolationParameters.ChaseSpeedMultiplier * InterpolatedTransformFragment.LastMoveSpeed);
			
			// Calculate current velocity
			FVector FrameMovement = InterpolatedLocation - InterpolatedTransform.GetLocation();
			float DeltaTimeSeconds = Context.GetDeltaTimeSeconds();
			if (!FMath::IsNearlyZero(DeltaTimeSeconds))
			{
				InterpolatedTransformFragment.LocalVelocity = FrameMovement / DeltaTimeSeconds;
			}

			FQuat TargetLookRotation;
			bool bUpdateRotation = false;
			if (InterpolationParameters.bOrientTowardMovement)
			{
				// Rotate transform in the direction of current velocity if we're moving
				FVector LocalVelocityXY = InterpolatedTransformFragment.LocalVelocity;
				LocalVelocityXY.Z = 0;
				if (LocalVelocityXY.SizeSquared2D() > 100)
				{
					bUpdateRotation = true;
					TargetLookRotation = FRotationMatrix::MakeFromXZ(LocalVelocityXY, FVector::UpVector).ToQuat();					
				}
			}
			else
			{
				bUpdateRotation = true;
				TargetLookRotation = RawTransform.GetRotation();
			}
			if (bUpdateRotation)
			{
				InterpolatedTransform.SetRotation(FMath::QInterpTo(InterpolatedTransform.GetRotation(), TargetLookRotation,
					Context.GetDeltaTimeSeconds(), InterpolationParameters.RotationLerpSpeed));
			}

			// Update interpolated position
			InterpolatedTransform.SetLocation(InterpolatedLocation);
		}
	});
}

UMassCharacterInstanceProcessor::UMassCharacterInstanceProcessor()
: EntityQuery(*this)
{
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::Client | EProcessorExecutionFlags::Standalone);

	bAutoRegisterWithProcessingPhases = true;

	// This takes a considerable time and only affects rendering, so it can run later in the frame
	// and free up time for high priority tasks such as anim task dispatch
	ProcessingPhase = EMassProcessingPhase::PostPhysics;

	ExecutionOrder.ExecuteInGroup = UE::Mass::ProcessorGroupNames::CharacterVisualization;

	// Data dependency on FTransformFragment written by CharacterInterpolation (PrePhysics) is
	// guaranteed by phase ordering — cross-phase ExecuteAfter is not enforced by the scheduler.

	// Requires Game Thread to call into ISMC unfortunately
	bRequiresGameThreadExecution = true;
}

void UMassCharacterInstanceProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddSubsystemRequirement<UMassCharacterSubsystem>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddSubsystemRequirement<UMassActorSubsystem>(EMassFragmentAccess::ReadWrite);

	EntityQuery.AddRequirement<FMassNetworkIDFragment>(EMassFragmentAccess::ReadOnly);

	EntityQuery.AddRequirement<FMassRepresentationFragment>(EMassFragmentAccess::ReadWrite, EMassFragmentPresence::All);
	EntityQuery.AddRequirement<FMassActorFragment>(EMassFragmentAccess::ReadWrite, EMassFragmentPresence::All);
	EntityQuery.AddRequirement<FMassCharacterVisualizationFragment>(EMassFragmentAccess::ReadWrite, EMassFragmentPresence::All);
	// Needed for LOD significance when tearing down the SKM instance in the local-visualization-disabled branch.
	EntityQuery.AddRequirement<FMassRepresentationLODFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::All);
}

void UMassCharacterInstanceProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	EntityQuery.ForEachEntityChunk(Context, [](FMassExecutionContext& QueryContext)
	{
		UMassCharacterSubsystem* CharacterSubsystem = QueryContext.GetMutableSubsystem<UMassCharacterSubsystem>();
		if (CharacterSubsystem == nullptr)
		{
			return;
		}

		UMassActorSubsystem* ActorSubsystem = QueryContext.GetMutableSubsystem<UMassActorSubsystem>();
		if (ActorSubsystem == nullptr)
		{
			return;
		}
		
		const TConstArrayView<FMassNetworkIDFragment> NetIDList = QueryContext.GetFragmentView<FMassNetworkIDFragment>();
		const TArrayView<FMassRepresentationFragment> RepresentationList = QueryContext.GetMutableFragmentView<FMassRepresentationFragment>();
		const TConstArrayView<FMassRepresentationLODFragment> LODList = QueryContext.GetFragmentView<FMassRepresentationLODFragment>();

		TArrayView<FMassActorFragment> ActorList = QueryContext.GetMutableFragmentView<FMassActorFragment>();
		TArrayView<FMassCharacterVisualizationFragment> VisualizationList = QueryContext.GetMutableFragmentView<FMassCharacterVisualizationFragment>();

		for (FMassExecutionContext::FEntityIterator EntityIt = QueryContext.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			const FMassNetworkIDFragment& NetIDFragment = NetIDList[EntityIt];
			FMassActorFragment& ActorFragment = ActorList[EntityIt];
			FMassCharacterVisualizationFragment& VisualizationFragment = VisualizationList[EntityIt];
			FMassRepresentationFragment& RepresentationFragment = RepresentationList[EntityIt];

			// Game code (e.g. a death handler swapping to a local ragdoll) can suppress the Mass
			// visualization for this entity. Tear down any existing skinned-mesh instance, drop the
			// desc handle so the creation branch below stays dormant, and force CurrentRepresentation
			// to None so the standard representation updater stops touching it.
			if (CharacterSubsystem->IsLocalVisualizationDisabledForEntity(NetIDFragment.NetID))
			{
				UE::MassCharacters::Private::RemoveSkinnedMeshInstance(*CharacterSubsystem,
					QueryContext.GetEntity(EntityIt), RepresentationFragment, LODList[EntityIt].LODSignificance);
				RepresentationFragment.CurrentRepresentation = EMassRepresentationType::None;
				RepresentationFragment.SkinnedMeshDescHandle = FSkinnedMeshInstanceVisualizationDescHandle();
				VisualizationFragment.VisualizationHandle = FSkinnedMeshInstanceVisualizationDescHandle();
				continue;
			}

			// If there's an actual replicated Pawn for this entity, disable Mass representation.
			// UpdatePawnVisualizationStatus performs a single map lookup, checks cosmetics readiness,
			// sets mesh visibility, and returns the spawned pawn — replacing 4-5 separate lookups.
			ACharacter* SpawnedPawn = nullptr;
			const bool bIsPawnVisualizationReady = CharacterSubsystem->UpdatePawnVisualizationStatus(NetIDFragment.NetID, SpawnedPawn);

			if (!bIsPawnVisualizationReady)
			{
				if (!VisualizationFragment.VisualizationHandle.IsValid())
				{
					// ISM visualization is set up in FMassCharacterClientBubbleHandler::SetupVisualizationForEntities
					// when replication data arrives (PostReplicatedAdd/PostReplicatedChange).
					ActorFragment.ResetAndUpdateHandleMap(ActorSubsystem);
				}
			}
			else
			{
				if (SpawnedPawn && SpawnedPawn != ActorFragment.Get())
				{
					const FMassEntityHandle Entity = QueryContext.GetEntity(EntityIt);
					ActorFragment.SetAndUpdateHandleMap(Entity, SpawnedPawn, false);
				}
			}
		}
	});
}

UMassCharacterPawnReplicationFilterProcessor::UMassCharacterPawnReplicationFilterProcessor()
	: EntityQuery(*this)
{
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::Server);
	
	// TODO: Check whether this is really needed, setting for now to avoid any issues
	bRequiresGameThreadExecution = true;
}

void UMassCharacterPawnReplicationFilterProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	
	// TODO: We only need read access for these at init/first execution time.
	// Possibly separate into a different processor or initialize somewhere else
	EntityQuery.AddRequirement<FMassCharacterPawnReplicationFilterFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddSharedRequirement<FMassCharacterPawnReplicationFilterSharedFragment>(EMassFragmentAccess::ReadWrite);
	
	EntityQuery.AddSubsystemRequirement<UMassCharacterSubsystem>(EMassFragmentAccess::ReadWrite);

	ProcessorRequirements.AddSubsystemRequirement<UMassReplicationSubsystem>(EMassFragmentAccess::ReadWrite);
	ProcessorRequirements.AddSubsystemRequirement<UMassLODSubsystem>(EMassFragmentAccess::ReadWrite);
	ProcessorRequirements.AddSubsystemRequirement<UMassCharacterSubsystem>(EMassFragmentAccess::ReadWrite);
}

void UMassCharacterPawnReplicationFilterProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	const bool bHasEntities = EntityQuery.HasMatchingEntities();

	// Clean up stale data when network connection changes
	CleanupStaleConnectionIds(Context, bHasEntities);

	// Nothing else to do if there are no matching entities in the world
	if (!bHasEntities)
	{
		return;
	}
	
	UReplicationSystem* ReplicationSystem = UE::Net::FReplicationSystemUtil::GetReplicationSystem(Context.GetWorld());
	if (!ensure(ReplicationSystem))
	{
		return;
	}
	UEngineReplicationBridge* ReplicationBridge = Cast<UEngineReplicationBridge>(ReplicationSystem->GetReplicationBridge());
	if (!ensure(ReplicationBridge))
	{
		return;
	}
	
	UMassCharacterSubsystem* CharacterSubsystem = Context.GetMutableSubsystem<UMassCharacterSubsystem>();

	// Group viewpoints by client connection so split-screen players on the same connection contribute together.
	// CameraLocations/CameraDirections drive significance angle tests. PawnLocations drive proximity (camera fallback when no pawn).
	// Built once per tick and reused across every archetype below.
	struct FConnectionViewers
	{
		// First PC seen on this connection; the config lookup keys on it. Split-screen guests share
		// process-global cvars so any local PC's stored config is equivalent.
		APlayerController* ConfigBearingPC = nullptr;
		// Inline up to 4 viewers per connection (split-screen cap) so the common case avoids heap.
		TArray<FVector, TInlineAllocator<4>> CameraLocations;
		TArray<FVector, TInlineAllocator<4>> CameraDirections;
		TArray<FVector, TInlineAllocator<4>> PawnLocations;
	};
	// Static to reuse allocations between frames. Safe as long as processor only runs in Game Thread.
	static TMap<uint32, FConnectionViewers> ViewersByConnection;
	ViewersByConnection.Reset();
	for (FConstPlayerControllerIterator PlayerIterator = Context.GetWorld()->GetPlayerControllerIterator(); PlayerIterator; ++PlayerIterator)
	{
		APlayerController* PlayerController = PlayerIterator->Get();
		if (!PlayerController)
		{
			continue;
		}
		// Use the actual camera viewpoint so the angle test honors aim pitch
		// (Mass LOD may be configured to report pawn yaw only)
		FVector CameraLocation;
		FRotator CameraRotation;
		PlayerController->GetPlayerViewPoint(CameraLocation, CameraRotation);

		// Pawn location is the stable reference for proximity. Camera fallback when no pawn.
		const APawn* OwnedPawn = PlayerController->GetPawn();
		const FVector PawnLocation = OwnedPawn ? OwnedPawn->GetActorLocation() : CameraLocation;

		const UE::Net::FNetHandle PCNetHandle = UE::Net::FReplicationSystemUtil::GetNetHandle(PlayerController);
		const UE::Net::FNetRefHandle PCRefHandle = ReplicationBridge->GetReplicatedRefHandle(PCNetHandle);
		const uint32 ConnectionId = ReplicationSystem->GetOwningNetConnection(PCRefHandle);

		FConnectionViewers& Viewers = ViewersByConnection.FindOrAdd(ConnectionId);
		if (Viewers.ConfigBearingPC == nullptr)
		{
			// First-PC-wins on this connection. Safe because cvars are process-global: in
			// split-screen, every local PC pushes an identical FMassCharacterClientConfig to the
			// server, so whichever PC is iterated first resolves to the same stored payload.
			Viewers.ConfigBearingPC = PlayerController;
		}
		Viewers.CameraLocations.Add(CameraLocation);
		Viewers.CameraDirections.Add(CameraRotation.Vector());
		Viewers.PawnLocations.Add(PawnLocation);
	}

	EntityManager.ForEachSharedFragment<FMassCharacterPawnReplicationFilterSharedFragment>(
		[this, &Context, CharacterSubsystem](FMassCharacterPawnReplicationFilterSharedFragment& ReplicationFilterSharedFragment)
	{
		UMassReplicationSubsystem* ReplicationSubsystem = Context.GetMutableSubsystem<UMassReplicationSubsystem>();
		UMassLODSubsystem* LODSubsystem = Context.GetMutableSubsystem<UMassLODSubsystem>();
		if (ReplicationSubsystem == nullptr || LODSubsystem == nullptr)
		{
			return;
		}

		if (!ReplicationFilterSharedFragment.SignificanceCalculator.IsValid())
		{
			UE_LOGF(LogMassCharacters, Warning, "No significance calculator set! No Pawns will be replicated");
			return;
		}

		// For each client connection
		for (TPair<uint32, FConnectionViewers>& ConnectionPair : ViewersByConnection)
		{
			QUICK_SCOPE_CYCLE_COUNTER(ProcessConnection)

			const uint32 ClientConnectionId = ConnectionPair.Key;
			const FConnectionViewers& Viewers = ConnectionPair.Value;

			// No actual viewers for this connection
			if (Viewers.CameraLocations.Num() == 0)
			{
				continue;
			}

			// Start from trait values; merge only the fields the client has explicitly overridden via
			// cvar. Fields the client left at constructor default keep the trait's authored value.
			APlayerController* ConfigBearingPC = Viewers.ConfigBearingPC;
			FMassCharacterClientConfig ResolvedConfig;
			ResolvedConfig.MinPawnsPerClient        = static_cast<int32>(ReplicationFilterSharedFragment.MinPawnsPerClient);
			ResolvedConfig.MaxPawnsPerClient        = static_cast<int32>(ReplicationFilterSharedFragment.MaxPawnsPerClient);
			ResolvedConfig.MinReplicatedTimeSeconds = ReplicationFilterSharedFragment.MinReplicatedTimeSeconds;
			ResolvedConfig.ProximityReplicateCount  = static_cast<int32>(ReplicationFilterSharedFragment.ProximityReplicateCount);
			ResolvedConfig.ProximityReplicateDistance = ReplicationFilterSharedFragment.ProximityReplicateDistance;
			ResolvedConfig.bOptedIn = false;
			if (CharacterSubsystem != nullptr && ConfigBearingPC != nullptr)
			{
				FMassCharacterClientConfig Stored;
				if (CharacterSubsystem->TryGetClientConfig(ConfigBearingPC, ReplicationFilterSharedFragment.CVarPrefix, Stored))
				{
					// Re-clamp on read: RegisterPrefix's last-write-wins on clamp ranges means a
					// tighter range registered after Stored was captured would otherwise leak past.
					FMassCharacterCVarRegistry::ClampToBindings(ReplicationFilterSharedFragment.CVarPrefix, Stored);
					FMassCharacterCVarRegistry::ApplyMaskedOverrides(Stored, ResolvedConfig);
				}
			}

			// Bypass mode (opt-in required, client not opted in): force every entity to replicate, as
			// if selective filtering weren't installed. The pending-init token is intentionally NOT
			// consumed here so the OFF->ON edge survives bypass ticks and fires on the first opted-in
			// tick to flush this state.
			//
			// Cost note: walks every chunk and probes TMap per entity per opted-out connection per
			// tick. Mutation is edge-triggered, but iteration + probe are not. For high-entity counts
			// with many opted-out connections, replace with edge-triggered force-flag + a Mass
			// observer on FMassCharacterPawnReplicationFilterFragment::Add.
			if (ReplicationFilterSharedFragment.bRequiresClientOptIn && !ResolvedConfig.bOptedIn)
			{
				EntityQuery.ForEachEntityChunk(Context,
					[ClientConnectionId, SharedFragmentPtr = &ReplicationFilterSharedFragment](FMassExecutionContext& Context)
				{
					if (&Context.GetSharedFragment<FMassCharacterPawnReplicationFilterSharedFragment>() != SharedFragmentPtr)
					{
						return;
					}

					UMassCharacterSubsystem* InnerCharacterSubsystem = Context.GetMutableSubsystem<UMassCharacterSubsystem>();
					if (InnerCharacterSubsystem == nullptr)
					{
						return;
					}

					TArrayView<FMassCharacterPawnReplicationFilterFragment> ReplicationFilterList =
						Context.GetMutableFragmentView<FMassCharacterPawnReplicationFilterFragment>();
					for (FMassExecutionContext::FEntityIterator EntityIt = Context.CreateEntityIterator(); EntityIt; ++EntityIt)
					{
						FMassCharacterPawnReplicationFilterFragment& ReplicationFilterFragment = ReplicationFilterList[EntityIt];
						if (!ReplicationFilterFragment.IsValid())
						{
							continue;
						}
						if (!ReplicationFilterFragment.PawnSpawnTime.Contains(ClientConnectionId))
						{
							ReplicationFilterFragment.PawnSpawnTime.Add(ClientConnectionId, FPlatformTime::Seconds());
							InnerCharacterSubsystem->SetPawnReplicatedToConnection(ReplicationFilterFragment.NetRefHandle, ClientConnectionId, true);
						}
					}
				});
				continue;
			}

			// On the first opted-in tick after bypass, clear the forced PawnSpawnTime entries so
			// significance starts from a clean slate.
			const bool bConsumePendingInit = (CharacterSubsystem != nullptr && ConfigBearingPC != nullptr)
				? CharacterSubsystem->ConsumePendingReplicationInit(ConfigBearingPC, ReplicationFilterSharedFragment.CVarPrefix)
				: false;

			if (bConsumePendingInit)
			{
				EntityQuery.ForEachEntityChunk(Context,
					[ClientConnectionId, SharedFragmentPtr = &ReplicationFilterSharedFragment](FMassExecutionContext& Context)
				{
					if (&Context.GetSharedFragment<FMassCharacterPawnReplicationFilterSharedFragment>() != SharedFragmentPtr)
					{
						return;
					}

					UMassCharacterSubsystem* InnerCharacterSubsystem = Context.GetMutableSubsystem<UMassCharacterSubsystem>();
					if (InnerCharacterSubsystem == nullptr)
					{
						return;
					}

					TArrayView<FMassCharacterPawnReplicationFilterFragment> ReplicationFilterList =
						Context.GetMutableFragmentView<FMassCharacterPawnReplicationFilterFragment>();
					for (FMassExecutionContext::FEntityIterator EntityIt = Context.CreateEntityIterator(); EntityIt; ++EntityIt)
					{
						FMassCharacterPawnReplicationFilterFragment& ReplicationFilterFragment = ReplicationFilterList[EntityIt];
						if (!ReplicationFilterFragment.IsValid())
						{
							continue;
						}
						if (ReplicationFilterFragment.PawnSpawnTime.Contains(ClientConnectionId))
						{
							ReplicationFilterFragment.PawnSpawnTime.Remove(ClientConnectionId);
							InnerCharacterSubsystem->SetPawnReplicatedToConnection(ReplicationFilterFragment.NetRefHandle, ClientConnectionId, false);
						}
					}
				});
			}

			// Static to reuse allocations between frames. Safe as long as processor only runs in Game Thread.
			static TArray<float> EntitySignificances;
			static TArray<FMassEntityHandle> EntityHandles;
			EntitySignificances.Reset();
			EntityHandles.Reset();

			struct FProximityCandidate
			{
				FMassEntityHandle EntityHandle;
				double SqrDistance;
			};
			static TArray<FProximityCandidate> ProximityCandidates;
			ProximityCandidates.Reset();
			
			{
				QUICK_SCOPE_CYCLE_COUNTER(CalculateSignificance)

				const float ProximityDistanceSq = FMath::Square(ResolvedConfig.ProximityReplicateDistance);
				const bool bProximityEnabled = ResolvedConfig.ProximityReplicateCount > 0;

				// Go through all entities and calculate significance relative to this connection
				EntityQuery.ForEachEntityChunk(Context, [&Viewers, bProximityEnabled, ProximityDistanceSq, ClientConnectionId, SharedFragmentPtr = &ReplicationFilterSharedFragment]
					(FMassExecutionContext& Context)
				{
					const FMassCharacterPawnReplicationFilterSharedFragment& ReplicationFilterSharedFragment =
						Context.GetSharedFragment<FMassCharacterPawnReplicationFilterSharedFragment>();
					if (&ReplicationFilterSharedFragment != SharedFragmentPtr)
					{
						return;
					}

					TConstArrayView<FTransformFragment> TransformList = Context.GetFragmentView<FTransformFragment>();
					TArrayView<FMassCharacterPawnReplicationFilterFragment> ReplicationFilterList =
						Context.GetMutableFragmentView<FMassCharacterPawnReplicationFilterFragment>();
					for (FMassExecutionContext::FEntityIterator EntityIt = Context.CreateEntityIterator(); EntityIt; ++EntityIt)
					{
						FMassCharacterPawnReplicationFilterFragment& ReplicationFilterFragment = ReplicationFilterList[EntityIt];
						if (!ReplicationFilterFragment.IsValid())
						{
							continue;
						}

						const FTransformFragment& TransformFragment = TransformList[EntityIt];

						FTransform AdjustedTransform = TransformFragment.GetTransform();
						AdjustedTransform.AddToTranslation(FVector(0, 0, ReplicationFilterFragment.CapsuleHalfHeight));
						const FVector LiftedEntityLocation = AdjustedTransform.GetLocation();

						// Take the highest significance across all cameras on this connection.
						float LargestSignificance = 0.f;
						for (int32 ViewerIndex = 0; ViewerIndex < Viewers.CameraLocations.Num(); ++ViewerIndex)
						{
							const float ViewerSignificance = ReplicationFilterSharedFragment.SignificanceCalculator->GetReplicationSignificance(
								Viewers.CameraLocations[ViewerIndex], Viewers.CameraDirections[ViewerIndex], AdjustedTransform,
								ReplicationFilterFragment.CapsuleRadius, ReplicationFilterFragment.CapsuleHalfHeight);
							LargestSignificance = FMath::Max(LargestSignificance, ViewerSignificance);
						}
						const FMassEntityHandle EntityHandle = Context.GetEntity(EntityIt);
						EntitySignificances.Add(LargestSignificance);
						EntityHandles.Add(EntityHandle);

						ReplicationFilterFragment.EntitySignificance = LargestSignificance;

						// Track proximity to any pawn on this connection. Owning entity is always
						// replicated unconditionally, so don't waste a forced slot on it.
						if (bProximityEnabled && ReplicationFilterFragment.OwningConnectionId != ClientConnectionId)
						{
							double MinDistSq = TNumericLimits<double>::Max();
							for (int32 ViewerIndex = 0; ViewerIndex < Viewers.PawnLocations.Num(); ++ViewerIndex)
							{
								const double DistSq = FVector::DistSquared(Viewers.PawnLocations[ViewerIndex], LiftedEntityLocation);
								MinDistSq = FMath::Min(MinDistSq, DistSq);
							}
							if (MinDistSq < ProximityDistanceSq)
							{
								ProximityCandidates.Add({ EntityHandle, MinDistSq });
							}
						}
					}
				});
			}

			// Early out if there's no entities being considered
			if (EntitySignificances.Num() == 0)
			{
				continue;
			}

			// Build the forced-replicate set from the closest proximity candidates.
			// Capped so it never displaces Min and never exceeds Max. Guards Min > Max misconfig.
			const int32 ResolvedMin = FMath::Max(0, ResolvedConfig.MinPawnsPerClient);
			const int32 ResolvedMax = FMath::Max(0, ResolvedConfig.MaxPawnsPerClient);
			const int32 ResolvedProximity = FMath::Max(0, ResolvedConfig.ProximityReplicateCount);
			const uint32 ForcedCap = (ResolvedMax > ResolvedMin)
				? static_cast<uint32>(ResolvedMax - ResolvedMin)
				: 0u;
			const uint32 ForcedCount = FMath::Min(static_cast<uint32>(ResolvedProximity), ForcedCap);

			static TSet<FMassEntityHandle> ForcedSet;
			ForcedSet.Reset();
			if (ForcedCount > 0 && ProximityCandidates.Num() > 0)
			{
				ProximityCandidates.Sort([](const FProximityCandidate& A, const FProximityCandidate& B) { return A.SqrDistance < B.SqrDistance; });
				const uint32 NumForced = FMath::Min(ForcedCount, static_cast<uint32>(ProximityCandidates.Num()));
				ForcedSet.Reserve(NumForced);
				for (uint32 i = 0; i < NumForced; ++i)
				{
					ForcedSet.Add(ProximityCandidates[i].EntityHandle);
				}
			}

			// Build the non-forced significance list for threshold computation. Forced entities are
			// excluded so Min still draws from significance ranks alone.
			static TArray<float> NonForcedSignificances;
			NonForcedSignificances.Reset();
			NonForcedSignificances.Reserve(EntitySignificances.Num());
			for (int32 i = 0; i < EntitySignificances.Num(); ++i)
			{
				if (!ForcedSet.Contains(EntityHandles[i]))
				{
					NonForcedSignificances.Add(EntitySignificances[i]);
				}
			}
			NonForcedSignificances.Sort([](const float& A, const float& B) { return A > B; });

			uint32 ReplicatedPawnCount = 0;
			// Calculate whether to replicate pawns with hysteresis
			EntityQuery.ForEachEntityChunk(Context,
				[ClientConnectionId, &ResolvedConfig, ResolvedMin, ResolvedMax, &ReplicatedPawnCount, SharedFragmentPtr = &ReplicationFilterSharedFragment]
				(FMassExecutionContext& Context)
			{
				if (&Context.GetSharedFragment<FMassCharacterPawnReplicationFilterSharedFragment>() != SharedFragmentPtr)
				{
					return;
				}

				check(NonForcedSignificances.Num() > 0 || ForcedSet.Num() > 0);

				UMassCharacterSubsystem* CharacterSubsystem = Context.GetMutableSubsystem<UMassCharacterSubsystem>();
				if (CharacterSubsystem == nullptr)
				{
					return;
				}

				const bool bHasNonForced = NonForcedSignificances.Num() > 0;
				const int32 EffectiveMaxBudget = FMath::Max(0, ResolvedMax - ForcedSet.Num());
				const int32 MinPawnIndex = bHasNonForced ?
					FMath::Clamp(ResolvedMin - 1, 0, NonForcedSignificances.Num() - 1) : 0;
				const int32 MaxPawnIndex = bHasNonForced ?
					FMath::Clamp(EffectiveMaxBudget - 1, 0, NonForcedSignificances.Num() - 1) : 0;

				const float SignificanceForMinPawnCount = bHasNonForced ? NonForcedSignificances[MinPawnIndex] : 0.f;
				const float SignificanceForMaxPawnCount = bHasNonForced ? NonForcedSignificances[MaxPawnIndex] : 0.f;

				const int32 MedianPawnIndex = (MinPawnIndex + MaxPawnIndex) / 2;
				const float MedianSignificance = bHasNonForced ? NonForcedSignificances[MedianPawnIndex] : 0.f;
					
				const TArrayView<FMassCharacterPawnReplicationFilterFragment> ReplicationFilterList =
					Context.GetMutableFragmentView<FMassCharacterPawnReplicationFilterFragment>();

				// Determine for each entity whether it should be replicated based on the ForcedSet & significance 
				for (FMassExecutionContext::FEntityIterator EntityIt = Context.CreateEntityIterator(); EntityIt; ++EntityIt)
				{
					FMassCharacterPawnReplicationFilterFragment& ReplicationFilterFragment = ReplicationFilterList[EntityIt];
					if (!ReplicationFilterFragment.IsValid())
					{
						continue;
					}
					
					bool bWasReplicated = ReplicationFilterFragment.PawnSpawnTime.Contains(ClientConnectionId);

					bool bShouldReplicate;
					if (ClientConnectionId == ReplicationFilterFragment.OwningConnectionId)
					{
						// Always replicate own pawn regardless of settings
						bShouldReplicate = true;
					}
					else if (ResolvedMax == 0)
					{
						// Never replicate non-owned pawns if target replicated count is 0
						bShouldReplicate = false;
					}
					else if (ForcedSet.Contains(Context.GetEntity(EntityIt)))
					{
						// Always replicate if in forced replication set
						bShouldReplicate = true;
					}
					else
					{
						float EntitySignificance = ReplicationFilterFragment.EntitySignificance;

						if (!bHasNonForced || EffectiveMaxBudget == 0)
						{
							// Forced replicates have consumed the entire Max budget; no room for sig-driven entries.
							bShouldReplicate = false;
						}
						else if (EntitySignificance >= SignificanceForMinPawnCount)
						{
							// If significance puts us below min pawn count, always replicate
							bShouldReplicate = true;
						}
						else if (EntitySignificance <= SignificanceForMaxPawnCount)
						{
							// If significance puts us after max pawn count, force not replicated
							bShouldReplicate = false;
						}
						else
						{
							if (bWasReplicated)
							{
								// TODO: Investigate whether we can lean on Iris' native hysteresis logic instead of rolling our own.
								// Keeping this code for now since we may want to add more specific rules down the road.
								
								// Apply time based hysteresis
								// If spawned for less than X seconds, keep spawned
								const double& SpawnTime = ReplicationFilterFragment.PawnSpawnTime.FindChecked(ClientConnectionId);
								double TimeSinceSpawned = FPlatformTime::Seconds() - SpawnTime;

								if (TimeSinceSpawned < ResolvedConfig.MinReplicatedTimeSeconds)
								{
									bShouldReplicate = true;
								}
								// Apply significance based hysteresis
								// If replicated and significance smaller than median, despawn
								else if (EntitySignificance < MedianSignificance)
								{
									bShouldReplicate = false;
								}
								else 
								{
									// Default: keep spawned for now
									bShouldReplicate = true;
								}
							}
							else
							{
								// Do not replicate preemptively
								bShouldReplicate = false;
							}
						}
					}

					if (!bWasReplicated && bShouldReplicate)
					{
						ReplicationFilterFragment.PawnSpawnTime.Add(ClientConnectionId, FPlatformTime::Seconds());
					}
					else if (bWasReplicated && !bShouldReplicate)
					{
						ReplicationFilterFragment.PawnSpawnTime.Remove(ClientConnectionId);
					}

					if (bShouldReplicate)
					{
						ReplicatedPawnCount++;
					}

					if (bWasReplicated != bShouldReplicate)
					{
						CharacterSubsystem->SetPawnReplicatedToConnection(ReplicationFilterFragment.NetRefHandle, ClientConnectionId, bShouldReplicate);
					}
				}
			});
		}
	});
}

void UMassCharacterPawnReplicationFilterProcessor::CleanupStaleConnectionIds(FMassExecutionContext& Context, bool bHasEntities)
{
	UMassCharacterSubsystem* CharacterSubsystem = Context.GetMutableSubsystem<UMassCharacterSubsystem>();
	if (CharacterSubsystem == nullptr)
	{
		return;
	}

	const bool bFullReset = CharacterSubsystem->IsFullResetPending();
	const TSet<uint32>& PendingRemovals = CharacterSubsystem->GetPendingConnectionRemovals();

	if (bHasEntities)
	{
		if (bFullReset)
		{
			// OwningConnectionId is left alone: Iris repopulates it via OnReplicationStartedForIris
			// during system recreate.
			EntityQuery.ForEachEntityChunk(Context, [](FMassExecutionContext& ChunkContext)
			{
				for (FMassCharacterPawnReplicationFilterFragment& Fragment :
					ChunkContext.GetMutableFragmentView<FMassCharacterPawnReplicationFilterFragment>())
				{
					Fragment.PawnSpawnTime.Reset();
				}
			});
		}
		else if (!PendingRemovals.IsEmpty())
		{
			EntityQuery.ForEachEntityChunk(Context, [&PendingRemovals](FMassExecutionContext& ChunkContext)
			{
				for (FMassCharacterPawnReplicationFilterFragment& Fragment :
					ChunkContext.GetMutableFragmentView<FMassCharacterPawnReplicationFilterFragment>())
				{
					for (uint32 ConnectionId : PendingRemovals)
					{
						Fragment.PawnSpawnTime.Remove(ConnectionId);
					}
					// Clear stale owning-connection so a recycled ConnectionId does not grant a new
					// player force-ownership of entities their predecessor owned.
					if (PendingRemovals.Contains(Fragment.OwningConnectionId))
					{
						Fragment.OwningConnectionId = 0;
					}
				}
			});
		}
	}

	// Acknowledge the drain regardless of whether entities existed.
	CharacterSubsystem->ClearPendingConnectionRemovals();
	if (bFullReset)
	{
		CharacterSubsystem->ClearFullResetPending();
	}
}

UMassCharacterInstancedAnimationCalculatorProcessor::UMassCharacterInstancedAnimationCalculatorProcessor()
: EntityQuery(*this)
{
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::Server | EProcessorExecutionFlags::Standalone);

	bAutoRegisterWithProcessingPhases = true;

	// This takes a considerable time and only affects rendering, so it can run later in the frame and free up time for high priority tasks
	ProcessingPhase = EMassProcessingPhase::PostPhysics;

	ExecutionOrder.ExecuteInGroup = UE::Mass::ProcessorGroupNames::CharacterVisualization;

	// Depends on interpolated position data
	ExecutionOrder.ExecuteAfter.Add(UE::Mass::ProcessorGroupNames::CharacterInterpolation);

	// Accessing Actors subsystem requires the game thread
	bRequiresGameThreadExecution = true;
}

void UMassCharacterInstancedAnimationCalculatorProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FMassCharacterInstancedAnimationFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FMassActorFragment>(EMassFragmentAccess::ReadOnly);

	EntityQuery.AddConstSharedRequirement<FMassCharacterInstancedAnimationParameters>();
}

void UMassCharacterInstancedAnimationCalculatorProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	EntityQuery.ForEachEntityChunk(Context, [](FMassExecutionContext& Context)
	{
		const TConstArrayView<FMassActorFragment> ActorList = Context.GetFragmentView<FMassActorFragment>();

		const FMassCharacterInstancedAnimationParameters& InstancedAnimationParameters = Context.GetConstSharedFragment<FMassCharacterInstancedAnimationParameters>();
		TArrayView<FMassCharacterInstancedAnimationFragment> InstancedAnimationList = Context.GetMutableFragmentView<FMassCharacterInstancedAnimationFragment>();

		for (FMassExecutionContext::FEntityIterator EntityIt = Context.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			FMassCharacterInstancedAnimationFragment& InstancedAnimationFragment = InstancedAnimationList[EntityIt];

			InstancedAnimationFragment.BlendSpaceLayers.Reset();
			InstancedAnimationFragment.ManualLayers.Reset();

			if (!InstancedAnimationParameters.AnimationSelectorObject.IsValid())
			{
				continue;
			}

			const FMassActorFragment& ActorInfo = ActorList[EntityIt];
			const AActor* Actor = ActorInfo.Get();


			// Always update AutoPlay sequence index (layer 0)
			uint8 AnimationIndex = InstancedAnimationParameters.AnimationSelectorObject->GetAnimationForActor(Actor);
			if (AnimationIndex != InstancedAnimationFragment.AnimationIndex)
			{
				InstancedAnimationFragment.AnimationIndex = AnimationIndex;
			}

			// Update BlendSpace layers
			InstancedAnimationParameters.AnimationSelectorObject->GetBlendSpaceLayersForActor(Actor, InstancedAnimationFragment.BlendSpaceLayers);

			// Update Manual layers
			InstancedAnimationParameters.AnimationSelectorObject->GetManualLayersForActor(Actor, InstancedAnimationFragment.ManualLayers);
		}
	});
}

UMassCharacterInstancedAnimationProcessor::UMassCharacterInstancedAnimationProcessor()
: EntityQuery(*this)
{
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::Client | EProcessorExecutionFlags::Standalone);

	bAutoRegisterWithProcessingPhases = true;

	// Run in PostPhysics so we execute after UMassCharacterInstancedAnimationCalculatorProcessor,
	// which writes AnimationIndex in the same phase. UMassConsumeInstancedSkinnedMeshAnimationProcessor
	// runs in PrePhysics and will pick up our output on the following frame — one frame of latency
	// is acceptable for crowd animation data.
	ProcessingPhase = EMassProcessingPhase::PostPhysics;
	ExecutionOrder.ExecuteAfter.Add(UMassCharacterInstancedAnimationCalculatorProcessor::StaticClass()->GetFName());
}

void UMassCharacterInstancedAnimationProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FMassRepresentationAnimationFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FMassCharacterInstancedAnimationFragment>(EMassFragmentAccess::ReadOnly);

	EntityQuery.AddRequirement<FMassRepresentationAnimationBlendSpaceLayersFragment>(EMassFragmentAccess::ReadWrite, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FMassRepresentationAnimationManualLayersFragment>(EMassFragmentAccess::ReadWrite, EMassFragmentPresence::Optional);
}

void UMassCharacterInstancedAnimationProcessor::Execute(FMassEntityManager& InEntityManager, FMassExecutionContext& Context)
{
	EntityQuery.ForEachEntityChunk(Context, [](FMassExecutionContext& QueryContext)
		{
			TConstArrayView<FMassCharacterInstancedAnimationFragment> InstancedAnimationList = QueryContext.GetFragmentView<FMassCharacterInstancedAnimationFragment>();
			TArrayView<FMassRepresentationAnimationFragment> AnimationList = QueryContext.GetMutableFragmentView<FMassRepresentationAnimationFragment>();
			TArrayView<FMassRepresentationAnimationBlendSpaceLayersFragment> AnimationBlendspaceLayersList = QueryContext.GetMutableFragmentView<FMassRepresentationAnimationBlendSpaceLayersFragment>();
			TArrayView<FMassRepresentationAnimationManualLayersFragment> AnimationManualLayersList = QueryContext.GetMutableFragmentView<FMassRepresentationAnimationManualLayersFragment>();

			const bool bHasBlendspaceLayers = (AnimationBlendspaceLayersList.Num() > 0);
			const bool bHasManualLayers = (AnimationManualLayersList.Num() > 0);

			for (FMassExecutionContext::FEntityIterator EntityIt = QueryContext.CreateEntityIterator(); EntityIt; ++EntityIt)
			{
				const FMassCharacterInstancedAnimationFragment& CharacterInstancedAnimationFragment = InstancedAnimationList[EntityIt];
				FMassRepresentationAnimationFragment& AnimationFragment = AnimationList[EntityIt];

				// Always write AutoPlay data (layer 0)
				AnimationFragment.AnimData.SequenceIndex = CharacterInstancedAnimationFragment.AnimationIndex;

				if (bHasBlendspaceLayers)
				{
					FMassRepresentationAnimationBlendSpaceLayersFragment& AnimationBlendspaceLayers = AnimationBlendspaceLayersList[EntityIt];
					AnimationBlendspaceLayers.BlendSpaceLayers = CharacterInstancedAnimationFragment.BlendSpaceLayers;
				}

				if (bHasManualLayers)
				{
					FMassRepresentationAnimationManualLayersFragment& AnimationManualLayers = AnimationManualLayersList[EntityIt];
					AnimationManualLayers.ManualLayers = CharacterInstancedAnimationFragment.ManualLayers;
				}
			}
		});
}

UMassCharacterVisualizationInstanceRemover::UMassCharacterVisualizationInstanceRemover()
	: EntityQuery(*this)
{
	ExecutionFlags = static_cast<uint8>(EProcessorExecutionFlags::Client | EProcessorExecutionFlags::Standalone);
	ObservedTypes.Add(FMassCharacterVisualizationFragment::StaticStruct());
	ObservedOperations = EMassObservedOperationFlags::Remove;
	// Accessing ISKM components on the representation subsystem requires the game thread
	bRequiresGameThreadExecution = true;
}

void UMassCharacterVisualizationInstanceRemover::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FMassCharacterVisualizationFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FMassRepresentationFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FMassRepresentationLODFragment>(EMassFragmentAccess::ReadOnly);
	// Needed to clear any LocallyDisabledVisualizations entry keyed by this entity's NetID.
	EntityQuery.AddRequirement<FMassNetworkIDFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddSharedRequirement<FMassRepresentationSubsystemSharedFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddSubsystemRequirement<UMassCharacterSubsystem>(EMassFragmentAccess::ReadWrite);
}

void UMassCharacterVisualizationInstanceRemover::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	EntityQuery.ForEachEntityChunk(Context, [](FMassExecutionContext& Context)
	{
		UMassRepresentationSubsystem* RepresentationSubsystem = Context.GetMutableSharedFragment<FMassRepresentationSubsystemSharedFragment>().GetRepresentationSubsystem();
		if (!ensure(RepresentationSubsystem))
		{
			return;
		}

		UMassCharacterSubsystem* CharacterSubsystem = Context.GetMutableSubsystem<UMassCharacterSubsystem>();

		const TConstArrayView<FMassRepresentationFragment> RepresentationList = Context.GetFragmentView<FMassRepresentationFragment>();
		const TConstArrayView<FMassRepresentationLODFragment> LODList = Context.GetFragmentView<FMassRepresentationLODFragment>();
		const TConstArrayView<FMassNetworkIDFragment> NetIDList = Context.GetFragmentView<FMassNetworkIDFragment>();

		for (FMassExecutionContext::FEntityIterator EntityIt = Context.CreateEntityIterator(); EntityIt; ++EntityIt)
		{
			UE::MassCharacters::Private::RemoveSkinnedMeshInstance(*RepresentationSubsystem,
				Context.GetEntity(EntityIt), RepresentationList[EntityIt], LODList[EntityIt].LODSignificance);

			if (CharacterSubsystem)
			{
				CharacterSubsystem->SetLocalVisualizationDisabledForEntity(NetIDList[EntityIt].NetID, false);
			}
		}
	});
}
