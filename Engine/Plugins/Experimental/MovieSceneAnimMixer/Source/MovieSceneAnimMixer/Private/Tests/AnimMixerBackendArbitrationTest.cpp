// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimMixerDescReconcile.h"
#include "AnimMixerNodes/MovieSceneSequencerPlayerNode.h"
#include "AnimMixerOps/MovieSceneAnimMixerBlendOps.h"
#include "AnimMixerOps/MovieSceneAnimMixerRootMotionOps.h"
#include "AnimMixerUAFRoutes.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "MovieSceneAnimMixerModule.h"
#include "Systems/MovieSceneAnimNextTargetSystem.h"
#include "UAF/AnimNodeCore/UAFAnimNodeFactory.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimNodes/UAFAnimNodeDescAsset.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * Which route a UAF target delivers the mixer's result by.
 *
 * Resolution is a pure function of what the target asks for, what the system supports and the project
 * settings, so these cover it directly. Getting it wrong either delivers to somewhere the system does not
 * read, which leaves the actor unanimated, or changes what a project with the node backend off gets.
 */

namespace UE::MovieScene::Tests
{

static constexpr EAutomationTestFlags GBackendArbitrationTestFlags =
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

static FAnimNextVariableReference MakeVariable(FName Name)
{
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	return FAnimNextVariableReference(Name);
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
}

static FMovieSceneAnimNextInjectionTarget MakeTarget(EMovieSceneAnimMixerUAFRoute Route)
{
	FMovieSceneAnimNextInjectionTarget Target;
	Target.Route = Route;
	return Target;
}

/** A system supporting every route: two layers, two injection sites and output in two phases. */
static FAnimMixerUAFRoutes MakeEveryRoute()
{
	FAnimMixerUAFRoutes Routes;
	Routes.LayerRequests = { MakeVariable(TEXT("LayerA")), MakeVariable(TEXT("LayerB")) };
	Routes.InjectionSites = { MakeVariable(TEXT("GraphA")), MakeVariable(TEXT("GraphB")) };
	Routes.DefaultInjectionSite = MakeVariable(TEXT("GraphB"));
	Routes.TakeoverPhases = { TG_PrePhysics, TG_PostPhysics };
	return Routes;
}

static FAnimMixerUAFRouteSettings MakeSettings(bool bUseAnimOps)
{
	FAnimMixerUAFRouteSettings Settings;
	Settings.bUseAnimOps = bUseAnimOps;
	Settings.DefaultInjectionSite = NAME_None;
	Settings.TakeoverPhase = TG_PrePhysics;
	return Settings;
}

} // namespace UE::MovieScene::Tests

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerUAFRoute_OffAlwaysInjects,
	"MovieScene.AnimMixer.UAFRoute.OffAlwaysInjects",
	UE::MovieScene::Tests::GBackendArbitrationTestFlags)
