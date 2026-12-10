// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AI/MassEngineNavigationProcessors.h"

#include "Engine/StaticMesh.h"
#include "Mass/EntityFragments.h"
#include "MassEngineTypes.h"
#include "MassExecutionContext.h"
#include "Mesh/MassEngineMeshFragments.h"
#include "Physics/MassEnginePhysicsFragments.h"
#include "MassSignalSubsystem.h"

#include "AI/NavigationSystemBase.h"
#include "AI/Navigation/NavCollisionBase.h"
#include "AI/Navigation/NavigationElement.h"
#include "AI/Navigation/NavigationRelevantData.h"
#include "HAL/IConsoleManager.h"

// Helper

#include UE_INLINE_GENERATED_CPP_BY_NAME(MassEngineNavigationProcessors)

namespace UE::NavigationRelevant
{

// When enabled, a moving entity is removed from the navmesh while it moves and only (re)added once it has
// settled, so continuous motion does not rebuild navigation every frame.
static bool bThrottleNavigationDirtyUpdates = true;
static FAutoConsoleVariableRef CVarThrottleNavigationDirtyUpdates(
	TEXT("mass.navigation.ThrottleDirtyUpdates"),
	bThrottleNavigationDirtyUpdates,
	TEXT("When true, a moving entity is removed from the navmesh while it moves and re-added once it settles, instead of rebuilding navigation on every transform change."));

// Movement past which a settled entity is considered to have changed its navigation footprint enough to update.
static constexpr float NavigationDirtyDistanceThreshold = 50.f;    // cm
static constexpr float NavigationDirtyRotationThresholdDeg = 15.f; // degrees
static constexpr float NavigationDirtyScaleThreshold = 0.1f;       // per-axis absolute

// Speed at or above which the entity counts as moving and is kept out of the navmesh
static constexpr float NavigationMovingSpeedThreshold = 7.f;       // cm/s

// Minimum per-sample displacement for a move to count as motion. Filters physics jitter at rest, which the
// position-difference speed estimate (we have no velocity fragment) would otherwise read as a high speed.
static constexpr float NavigationJitterDistanceThreshold = 1.f;    // cm

// Time without a qualifying move after which a settled entity is (re)added to the navmesh
static constexpr float NavigationSettleDelaySeconds = 2.f;

// Internal signal this processor schedules on itself to re-evaluate an entity once it has stopped moving.
const FName NavigationSettleSignalName(TEXT("NavigationSettleCheck"));

// Returns true if the entity moved far enough from the last dirtied transform to warrant a navigation update.
bool HasMovedEnoughToDirtyNavigation(const FTransform& NewTransform, const FTransform& LastDirtiedTransform)
{
	if ((NewTransform.GetLocation() - LastDirtiedTransform.GetLocation()).SizeSquared() >= FMath::Square(NavigationDirtyDistanceThreshold))
	{
		return true;
	}

	const double DeltaRotationDeg = FMath::RadiansToDegrees(NewTransform.GetRotation().AngularDistance(LastDirtiedTransform.GetRotation()));
	if (DeltaRotationDeg >= NavigationDirtyRotationThresholdDeg)
	{
		return true;
	}

	return !NewTransform.GetScale3D().Equals(LastDirtiedTransform.GetScale3D(), NavigationDirtyScaleThreshold);
}

bool IsNavigationRelevant(const FMassPhysicsCollisionSettingsFragment& CollisionSettingsFragment,
	const FMassStaticMeshFragment& MeshFragment,
	const FTransformFragment& TransformFragment)
{
	if (TransformFragment.GetTransform().GetScale3D().IsNearlyZero())
	{
		return false;
	}

	// @see UPrimitiveComponent::IsNavigationRelevant()
	{
		if (!CollisionEnabledHasQuery(CollisionSettingsFragment.CollisionType))
		{
			return false;
		}

		const FCollisionResponseContainer& ResponseToChannels = CollisionSettingsFragment.CollisionResponse;
		if (!(ResponseToChannels.GetResponse(ECC_Pawn) == ECR_Block
			|| ResponseToChannels.GetResponse(ECC_Vehicle) == ECR_Block))
		{
			return false;
		}
	}

	// @see UStaticMeshComponent::IsNavigationRelevant()
	const UStaticMesh* Mesh = MeshFragment.Mesh.Get();
	return Mesh != nullptr && !Mesh->IsCompiling() && Mesh->IsNavigationRelevant();
}

void GetNavigationData(const FNavigationElement& Element, const FMassNavigationRelevantParameters& Parameters, const TWeakObjectPtr<UNavCollisionBase> WeakNavCollision, FNavigationRelevantData& OutData)
{
	// @see UPrimitiveComponent::GetNavigationData
	if (Parameters.bFillCollisionUnderneathForNavData)
	{
		FCompositeNavModifier CompositeNavModifier;
		CompositeNavModifier.SetFillCollisionUnderneathForNavmesh(true);
		OutData.Modifiers.Add(CompositeNavModifier);
	}

	// @see UStaticMeshComponent::GetNavigationData
	// but here we don't expose options to override the export (i.e., bOverrideNavigationExport & bForceNavigationObstacle)
	if (UNavCollisionBase* NavCollision = WeakNavCollision.Get())
	{
		if (NavCollision->IsDynamicObstacle())
		{
			NavCollision->GetNavigationModifier(OutData.Modifiers, Element.GetTransform());
		}

		// @todo: allow nav collision to use specific area class
		//if (NavArea)
		//{
		//	NavCollision->GetNavigationModifier(Data.Modifiers, Transform);
		//	TArray<FAreaNavModifier> Areas = Data.Modifiers.GetMutableAreas();
		//	for (FAreaNavModifier& Area : Areas)
		//	{
		//		Area.SetAreaClass(NavArea);
		//	}
		//}
	}
}

bool DoCustomNavigableGeometryExport(const FNavigationElement& Element, const TWeakObjectPtr<UNavCollisionBase> WeakNavCollision, FNavigableGeometryExport& OutGeomExport)
{
	if (const UNavCollisionBase* NavCollision = WeakNavCollision.Get())
	{
		// Dynamic obstacles are handled from GetNavigationData using NavModifiers
		if (NavCollision->IsDynamicObstacle())
		{
			// returning 'false' to skip call to the default export (i.e. ExportRigidBodySetup) since we only use the
			// geometry to mark an obstacle.
			return false;
		}

		if (const bool bHasExportedGeometry = NavCollision->ExportGeometry(Element.GetTransform(), OutGeomExport))
		{
			// returning 'false' to skip call to the default export (i.e. ExportRigidBodySetup) since the export
			// was handled by the NavCollision.
			return false;
		}
	}

	return true;
}

void ConfigureElement(
	const UObject* Owner,
	FNavigationElement& OutElement,
	const FMassStaticMeshFragment& MeshFragment,
	const FTransformFragment& TransformFragment,
	const FMassNavigationRelevantParameters& NavigationRelevantParameters)
{
	const UStaticMesh* StaticMesh = MeshFragment.Mesh.Get();
	const FTransform& Transform = TransformFragment.GetTransform();
	if (StaticMesh)
	{
		OutElement.SetBodySetup(StaticMesh->GetBodySetup());
		OutElement.SetBounds(StaticMesh->GetNavigationBounds(Transform));
	}
	OutElement.SetTransform(Transform);

	OutElement.NavigationDataExportDelegate.BindWeakLambda(Owner,
		[NavigationRelevantParameters, WeakNavCollision = TWeakObjectPtr<UNavCollisionBase>(StaticMesh ? StaticMesh->GetNavCollision() : nullptr)]
		(const FNavigationElement& Element, FNavigationRelevantData& OutNavigationRelevantData)
		{
			GetNavigationData(
				Element,
				NavigationRelevantParameters,
				WeakNavCollision,
				OutNavigationRelevantData);
		});
	OutElement.CustomGeometryExportDelegate.BindWeakLambda(Owner,
		[WeakNavCollision = TWeakObjectPtr<UNavCollisionBase>(StaticMesh ? StaticMesh->GetNavCollision() : nullptr)]
		(const FNavigationElement& Element, FNavigableGeometryExport& OutGeometry, bool& bOutExportDefaultGeometry)
		{
			bOutExportDefaultGeometry = DoCustomNavigableGeometryExport(
				Element,
				WeakNavCollision,
				OutGeometry);
		});
}
} // UE::NavigationRelevant

