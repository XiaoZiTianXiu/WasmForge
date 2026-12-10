// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Systems/MovieSceneAnimNextTargetSystem.h"

#include "AnimMixerOutputTakeover.h"
#include "UAF/AnimNodes/UAFAnimNodeDescAsset.h"
#include "UAF/AnimNodes/UAFInstantTransitionDesc.h"
#include "UAF/AnimNodes/UAFOverrideAssetRequest.h"
#include "MovieSceneAnimMixerSettings.h"

#include "Module/AnimNextModuleInstance.h"
#include "Module/ModuleTaskContext.h"

#include "EntitySystem/BuiltInComponentTypes.h"
#include "EntitySystem/Interrogation/MovieSceneInterrogationLinker.h"
#include "EntitySystem/MovieSceneEntityIDs.h"
#include "EntitySystem/MovieSceneEntitySystemLinker.h"
#include "EntitySystem/MovieSceneEntitySystemRunner.h"
#include "EntitySystem/MovieSceneEntitySystemTask.h"
#include "MovieSceneTracksComponentTypes.h"
#include "SkeletalMeshRestoreState.h"
#include "MovieSceneAnimMixerModule.h"

#include "Evaluation/PreAnimatedState/IMovieScenePreAnimatedStorage.h"
#include "Evaluation/PreAnimatedState/MovieScenePreAnimatedObjectStorage.h"
#include "Evaluation/PreAnimatedState/MovieScenePreAnimatedStorageID.h"
#include "Evaluation/PreAnimatedState/MovieScenePreAnimatedStorageID.inl"

#include "EvaluationVM/EvaluationTask.h"
#include "EvaluationVM/EvaluationProgram.h"
#include "EvaluationVM/EvaluationVM.h"
#include "GenerationTools.h"

#include "Systems/MovieSceneComponentTransformSystem.h"
#include "Systems/MovieSceneQuaternionInterpolationRotationSystem.h"
#include "Systems/MovieSceneObjectPropertySystem.h"
#include "EntitySystem/MovieScenePreAnimatedStateSystem.h"

#include "Animation/AnimationPoseData.h"
#include "BonePose.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "Systems/MovieSceneAnimMixerSystem.h"
#include "AnimMixerComponentTypes.h"
#include "MovieSceneAnimMixerSettings.h"
#include "AnimMixerUtils.h"

#include "Graph/AnimNext_LODPose.h"
#include "Injection/InjectionUtils.h"
#include "TraitInterfaces/IEvaluate.h"

#include "PrimitiveSceneProxy.h"
#include "Module/AnimNextModule.h"
#include "UObject/FortniteMainBranchObjectVersion.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneAnimNextTargetSystem)

FMovieSceneAnimNextInjectionTarget::FMovieSceneAnimNextInjectionTarget(const FAnimNextSoftVariableReference& InVariableReference)
	: InjectionSite(InVariableReference)
{
}

namespace UE::MovieScene
{

	/** Takes the mixer back off a graph's output. Defined with the publisher it forwards to. */
	static void ClearTakeoverTree(UUAFComponent* AnimNextComponent);

	/** Empties the variable a Sequencer layer reads, so the layer fades out. */
	static void ClearPublishedMixerRequest(UUAFComponent* AnimNextComponent, const FAnimNextVariableReference& RequestVariable);

	/** Pre-animated state for skeletal animations */
	struct FPreAnimatedAnimNextState
	{
		TObjectPtr<UMovieSceneAnimNextTargetSystem> System;
	
		// Pointer to the UAF Component's module. Since the system sets the value on the component, this is a strong ptr to prevent GC. 	
		TStrongObjectPtr<const UUAFSystem> PreAnimatedModule;

		// Whether the anim next module started enabled or not.
		bool bAnimNextModuleEnabled = false;

		// Whether evaluation changed the module, and therefore needs to be reset.
		bool bModuleReplaced = false;
	};

	/** Pre-animation traits for skeletal animations */
	struct FPreAnimatedAnimNextMixedSkeletalAnimationTraits : FBoundObjectPreAnimatedStateTraits
	{
		using KeyType = TTuple<FObjectKey, FMovieSceneAnimNextInjectionTarget>;
		using StorageType = FPreAnimatedAnimNextState;

