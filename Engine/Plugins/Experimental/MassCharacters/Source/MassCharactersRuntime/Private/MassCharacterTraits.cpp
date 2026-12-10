// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "MassCharacterTraits.h"

#include "MassActorSubsystem.h"
#include "MassCharacterCVarRegistry.h"
#include "MassCharacterSignificanceHandlers.h"
#include "MassCharacterSubsystem.h"
#include "MassCharactersRepresentationActorManagement.h"
#include "MassEntityTemplateRegistry.h"
#include "MassMovementFragments.h"
#include "MassCharacterFragments.h"
#include "MassRepresentationFragments.h"
#include "MassCharacterTypes.h"

#if WITH_EDITOR
#include "Misc/MessageDialog.h"
#endif

namespace UE::MassCharacters::Private
{
	bool IsValidCVarPrefix(FName Prefix, FString* OutReason = nullptr)
	{
		if (Prefix.IsNone())
		{
			return true;
		}
		const FString Str = Prefix.ToString();
		if (Str.IsEmpty())
		{
			return true;
		}
		for (TCHAR Ch : Str)
		{
			if (!FChar::IsAlnum(Ch) && Ch != TEXT('_'))
			{
				if (OutReason) { *OutReason = FString::Printf(TEXT("invalid character '%c' in CVarPrefix"), Ch); }
				return false;
			}
		}
		if (FChar::IsDigit(Str[0]))
		{
			if (OutReason) { *OutReason = TEXT("CVarPrefix cannot start with a digit"); }
			return false;
		}
		return true;
	}
}

void UMassCharacterInterpolationTrait::BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const
{
	FMassCharacterInterpolationParameters SharedInterpolation;
	SharedInterpolation.ChaseSpeedMultiplier = ChaseSpeedMultiplier;
	SharedInterpolation.ExtrapolatedPositionLerpSpeed = ExtrapolatedPositionLerpSpeed;
	SharedInterpolation.RotationLerpSpeed = RotationLerpSpeed;
	SharedInterpolation.bOrientTowardMovement = bOrientTowardMovement;
	
	FMassEntityManager& EntityManager = UE::Mass::Utils::GetEntityManagerChecked(World);
	const FConstSharedStruct InterpolationFragment = EntityManager.GetOrCreateConstSharedFragment(SharedInterpolation);
	BuildContext.AddConstSharedFragment(InterpolationFragment);

	BuildContext.AddFragment<FMassCharacterReplicatedTransformFragment>();
	BuildContext.AddFragment<FMassVelocityFragment>();
}

UMassCharacterVisualizationTrait::UMassCharacterVisualizationTrait()
{
	// Override the subsystem to support parallelization of the crowd
	RepresentationSubsystemClass = UMassCharacterSubsystem::StaticClass();
	Params.RepresentationActorManagementClass = UMassCharactersRepresentationActorManagement::StaticClass();
	Params.LODRepresentation[EMassLOD::High] = EMassRepresentationType::SkinnedMeshInstance;
	Params.LODRepresentation[EMassLOD::Medium] = EMassRepresentationType::SkinnedMeshInstance;
	Params.LODRepresentation[EMassLOD::Low] = EMassRepresentationType::SkinnedMeshInstance;
	Params.LODRepresentation[EMassLOD::Off] = EMassRepresentationType::None;

	Params.bKeepLowResActors = true;
	Params.bKeepActorExtraFrame = true;
	Params.bSpreadFirstVisualizationUpdate = false;
	Params.WorldPartitionGridNameContainingCollision = NAME_None;
	Params.NotVisibleUpdateRate = 0.5f;
	Params.bForceActorRepresentationForExternalActors = true;

	LODParams.BaseLODDistance[EMassLOD::High] = 0.f;
	LODParams.BaseLODDistance[EMassLOD::Medium] = 500.f;
	LODParams.BaseLODDistance[EMassLOD::Low] = 1000.f;
	LODParams.BaseLODDistance[EMassLOD::Off] = 5000.f;

	LODParams.VisibleLODDistance[EMassLOD::High] = 0.f;
	LODParams.VisibleLODDistance[EMassLOD::Medium] = 1000.f;
	LODParams.VisibleLODDistance[EMassLOD::Low] = 5000.f;
	LODParams.VisibleLODDistance[EMassLOD::Off] = 10000.f;

	LODParams.LODMaxCount[EMassLOD::High] = 10;
	LODParams.LODMaxCount[EMassLOD::Medium] = 20;
	LODParams.LODMaxCount[EMassLOD::Low] = 500;
	LODParams.LODMaxCount[EMassLOD::Off] = TNumericLimits<int32>::Max();

	LODParams.BufferHysteresisOnDistancePercentage = 20.0f;
	LODParams.DistanceToFrustum = 0.0f;
	LODParams.DistanceToFrustumHysteresis = 0.0f;

	bRegisterStaticMeshDesc = false;
}

