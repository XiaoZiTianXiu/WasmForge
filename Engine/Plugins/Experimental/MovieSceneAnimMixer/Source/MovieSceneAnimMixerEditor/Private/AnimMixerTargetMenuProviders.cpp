// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimMixerTargetMenuProviders.h"

#include "AnimGraphNode_SequencerMixerTarget.h"
#include "AnimMixerUAFRoutes.h"
#include "AnimMixerUtils.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimBlueprintGeneratedClass.h"
#include "Animation/AnimInstance.h"
#include "Component/AnimNextComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "GameFramework/Actor.h"
#include "Module/AnimNextModule.h"
#include "MovieSceneAnimMixerModule.h"
#include "MovieSceneAnimMixerSettings.h"
#include "MovieSceneMixedAnimationTarget.h"
#include "Systems/MovieSceneAnimBlueprintTargetSystem.h"
#include "Systems/MovieSceneAnimInstanceTargetSystem.h"
#include "Systems/MovieSceneAnimNextTargetSystem.h"
#include "Variables/AnimNextVariableReference.h"

#define LOCTEXT_NAMESPACE "AnimMixerTargetMenuProviders"

//------------------------------------------------------------------------------
// FAutomaticTargetMenuProvider
//------------------------------------------------------------------------------

UScriptStruct* FAutomaticTargetMenuProvider::GetHandledTargetStructType() const
{
	return FMovieSceneMixedAnimationTarget::StaticStruct();
}

void FAutomaticTargetMenuProvider::PopulateTargetMenu(
	FMenuBuilder& MenuBuilder,
	TObjectPtr<UObject> BoundObject,
	TFunction<void(TInstancedStruct<FMovieSceneMixedAnimationTarget>)> OnTargetSelected)
{
	MenuBuilder.AddMenuEntry(
		LOCTEXT("AutomaticTarget", "Automatic"),
		LOCTEXT("AutomaticTargetTooltip", "Automatically determine the animation target based on the object's configuration."),
		FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateLambda([OnTargetSelected]()
			{
				OnTargetSelected(TInstancedStruct<FMovieSceneMixedAnimationTarget>::Make());
			})
		)
	);
}

//------------------------------------------------------------------------------
// FAnimInstanceTargetMenuProvider
//------------------------------------------------------------------------------

UScriptStruct* FAnimInstanceTargetMenuProvider::GetHandledTargetStructType() const
{
	return FMovieSceneAnimInstanceTarget::StaticStruct();
}

void FAnimInstanceTargetMenuProvider::PopulateTargetMenu(
	FMenuBuilder& MenuBuilder,
	TObjectPtr<UObject> BoundObject,
	TFunction<void(TInstancedStruct<FMovieSceneMixedAnimationTarget>)> OnTargetSelected)
{
	MenuBuilder.AddMenuEntry(
		LOCTEXT("CustomAnimInstanceTarget", "Custom Anim Instance"),
		LOCTEXT("CustomAnimInstanceTargetTooltip", "Use a custom anim instance on the skeletal mesh component."),
		FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateLambda([OnTargetSelected]()
			{
				OnTargetSelected(TInstancedStruct<FMovieSceneAnimInstanceTarget>::Make());
			})
		)
	);
}

//------------------------------------------------------------------------------
// FAnimBlueprintTargetMenuProvider
//------------------------------------------------------------------------------

UScriptStruct* FAnimBlueprintTargetMenuProvider::GetHandledTargetStructType() const
{
	return FMovieSceneAnimBlueprintTarget::StaticStruct();
}

void FAnimBlueprintTargetMenuProvider::PopulateTargetMenu(
	FMenuBuilder& MenuBuilder,
	TObjectPtr<UObject> BoundObject,
	TFunction<void(TInstancedStruct<FMovieSceneMixedAnimationTarget>)> OnTargetSelected)
{
	MenuBuilder.AddSubMenu(
		LOCTEXT("AnimBlueprintTarget", "Anim Blueprint Target"),
		LOCTEXT("AnimBlueprintTargetTooltip", "Target a specific Sequencer Mixer Target node in an Animation Blueprint."),
		FNewMenuDelegate::CreateRaw(this, &FAnimBlueprintTargetMenuProvider::PopulateAnimBlueprintTargetSubmenu, BoundObject, OnTargetSelected)
	);
}