		void RestorePreAnimatedValue(const KeyType& ObjectAndTarget, StorageType& InOutCachedValue, const FRestoreStateParams& Params)
		{
			if (InOutCachedValue.System)
			{
				// Delivery stops before the target is dropped. A published tree outlives the entity that
				// published it, and OnUnlink only walks CurrentTargets, so nothing could stop it later.
				const FObjectKey BoundComponent = ObjectAndTarget.Get<0>();
				const FMovieSceneAnimNextInjectionTarget& Target = ObjectAndTarget.Get<1>();

				InOutCachedValue.System->CurrentTargets.RemoveAll([&BoundComponent, &Target](FMovieSceneAnimNextTargetData& TargetData)
					{
						if (TargetData.BoundComponent != BoundComponent || !(TargetData.Target == Target))
						{
							return false;
						}

						UMovieSceneAnimNextTargetSystem::StopDelivery(TargetData);
						return true;
					});
			}

			if (InOutCachedValue.bModuleReplaced)
			{
				if (UUAFComponent* AnimNextComponent = Cast<UUAFComponent>(ObjectAndTarget.Key.ResolveObjectPtr()))
				{
					// TODO the animation needs to be updated, or the post needs to be reset to ref pose when restoring to a previous module.
					// Currently there is no support for this in UAF.
					// This is most pronounced in the editor, where the mesh stays in the same pose when the sequence is closed.
					FAnimMixerUtils::UnregisterUAFSystem(AnimNextComponent);
					FAnimMixerUtils::SetUAFComponentModule(AnimNextComponent, InOutCachedValue.PreAnimatedModule.Get());
					FAnimMixerUtils::RegisterUAFSystem(AnimNextComponent);
				}
			}
			
			// Reset the anim next module back to not being enabled if applicable
			if (!InOutCachedValue.bAnimNextModuleEnabled)
			{
				if (UUAFComponent* AnimNextComponent = Cast<UUAFComponent>(ObjectAndTarget.Key.ResolveObjectPtr()))
				{
					AnimNextComponent->SetActive(false);
				}
			}
		}
	};
	struct FPreAnimatedSkelMeshComponentTraits : FBoundObjectPreAnimatedStateTraits
	{
		using KeyType = FObjectKey;
		using StorageType = FSkeletalMeshRestoreState;

		StorageType CachePreAnimatedValue(const KeyType& Object)
		{
			USkeletalMeshComponent* SkelMeshComp = CastChecked<USkeletalMeshComponent>(Object.ResolveObjectPtr());

			StorageType State;
			State.SaveState(SkelMeshComp);
			if (FPrimitiveSceneProxy* Proxy = SkelMeshComp->GetSceneProxy())
			{
PRAGMA_DISABLE_DEPRECATION_WARNINGS
				Proxy->SetCanSkipRedundantTransformUpdates(false);
PRAGMA_ENABLE_DEPRECATION_WARNINGS
			}
			return State;
		}

		void RestorePreAnimatedValue(const KeyType& Object, StorageType& InOutCachedValue, const FRestoreStateParams& Params)
		{
			USkeletalMeshComponent* SkelMeshComp = Cast<USkeletalMeshComponent>(Object.ResolveObjectPtr());
			if (SkelMeshComp != nullptr && SkelMeshComp->GetSceneProxy())
			{
				if (FPrimitiveSceneProxy* Proxy = SkelMeshComp->GetSceneProxy())
				{
PRAGMA_DISABLE_DEPRECATION_WARNINGS
					Proxy->SetCanSkipRedundantTransformUpdates(true);
PRAGMA_ENABLE_DEPRECATION_WARNINGS
				}
				InOutCachedValue.RestoreState();
			}
		}
	};

	/** Pre-animation storage for anim next target */
	struct FPreAnimatedAnimNextMixedSkeletalAnimationStorage : TPreAnimatedStateStorage<FPreAnimatedAnimNextMixedSkeletalAnimationTraits>
	{
		static TAutoRegisterPreAnimatedStorageID<FPreAnimatedAnimNextMixedSkeletalAnimationStorage> StorageID;