//----------------------------------------------------------------------//
// UMassNavigationElementProcessor
//----------------------------------------------------------------------//
UMassNavigationElementProcessor::UMassNavigationElementProcessor(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, NewRelevantEntityQuery(*this)
{
	bRequiresGameThreadExecution = true;
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::AllWorldModes);
}

void UMassNavigationElementProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	NewRelevantEntityQuery.AddConstSharedRequirement<FMassPhysicsCollisionSettingsFragment>();
	NewRelevantEntityQuery.AddConstSharedRequirement<FMassStaticMeshFragment>();
	NewRelevantEntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	NewRelevantEntityQuery.AddTagRequirement<FMassNavigationEvaluatedTag>(EMassFragmentPresence::None);
}

void UMassNavigationElementProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& ExecutionContext)
{
	using namespace UE::NavigationRelevant;

	const UObject* EntityManagerOwner = ExecutionContext.GetEntityManagerChecked().GetOwner();
	check(EntityManagerOwner);

	// @todo: hardcoded for now but should use some default settings and eventually add dedicated component to override settings
	FMassNavigationRelevantParameters Parameters;
	Parameters.bFillCollisionUnderneathForNavData = false;
	const FConstSharedStruct ParametersSharedFragment = EntityManager.GetOrCreateConstSharedFragment(Parameters);

	NewRelevantEntityQuery.ForEachEntityChunk(ExecutionContext,
		[EntityManagerOwner, ParametersSharedFragment](FMassExecutionContext& Context)
		{
			const TConstArrayView<FTransformFragment> TransformFragments = Context.GetFragmentView<FTransformFragment>();
			const FMassStaticMeshFragment& MeshFragment = Context.GetConstSharedFragment<FMassStaticMeshFragment>();
			const FMassPhysicsCollisionSettingsFragment& CollisionSettingsFragment = Context.GetConstSharedFragment<FMassPhysicsCollisionSettingsFragment>();

			const UWorld* World = EntityManagerOwner->GetWorld();
			const double NowSeconds = World ? World->GetTimeSeconds() : 0.;

			for (FMassExecutionContext::FEntityIterator EntityIt = Context.CreateEntityIterator(); EntityIt; ++EntityIt)
			{
				const FMassEntityHandle EntityHandle = Context.GetEntity(EntityIt);

				// Both paths below add FMassNavigationEvaluatedTag so this entity is excluded from future runs.
				if (!IsNavigationRelevant(CollisionSettingsFragment, MeshFragment, TransformFragments[EntityIt]))
				{
					Context.Defer().AddTag<FMassNavigationEvaluatedTag>(EntityHandle);

					continue;
				}

				FMassArchetypeSharedFragmentValues SharedValues;
				SharedValues.Add(ParametersSharedFragment);

				const FTransform& EntityTransform = TransformFragments[EntityIt].GetTransform();
				FNavigationElement Element(*EntityManagerOwner, EntityHandle.AsNumber());
				ConfigureElement(EntityManagerOwner, Element, MeshFragment, TransformFragments[EntityIt], ParametersSharedFragment.Get<const FMassNavigationRelevantParameters>());
				const FNavigationElementHandle NavigationElementHandle = FNavigationSystem::AddNavigationElement(EntityManagerOwner->GetWorld(), MoveTemp(Element));

				FMassNavigationRelevantFragment NavigationRelevantFragment(NavigationElementHandle);
				NavigationRelevantFragment.LastDirtiedTransform = EntityTransform;
				NavigationRelevantFragment.LastSampledLocation = EntityTransform.GetLocation();
				NavigationRelevantFragment.LastSampledTimeSeconds = NowSeconds;
				Context.Defer().AddFragmentInstancesWithSharedFragments(EntityHandle, MoveTemp(SharedValues), MoveTemp(NavigationRelevantFragment), FMassNavigationEvaluatedTag{});
			}
		});
}