void FAnimBlueprintTargetMenuProvider::PopulateAnimBlueprintTargetSubmenu(
	FMenuBuilder& MenuBuilder,
	TObjectPtr<UObject> BoundObject,
	TFunction<void(TInstancedStruct<FMovieSceneMixedAnimationTarget>)> OnTargetSelected)
{
	// Try to find SequencerMixerTarget nodes from the bound object's anim blueprint
	TArray<FName> TargetNames;

	// Get the skeletal mesh component from the bound object
	USkeletalMeshComponent* SkeletalMeshComponent = nullptr;
	if (AActor* Actor = Cast<AActor>(BoundObject))
	{
		SkeletalMeshComponent = Actor->FindComponentByClass<USkeletalMeshComponent>();
	}
	else if (USkeletalMeshComponent* SMC = Cast<USkeletalMeshComponent>(BoundObject))
	{
		SkeletalMeshComponent = SMC;
	}

	if (SkeletalMeshComponent)
	{
		// Get the configured anim blueprint class
		if (UClass* AnimClass = SkeletalMeshComponent->GetAnimClass())
		{
			if (UAnimBlueprintGeneratedClass* AnimBPClass = Cast<UAnimBlueprintGeneratedClass>(AnimClass))
			{
				// Find all SequencerMixerTarget nodes in the anim blueprint
				// Use CDO to get default property values since we may not have a runtime instance
				UAnimInstance* AnimCDO = AnimBPClass->GetDefaultObject<UAnimInstance>();
				for (const FStructProperty* NodeProperty : AnimBPClass->AnimNodeProperties)
				{
					if (NodeProperty && NodeProperty->Struct == FAnimNode_SequencerMixerTarget::StaticStruct())
					{
						// Get the node and its target name from the CDO
						const FAnimNode_SequencerMixerTarget* Node = NodeProperty->ContainerPtrToValuePtr<FAnimNode_SequencerMixerTarget>(AnimCDO);
						if (Node && !Node->TargetName.IsNone())
						{
							TargetNames.AddUnique(Node->TargetName);
						}
					}
				}
			}
		}
	}

	// Always add the default target name
	TargetNames.AddUnique(FAnimNode_SequencerMixerTarget::DefaultTargetName);

	// Add menu entries for each discovered target
	for (const FName& TargetName : TargetNames)
	{
		MenuBuilder.AddMenuEntry(
			FText::FromName(TargetName),
			FText::Format(LOCTEXT("AnimBlueprintTargetEntryTooltip", "Target the '{0}' Sequencer Mixer Target node."), FText::FromName(TargetName)),
			FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateLambda([OnTargetSelected, TargetName]()
				{
					OnTargetSelected(TInstancedStruct<FMovieSceneAnimBlueprintTarget>::Make(TargetName));
				})
			)
		);
	}
}

//------------------------------------------------------------------------------
// FAnimNextInjectionTargetMenuProvider
//------------------------------------------------------------------------------

UScriptStruct* FAnimNextInjectionTargetMenuProvider::GetHandledTargetStructType() const
{
	return FMovieSceneAnimNextInjectionTarget::StaticStruct();
}

void FAnimNextInjectionTargetMenuProvider::PopulateTargetMenu(
	FMenuBuilder& MenuBuilder,
	TObjectPtr<UObject> BoundObject,
	TFunction<void(TInstancedStruct<FMovieSceneMixedAnimationTarget>)> OnTargetSelected)
{
	MenuBuilder.AddSubMenu(
		LOCTEXT("UAFModuleInjectionTarget", "UAF Module Injection"),
		LOCTEXT("UAFModuleInjectionTargetTooltip", "Target an injection site on an Unreal Animation Framework module."),
		FNewMenuDelegate::CreateRaw(this, &FAnimNextInjectionTargetMenuProvider::PopulateAnimNextTargetSubmenu, BoundObject, OnTargetSelected)
	);
}