		void BeginTrackingEntity(FMovieSceneEntityID EntityID, bool bWantsRestoreState, FRootInstanceHandle RootInstanceHandle, UUAFComponent* Component, const FMovieSceneAnimNextInjectionTarget& Target)
		{
			if (!this->ParentExtension->IsCapturingGlobalState() && !bWantsRestoreState)
			{
				return;
			}

			FPreAnimatedEntityCaptureSource* EntityMetaData = this->ParentExtension->GetOrCreateEntityMetaData();

			KeyType Key{ Component, Target };
	
			FPreAnimatedStorageIndex       StorageIndex = this->GetOrCreateStorageIndex(Key);
			FPreAnimatedStorageGroupHandle GroupHandle  = this->Traits.MakeGroup(Component);
			FPreAnimatedStateEntry Entry { GroupHandle, FPreAnimatedStateCachedValueHandle{ this->StorageID, StorageIndex } };

			EntityMetaData->BeginTrackingEntity(Entry, EntityID, RootInstanceHandle, bWantsRestoreState);
		}

		template<typename OnCacheValue /* StorageType(const KeyType&) */>
		void CachePreAnimatedValue(UUAFComponent* Component, const FMovieSceneAnimNextInjectionTarget& Target, OnCacheValue&& CacheCallback)
		{
			EPreAnimatedCaptureSourceTracking TrackingMode = EPreAnimatedCaptureSourceTracking::CacheIfTracked;

			if (this->ShouldTrackCaptureSource(TrackingMode, Component, Target))
			{
				KeyType Key{ Component, Target };
	
				FPreAnimatedStorageIndex       StorageIndex = this->GetOrCreateStorageIndex(Key);
				FPreAnimatedStorageGroupHandle GroupHandle  = this->Traits.MakeGroup(Component);
				FPreAnimatedStateEntry Entry { GroupHandle, FPreAnimatedStateCachedValueHandle{ this->StorageID, StorageIndex } };

				this->TrackCaptureSource(Entry, TrackingMode);

				EPreAnimatedStorageRequirement StorageRequirement = this->ParentExtension->GetStorageRequirement(Entry);
				if (!this->IsStorageRequirementSatisfied(StorageIndex, StorageRequirement))
				{
					StorageType NewValue = CacheCallback(Component);
					this->AssignPreAnimatedValue(StorageIndex, StorageRequirement, MoveTemp(NewValue));
				}
			}
		}

	};

	struct FPreAnimatedSkelMeshComponentStorage : TPreAnimatedStateStorage_ObjectTraits<FPreAnimatedSkelMeshComponentTraits>
	{
		static TAutoRegisterPreAnimatedStorageID<FPreAnimatedSkelMeshComponentStorage> StorageID;
	};

	TAutoRegisterPreAnimatedStorageID<FPreAnimatedAnimNextMixedSkeletalAnimationStorage> FPreAnimatedAnimNextMixedSkeletalAnimationStorage::StorageID;
	TAutoRegisterPreAnimatedStorageID<FPreAnimatedSkelMeshComponentStorage> FPreAnimatedSkelMeshComponentStorage::StorageID;

	/** Task for evaluating and applying animation tasks */
	struct FEvaluateAnimNextTasks
	{
	private:

		UMovieSceneEntitySystemLinker* Linker;
		UMovieSceneAnimNextTargetSystem* System;

		TSharedPtr<FPreAnimatedAnimNextMixedSkeletalAnimationStorage> PreAnimatedStorage;
		TSharedPtr<FPreAnimatedSkelMeshComponentStorage> PreAnimatedSkelMeshCompStorage;

	public:

		FEvaluateAnimNextTasks(UMovieSceneEntitySystemLinker* InLinker, UMovieSceneAnimNextTargetSystem* InSystem)
			: Linker(InLinker)
			, System(InSystem)
		{
			PreAnimatedStorage = InLinker->PreAnimatedState.GetOrCreateStorage<FPreAnimatedAnimNextMixedSkeletalAnimationStorage>();
			PreAnimatedSkelMeshCompStorage = InLinker->PreAnimatedState.GetOrCreateStorage<FPreAnimatedSkelMeshComponentStorage>();
		}

