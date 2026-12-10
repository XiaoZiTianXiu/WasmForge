// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimMixerUAFRoutes.h"

#include "Graph/AnimNextAnimGraph.h"
#include "Module/AnimNextModule.h"
#include "MovieSceneAnimMixerSettings.h"
#include "Param/ParamType.h"
#include "Script/UAFRigVMComponent.h"
#include "StructUtils/PropertyBag.h"
#include "Systems/MovieSceneAnimNextTargetSystem.h"
#include "UAF/AnimNodes/UAFOverrideAssetRequest.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimMixerUAFRoutes)

namespace UE::MovieScene
{

namespace UAFRoutes
{
	// An instance finds a site by name, taking the first declaration, so a later site of the same name
	// can never be injected into and is left out
	static void AddInjectionSite(TArray<FAnimNextVariableReference>& OutInjectionSites, const FAnimNextVariableReference& InjectionSite)
	{
		const FName Name = InjectionSite.GetName();
		if (!OutInjectionSites.ContainsByPredicate([Name](const FAnimNextVariableReference& Existing) { return Existing.GetName() == Name; }))
		{
			OutInjectionSites.Add(InjectionSite);
		}
	}

	static void GatherInjectionSites(const FInstancedPropertyBag& Variables, const UObject* Owner, TArray<FAnimNextVariableReference>& OutInjectionSites)
	{
		const UPropertyBag* BagStruct = Variables.GetPropertyBagStruct();
		if (BagStruct == nullptr)
		{
			return;
		}

		const FAnimNextParamType AnimGraphType = FAnimNextParamType::GetType<FAnimNextAnimGraph>();
		for (const FPropertyBagPropertyDesc& Desc : BagStruct->GetPropertyDescs())
		{
			if (FAnimNextParamType::FromPropertyBagPropertyDesc(Desc) == AnimGraphType)
			{
				AddInjectionSite(OutInjectionSites, FAnimNextVariableReference::FromName(Desc.Name, Owner));
			}
		}
	}

	static void GatherInjectionSites(const UScriptStruct* Variables, TArray<FAnimNextVariableReference>& OutInjectionSites)
	{
		const FAnimNextParamType AnimGraphType = FAnimNextParamType::GetType<FAnimNextAnimGraph>();
		for (TFieldIterator<FProperty> It(Variables); It; ++It)
		{
			if (FAnimNextParamType::FromProperty(*It) == AnimGraphType)
			{
				AddInjectionSite(OutInjectionSites, FAnimNextVariableReference::FromProperty(*It, Variables));
			}
		}
	}

	static void GatherLayerRequests(const UUAFSystem& System, TArray<FAnimNextVariableReference>& OutLayerRequests)
	{
		const FAnimNextParamType RequestType = FAnimNextParamType::GetType<UE::UAF::FUAFOverrideAssetRequest>();
		TSet<FName> SeenNames;

		auto GatherFrom = [&RequestType, &SeenNames, &OutLayerRequests](const FInstancedPropertyBag& Variables, const UObject* Owner)
		{
			const UPropertyBag* BagStruct = Variables.GetPropertyBagStruct();
			if (BagStruct == nullptr)
			{
				return;
			}

			for (const FPropertyBagPropertyDesc& Desc : BagStruct->GetPropertyDescs())
			{
				// The first declaration is the one a write by name lands on, so a later one of the same name is
				// never written, and a mistyped first one hides it too
				bool bAlreadySeen = false;
				SeenNames.Add(Desc.Name, &bAlreadySeen);
				if (!bAlreadySeen && FAnimNextParamType::FromPropertyBagPropertyDesc(Desc) == RequestType)
				{
					OutLayerRequests.Add(FAnimNextVariableReference::FromName(Desc.Name, Owner));
				}
			}
		};

		GatherFrom(System.GetInputVariableDefaults(), &System);
		for (const UUAFRigVMAsset* ReferencedAsset : System.GetReferencedVariableAssets())
		{
			if (ReferencedAsset != nullptr)
			{
				GatherFrom(ReferencedAsset->GetInputVariableDefaults(), ReferencedAsset);
			}
		}
	}