void FAnimNextInjectionTargetMenuProvider::PopulateAnimNextTargetSubmenu(
	FMenuBuilder& MenuBuilder,
	TObjectPtr<UObject> BoundObject,
	TFunction<void(TInstancedStruct<FMovieSceneMixedAnimationTarget>)> OnTargetSelected)
{
	using namespace UE::MovieScene;

	UUAFComponent* AnimNextComponent = Cast<UUAFComponent>(BoundObject);
	if (AnimNextComponent == nullptr)
	{
		const UActorComponent* ActorComponent = Cast<UActorComponent>(BoundObject);
		const AActor* Actor = ActorComponent ? ActorComponent->GetOwner() : Cast<AActor>(BoundObject);
		AnimNextComponent = Actor ? Actor->FindComponentByClass<UUAFComponent>() : nullptr;
	}

	// Sequencer gives a component with no valid system the project's default one, so its routes are the ones offered
	const UUAFSystem* System = nullptr;
	if (FAnimMixerUtils::IsUAFModuleValid(AnimNextComponent))
	{
		System = FAnimMixerUtils::GetUAFModule(AnimNextComponent);
	}
	else
	{
		System = GetDefault<UMovieSceneAnimMixerSettings>()->DefaultUAFModule.LoadSynchronous();
	}

	const FAnimMixerUAFRoutes Routes = GatherUAFRoutes(System);
	const bool bNodeRoutesAvailable = ShouldUseAnimOpMixer();
	const FText NodeRouteUnavailable = LOCTEXT("UAFNodeRouteUnavailable", "Needs Sequencer.AnimMixer.UseAnimOps, without which the mixer injects at the default injection site.");

	auto AddTargetEntry = [&MenuBuilder, &OnTargetSelected](const FText& Label, const FText& Tooltip, const FMovieSceneAnimNextInjectionTarget& Target, bool bAvailable)
	{
		MenuBuilder.AddMenuEntry(
			Label,
			Tooltip,
			FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateLambda([OnTargetSelected, Target]()
				{
					OnTargetSelected(TInstancedStruct<FMovieSceneAnimNextInjectionTarget>::Make(Target));
				}),
				FCanExecuteAction::CreateLambda([bAvailable]()
				{
					return bAvailable;
				})
			)
		);
	};

	FMovieSceneAnimNextInjectionTarget Automatic;
	AddTargetEntry(
		LOCTEXT("UAFAutomaticRoute", "Automatic"),
		LOCTEXT("UAFAutomaticRouteTooltip", "Use the system's Sequencer layer if it has one, otherwise its default injection site, otherwise take over its output."),
		Automatic,
		true);

	if (!Routes.LayerRequests.IsEmpty())
	{
		MenuBuilder.BeginSection(NAME_None, LOCTEXT("UAFLayersSection", "Sequencer Layers"));
		for (const FAnimNextVariableReference& LayerRequest : Routes.LayerRequests)
		{
			FMovieSceneAnimNextInjectionTarget Layer;
			Layer.Route = EMovieSceneAnimMixerUAFRoute::Layer;
			Layer.LayerRequest = LayerRequest.GetName();
			AddTargetEntry(
				FText::FromName(LayerRequest.GetName()),
				bNodeRoutesAvailable ? LOCTEXT("UAFLayerRouteTooltip", "Blend the sequence in through the Override Asset Slot layer that reads this request variable.") : NodeRouteUnavailable,
				Layer,
				bNodeRoutesAvailable);
		}
		MenuBuilder.EndSection();
	}

	if (!Routes.InjectionSites.IsEmpty())
	{
		MenuBuilder.BeginSection(NAME_None, LOCTEXT("UAFInjectionSitesSection", "Injection Sites"));
		for (const FAnimNextVariableReference& InjectionSite : Routes.InjectionSites)
		{
			FMovieSceneAnimNextInjectionTarget InjectionTarget;
			InjectionTarget.Route = EMovieSceneAnimMixerUAFRoute::LegacyInjection;
			InjectionTarget.InjectionSite = InjectionSite;
			AddTargetEntry(
				FText::FromName(InjectionSite.GetName()),
				LOCTEXT("UAFInjectionRouteTooltip", "Inject the sequence into the system at this anim graph injection site."),
				InjectionTarget,
				true);
		}
		MenuBuilder.EndSection();
	}

	MenuBuilder.BeginSection(NAME_None, LOCTEXT("UAFTakeoverSection", "Output"));
	for (const ETickingGroup Phase : Routes.TakeoverPhases)
	{
		FMovieSceneAnimNextInjectionTarget Takeover;
		Takeover.Route = EMovieSceneAnimMixerUAFRoute::Takeover;
		Takeover.TakeoverPhase = Phase;
		AddTargetEntry(
			FText::Format(LOCTEXT("UAFTakeoverRoute", "Take over output at {0}"), GetUAFPhaseDisplayName(Phase)),
			bNodeRoutesAvailable ? LOCTEXT("UAFTakeoverRouteTooltip", "Replace the pose the system writes in this phase with the sequence layered over it. Later phases still write over the result.") : NodeRouteUnavailable,
			Takeover,
			bNodeRoutesAvailable);
	}
	MenuBuilder.EndSection();
}

#undef LOCTEXT_NAMESPACE