//----------------------------------------------------------------------//
// UMassDirtyNavigationRelevantUpdateProcessor
//----------------------------------------------------------------------//
UMassDirtyNavigationRelevantUpdateProcessor::UMassDirtyNavigationRelevantUpdateProcessor(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bRequiresGameThreadExecution = true;
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::AllWorldModes);
}

void UMassDirtyNavigationRelevantUpdateProcessor::InitializeInternal(UObject& Owner, const TSharedRef<FMassEntityManager>& EntityManager)
{
	Super::InitializeInternal(Owner, EntityManager);

	if (const UWorld* World = GetWorld())
	{
		if (UMassSignalSubsystem* SignalSubsystem = World->GetSubsystem<UMassSignalSubsystem>())
		{
			SubscribeToSignal(*SignalSubsystem, UE::Mass::Signals::TransformChanged);
			SubscribeToSignal(*SignalSubsystem, UE::Mass::Signals::MeshChanged);
			SubscribeToSignal(*SignalSubsystem, UE::NavigationRelevant::NavigationSettleSignalName);
		}
	}
}

void UMassDirtyNavigationRelevantUpdateProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddConstSharedRequirement<FMassPhysicsCollisionSettingsFragment>();
	EntityQuery.AddConstSharedRequirement<FMassStaticMeshFragment>();
	EntityQuery.AddConstSharedRequirement<FMassNavigationRelevantParameters>();
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FMassNavigationRelevantFragment>(EMassFragmentAccess::ReadWrite);
}

