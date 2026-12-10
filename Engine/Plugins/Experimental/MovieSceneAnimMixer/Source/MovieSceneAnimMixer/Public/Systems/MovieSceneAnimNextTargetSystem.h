// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimMixerComponentTypes.h"
#include "AnimMixerUAFRoutes.h"
#include "CoreTypes.h"
#include "EntitySystem/MovieSceneEntitySystem.h"
#include "MovieSceneAnimMixerModule.h"
#include "MovieSceneMixedAnimationTarget.h"
#include "Injection/IEvaluationModifier.h"
#include "Injection/InjectionRequest.h"
#include "Component/AnimNextComponent.h"
#include <atomic>
#include "MovieSceneAnimNextTargetSystem.generated.h"

class UUAFAnimNodeDescAsset;
class UUAFSystem;


struct FAnimNextEvaluationTask;

struct FMovieSceneAnimMixerEvaluationModifier : public UE::UAF::IEvaluationModifier
{
	FMovieSceneAnimMixerEvaluationModifier(TSharedPtr<FAnimNextEvaluationTask> InTaskToInject)
		: TaskToInject(InTaskToInject)
	{
	}

	// IEvaluationModifier interface
	virtual void PreEvaluate(UE::UAF::FEvaluateTraversalContext& Context) const override {}

	virtual void PostEvaluate(UE::UAF::FEvaluateTraversalContext& Context) const override;

	TSharedPtr<FAnimNextEvaluationTask> TaskToInject = nullptr;

};

/**
 * Targets an Unreal Animation Framework system. Delivers the mixer's result by whichever route is chosen here, or
 * by the best route the system supports when left automatic.
 */
USTRUCT(meta=(DisplayName="UAF Module Injection", PythonType))
struct MOVIESCENEANIMMIXER_API FMovieSceneAnimNextInjectionTarget : public FMovieSceneMixedAnimationTarget
{
	GENERATED_BODY()

	FMovieSceneAnimNextInjectionTarget(const FAnimNextSoftVariableReference& InVariableReference);

	FMovieSceneAnimNextInjectionTarget()
		: InjectionSite()
	{

	}


	UPROPERTY()
	FName InjectionSiteName_DEPRECATED;

	// How the mixer's result reaches the system. Automatic picks the best route the system supports.
	UPROPERTY(EditAnywhere, Category="Animation")
	EMovieSceneAnimMixerUAFRoute Route = EMovieSceneAnimMixerUAFRoute::Automatic;

	// The anim graph injection site to inject at, when Route is LegacyInjection. With Route Automatic, a site
	// named here is used when the system has a site of that name.
	UPROPERTY(EditAnywhere, Category="Animation", meta = (AllowedType = "FAnimNextAnimGraph"))
	FAnimNextVariableReference InjectionSite;

	// The override request variable the Sequencer layer to play through reads, when Route is Layer.
	UPROPERTY(EditAnywhere, Category="Animation", meta = (EditCondition = "Route == EMovieSceneAnimMixerUAFRoute::Layer", EditConditionHides))
	FName LayerRequest;

	// The phase whose output the mixer takes over, when Route is Takeover.
	UPROPERTY(EditAnywhere, Category="Animation", meta = (EditCondition = "Route == EMovieSceneAnimMixerUAFRoute::Takeover", EditConditionHides))
	TEnumAsByte<ETickingGroup> TakeoverPhase = TG_PrePhysics;


	inline friend uint32 GetTypeHash(const FMovieSceneAnimNextInjectionTarget& Target)
	{
		uint32 Hash = HashCombine(GetTypeHash(FMovieSceneAnimNextInjectionTarget::StaticStruct()), GetTypeHash(Target.InjectionSite));
		Hash = HashCombine(Hash, GetTypeHash(Target.Route));
		Hash = HashCombine(Hash, GetTypeHash(Target.LayerRequest));
		return HashCombine(Hash, GetTypeHash(Target.TakeoverPhase.GetValue()));
	}

	// Whether two targets ask for the same delivery, which is what identifies a target on a given component
	bool operator==(const FMovieSceneAnimNextInjectionTarget& Other) const
	{
		return Route == Other.Route
			&& InjectionSite == Other.InjectionSite
			&& LayerRequest == Other.LayerRequest
			&& TakeoverPhase == Other.TakeoverPhase;
	}

#if WITH_EDITORONLY_DATA
	bool Serialize(FArchive& Ar);
	void PostSerialize(const FArchive& Ar);
#endif

#if WITH_EDITOR
	virtual FText GetShortDisplayName() const override;
#endif
};

struct FMovieSceneAnimNextTargetData
{
	TWeakObjectPtr<UUAFComponent> AnimNextComponent = nullptr;

	/** The component as a key, which still identifies the target once the component is being destroyed. */
	FObjectKey BoundComponent;

	/** What the track asked for, which together with the component identifies this target. */
	FMovieSceneAnimNextInjectionTarget Target;

	/** Where the mixer's result is delivered. Exactly one delivery path runs, the one this names. */
	UE::MovieScene::FAnimMixerUAFRoute Route;

	/** The system Route was resolved from, so a component switching systems resolves again. */
	TWeakObjectPtr<const UUAFSystem> ResolvedSystem;

	/** Whether Route was resolved with the node backend on, so toggling it resolves again. */
	bool bResolvedWithAnimOps = false;

	/**
	 * Whether the route this target resolved to is held by another target on the same component. A component
	 * has one layer variable and one takeover, so this target delivers nothing and resolves again until it is free.
	 */
	bool bRouteHeldByAnotherTarget = false;

#if WITH_EDITOR
	/** The asset compile count Route was resolved at, so recompiling the system resolves again. */
	uint32 ResolvedAtCompileCount = 0;
#endif

	/** The injected modifier, for LegacyInjection only. */
	UE::UAF::FInjectionRequestPtr InjectionRequestHandle = nullptr;
	TSharedPtr<FMovieSceneAnimMixerEvaluationModifier> Modifier = nullptr;

	/** The asset holding the tree the Layer route requests, kept until the tree changes. */
	TObjectPtr<UUAFAnimNodeDescAsset> LayerAsset = nullptr;
};

// System that handles applying animation mixer evaluation tasks to an injection site in an Unreal Animation Framework module
UCLASS(MinimalAPI)
class UMovieSceneAnimNextTargetSystem
	: public UMovieSceneEntitySystem
{
public:

	GENERATED_BODY()

	UMovieSceneAnimNextTargetSystem(const FObjectInitializer& ObjInit);

	MOVIESCENEANIMMIXER_API static void AddReferencedObjects(UObject* InThis, FReferenceCollector& Collector);

	void OnLink() override;
	void OnUnlink() override;

	TArray<FMovieSceneAnimNextTargetData> CurrentTargets;

	/** Stops whatever delivery a target's route runs, leaving the system as it was before the target. */
	static void StopDelivery(FMovieSceneAnimNextTargetData& TargetData);

#if WITH_EDITOR
	/** How many asset compiles have finished while linked. A target resolved before the latest resolves again. */
	uint32 GetCompileCount() const
	{
		return CompileCount.load(std::memory_order_relaxed);
	}
#endif

private:

	virtual void OnSchedulePersistentTasks(UE::MovieScene::IEntitySystemScheduler* TaskScheduler) override;

#if WITH_EDITOR
	/** Counted from whichever thread finishes a compile, and read on the game thread. */
	std::atomic<uint32> CompileCount = 0;

	FDelegateHandle CompileFinishedHandle;
#endif
};