bool FAnimMixerUAFRoute_OffAlwaysInjects::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	// Turned off, there is no tree to deliver, so every target injects a program at the site it names, or at
	// the project's default site with fallback to the system's own, whatever it asks for and whatever the
	// system supports.
	FAnimMixerUAFRouteSettings Settings = MakeSettings(false);
	Settings.DefaultInjectionSite = TEXT("ProjectDefault");

	for (const EMovieSceneAnimMixerUAFRoute Asked : { EMovieSceneAnimMixerUAFRoute::Automatic, EMovieSceneAnimMixerUAFRoute::Layer,
		EMovieSceneAnimMixerUAFRoute::Takeover })
	{
		for (const FAnimMixerUAFRoutes& Routes : { MakeEveryRoute(), FAnimMixerUAFRoutes() })
		{
			const FAnimMixerUAFRoute Route = ResolveUAFRoute(MakeTarget(Asked), Routes, Settings);

			TestTrue(TEXT("A target naming no site injects"), Route.Kind == EMovieSceneAnimMixerUAFRoute::LegacyInjection);
			TestTrue(TEXT("A target naming no site injects at the project's default site"), Route.InjectionSite.GetName() == TEXT("ProjectDefault"));
			TestTrue(TEXT("A target naming no site falls back to the system's own default"), Route.bUseModuleFallback);
			TestTrue(TEXT("An injection consumes a program"), Route.GetBackend() == EAnimMixerBackend::Tasks);
		}
	}

	FMovieSceneAnimNextInjectionTarget Named = MakeTarget(EMovieSceneAnimMixerUAFRoute::Automatic);
	Named.InjectionSite = MakeVariable(TEXT("Missing"));

	const FAnimMixerUAFRoute NamedRoute = ResolveUAFRoute(Named, MakeEveryRoute(), Settings);
	TestTrue(TEXT("A target naming a site injects"), NamedRoute.Kind == EMovieSceneAnimMixerUAFRoute::LegacyInjection);
	TestTrue(TEXT("A target naming a site injects there even when the system lacks it"), NamedRoute.InjectionSite.GetName() == TEXT("Missing"));
	TestFalse(TEXT("A target naming a site does not fall back"), NamedRoute.bUseModuleFallback);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerUAFRoute_AutomaticPicksTheBestSupported,
	"MovieScene.AnimMixer.UAFRoute.AutomaticPicksTheBestSupported",
	UE::MovieScene::Tests::GBackendArbitrationTestFlags)
bool FAnimMixerUAFRoute_AutomaticPicksTheBestSupported::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	const FAnimMixerUAFRouteSettings Settings = MakeSettings(true);
	const FMovieSceneAnimNextInjectionTarget Automatic = MakeTarget(EMovieSceneAnimMixerUAFRoute::Automatic);
	FAnimMixerUAFRoutes Routes = MakeEveryRoute();

	FAnimMixerUAFRoute Route = ResolveUAFRoute(Automatic, Routes, Settings);
	TestTrue(TEXT("A system with layers is driven through the first"),
		Route.Kind == EMovieSceneAnimMixerUAFRoute::Layer && Route.RequestVariable.GetName() == TEXT("LayerA"));
	TestTrue(TEXT("A layer consumes a tree"), Route.GetBackend() == EAnimMixerBackend::Nodes);

	Routes.LayerRequests.Reset();
	Route = ResolveUAFRoute(Automatic, Routes, Settings);
	TestTrue(TEXT("Without a layer, the system's default injection site"),
		Route.Kind == EMovieSceneAnimMixerUAFRoute::LegacyInjection && Route.InjectionSite.GetName() == TEXT("GraphB"));
	TestTrue(TEXT("An injection consumes a program"), Route.GetBackend() == EAnimMixerBackend::Tasks);

	FAnimMixerUAFRouteSettings ProjectDefault = Settings;
	ProjectDefault.DefaultInjectionSite = TEXT("GraphA");
	Route = ResolveUAFRoute(Automatic, Routes, ProjectDefault);
	TestTrue(TEXT("The project's default injection site comes before the system's"),
		Route.Kind == EMovieSceneAnimMixerUAFRoute::LegacyInjection && Route.InjectionSite.GetName() == TEXT("GraphA"));

	Routes.DefaultInjectionSite.Reset();
	Route = ResolveUAFRoute(Automatic, Routes, Settings);
	TestTrue(TEXT("Without a default injection site, the first one"),
		Route.Kind == EMovieSceneAnimMixerUAFRoute::LegacyInjection && Route.InjectionSite.GetName() == TEXT("GraphA"));

	Routes.InjectionSites.Reset();
	Route = ResolveUAFRoute(Automatic, Routes, Settings);
	TestTrue(TEXT("With nowhere else, the output is taken over in the project's phase"),
		Route.Kind == EMovieSceneAnimMixerUAFRoute::Takeover && Route.Phase == TG_PrePhysics);
	TestTrue(TEXT("A takeover consumes a tree"), Route.GetBackend() == EAnimMixerBackend::Nodes);

	Routes.TakeoverPhases = { TG_PostPhysics };
	Route = ResolveUAFRoute(Automatic, Routes, Settings);
	TestTrue(TEXT("A system that never writes in the project's phase is taken over where it does write"),
		Route.Kind == EMovieSceneAnimMixerUAFRoute::Takeover && Route.Phase == TG_PostPhysics);

	Route = ResolveUAFRoute(Automatic, FAnimMixerUAFRoutes(), Settings);
	TestTrue(TEXT("A system nothing is known about is taken over in the project's phase"),
		Route.Kind == EMovieSceneAnimMixerUAFRoute::Takeover && Route.Phase == TG_PrePhysics);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerUAFRoute_ChosenRouteIsUsedWhenSupported,
	"MovieScene.AnimMixer.UAFRoute.ChosenRouteIsUsedWhenSupported",
	UE::MovieScene::Tests::GBackendArbitrationTestFlags)