		/**
		 * Hands a tree to the component that runs the mixer over whatever the graph writes.
		 *
		 * Queued rather than written directly, because module instance components belong to the module's
		 * own update and there is no instance to reach from here until it runs.
		 */
		static void PublishTakeoverTree(
			UUAFComponent* AnimNextComponent,
			const FAnimMixerNodeDescPtr& NodeDesc,
			USkeletalMeshComponent* MeshComponent,
			ETickingGroup TakeoverTickGroup)
		{
			if (!AnimNextComponent)
			{
				return;
			}

			AnimNextComponent->QueueTask(NAME_None,
				[NodeDesc, MeshComponent, TakeoverTickGroup](const UE::UAF::FModuleTaskContext& InContext)
				{
					if (FAnimNextModuleInstance* ModuleInstance = InContext.GetModuleInstance())
					{
						FMovieSceneMixerOutputTakeoverComponent& Takeover =
							static_cast<FMovieSceneMixerOutputTakeoverComponent&>(
								ModuleInstance->GetOrAddComponent(FMovieSceneMixerOutputTakeoverComponent::StaticStruct()));

						Takeover.SetMixerTree(NodeDesc, MeshComponent, TakeoverTickGroup);
					}
				});
		}

		/**
		 * Hands a tree to a Sequencer layer by writing an override request for its asset to the variable that
		 * layer reads. A null asset stops the request, and the layer blends out.
		 *
		 * Written straight through the component rather than queued, because the variable is buffered:
		 * the write lands in a pending value that the module copies into the live one before its next
		 * evaluation reads it.
		 */
		static void PublishMixerRequest(
			UUAFComponent* AnimNextComponent,
			const FAnimNextVariableReference& RequestVariable,
			UUAFAnimNodeDescAsset* Asset)
		{
			if (!AnimNextComponent || RequestVariable.IsNone())
			{
				return;
			}

			// Instant both ways, since the sequence's own easing blends the mixer in and out
			UE::UAF::FUAFOverrideAssetRequest Request;
			Request.Asset = Asset;
			Request.BlendInOverride.InitializeAs<UE::UAF::FUAFInstantTransitionDesc>();
			Request.BlendOutOverride.InitializeAs<UE::UAF::FUAFInstantTransitionDesc>();
			Request.bAutoBlendOut = false;

			AnimNextComponent->SetVariable(FUAFInputVariableReference(RequestVariable), Request);
		}