void UMassCharacterVisualizationTrait::SanitizeMeshParams(FMassRepresentationParameters& InOutParams,
	const bool bStaticMeshDeterminedInvalid, const bool bSkinnedMeshDeterminedInvalid) const
{
	if (bSkinnedMeshDeterminedInvalid || (SkinnedMeshInstanceDesc.IsValid() == false))
	{
		for (int32 LODIndex = 0; LODIndex < EMassLOD::Max; ++LODIndex)
		{
			if (InOutParams.LODRepresentation[LODIndex] == EMassRepresentationType::SkinnedMeshInstance)
			{
				// We need a fallback SKM configured, or else the base SanitizeMeshParams will silently revert all SKM LODRepresentation to None.
				// The system should populate with proper meshes at runtime, but we deliberately want a fallback mesh to exist just in case to
				// make sure we have some kind of visualization working for the instance if something else fails.
				// Warn the user if this was not set up.
				UE_LOGF(LogMassCharacters, Warning, "UMassCharacterVisualizationTrait in %ls needs a fallback SKM asset set up!", *GetPathName());
				break;
			}
		}
	}
	
	Super::SanitizeMeshParams(InOutParams, bStaticMeshDeterminedInvalid, false);
}

void UMassCharacterVisualizationTrait::BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const
{
	// TODO: LODRepresentation entries point to EMassRepresentationType::SkinnedMeshInstance but
	// SkinnedMeshDescHandle is populated at runtime by UMassCharacterInstanceProcessor.
	// Until that happens, processors that consume SkinnedMeshDescHandle (e.g. UMassConsumeInstancedSkinnedMeshAnimationProcessor,
	// UMassRepresentationProcessor) may fire non-fatal ensureMsgf guards on frame 0.
	// We need to have a default visualization provided in the Params
	Super::BuildTemplate(BuildContext, World);

	BuildContext.AddFragment<FMassRepresentationAnimationFragment>();

	FMassCharacterInstancedVisualizationParameters SharedInstancedVisualization;
	SharedInstancedVisualization.VisualizationLookupObject = VisualizationLookupClass ? VisualizationLookupClass->GetDefaultObject<UMassCharacterVisualizationHandler>() : nullptr;
	SharedInstancedVisualization.TimeToInterpolateTowardPawnSeconds = TimeToInterpolateTowardPawnSeconds;
	SharedInstancedVisualization.LocalVisualizationTransform = LocalVisualizationTransform;

	FMassEntityManager& EntityManager = UE::Mass::Utils::GetEntityManagerChecked(World);
	const FConstSharedStruct& InstancedVisualizationFragment = EntityManager.GetOrCreateConstSharedFragment(SharedInstancedVisualization);
	BuildContext.AddConstSharedFragment(InstancedVisualizationFragment);

	BuildContext.AddFragment<FMassCharacterVisualizationFragment>();
	BuildContext.AddFragment<FMassActorFragment>();
}

void UMassCharacterInstancedAnimationTrait::BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const
{
	FMassCharacterInstancedAnimationParameters SharedInstancedAnimation;
	SharedInstancedAnimation.AnimationSelectorObject = AnimationSelectorClass ? AnimationSelectorClass->GetDefaultObject<UMassCharacterAnimationHandler>() : nullptr;

	FMassEntityManager& EntityManager = UE::Mass::Utils::GetEntityManagerChecked(World);
	const FConstSharedStruct& SharedInstancedAnimationFragment = EntityManager.GetOrCreateConstSharedFragment(SharedInstancedAnimation);
	BuildContext.AddConstSharedFragment(SharedInstancedAnimationFragment);

	BuildContext.RequireFragment<FMassCharacterReplicatedTransformFragment>();
	BuildContext.RequireFragment<FMassCharacterVisualizationFragment>();
	BuildContext.RequireFragment<FMassActorFragment>();

	BuildContext.AddFragment<FMassCharacterInstancedAnimationFragment>();
	BuildContext.AddFragment<FMassRepresentationAnimationBlendSpaceLayersFragment>();
	BuildContext.AddFragment<FMassRepresentationAnimationManualLayersFragment>();
}

void UMassCharacterSelectivePawnReplicationTrait::BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const
{
	FMassCharacterPawnReplicationFilterSharedFragment SharedCharacterFilter;
	SharedCharacterFilter.MinPawnsPerClient = MinPawnsPerClient;
	SharedCharacterFilter.MaxPawnsPerClient = MaxPawnsPerClient;
	SharedCharacterFilter.MinReplicatedTimeSeconds = MinReplicatedTimeSeconds;
	SharedCharacterFilter.ProximityReplicateCount = ProximityReplicateCount;
	SharedCharacterFilter.ProximityReplicateDistance = ProximityReplicateDistance;
	SharedCharacterFilter.SignificanceCalculator = SignificanceCalculator;
	SharedCharacterFilter.bRequiresClientOptIn = bRequiresClientOptIn;
	SharedCharacterFilter.CVarPrefix = ConfigBindings.CVarPrefix;

	FMassEntityManager& EntityManager = UE::Mass::Utils::GetEntityManagerChecked(World);
	const FSharedStruct& CharacterFilterFragment = EntityManager.GetOrCreateSharedFragment(SharedCharacterFilter);
	BuildContext.AddSharedFragment(CharacterFilterFragment);

	BuildContext.AddFragment<FMassCharacterPawnReplicationFilterFragment>();

	// Idempotent: the registry de-dupes against earlier PostLoad / GFA / settings-scan calls.
	// Authored values seed the cvar defaults so designer intent flows through when the project
	// hasn't explicitly overridden the cvars via INI / scalability / console.
	FMassCharacterCVarRegistry::RegisterPrefix(ConfigBindings, MakeInitialClientConfig());
}