	static const FAnimNextVariableReference* FindInjectionSite(const FAnimMixerUAFRoutes& Routes, FName Name)
	{
		if (Name.IsNone())
		{
			return nullptr;
		}

		// Matched by name, because targets saved from older versions hold a reference with no owner
		return Routes.InjectionSites.FindByPredicate([Name](const FAnimNextVariableReference& InjectionSite)
			{
				return InjectionSite.GetName() == Name;
			});
	}

	static FAnimMixerUAFRoute MakeRoute(EMovieSceneAnimMixerUAFRoute Kind)
	{
		FAnimMixerUAFRoute Route;
		Route.Kind = Kind;
		return Route;
	}

	static FAnimMixerUAFRoute MakeLayerRoute(const FAnimNextVariableReference& RequestVariable)
	{
		FAnimMixerUAFRoute Route = MakeRoute(EMovieSceneAnimMixerUAFRoute::Layer);
		Route.RequestVariable = RequestVariable;
		return Route;
	}

	static FAnimMixerUAFRoute MakeInjectionRoute(const FAnimNextVariableReference& InjectionSite, bool bUseModuleFallback)
	{
		FAnimMixerUAFRoute Route = MakeRoute(EMovieSceneAnimMixerUAFRoute::LegacyInjection);
		Route.InjectionSite = InjectionSite;
		Route.bUseModuleFallback = bUseModuleFallback;
		return Route;
	}

	static FAnimMixerUAFRoute MakeTakeoverRoute(ETickingGroup Phase)
	{
		FAnimMixerUAFRoute Route = MakeRoute(EMovieSceneAnimMixerUAFRoute::Takeover);
		Route.Phase = Phase;
		return Route;
	}