		/**
		 * Resolves where a target delivers, from the system its component runs, and starts that delivery.
		 *
		 * Only an injection has anything to start, since the other routes publish every evaluation. An
		 * unchanged route keeps its delivery running, so re-resolving does not disturb it.
		 */
		void ResolveRoute(
			FMovieSceneAnimNextTargetData& TargetData,
			UUAFComponent* AnimNextComponent,
			const UUAFSystem* UAFSystem,
			const FAnimMixerUAFRouteSettings& Settings) const
		{
			FAnimMixerUAFRoutes Routes = GatherUAFRoutes(UAFSystem);
			const FAnimMixerUAFRoute NewRoute = ResolveUAFRoute(TargetData.Target, Routes, Settings);

			TargetData.ResolvedSystem = UAFSystem;
			TargetData.bResolvedWithAnimOps = Settings.bUseAnimOps;
#if WITH_EDITOR
			TargetData.ResolvedAtCompileCount = System->GetCompileCount();
#endif

			if (NewRoute == TargetData.Route)
			{
				return;
			}

			// A component has one layer variable and one takeover, so only one of its targets can use each
			const bool bSingleSlotRoute = NewRoute.Kind == EMovieSceneAnimMixerUAFRoute::Layer || NewRoute.Kind == EMovieSceneAnimMixerUAFRoute::Takeover;
			const bool bHeldByAnotherTarget = bSingleSlotRoute && System->CurrentTargets.ContainsByPredicate([&TargetData, &NewRoute](const FMovieSceneAnimNextTargetData& Other)
				{
					return &Other != &TargetData && Other.BoundComponent == TargetData.BoundComponent && Other.Route.Kind == NewRoute.Kind;
				});

			UMovieSceneAnimNextTargetSystem::StopDelivery(TargetData);

			if (bHeldByAnotherTarget)
			{
				UE_CLOGF(!TargetData.bRouteHeldByAnotherTarget, LogMovieSceneAnimMixer, Warning,
					"Sequencer can't deliver to %ls by route %ls, because another animation track already does. That track has to stop before this one delivers.",
					*GetNameSafe(AnimNextComponent), *StaticEnum<EMovieSceneAnimMixerUAFRoute>()->GetNameStringByValue(static_cast<int64>(NewRoute.Kind)));
				TargetData.bRouteHeldByAnotherTarget = true;
				return;
			}

			TargetData.bRouteHeldByAnotherTarget = false;
			TargetData.Route = NewRoute;

			if (NewRoute.Kind != EMovieSceneAnimMixerUAFRoute::LegacyInjection)
			{
				return;
			}

			UE::UAF::FInjectionSite InjectionSite(NewRoute.InjectionSite);
			InjectionSite.bUseModuleFallback = NewRoute.bUseModuleFallback;

			TargetData.Modifier = MakeShared<FMovieSceneAnimMixerEvaluationModifier>(nullptr);
			TargetData.InjectionRequestHandle = UE::UAF::FInjectionUtils::InjectEvaluationModifier(
				AnimNextComponent, TargetData.Modifier.ToSharedRef(), InjectionSite);

			if (!TargetData.InjectionRequestHandle.IsValid() && Settings.bUseAnimOps)
			{
				// The system had nowhere to inject after all, so it is resolved again as a system with no
				// injection sites. That never resolves to an injection, so this cannot repeat.
				UE_LOGF(LogMovieSceneAnimMixer, Warning,
					"Sequencer could not inject into injection site %ls on %ls, and uses another route instead.",
					*NewRoute.InjectionSite.GetName().ToString(), *GetNameSafe(UAFSystem));

				Routes.InjectionSites.Reset();
				Routes.DefaultInjectionSite.Reset();

				TargetData.Modifier.Reset();
				TargetData.Route = ResolveUAFRoute(TargetData.Target, Routes, Settings);
			}
		}