void UMassDirtyNavigationRelevantUpdateProcessor::SignalEntities(
	FMassEntityManager& EntityManager,
	FMassExecutionContext& ExecutionContext,
	FMassSignalNameLookup& EntitySignals)
{
	using namespace UE::NavigationRelevant;

	const UObject* EntityManagerOwner = ExecutionContext.GetEntityManagerChecked().GetOwner();
	check(EntityManagerOwner);

	UWorld* World = GetWorld();
	UMassSignalSubsystem* SignalSubsystem = World ? World->GetSubsystem<UMassSignalSubsystem>() : nullptr;

	// SignalEntities only runs because the signal subsystem delivered a signal to this world, so both are normally
	// valid; bail out rather than run the speed/settle math against a null world if that ever does not hold.
	if (!World || !SignalSubsystem)
	{
		return;
	}

	TArray<FName> SignalsForEntity;
	EntityQuery.ForEachEntityChunk(ExecutionContext,
		[EntityManagerOwner, World, SignalSubsystem, &EntitySignals, &SignalsForEntity](FMassExecutionContext& Context)
		{
			const TConstArrayView<FTransformFragment> TransformFragments = Context.GetFragmentView<FTransformFragment>();
			const TArrayView<FMassNavigationRelevantFragment> NavigationRelevantFragments = Context.GetMutableFragmentView<FMassNavigationRelevantFragment>();

			const FMassPhysicsCollisionSettingsFragment& CollisionSettingsFragment = Context.GetConstSharedFragment<FMassPhysicsCollisionSettingsFragment>();
			const FMassStaticMeshFragment& MeshFragment = Context.GetConstSharedFragment<FMassStaticMeshFragment>();
			const FMassNavigationRelevantParameters& NavigationRelevantParameters = Context.GetConstSharedFragment<FMassNavigationRelevantParameters>();

			const double NowSeconds = World->GetTimeSeconds();

			// Add the element if it is not registered yet, otherwise update it in place. Refreshes LastDirtiedTransform.
			auto DirtyNavigationElement =
				[EntityManagerOwner, World, &Context, &NavigationRelevantFragments,
				&TransformFragments, &MeshFragment, &NavigationRelevantParameters]
				(const FMassExecutionContext::FEntityIterator& EntityIt)
			{
				FMassNavigationRelevantFragment& NavFragment = NavigationRelevantFragments[EntityIt];
				FNavigationElement Element(*EntityManagerOwner, Context.GetEntity(EntityIt).AsNumber());
				ConfigureElement(EntityManagerOwner, Element, MeshFragment, TransformFragments[EntityIt], NavigationRelevantParameters);
				if (NavFragment.Handle.IsValid())
				{
					FNavigationSystem::UpdateNavigationElement(World, NavFragment.Handle, MoveTemp(Element));
				}
				else
				{
					NavFragment.Handle = FNavigationSystem::AddNavigationElement(World, MoveTemp(Element));
				}
				NavFragment.LastDirtiedTransform = TransformFragments[EntityIt].GetTransform();
			};

			for (FMassExecutionContext::FEntityIterator EntityIt = Context.CreateEntityIterator(); EntityIt; ++EntityIt)
			{
				FMassNavigationRelevantFragment& NavFragment = NavigationRelevantFragments[EntityIt];
				const FTransform& CurrentTransform = TransformFragments[EntityIt].GetTransform();
				const bool bWasRegistered = NavFragment.Handle.IsValid();

				SignalsForEntity.Reset();
				EntitySignals.GetSignalsForEntity(Context.GetEntity(EntityIt), SignalsForEntity);
				const bool bMeshChanged = SignalsForEntity.Contains(UE::Mass::Signals::MeshChanged);
				const bool bTransformChanged = SignalsForEntity.Contains(UE::Mass::Signals::TransformChanged);
				const bool bSettleCheck = SignalsForEntity.Contains(NavigationSettleSignalName);

				// A settle signal that fires is no longer in flight: clear the flag now, before any early-out, so it stays
				// accurate across relevance changes and we never leave the flag set with no signal queued (or vice versa).
				if (bSettleCheck)
				{
					NavFragment.bSettleCheckScheduled = false;
				}

				// No longer navigation-relevant (e.g. collision disabled or zero scale): make sure it is unregistered.
				if (!IsNavigationRelevant(CollisionSettingsFragment, MeshFragment, TransformFragments[EntityIt]))
				{
					if (bWasRegistered)
					{
						FNavigationSystem::RemoveNavigationElement(World, NavFragment.Handle);
						NavFragment.Handle.Invalidate();
					}

					// Keep the settle alive if it fired here: the entity may regain relevance with no further signal to
					// wake us, so retry until it is relevant again (and re-added) or destroyed.
					if (bSettleCheck && bThrottleNavigationDirtyUpdates)
					{
						SignalSubsystem->DelaySignalEntityDeferred(Context, NavigationSettleSignalName, Context.GetEntity(EntityIt), NavigationSettleDelaySeconds);
						NavFragment.bSettleCheckScheduled = true;
					}

					continue;
				}

				// Throttling disabled: restore the original behavior of dirtying on every transform or mesh change. Also
				// re-add if a previous throttled run removed the element, so toggling the cvar off cannot leave it stale.
				if (!bThrottleNavigationDirtyUpdates)
				{
					if (bTransformChanged || bMeshChanged || !NavFragment.Handle.IsValid())
					{
						DirtyNavigationElement(EntityIt);
					}
					continue;
				}

				// A move below the jitter floor is treated as rest: we neither read it as speed nor advance the sample, so
				// rest jitter cannot be mistaken for motion nor keep the settle clock from advancing.
				bool bMovingFast = false;
				if (bTransformChanged)
				{
					const double DeltaTimeSeconds = NowSeconds - NavFragment.LastSampledTimeSeconds;
					const float MoveDistance = static_cast<float>((CurrentTransform.GetLocation() - NavFragment.LastSampledLocation).Size());
					if (MoveDistance >= NavigationJitterDistanceThreshold)
					{
						// A gap longer than the settle delay means the entity was at rest, so the elapsed time spans the idle
						// period rather than the move. Re-base the sample and read the real speed on the next move instead.
						if (DeltaTimeSeconds > UE_KINDA_SMALL_NUMBER && DeltaTimeSeconds <= NavigationSettleDelaySeconds)
						{
							const float SpeedCmPerSecond = static_cast<float>(MoveDistance / DeltaTimeSeconds);
							bMovingFast = SpeedCmPerSecond >= NavigationMovingSpeedThreshold;
						}
						NavFragment.LastSampledLocation = CurrentTransform.GetLocation();
						NavFragment.LastSampledTimeSeconds = NowSeconds;
					}
				}

				// Consume a settle-check signal: it is settled if no move happened for the delay, otherwise wait the rest.
				bool bSettledLongEnough = false;
				if (bSettleCheck)
				{
					const double IdleSeconds = NowSeconds - NavFragment.LastSampledTimeSeconds;
					if (IdleSeconds + UE_KINDA_SMALL_NUMBER >= NavigationSettleDelaySeconds)
					{
						bSettledLongEnough = true;
					}
					else
					{
						SignalSubsystem->DelaySignalEntityDeferred(Context, NavigationSettleSignalName, Context.GetEntity(EntityIt), static_cast<float>(NavigationSettleDelaySeconds - IdleSeconds));
						NavFragment.bSettleCheckScheduled = true;
					}
				}

				// Arm a settle check after a move so we re-evaluate once the entity stops. bSettleCheckScheduled keeps exactly
				// one delayed signal in flight per entity; it is cleared above when that signal fires.
				if (bTransformChanged && !NavFragment.bSettleCheckScheduled)
				{
					SignalSubsystem->DelaySignalEntityDeferred(Context, NavigationSettleSignalName, Context.GetEntity(EntityIt), NavigationSettleDelaySeconds);
					NavFragment.bSettleCheckScheduled = true;
				}

				// While moving fast, keep the entity out of the navmesh; the armed settle check re-adds it once it stops.
				if (bMovingFast)
				{
					if (bWasRegistered)
					{
						FNavigationSystem::RemoveNavigationElement(World, NavFragment.Handle);
						NavFragment.Handle.Invalidate();
					}
					continue;
				}

				// Dirty on a mesh change, a slow move that crossed the footprint threshold, or once the entity has settled.
				const bool bShouldDirty = bMeshChanged
					|| (bTransformChanged && HasMovedEnoughToDirtyNavigation(CurrentTransform, NavFragment.LastDirtiedTransform))
					|| (bSettledLongEnough && (!NavFragment.Handle.IsValid() || HasMovedEnoughToDirtyNavigation(CurrentTransform, NavFragment.LastDirtiedTransform)));

				if (bShouldDirty)
				{
					DirtyNavigationElement(EntityIt);
				}
			}
		});
}