	static FAnimMixerUAFRoute ResolveAutomatic(const FAnimMixerUAFRoutes& Routes, const FAnimMixerUAFRouteSettings& Settings)
	{
		if (!Routes.LayerRequests.IsEmpty())
		{
			return MakeLayerRoute(Routes.LayerRequests[0]);
		}

		// The project's default site first, then the system's own, then any
		const FAnimNextVariableReference* InjectionSite = FindInjectionSite(Routes, Settings.DefaultInjectionSite);
		if (InjectionSite == nullptr && !Routes.DefaultInjectionSite.IsNone())
		{
			InjectionSite = &Routes.DefaultInjectionSite;
		}
		if (InjectionSite == nullptr && !Routes.InjectionSites.IsEmpty())
		{
			InjectionSite = &Routes.InjectionSites[0];
		}
		if (InjectionSite != nullptr)
		{
			return MakeInjectionRoute(*InjectionSite, true);
		}

		// Taking over a phase the system never writes in would do nothing at all
		const bool bWritesInProjectPhase = Routes.TakeoverPhases.IsEmpty() || Routes.TakeoverPhases.Contains(Settings.TakeoverPhase);
		return MakeTakeoverRoute(bWritesInProjectPhase ? Settings.TakeoverPhase : Routes.TakeoverPhases[0]);
	}
}

EAnimMixerBackend FAnimMixerUAFRoute::GetBackend() const
{
	return Kind == EMovieSceneAnimMixerUAFRoute::LegacyInjection ? EAnimMixerBackend::Tasks : EAnimMixerBackend::Nodes;
}

bool FAnimMixerUAFRoute::operator==(const FAnimMixerUAFRoute& Other) const
{
	return Kind == Other.Kind
		&& InjectionSite == Other.InjectionSite
		&& bUseModuleFallback == Other.bUseModuleFallback
		&& Phase == Other.Phase
		&& RequestVariable == Other.RequestVariable;
}

FAnimMixerUAFRoutes GatherUAFRoutes(const UUAFSystem* System)
{
	FAnimMixerUAFRoutes Routes;
	const UMovieSceneAnimMixerSettings* Settings = GetDefault<UMovieSceneAnimMixerSettings>();

	if (System != nullptr)
	{
		UAFRoutes::GatherLayerRequests(*System, Routes.LayerRequests);

		// The same variables, in the same order, that an instance of the system searches for a site
		UAFRoutes::GatherInjectionSites(System->GetInternalVariableDefaults(), System, Routes.InjectionSites);
		for (const UUAFRigVMAsset* ReferencedAsset : System->GetReferencedVariableAssets())
		{
			if (ReferencedAsset != nullptr)
			{
				UAFRoutes::GatherInjectionSites(ReferencedAsset->GetInternalVariableDefaults(), ReferencedAsset, Routes.InjectionSites);
			}
		}
		for (const UScriptStruct* ReferencedStruct : System->GetReferencedVariableStructs())
		{
			if (ReferencedStruct != nullptr)
			{
				UAFRoutes::GatherInjectionSites(ReferencedStruct, Routes.InjectionSites);
			}
		}
		Routes.DefaultInjectionSite = System->GetDefaultInjectionSite();

		Routes.TakeoverPhases = FUAFRigVMComponent::GetSystemOutputTickGroups(*System);
	}

	if (Routes.TakeoverPhases.IsEmpty())
	{
		Routes.TakeoverPhases.Add(Settings->OutputTakeoverTickGroup);
	}

	return Routes;
}

FAnimMixerUAFRouteSettings FAnimMixerUAFRouteSettings::FromProject()
{
	FAnimMixerUAFRouteSettings Settings;
	Settings.bUseAnimOps = ShouldUseAnimOpMixer();
	Settings.DefaultInjectionSite = GSequencerDefaultAnimNextInjectionSite;
	Settings.TakeoverPhase = GetDefault<UMovieSceneAnimMixerSettings>()->OutputTakeoverTickGroup;
	return Settings;
}

FAnimMixerUAFRoute ResolveUAFRoute(
	const FMovieSceneAnimNextInjectionTarget& Target,
	const FAnimMixerUAFRoutes& Routes,
	const FAnimMixerUAFRouteSettings& Settings)
{
	using namespace UAFRoutes;

	if (!Settings.bUseAnimOps)
	{
		if (!Target.InjectionSite.IsNone())
		{
			return MakeInjectionRoute(Target.InjectionSite, false);
		}

		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		return MakeInjectionRoute(FAnimNextVariableReference(Settings.DefaultInjectionSite), true);
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
	}

	switch (Target.Route)
	{
	case EMovieSceneAnimMixerUAFRoute::Layer:
		if (const FAnimNextVariableReference* LayerRequest = Routes.LayerRequests.FindByPredicate(
			[&Target](const FAnimNextVariableReference& Request) { return Request.GetName() == Target.LayerRequest; }))
		{
			return MakeLayerRoute(*LayerRequest);
		}
		break;

	case EMovieSceneAnimMixerUAFRoute::LegacyInjection:
		if (const FAnimNextVariableReference* InjectionSite = FindInjectionSite(Routes, Target.InjectionSite.GetName()))
		{
			return MakeInjectionRoute(*InjectionSite, false);
		}
		break;

	case EMovieSceneAnimMixerUAFRoute::Takeover:
		if (Routes.TakeoverPhases.Contains(Target.TakeoverPhase.GetValue()))
		{
			return MakeTakeoverRoute(Target.TakeoverPhase);
		}
		break;

	case EMovieSceneAnimMixerUAFRoute::Automatic:
		// A target saved before routes could be chosen names its injection site here
		if (const FAnimNextVariableReference* InjectionSite = FindInjectionSite(Routes, Target.InjectionSite.GetName()))
		{
			return MakeInjectionRoute(*InjectionSite, false);
		}
		break;
	}

	return ResolveAutomatic(Routes, Settings);
}

#if WITH_EDITOR
FText GetUAFPhaseDisplayName(ETickingGroup Phase)
{
	return StaticEnum<ETickingGroup>()->GetDisplayNameTextByValue(Phase);
}
#endif

} // namespace UE::MovieScene