		void ForEachEntity
		(
			FMovieSceneEntityID EntityID,
			FObjectComponent ObjectComponent,
			const TInstancedStruct<FMovieSceneMixedAnimationTarget>& Target,
			TSharedPtr<FAnimNextEvaluationTask> MixerTask,
			FAnimMixerNodeDescPtr MixerNodeDesc
		) const
		{
			// Invalid or incompatible target, return.
			const FMovieSceneAnimNextInjectionTarget* InjectionTarget = Target.GetPtr<FMovieSceneAnimNextInjectionTarget>();
			if (!InjectionTarget)
			{
				return;
			}

			// TODO: It's valid (or will be) to use Anim Next without a Skeletal Mesh Component.
			// We'll need to refactor this to be able to pass an Anim Next component here and refactor core anim tracks to match.

			UObject* BoundMesh = ObjectComponent.GetObject();
			USkeletalMeshComponent* SkeletalMeshComponent = Cast<USkeletalMeshComponent>(BoundMesh);
			UUAFComponent* AnimNextComponent = Cast<UUAFComponent>(BoundMesh);
			bool bModuleReplaced = false;

			if (!AnimNextComponent)
			{
				AActor* Actor = nullptr;
				// Could be a skeletal mesh component
				if (UActorComponent* ActorComponent = Cast<UActorComponent>(BoundMesh))
				{
					Actor = ActorComponent->GetOwner();
				}
				else
				{
					Actor = Cast<AActor>(ObjectComponent.GetObject());
				}

				if (Actor)
				{
					AnimNextComponent = Actor->FindComponentByClass<UUAFComponent>();
				}
			}

			if (AnimNextComponent)
			{
				TStrongObjectPtr<const UUAFSystem> PreAnimatedModule = TStrongObjectPtr<const UUAFSystem>(FAnimMixerUtils::GetUAFModule(AnimNextComponent));
				if (!FAnimMixerUtils::IsUAFModuleValid(AnimNextComponent))
				{
					const UMovieSceneAnimMixerSettings* AnimMixerSettings = GetDefault<UMovieSceneAnimMixerSettings>();

					FAnimMixerUtils::UnregisterUAFSystem(AnimNextComponent);
					FAnimMixerUtils::SetUAFComponentModule(AnimNextComponent, AnimMixerSettings->DefaultUAFModule.LoadSynchronous());
					FAnimMixerUtils::RegisterUAFSystem(AnimNextComponent);

					bModuleReplaced = true;
				}
				FMovieSceneAnimNextTargetData* TargetData = System->CurrentTargets.FindByPredicate([AnimNextComponent, InjectionTarget](const FMovieSceneAnimNextTargetData& Data)
					{
						return Data.AnimNextComponent == AnimNextComponent && Data.Target == *InjectionTarget;
					});

				const bool bIsNewTarget = (TargetData == nullptr);
				if (bIsNewTarget)
				{
					TargetData = &System->CurrentTargets.AddDefaulted_GetRef();
					TargetData->AnimNextComponent = AnimNextComponent;
					TargetData->BoundComponent = FObjectKey(AnimNextComponent);
					TargetData->Target = *InjectionTarget;
				}

				// Resolved once, and again only when what it was resolved from changes
				const UUAFSystem* UAFSystem = FAnimMixerUtils::GetUAFModule(AnimNextComponent);
				const FAnimMixerUAFRouteSettings RouteSettings = FAnimMixerUAFRouteSettings::FromProject();

				bool bNeedsResolve = bIsNewTarget
					|| TargetData->ResolvedSystem.Get() != UAFSystem
					|| TargetData->bResolvedWithAnimOps != RouteSettings.bUseAnimOps
					|| TargetData->bRouteHeldByAnotherTarget;
#if WITH_EDITOR
				bNeedsResolve |= TargetData->ResolvedAtCompileCount != System->GetCompileCount();
#endif
				if (bNeedsResolve)
				{
					ResolveRoute(*TargetData, AnimNextComponent, UAFSystem, RouteSettings);
				}

				switch (TargetData->Route.Kind)
				{
				case EMovieSceneAnimMixerUAFRoute::LegacyInjection:
					if (TargetData->Modifier.IsValid())
					{
						TargetData->Modifier->TaskToInject = MixerTask;
					}
					break;

				case EMovieSceneAnimMixerUAFRoute::Layer:
				{
					// A new asset only for a new tree, since the layer restarts its content when the asset changes
					const bool bHasTree = MixerNodeDesc.IsValid() && MixerNodeDesc->IsValid();
					if (!bHasTree)
					{
						TargetData->LayerAsset = nullptr;
					}
					else if (TargetData->LayerAsset == nullptr || TargetData->LayerAsset->GetNodeDesc() != MixerNodeDesc)
					{
						TargetData->LayerAsset = UUAFAnimNodeDescAsset::Create(MixerNodeDesc);
					}
					PublishMixerRequest(AnimNextComponent, TargetData->Route.RequestVariable, TargetData->LayerAsset);
					break;
				}

				case EMovieSceneAnimMixerUAFRoute::Takeover:
					PublishTakeoverTree(AnimNextComponent, MixerNodeDesc, SkeletalMeshComponent, TargetData->Route.Phase);
					break;

				default:
					break;
				}

				if (bIsNewTarget)
				{
					// For now, we always restore state
					PreAnimatedStorage->BeginTrackingEntity(EntityID, true, FRootInstanceHandle(), AnimNextComponent, *InjectionTarget);
					PreAnimatedSkelMeshCompStorage->BeginTrackingEntity(EntityID, true, FRootInstanceHandle(), SkeletalMeshComponent);

					bool bAnimNextModuleEnabled = AnimNextComponent->IsActive();

					auto OnCacheAnimatedState = [this, bAnimNextModuleEnabled, bModuleReplaced, PreAnimatedModule](UUAFComponent*)
					{
						FPreAnimatedAnimNextState State;
						State.System = this->System;
						State.bAnimNextModuleEnabled = bAnimNextModuleEnabled;
						State.bModuleReplaced = bModuleReplaced;
						State.PreAnimatedModule = PreAnimatedModule;
						return State;
					};

					PreAnimatedStorage->CachePreAnimatedValue(AnimNextComponent, *InjectionTarget, OnCacheAnimatedState);
					PreAnimatedSkelMeshCompStorage->CachePreAnimatedValue(FCachePreAnimatedValueParams(), SkeletalMeshComponent);

					// Force enable the anim next module if not currently enabled
					if (!bAnimNextModuleEnabled)
					{
						AnimNextComponent->SetActive(true);
					}
				}
			}

		}
	};