//----------------------------------------------------------------------//
// UMassNavigationRelevantMassDeinitializer
//----------------------------------------------------------------------//
UMassNavigationRelevantMassDeinitializer::UMassNavigationRelevantMassDeinitializer()
	: EntityQuery(*this)
	, NonRelevantEntityQuery(*this)
{
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::AllWorldModes);
	ObservedTypes.Append({
		FMassStaticMeshFragment::StaticStruct(),
		FTransformFragment::StaticStruct(),
		FMassPhysicsCollisionSettingsFragment::StaticStruct()});
	ObservedOperations = EMassObservedOperationFlags::Remove;
	bRequiresGameThreadExecution = true;
}

void UMassNavigationRelevantMassDeinitializer::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddConstSharedRequirement<FMassStaticMeshFragment>(EMassFragmentPresence::All);
	EntityQuery.AddConstSharedRequirement<FMassPhysicsCollisionSettingsFragment>(EMassFragmentPresence::All);
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FMassNavigationRelevantFragment>(EMassFragmentAccess::ReadOnly);

	NonRelevantEntityQuery.AddTagRequirement<FMassNavigationEvaluatedTag>(EMassFragmentPresence::All);
	NonRelevantEntityQuery.AddRequirement<FMassNavigationRelevantFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::None);
}

void UMassNavigationRelevantMassDeinitializer::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& ExecutionContext)
{
	EntityQuery.ForEachEntityChunk(ExecutionContext,
		[World = GetWorld()](FMassExecutionContext& Context)
		{
			const TConstArrayView<FMassNavigationRelevantFragment> NavigationRelevantFragments = Context.GetFragmentView<FMassNavigationRelevantFragment>();
			for (FMassExecutionContext::FEntityIterator EntityIt = Context.CreateEntityIterator(); EntityIt; ++EntityIt)
			{
				if (NavigationRelevantFragments[EntityIt].Handle.IsValid())
				{
					FNavigationSystem::RemoveNavigationElement(World, NavigationRelevantFragments[EntityIt].Handle);
				}
			}

			Context.Defer().RemoveElements<FMassNavigationRelevantFragment, FMassNavigationRelevantParameters, FMassNavigationEvaluatedTag>(Context.GetEntities());
		});

	// Remove the evaluated tag from non-navigation-relevant entities so they can be re-evaluated
	NonRelevantEntityQuery.ForEachEntityChunk(ExecutionContext,
		[](FMassExecutionContext& Context)
		{
			Context.Defer().RemoveElements<FMassNavigationEvaluatedTag>(Context.GetEntities());
		});
}