void UMassCharacterSelectivePawnReplicationTrait::PostLoad()
{
	Super::PostLoad();

	FString InvalidReason;
	if (!UE::MassCharacters::Private::IsValidCVarPrefix(ConfigBindings.CVarPrefix, &InvalidReason))
	{
		UE_LOGF(LogMassCharacters, Warning, "%ls has invalid CVarPrefix '%ls' (%ls); falling back to global prefix.",
			*GetPathName(), *ConfigBindings.CVarPrefix.ToString(), *InvalidReason);
		ConfigBindings.CVarPrefix = NAME_None;
	}

	ConfigBindings.bHasCVarPrefix = !ConfigBindings.CVarPrefix.IsNone();

	// Min > Max ranges produce undefined-but-bounded results in SetClientConfig's clamp. Editor
	// edits pin these via PostEditChangeProperty; the asserts here cover assets that bypass it
	// (data-driven, command-line cooks, hand-edited assets).
	checkSlow(ConfigBindings.MinPawnsPerClientRange.Min        <= ConfigBindings.MinPawnsPerClientRange.Max);
	checkSlow(ConfigBindings.MaxPawnsPerClientRange.Min        <= ConfigBindings.MaxPawnsPerClientRange.Max);
	checkSlow(ConfigBindings.MinReplicatedTimeSecondsRange.Min <= ConfigBindings.MinReplicatedTimeSecondsRange.Max);
	checkSlow(ConfigBindings.ProximityReplicateCountRange.Min  <= ConfigBindings.ProximityReplicateCountRange.Max);
	checkSlow(ConfigBindings.ProximityReplicateDistanceRange.Min <= ConfigBindings.ProximityReplicateDistanceRange.Max);

	// Covers the no-Game-Features path (assets loaded via UMassCharacterSettings or direct refs).
	FMassCharacterCVarRegistry::RegisterPrefix(ConfigBindings, MakeInitialClientConfig());
}

#if WITH_EDITOR
void UMassCharacterSelectivePawnReplicationTrait::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	const FName MemberName = PropertyChangedEvent.MemberProperty ? PropertyChangedEvent.MemberProperty->GetFName() : NAME_None;
	if (MemberName == GET_MEMBER_NAME_CHECKED(UMassCharacterSelectivePawnReplicationTrait, ConfigBindings))
	{
		FString InvalidReason;
		if (!UE::MassCharacters::Private::IsValidCVarPrefix(ConfigBindings.CVarPrefix, &InvalidReason))
		{
			UE_LOGF(LogMassCharacters, Warning, "%ls has invalid CVarPrefix '%ls' (%ls); reverting to None.",
				*GetPathName(), *ConfigBindings.CVarPrefix.ToString(), *InvalidReason);
			ConfigBindings.CVarPrefix = NAME_None;
		}

		ConfigBindings.bHasCVarPrefix = !ConfigBindings.CVarPrefix.IsNone();

		// Pin Min <= Max on every range to avoid degenerate clamps.
		if (ConfigBindings.MinPawnsPerClientRange.Min > ConfigBindings.MinPawnsPerClientRange.Max)
		{
			ConfigBindings.MinPawnsPerClientRange.Max = ConfigBindings.MinPawnsPerClientRange.Min;
		}
		if (ConfigBindings.MaxPawnsPerClientRange.Min > ConfigBindings.MaxPawnsPerClientRange.Max)
		{
			ConfigBindings.MaxPawnsPerClientRange.Max = ConfigBindings.MaxPawnsPerClientRange.Min;
		}
		if (ConfigBindings.MinReplicatedTimeSecondsRange.Min > ConfigBindings.MinReplicatedTimeSecondsRange.Max)
		{
			ConfigBindings.MinReplicatedTimeSecondsRange.Max = ConfigBindings.MinReplicatedTimeSecondsRange.Min;
		}
		if (ConfigBindings.ProximityReplicateCountRange.Min > ConfigBindings.ProximityReplicateCountRange.Max)
		{
			ConfigBindings.ProximityReplicateCountRange.Max = ConfigBindings.ProximityReplicateCountRange.Min;
		}
		if (ConfigBindings.ProximityReplicateDistanceRange.Min > ConfigBindings.ProximityReplicateDistanceRange.Max)
		{
			ConfigBindings.ProximityReplicateDistanceRange.Max = ConfigBindings.ProximityReplicateDistanceRange.Min;
		}
	}
}
#endif