	static void ClearTakeoverTree(UUAFComponent* AnimNextComponent)
	{
		FEvaluateAnimNextTasks::PublishTakeoverTree(AnimNextComponent, nullptr, nullptr, TG_PrePhysics);
	}

	static void ClearPublishedMixerRequest(UUAFComponent* AnimNextComponent, const FAnimNextVariableReference& RequestVariable)
	{
		FEvaluateAnimNextTasks::PublishMixerRequest(AnimNextComponent, RequestVariable, nullptr);
	}

} // namespace UE::MovieScene

void FMovieSceneAnimMixerEvaluationModifier::PostEvaluate(UE::UAF::FEvaluateTraversalContext& Context) const
{
	if (TaskToInject.IsValid())
	{
		Context.AppendTaskPtr(TaskToInject);
	}
}

#if WITH_EDITORONLY_DATA
bool FMovieSceneAnimNextInjectionTarget::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(FFortniteMainBranchObjectVersion::GUID);
	return false;
}

void FMovieSceneAnimNextInjectionTarget::PostSerialize(const FArchive& Ar)
{
	if (Ar.IsLoading() && Ar.CustomVer(FFortniteMainBranchObjectVersion::GUID) < FFortniteMainBranchObjectVersion::AnimNextVariableReferences)
	{
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		InjectionSite = FAnimNextVariableReference(InjectionSiteName_DEPRECATED);
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
	}
}
#endif

#if WITH_EDITOR
FText FMovieSceneAnimNextInjectionTarget::GetShortDisplayName() const
{
	switch (Route)
	{
	case EMovieSceneAnimMixerUAFRoute::Layer:
		return FText::Format(NSLOCTEXT("MovieSceneAnimNextInjectionTarget", "UAFLayer", "UAF Layer: {0}"), FText::FromName(LayerRequest));

	case EMovieSceneAnimMixerUAFRoute::Takeover:
		return FText::Format(NSLOCTEXT("MovieSceneAnimNextInjectionTarget", "UAFTakeover", "UAF Takeover: {0}"), UE::MovieScene::GetUAFPhaseDisplayName(TakeoverPhase));

	default:
		break;
	}

	if (!InjectionSite.IsNone())
	{
		return FText::FromName(InjectionSite.GetName());
	}
	return NSLOCTEXT("MovieSceneAnimNextInjectionTarget", "UAFAutomatic", "UAF Automatic");
}
#endif

void UMovieSceneAnimNextTargetSystem::StopDelivery(FMovieSceneAnimNextTargetData& TargetData)
{
	using namespace UE::MovieScene;

	UUAFComponent* AnimNextComponent = TargetData.AnimNextComponent.Get();

	switch (TargetData.Route.Kind)
	{
	case EMovieSceneAnimMixerUAFRoute::LegacyInjection:
		if (TargetData.InjectionRequestHandle.IsValid())
		{
			UE::UAF::FInjectionUtils::Uninject(TargetData.InjectionRequestHandle);
		}
		TargetData.InjectionRequestHandle = nullptr;
		TargetData.Modifier.Reset();
		break;

	// A published tree outlives the entity that published it, so it is taken back rather than left
	// holding a description nothing updates any more
	case EMovieSceneAnimMixerUAFRoute::Layer:
		ClearPublishedMixerRequest(AnimNextComponent, TargetData.Route.RequestVariable);
		TargetData.LayerAsset = nullptr;
		break;

	case EMovieSceneAnimMixerUAFRoute::Takeover:
		ClearTakeoverTree(AnimNextComponent);
		break;

	default:
		break;
	}

	TargetData.Route = FAnimMixerUAFRoute();
}