bool FAnimMixerUAFRoute_ChosenRouteIsUsedWhenSupported::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	const FAnimMixerUAFRouteSettings Settings = MakeSettings(true);
	const FAnimMixerUAFRoutes Routes = MakeEveryRoute();

	FMovieSceneAnimNextInjectionTarget Injection = MakeTarget(EMovieSceneAnimMixerUAFRoute::LegacyInjection);
	Injection.InjectionSite = MakeVariable(TEXT("GraphA"));
	FAnimMixerUAFRoute Route = ResolveUAFRoute(Injection, Routes, Settings);
	TestTrue(TEXT("A chosen injection site is used over the layer and the default injection site"),
		Route.Kind == EMovieSceneAnimMixerUAFRoute::LegacyInjection && Route.InjectionSite.GetName() == TEXT("GraphA"));
	TestFalse(TEXT("A chosen injection site does not fall back"), Route.bUseModuleFallback);

	FMovieSceneAnimNextInjectionTarget Takeover = MakeTarget(EMovieSceneAnimMixerUAFRoute::Takeover);
	Takeover.TakeoverPhase = TG_PostPhysics;
	Route = ResolveUAFRoute(Takeover, Routes, Settings);
	TestTrue(TEXT("A chosen takeover phase is used"),
		Route.Kind == EMovieSceneAnimMixerUAFRoute::Takeover && Route.Phase == TG_PostPhysics);

	FAnimMixerUAFRoutes NoLayer = Routes;
	NoLayer.LayerRequests.Reset();
	Route = ResolveUAFRoute(MakeTarget(EMovieSceneAnimMixerUAFRoute::Layer), NoLayer, Settings);
	TestTrue(TEXT("A layer the system lacks resolves as automatic"),
		Route.Kind == EMovieSceneAnimMixerUAFRoute::LegacyInjection && Route.InjectionSite.GetName() == TEXT("GraphB"));

	Injection.InjectionSite = MakeVariable(TEXT("Missing"));
	Route = ResolveUAFRoute(Injection, Routes, Settings);
	TestTrue(TEXT("An injection site the system lacks resolves as automatic"), Route.Kind == EMovieSceneAnimMixerUAFRoute::Layer);

	Takeover.TakeoverPhase = TG_DuringPhysics;
	Route = ResolveUAFRoute(Takeover, Routes, Settings);
	TestTrue(TEXT("A takeover phase the system never writes in resolves as automatic"), Route.Kind == EMovieSceneAnimMixerUAFRoute::Layer);

	FMovieSceneAnimNextInjectionTarget Layer = MakeTarget(EMovieSceneAnimMixerUAFRoute::Layer);
	Layer.LayerRequest = TEXT("LayerB");
	Route = ResolveUAFRoute(Layer, Routes, Settings);
	TestTrue(TEXT("A chosen layer is used over the first"),
		Route.Kind == EMovieSceneAnimMixerUAFRoute::Layer && Route.RequestVariable.GetName() == TEXT("LayerB"));

	Layer.LayerRequest = TEXT("Missing");
	Route = ResolveUAFRoute(Layer, Routes, Settings);
	TestTrue(TEXT("A layer the system lacks resolves as automatic, through its first layer"),
		Route.Kind == EMovieSceneAnimMixerUAFRoute::Layer && Route.RequestVariable.GetName() == TEXT("LayerA"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerUAFRoute_SavedSiteNameKeepsWorking,
	"MovieScene.AnimMixer.UAFRoute.SavedSiteNameKeepsWorking",
	UE::MovieScene::Tests::GBackendArbitrationTestFlags)
bool FAnimMixerUAFRoute_SavedSiteNameKeepsWorking::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::Tests;

	// A target saved before routes could be chosen is automatic with its site in InjectionSite
	const FAnimMixerUAFRouteSettings Settings = MakeSettings(true);
	FAnimMixerUAFRoutes Routes = MakeEveryRoute();

	FMovieSceneAnimNextInjectionTarget Saved = MakeTarget(EMovieSceneAnimMixerUAFRoute::Automatic);
	Saved.InjectionSite = MakeVariable(TEXT("GraphA"));
	FAnimMixerUAFRoute Route = ResolveUAFRoute(Saved, Routes, Settings);
	TestTrue(TEXT("A saved injection site name injects there, over the layer"),
		Route.Kind == EMovieSceneAnimMixerUAFRoute::LegacyInjection && Route.InjectionSite.GetName() == TEXT("GraphA"));
	TestFalse(TEXT("A saved injection site name does not fall back"), Route.bUseModuleFallback);

	Saved.InjectionSite = MakeVariable(TEXT("Missing"));
	Route = ResolveUAFRoute(Saved, Routes, Settings);
	TestTrue(TEXT("A saved name the system lacks resolves as automatic"), Route.Kind == EMovieSceneAnimMixerUAFRoute::Layer);

	Routes.LayerRequests.Reset();
	Route = ResolveUAFRoute(Saved, Routes, Settings);
	TestTrue(TEXT("A saved name the system lacks falls back to the system's default injection site"),
		Route.Kind == EMovieSceneAnimMixerUAFRoute::LegacyInjection && Route.InjectionSite.GetName() == TEXT("GraphB"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerBackendArbitration_ConsoleVariableGatesTheTree,
	"MovieScene.AnimMixer.BackendArbitration.ConsoleVariableGatesTheTree",
	UE::MovieScene::Tests::GBackendArbitrationTestFlags)
bool FAnimMixerBackendArbitration_ConsoleVariableGatesTheTree::RunTest(const FString&)
{
	using namespace UE::MovieScene;

	IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("Sequencer.AnimMixer.UseAnimOps"));
	if (!CVar)
	{
		AddError(TEXT("Sequencer.AnimMixer.UseAnimOps is not registered."));
		return false;
	}

	const bool bPrevious = CVar->GetBool();

	CVar->Set(false, ECVF_SetByCode);
	TestFalse(TEXT("Off produces no node tree"), ShouldUseAnimOpMixer());

	CVar->Set(true, ECVF_SetByCode);
	TestTrue(TEXT("On produces a node tree for a target to read"), ShouldUseAnimOpMixer());

	CVar->Set(bPrevious, ECVF_SetByCode);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerBackendArbitration_SectionDescKeepsItsStorageWhenItsTypeChanges,
	"MovieScene.AnimMixer.NodeLifetime.SectionDescKeepsItsStorageWhenItsTypeChanges",
	UE::MovieScene::Tests::GBackendArbitrationTestFlags)
bool FAnimMixerBackendArbitration_SectionDescKeepsItsStorageWhenItsTypeChanges::RunTest(const FString&)
{
	using namespace UE::MovieScene;
	using namespace UE::MovieScene::DescReconcile;

	// A section changes what it contributes when its root motion settings do, and a section whose
	// contribution is the whole arrangement has its description published as the tree itself. Freeing
	// that storage to reinterpret it pulls it out from under any node built on it, and a section
	// publishes from its own system rather than from the mixer, so the anim worker may be reading it.
	FAnimMixerNodeDescPtr SectionDesc;

	FMovieSceneSequencerPlayerNodeDesc& AsPlayer =
		GetOrCreateSectionDesc<FMovieSceneSequencerPlayerNodeDesc>(SectionDesc);
	AsPlayer.CurrentTime = 0.25f;

	// What a live node holds: the description itself, and the tree it was published as.
	const FAnimMixerNodeDescPtr PublishedTree = SectionDesc;
	const void* PublishedStorage = &SectionDesc->Get<UE::UAF::FUAFAnimNodeDesc>();

	FMovieSceneApplyRootMotionOverrideOpDesc& AsOverride =
		GetOrCreateSectionDesc<FMovieSceneApplyRootMotionOverrideOpDesc>(SectionDesc);
	AsOverride.ChildBoneIndex = 1;

	TestTrue(
		TEXT("Changing the contribution's type publishes a new description rather than reusing the storage"),
		&SectionDesc->Get<UE::UAF::FUAFAnimNodeDesc>() != PublishedStorage);

	TestTrue(
		TEXT("The description already published stays alive"),
		PublishedTree.IsValid() && PublishedTree->IsValid());

	// Reading it is what a node does every update, so it has to still be the type it was built from.
	TestTrue(
		TEXT("The description already published still holds what it held"),
		PublishedTree->GetScriptStruct() == FMovieSceneSequencerPlayerNodeDesc::StaticStruct()
			&& PublishedTree->Get<FMovieSceneSequencerPlayerNodeDesc>().CurrentTime == 0.25f);

	// Asking again for the type it already is must not churn the allocation, or every section would
	// rebuild its nodes every evaluation and lose whatever they had accumulated.
	const void* OverrideStorage = &SectionDesc->Get<UE::UAF::FUAFAnimNodeDesc>();
	GetOrCreateSectionDesc<FMovieSceneApplyRootMotionOverrideOpDesc>(SectionDesc);

	TestTrue(
		TEXT("Asking for the type it already is keeps the same description"),
		&SectionDesc->Get<UE::UAF::FUAFAnimNodeDesc>() == OverrideStorage);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimMixerUAFRoute_LayerAssetPlaysTheTree,
	"MovieScene.AnimMixer.UAFRoute.LayerAssetPlaysTheTree",
	UE::MovieScene::Tests::GBackendArbitrationTestFlags)
bool FAnimMixerUAFRoute_LayerAssetPlaysTheTree::RunTest(const FString&)
{
	using namespace UE::UAF;

	// The Layer route hands the layer an asset holding the mixer's tree, so the factory has to play that tree
	TSharedRef<TInstancedStruct<FUAFAnimNodeDesc>> Tree = MakeShared<TInstancedStruct<FUAFAnimNodeDesc>>();
	Tree->InitializeAs<FMovieSceneReferencePoseDesc>();
	UUAFAnimNodeDescAsset* Asset = UUAFAnimNodeDescAsset::Create(Tree);

	TestTrue(TEXT("The asset holds the tree it was made with"), Asset->GetNodeDesc() == Tree);

	FUAFAnimNodeReferenceCollector GCReferences;
	{
		FUAFAnimGraphUpdateContext Context(nullptr, nullptr, GCReferences, 0.0f);

		FUAFAnimNodePtr Node = FUAFAnimNodeFactory::CreateUAFAnimNodeFromObject(Asset, Context);
		const FUAFModifierAnimNode* Wrapper = UE::UAF::Cast<FUAFModifierAnimNode>(Node.GetReference());
		TestTrue(TEXT("The factory builds a node for the asset"), Wrapper != nullptr);
		TestTrue(TEXT("The node plays the asset's tree beneath it"), Wrapper != nullptr && Wrapper->GetChild().IsValid());

		Node.SafeRelease();
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