UMovieSceneAnimNextTargetSystem::UMovieSceneAnimNextTargetSystem(const FObjectInitializer& ObjInit)
	: Super(ObjInit)
{
	using namespace UE::MovieScene;

	FMovieSceneTracksComponentTypes* TrackComponents = FMovieSceneTracksComponentTypes::Get();
	FAnimMixerComponentTypes* AnimMixerComponents = FAnimMixerComponentTypes::Get();

	RelevantComponent = AnimMixerComponents->MixerTask;
	Phase = ESystemPhase::Scheduling;

	SystemCategories |= FSystemInterrogator::GetExcludedFromInterrogationCategory();

	if (HasAnyFlags(RF_ClassDefaultObject))
	{
		DefineImplicitPrerequisite(UMovieSceneAnimMixerSystem::StaticClass(), GetClass());
		DefineImplicitPrerequisite(GetClass(), UMovieSceneRestorePreAnimatedStateSystem::StaticClass());
	}
}

void UMovieSceneAnimNextTargetSystem::AddReferencedObjects(UObject* InThis, FReferenceCollector& Collector)
{
	UMovieSceneAnimNextTargetSystem* This = static_cast<UMovieSceneAnimNextTargetSystem*>(InThis);

	Super::AddReferencedObjects(InThis, Collector);

	for (FMovieSceneAnimNextTargetData& TargetData : This->CurrentTargets)
	{
		if (TargetData.InjectionRequestHandle)
		{
			TargetData.InjectionRequestHandle->ExternalAddReferencedObjects(Collector);
		}
		Collector.AddReferencedObject(TargetData.LayerAsset);
	}
}

void UMovieSceneAnimNextTargetSystem::OnLink()
{
#if WITH_EDITOR
	CompileFinishedHandle = UUAFRigVMAsset::OnCompileJobFinished().AddWeakLambda(this, [this](UUAFRigVMAsset*)
		{
			CompileCount.fetch_add(1, std::memory_order_relaxed);
		});
#endif
}

void UMovieSceneAnimNextTargetSystem::OnUnlink()
{
#if WITH_EDITOR
	UUAFRigVMAsset::OnCompileJobFinished().Remove(CompileFinishedHandle);
	CompileFinishedHandle.Reset();
#endif

	for (FMovieSceneAnimNextTargetData& TargetData : CurrentTargets)
	{
		StopDelivery(TargetData);
	}

	CurrentTargets.Empty();
}

void UMovieSceneAnimNextTargetSystem::OnSchedulePersistentTasks(UE::MovieScene::IEntitySystemScheduler* TaskScheduler)
{
	using namespace UE::MovieScene;

	FBuiltInComponentTypes* BuiltInComponents = FBuiltInComponentTypes::Get();
	FMovieSceneTracksComponentTypes* TrackComponents = FMovieSceneTracksComponentTypes::Get();
	FAnimMixerComponentTypes* AnimMixerComponents = FAnimMixerComponentTypes::Get();

	// Evaluate anim tasks targeting an anim next injection point
	FTaskParams Params(TEXT("Apply AnimNext Animation Tasks"));
	Params.ForceGameThread();
	FTaskID EvaluateTask = FEntityTaskBuilder()
		.ReadEntityIDs()
		.Read(AnimMixerComponents->MeshComponent)
		.Read(AnimMixerComponents->Target)
		.Read(AnimMixerComponents->MixerTask)
		.Read(AnimMixerComponents->MixerNodeDesc)
		.SetParams(Params)
		.Schedule_PerEntity<FEvaluateAnimNextTasks>(&Linker->EntityManager, TaskScheduler,
			Linker, this);
}
