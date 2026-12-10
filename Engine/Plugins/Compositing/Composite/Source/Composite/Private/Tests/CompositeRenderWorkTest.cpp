// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"
#include "Components/ActorTestSpawner.h"
#include "CompositeRenderWork.h"
#include "Layers/CompositeLayerMainRender.h"
#include "Layers/CompositeLayerPlate.h"
#include "Layers/CompositeLayerProcessing.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Passes/CompositeCorePassFXAAProxy.h"
#include "Passes/CompositeCorePassMergeProxy.h"
#include "Passes/CompositePassColorGrading.h"
#include "Passes/CompositePassFXAA.h"
#include "Passes/CompositePassMaterial.h"
#include "Passes/CompositePassTranslucency.h"

namespace UE::Composite::Tests
{
namespace RenderWorkTests
{
	using namespace UE::CompositeCore;
	using ELocation = ISceneViewExtension::EPostProcessingPass;

	// Inspect the real generated graph rather than reimplementing traversal in the tests.
	const FCompositeCorePassProxy* GetInputProxy(const FCompositeCorePassProxy* Proxy, int32 InputIndex = 0)
	{
		if (Proxy && InputIndex >= 0 && InputIndex < Proxy->GetNumDeclaredInputs())
		{
			const FPassInputDecl& Input = Proxy->GetDeclaredInput(InputIndex);
			if (Input.IsType<const FCompositeCorePassProxy*>())
			{
				return Input.Get<const FCompositeCorePassProxy*>();
			}
		}
		return nullptr;
	}

	bool HasExternalInput(const FCompositeCorePassProxy* Proxy, int32 InputIndex, ResourceId Id)
	{
		if (Proxy && InputIndex >= 0 && InputIndex < Proxy->GetNumDeclaredInputs())
		{
			const FPassInputDecl& Input = Proxy->GetDeclaredInput(InputIndex);
			return Input.IsType<FPassExternalResourceDesc>() && Input.Get<FPassExternalResourceDesc>().Id == Id;
		}
		return false;
	}

	const FMergePassProxy* GetMerge(const FCompositeCorePassProxy* Proxy)
	{
		return Proxy && Proxy->GetTypeName() == FMergePassProxy::GetTypeNameStatic()
			? static_cast<const FMergePassProxy*>(Proxy) : nullptr;
	}
}

TEST_CLASS_WITH_FLAGS(FCompositeRenderWorkTests, "Composite.UnitTests.RenderWork",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
{
	TUniquePtr<FActorTestSpawner> Spawner;
	ACompositeActor* Actor = nullptr;

	BEFORE_EACH()
	{
		Spawner = MakeUnique<FActorTestSpawner>();
		Actor = &Spawner->SpawnActor<ACompositeActor>();
		Actor->bEnableScreenSpaceReflections = false;
	}

	AFTER_EACH()
	{
		Actor->SetCompositeLayers({});
		Spawner.Reset();
	}

	UE::CompositeCore::FRenderWork Gather()
	{
		return UE::Composite::Private::GatherFrameRenderWork(*Actor, {});
	}

	UCompositeLayerProcessing* MakeProcessing()
	{
		UCompositeLayerProcessing* Layer = NewObject<UCompositeLayerProcessing>(Actor);
		// Authored top-down; FXAA executes before Color Grading.
		Layer->LayerPasses = { NewObject<UCompositePassColorGrading>(Layer), NewObject<UCompositePassFXAA>(Layer) };
		return Layer;
	}

	TEST_METHOD(LayerMergeDefaultsToIntermediateUntilTheGraphMarksItsOutput)
	{
		using namespace RenderWorkTests;
		FRenderWork Work;
		FCompositeTraversalContext Context;
		UCompositeLayerMainRender* Main = NewObject<UCompositeLayerMainRender>(Actor);
		const FMergePassProxy* Merge = GetMerge(Main->GetProxy(
			MakeExternalInput(ResourceId::BuiltInEmpty), Context, *Work.FrameAllocator));
		ASSERT_THAT(IsNotNull(Merge));
		ASSERT_THAT(AreEqual(ECompositeOutputMode::Intermediate, Merge->OutputMode));
	}

	TEST_METHOD(CoreDefaultGraphExplicitlyConvertsAtBothLocations)
	{
		using namespace RenderWorkTests;
		const FRenderWork& Work = FRenderWork::GetDefault();
		ASSERT_THAT(AreEqual(2, Work.FramePasses.Num()));
		for (ELocation Location : { ELocation::SSRInput, ELocation::Tonemap })
		{
			const auto* Passes = Work.FramePasses.Find(Location);
			ASSERT_THAT(IsNotNull(Passes));
			ASSERT_THAT(AreEqual(1, Passes->Num()));
			const FMergePassProxy* Merge = GetMerge((*Passes)[0]);
			ASSERT_THAT(IsNotNull(Merge));
			ASSERT_THAT(AreEqual(ECompositeOutputMode::SceneColor, Merge->OutputMode));
		}
	}

	UCompositeLayerProcessing* MakeSceneDependentProcessing()
	{
		UCompositeLayerProcessing* Layer = NewObject<UCompositeLayerProcessing>(Actor);
		UCompositePassMaterial* MaterialPass = NewObject<UCompositePassMaterial>(Layer);
		UMaterial* Material = NewObject<UMaterial>();
		Material->MaterialDomain = MD_PostProcess;
		MaterialPass->PostProcessMaterial = Material;
		// No shader map: dependency detection conservatively marks this material
		// location-dependent. In execution order: FXAA -> Material -> Color Grading.
		Layer->LayerPasses = {
			NewObject<UCompositePassColorGrading>(Layer), MaterialPass, NewObject<UCompositePassFXAA>(Layer)
		};
		return Layer;
	}

	void CheckSceneDependentChain(const FCompositeCorePassProxy* Final, const FCompositeCorePassProxy* Seed)
	{
		using namespace RenderWorkTests;
		ASSERT_THAT(IsNotNull(Final));
		ASSERT_THAT(AreEqual(UE::Composite::Private::FColorGradingCompositePassProxy::GetTypeNameStatic(), Final->GetTypeName()));
		const FCompositeCorePassProxy* Material = GetInputProxy(Final);
		ASSERT_THAT(IsNotNull(Material));
		const FCompositeCorePassProxy* FXAA = GetInputProxy(Material);
		ASSERT_THAT(IsNotNull(FXAA));
		ASSERT_THAT(AreEqual(FFXAAPassProxy::GetTypeNameStatic(), FXAA->GetTypeName()));
		if (Seed)
		{
			ASSERT_THAT(AreEqual(Seed, GetInputProxy(FXAA)));
		}
		else
		{
			ASSERT_THAT(IsTrue(HasExternalInput(FXAA, 0, ResourceId::BuiltInEmpty)));
		}
	}

	TEST_METHOD(SkippedAndNullProducingEntriesPreserveAccumulatedInput)
	{
		using namespace RenderWorkTests;
		UCompositeLayerMainRender* Disabled = NewObject<UCompositeLayerMainRender>(Actor);
		Disabled->SetIsEnabled(false);
		UCompositeLayerMainRender* First = NewObject<UCompositeLayerMainRender>(Actor);
		UCompositeLayerMainRender* Second = NewObject<UCompositeLayerMainRender>(Actor);
		Actor->SetCompositeLayers({
			Second, NewObject<UCompositeLayerProcessing>(Actor), nullptr, Disabled,
			First, NewObject<UCompositeLayerProcessing>(Actor), Disabled, nullptr
		});

		FRenderWork Work = Gather();
		ASSERT_THAT(AreEqual(1, Work.FramePasses.Num()));
		const TArray<const FCompositeCorePassProxy*>* Passes = Work.FramePasses.Find(ELocation::Tonemap);
		ASSERT_THAT(IsNotNull(Passes));
		ASSERT_THAT(AreEqual(2, Passes->Num()));
		ASSERT_THAT(IsTrue(HasExternalInput((*Passes)[0], 1, ResourceId::BuiltInEmpty)));
		ASSERT_THAT(AreEqual((*Passes)[0], GetInputProxy((*Passes)[1], 1)));
	}

	TEST_METHOD(ProcessingBetweenAndAfterLayersPreservesEntireChildChains)
	{
		using namespace RenderWorkTests;
		UCompositeLayerPlate* Plate = NewObject<UCompositeLayerPlate>(Actor);
		UCompositeLayerProcessing* Middle = MakeProcessing();
		UCompositeLayerMainRender* Main = NewObject<UCompositeLayerMainRender>(Actor);
		UCompositeLayerProcessing* Last = MakeProcessing();
		Actor->SetCompositeLayers({ Last, Main, Middle, Plate });

		FRenderWork Work = Gather();
		const auto* Passes = Work.FramePasses.Find(ELocation::Tonemap);
		ASSERT_THAT(IsNotNull(Passes));
		ASSERT_THAT(AreEqual(4, Passes->Num()));
		ASSERT_THAT(IsNotNull(GetMerge((*Passes)[0])));
		ASSERT_THAT(IsTrue(HasExternalInput((*Passes)[0], 1, ResourceId::BuiltInEmpty)));
		for (int32 Index : { 1, 3 })
		{
			ASSERT_THAT(AreEqual(UE::Composite::Private::FColorGradingCompositePassProxy::GetTypeNameStatic(), (*Passes)[Index]->GetTypeName()));
			const FCompositeCorePassProxy* FirstChild = GetInputProxy((*Passes)[Index]);
			ASSERT_THAT(IsNotNull(FirstChild));
			ASSERT_THAT(AreEqual(FFXAAPassProxy::GetTypeNameStatic(), FirstChild->GetTypeName()));
			ASSERT_THAT(AreEqual((*Passes)[Index - 1], GetInputProxy(FirstChild)));
		}
		ASSERT_THAT(AreEqual((*Passes)[1], GetInputProxy((*Passes)[2], 1)));
	}

	TEST_METHOD(LayerChildPassesTransformSourceRatherThanAccumulatedBackground)
	{
		using namespace RenderWorkTests;
		UCompositeLayerPlate* Plate = NewObject<UCompositeLayerPlate>(Actor);
		UCompositeLayerMainRender* Main = NewObject<UCompositeLayerMainRender>(Actor);
		Main->LayerPasses.Add(NewObject<UCompositePassFXAA>(Main));
		Actor->SetCompositeLayers({ Main, Plate });
		FRenderWork Work = Gather();
		const auto* Passes = Work.FramePasses.Find(ELocation::Tonemap);
		ASSERT_THAT(IsNotNull(Passes));
		ASSERT_THAT(AreEqual(2, Passes->Num()));
		ASSERT_THAT(AreEqual((*Passes)[0], GetInputProxy((*Passes)[1], 1)));
		const FCompositeCorePassProxy* SourceFXAA = GetInputProxy((*Passes)[1]);
		ASSERT_THAT(IsNotNull(SourceFXAA));
		ASSERT_THAT(AreEqual(FFXAAPassProxy::GetTypeNameStatic(), SourceFXAA->GetTypeName()));
		const FPassInputDecl& Source = SourceFXAA->GetDeclaredInput(0);
		ASSERT_THAT(IsTrue(Source.IsType<FPassInternalResourceDesc>()));
		ASSERT_THAT(IsTrue(Source.Get<FPassInternalResourceDesc>().bOriginalCopyBeforePasses));
		ASSERT_THAT(AreEqual(0, Source.Get<FPassInternalResourceDesc>().Index));
	}

	TEST_METHOD(ProcessingOnlyStackStartsWithTransparentEmptyNotSceneColor)
	{
		using namespace RenderWorkTests;
		Actor->SetCompositeLayers({ MakeProcessing() });
		FRenderWork Work = Gather();
		const auto* Passes = Work.FramePasses.Find(ELocation::Tonemap);
		ASSERT_THAT(IsNotNull(Passes));
		ASSERT_THAT(AreEqual(1, Passes->Num()));
		ASSERT_THAT(IsTrue(HasExternalInput(GetInputProxy((*Passes)[0]), 0, ResourceId::BuiltInEmpty)));
		// No synthetic merge/finalization is introduced by explicit input wiring.
		ASSERT_THAT(IsNull(GetMerge((*Passes)[0])));
	}

	TEST_METHOD(EmptyAndEffectivelyEmptyStacksProduceNoFrameWork)
	{
		UE::CompositeCore::FRenderWork EmptyWork = Gather();
		ASSERT_THAT(IsTrue(EmptyWork.FramePasses.IsEmpty()));
		ASSERT_THAT(IsTrue(EmptyWork.PreprocessingPasses.IsEmpty()));
		UCompositeLayerProcessing* Empty = NewObject<UCompositeLayerProcessing>(Actor);
		UCompositePassFXAA* Disabled = NewObject<UCompositePassFXAA>(Empty);
		Disabled->SetIsEnabled(false);
		Empty->LayerPasses = { Disabled, nullptr };
		Actor->SetCompositeLayers({ Empty, nullptr });
		UE::CompositeCore::FRenderWork DisabledWork = Gather();
		ASSERT_THAT(IsTrue(DisabledWork.FramePasses.IsEmpty()));
		ASSERT_THAT(IsTrue(DisabledWork.PreprocessingPasses.IsEmpty()));
	}

	TEST_METHOD(SoloSelectsOnlyTheLayerAndItsOwnPasses)
	{
		using namespace RenderWorkTests;
		UCompositeLayerPlate* Plate = NewObject<UCompositeLayerPlate>(Actor);
		UCompositeLayerMainRender* Main = NewObject<UCompositeLayerMainRender>(Actor);
		Main->LayerPasses.Add(NewObject<UCompositePassFXAA>(Main));
		Main->Operation = ECompositeCoreMergeOp::Add;
		Actor->SetCompositeLayers({ MakeProcessing(), Main, Plate });
		Main->SetIsSolo(true);
		FRenderWork Work = Gather();
		const auto* Passes = Work.FramePasses.Find(ELocation::Tonemap);
		ASSERT_THAT(IsNotNull(Passes));
		ASSERT_THAT(AreEqual(1, Passes->Num()));
		const FMergePassProxy* Merge = GetMerge((*Passes)[0]);
		ASSERT_THAT(IsNotNull(Merge));
		ASSERT_THAT(AreEqual(ECompositeCoreMergeOp::None, Merge->MergeOp));
		ASSERT_THAT(IsTrue(HasExternalInput(Merge, 1, ResourceId::BuiltInEmpty)));
		ASSERT_THAT(IsNotNull(GetInputProxy(Merge)));
	}

	TEST_METHOD(DisabledSoloDoesNotSuppressOtherLayers)
	{
		using namespace RenderWorkTests;
		UCompositeLayerMainRender* Main = NewObject<UCompositeLayerMainRender>(Actor);
		UCompositeLayerPlate* Disabled = NewObject<UCompositeLayerPlate>(Actor);
		Actor->SetCompositeLayers({ Main, Disabled });
		Disabled->SetIsSolo(true);
		Disabled->SetIsEnabled(false);
		FRenderWork Work = Gather();
		const auto* Passes = Work.FramePasses.Find(ELocation::Tonemap);
		ASSERT_THAT(IsNotNull(Passes));
		ASSERT_THAT(AreEqual(1, Passes->Num()));
		const FMergePassProxy* Merge = GetMerge((*Passes)[0]);
		ASSERT_THAT(IsNotNull(Merge));
		ASSERT_THAT(AreEqual(FString(TEXT("MainRender")), FString(Merge->ParentName)));
	}

	TEST_METHOD(SingleLayerKeepsExistingImplicitSoloMergeBehavior)
	{
		using namespace RenderWorkTests;
		UCompositeLayerMainRender* Main = NewObject<UCompositeLayerMainRender>(Actor);
		Main->Operation = ECompositeCoreMergeOp::Multiply;
		Actor->SetCompositeLayers({ Main });
		FRenderWork Work = Gather();
		const auto* Passes = Work.FramePasses.Find(ELocation::Tonemap);
		ASSERT_THAT(IsNotNull(Passes));
		ASSERT_THAT(AreEqual(1, Passes->Num()));
		const FMergePassProxy* Merge = GetMerge((*Passes)[0]);
		ASSERT_THAT(IsNotNull(Merge));
		ASSERT_THAT(AreEqual(ECompositeCoreMergeOp::None, Merge->MergeOp));
	}

	TEST_METHOD(SSRRebuildsSceneDependentSuffixAndReferencesSharedPrefix)
	{
		using namespace RenderWorkTests;
		Actor->bEnableScreenSpaceReflections = true;
		UCompositeLayerPlate* Plate = NewObject<UCompositeLayerPlate>(Actor);
		UCompositeLayerMainRender* Main = NewObject<UCompositeLayerMainRender>(Actor);
		Actor->SetCompositeLayers({ MakeProcessing(), Main, MakeProcessing(), Plate });
		FRenderWork Work = Gather();
		ASSERT_THAT(AreEqual(2, Work.FramePasses.Num()));
		const auto* SSR = Work.FramePasses.Find(ELocation::SSRInput);
		const auto* Tonemap = Work.FramePasses.Find(ELocation::Tonemap);
		ASSERT_THAT(IsNotNull(SSR));
		ASSERT_THAT(IsNotNull(Tonemap));
		ASSERT_THAT(AreEqual(4, SSR->Num()));
		ASSERT_THAT(AreEqual(2, Tonemap->Num()));
		ASSERT_THAT(IsTrue((*SSR)[2] != (*Tonemap)[0]));
		ASSERT_THAT(AreEqual((*SSR)[1], GetInputProxy((*Tonemap)[0], 1)));
		ASSERT_THAT(AreEqual((*Tonemap)[0], GetInputProxy(GetInputProxy((*Tonemap)[1]))));
		ASSERT_THAT(AreEqual((*SSR)[2], GetInputProxy(GetInputProxy((*SSR)[3]))));
	}

	TEST_METHOD(SSRWithoutSceneDependentLayersRebuildsFinalMerge)
	{
		using namespace RenderWorkTests;
		Actor->bEnableScreenSpaceReflections = true;
		Actor->SetCompositeLayers({ NewObject<UCompositeLayerPlate>(Actor), MakeProcessing(), NewObject<UCompositeLayerPlate>(Actor) });
		FRenderWork Work = Gather();
		const auto* SSR = Work.FramePasses.Find(ELocation::SSRInput);
		const auto* Tonemap = Work.FramePasses.Find(ELocation::Tonemap);
		ASSERT_THAT(IsNotNull(SSR));
		ASSERT_THAT(IsNotNull(Tonemap));
		ASSERT_THAT(AreEqual(3, SSR->Num()));
		ASSERT_THAT(AreEqual(1, Tonemap->Num()));
		ASSERT_THAT(IsNotNull(GetMerge((*Tonemap)[0])));
		ASSERT_THAT(IsTrue((*SSR)[2] != (*Tonemap)[0]));
		ASSERT_THAT(AreEqual((*SSR)[1], GetInputProxy((*Tonemap)[0], 1)));
	}

	TEST_METHOD(SSRProcessingBranchEntryRetainsEveryChildAndSharedPredecessor)
	{
		using namespace RenderWorkTests;
		Actor->bEnableScreenSpaceReflections = true;
		Actor->SetCompositeLayers({
			NewObject<UCompositeLayerPlate>(Actor), MakeSceneDependentProcessing(), NewObject<UCompositeLayerPlate>(Actor)
		});
		FRenderWork Work = Gather();
		const auto* SSR = Work.FramePasses.Find(ELocation::SSRInput);
		const auto* Tonemap = Work.FramePasses.Find(ELocation::Tonemap);
		ASSERT_THAT(IsNotNull(SSR));
		ASSERT_THAT(IsNotNull(Tonemap));
		ASSERT_THAT(AreEqual(3, SSR->Num()));
		ASSERT_THAT(AreEqual(2, Tonemap->Num()));
		CheckSceneDependentChain((*SSR)[1], (*SSR)[0]);
		CheckSceneDependentChain((*Tonemap)[0], (*SSR)[0]);
		ASSERT_THAT(IsTrue((*SSR)[1] != (*Tonemap)[0]));
		ASSERT_THAT(IsTrue(GetInputProxy((*SSR)[1]) != GetInputProxy((*Tonemap)[0])));
		ASSERT_THAT(AreEqual((*Tonemap)[0], GetInputProxy((*Tonemap)[1], 1)));
	}

	TEST_METHOD(SSRProcessingBranchAtStartUsesEmptyInputAtBothLocations)
	{
		using namespace RenderWorkTests;
		Actor->bEnableScreenSpaceReflections = true;
		Actor->SetCompositeLayers({ NewObject<UCompositeLayerPlate>(Actor), MakeSceneDependentProcessing() });
		FRenderWork Work = Gather();
		const auto* SSR = Work.FramePasses.Find(ELocation::SSRInput);
		const auto* Tonemap = Work.FramePasses.Find(ELocation::Tonemap);
		ASSERT_THAT(IsNotNull(SSR));
		ASSERT_THAT(IsNotNull(Tonemap));
		ASSERT_THAT(AreEqual(2, SSR->Num()));
		ASSERT_THAT(AreEqual(2, Tonemap->Num()));
		CheckSceneDependentChain((*SSR)[0], nullptr);
		CheckSceneDependentChain((*Tonemap)[0], nullptr);
		ASSERT_THAT(IsTrue((*SSR)[0] != (*Tonemap)[0]));
		ASSERT_THAT(AreEqual((*Tonemap)[0], GetInputProxy((*Tonemap)[1], 1)));
	}

	TEST_METHOD(SSRBranchIndicesIgnoreSkippedAndNullProducingEntries)
	{
		using namespace RenderWorkTests;
		Actor->bEnableScreenSpaceReflections = true;
		UCompositeLayerMainRender* Disabled = NewObject<UCompositeLayerMainRender>(Actor);
		Disabled->SetIsEnabled(false);
		Actor->SetCompositeLayers({
			nullptr, NewObject<UCompositeLayerPlate>(Actor), NewObject<UCompositeLayerProcessing>(Actor),
			MakeSceneDependentProcessing(), Disabled, nullptr, NewObject<UCompositeLayerProcessing>(Actor),
			NewObject<UCompositeLayerPlate>(Actor), nullptr
		});
		FRenderWork Work = Gather();
		const auto* SSR = Work.FramePasses.Find(ELocation::SSRInput);
		const auto* Tonemap = Work.FramePasses.Find(ELocation::Tonemap);
		ASSERT_THAT(IsNotNull(SSR));
		ASSERT_THAT(IsNotNull(Tonemap));
		ASSERT_THAT(AreEqual(3, SSR->Num()));
		ASSERT_THAT(AreEqual(2, Tonemap->Num()));
		CheckSceneDependentChain((*Tonemap)[0], (*SSR)[0]);
		ASSERT_THAT(AreEqual((*Tonemap)[0], GetInputProxy((*Tonemap)[1], 1)));
	}

	TEST_METHOD(SSRRebuildsLastMergeAndTrailingSceneIndependentProcessing)
	{
		using namespace RenderWorkTests;
		Actor->bEnableScreenSpaceReflections = true;
		Actor->SetCompositeLayers({
			MakeProcessing(), NewObject<UCompositeLayerPlate>(Actor), MakeProcessing(), NewObject<UCompositeLayerPlate>(Actor)
		});
		FRenderWork Work = Gather();
		const auto* SSR = Work.FramePasses.Find(ELocation::SSRInput);
		const auto* Tonemap = Work.FramePasses.Find(ELocation::Tonemap);
		ASSERT_THAT(IsNotNull(SSR));
		ASSERT_THAT(IsNotNull(Tonemap));
		ASSERT_THAT(AreEqual(4, SSR->Num()));
		ASSERT_THAT(AreEqual(2, Tonemap->Num()));
		ASSERT_THAT(IsNotNull(GetMerge((*Tonemap)[0])));
		ASSERT_THAT(IsTrue((*SSR)[2] != (*Tonemap)[0]));
		ASSERT_THAT(AreEqual((*SSR)[1], GetInputProxy((*Tonemap)[0], 1)));
		ASSERT_THAT(AreEqual((*Tonemap)[0], GetInputProxy(GetInputProxy((*Tonemap)[1]))));
	}

	TEST_METHOD(SSROutputConversionBoundaryPrecedesALaterSceneDependency)
	{
		using namespace RenderWorkTests;
		Actor->bEnableScreenSpaceReflections = true;
		Actor->SetCompositeLayers({
			MakeSceneDependentProcessing(), MakeProcessing(),
			NewObject<UCompositeLayerPlate>(Actor), NewObject<UCompositeLayerPlate>(Actor)
		});
		FRenderWork Work = Gather();
		const auto* SSR = Work.FramePasses.Find(ELocation::SSRInput);
		const auto* Tonemap = Work.FramePasses.Find(ELocation::Tonemap);
		ASSERT_THAT(IsNotNull(SSR));
		ASSERT_THAT(IsNotNull(Tonemap));
		ASSERT_THAT(AreEqual(4, SSR->Num()));
		ASSERT_THAT(AreEqual(3, Tonemap->Num()));
		ASSERT_THAT(IsNotNull(GetMerge((*Tonemap)[0])));
		ASSERT_THAT(AreEqual((*SSR)[0], GetInputProxy((*Tonemap)[0], 1)));
		ASSERT_THAT(AreEqual((*Tonemap)[0], GetInputProxy(GetInputProxy((*Tonemap)[1]))));
		CheckSceneDependentChain((*Tonemap)[2], (*Tonemap)[1]);
	}

	TEST_METHOD(SSRProcessingOnlyStacksRetainTheirChainsWithoutAddingAMerge)
	{
		using namespace RenderWorkTests;
		Actor->bEnableScreenSpaceReflections = true;
		for (bool bSceneDependent : { false, true })
		{
			Actor->SetCompositeLayers({
				bSceneDependent ? MakeSceneDependentProcessing() : MakeProcessing(), MakeProcessing()
			});
			FRenderWork Work = Gather();
			const auto* SSR = Work.FramePasses.Find(ELocation::SSRInput);
			const auto* Tonemap = Work.FramePasses.Find(ELocation::Tonemap);
			ASSERT_THAT(IsNotNull(SSR));
			ASSERT_THAT(IsNotNull(Tonemap));
			ASSERT_THAT(AreEqual(2, SSR->Num()));
			ASSERT_THAT(AreEqual(1, Tonemap->Num()));
			ASSERT_THAT(IsNull(GetMerge((*Tonemap)[0])));
			ASSERT_THAT(IsTrue((*SSR)[1] != (*Tonemap)[0]));
			if (bSceneDependent)
			{
				CheckSceneDependentChain((*Tonemap)[0], (*SSR)[0]);
			}
			else
			{
				const FCompositeCorePassProxy* FXAA = GetInputProxy((*Tonemap)[0]);
				ASSERT_THAT(IsNotNull(FXAA));
				ASSERT_THAT(AreEqual(FFXAAPassProxy::GetTypeNameStatic(), FXAA->GetTypeName()));
				ASSERT_THAT(AreEqual((*SSR)[0], GetInputProxy(FXAA)));
			}
		}
	}

	TEST_METHOD(SSRSingleProcessingLayerRetainsEmptySeedWithoutAddingAMerge)
	{
		using namespace RenderWorkTests;
		Actor->bEnableScreenSpaceReflections = true;
		Actor->SetCompositeLayers({ MakeSceneDependentProcessing() });
		FRenderWork Work = Gather();
		ASSERT_THAT(AreEqual(2, Work.FramePasses.Num()));
		for (const auto& Pair : Work.FramePasses)
		{
			ASSERT_THAT(AreEqual(1, Pair.Value.Num()));
			ASSERT_THAT(IsNull(GetMerge(Pair.Value[0])));
			CheckSceneDependentChain(Pair.Value[0], nullptr);
		}
	}

	TEST_METHOD(MaterialInSourceChildChainMakesItsLayerLocationDependent)
	{
		using namespace RenderWorkTests;
		Actor->bEnableScreenSpaceReflections = true;
		UCompositeLayerPlate* First = NewObject<UCompositeLayerPlate>(Actor);
		UCompositeLayerPlate* Second = NewObject<UCompositeLayerPlate>(Actor);
		UCompositePassMaterial* MaterialPass = NewObject<UCompositePassMaterial>(Second);
		UMaterial* Material = NewObject<UMaterial>();
		Material->MaterialDomain = MD_PostProcess;
		MaterialPass->PostProcessMaterial = Material;
		Second->LayerPasses = { NewObject<UCompositePassFXAA>(Second), MaterialPass };
		Actor->SetCompositeLayers({ NewObject<UCompositeLayerPlate>(Actor), Second, First });

		// A fresh material has no shader map: the production dependency check must
		// conservatively rebuild it per location, not share an unknown scene dependency.
		FRenderWork Work = Gather();
		const auto* SSR = Work.FramePasses.Find(ELocation::SSRInput);
		const auto* Tonemap = Work.FramePasses.Find(ELocation::Tonemap);
		ASSERT_THAT(IsNotNull(SSR));
		ASSERT_THAT(IsNotNull(Tonemap));
		ASSERT_THAT(AreEqual(3, SSR->Num()));
		ASSERT_THAT(AreEqual(2, Tonemap->Num()));
		ASSERT_THAT(AreEqual((*SSR)[0], GetInputProxy((*Tonemap)[0], 1)));
		const FCompositeCorePassProxy* SourceFXAA = GetInputProxy((*Tonemap)[0]);
		ASSERT_THAT(IsNotNull(SourceFXAA));
		ASSERT_THAT(AreEqual(FFXAAPassProxy::GetTypeNameStatic(), SourceFXAA->GetTypeName()));
		ASSERT_THAT(IsNotNull(GetInputProxy(SourceFXAA)));
		ASSERT_THAT(IsTrue(SourceFXAA != GetInputProxy((*SSR)[1])));
	}

	TEST_METHOD(MaterialInProcessingAfterMainRenderKeepsBothChildrenAtEachLocation)
	{
		using namespace RenderWorkTests;
		Actor->bEnableScreenSpaceReflections = true;
		UCompositeLayerProcessing* Processing = NewObject<UCompositeLayerProcessing>(Actor);
		UCompositePassMaterial* MaterialPass = NewObject<UCompositePassMaterial>(Processing);
		UMaterial* Material = NewObject<UMaterial>();
		Material->MaterialDomain = MD_PostProcess;
		MaterialPass->PostProcessMaterial = Material;
		Processing->LayerPasses = { NewObject<UCompositePassFXAA>(Processing), MaterialPass };
		Actor->SetCompositeLayers({
			Processing, NewObject<UCompositeLayerMainRender>(Actor), NewObject<UCompositeLayerPlate>(Actor)
		});

		FRenderWork Work = Gather();
		ASSERT_THAT(AreEqual(2, Work.FramePasses.Num()));
		for (const auto& Pair : Work.FramePasses)
		{
			const int32 MainIndex = Pair.Key == ELocation::SSRInput ? 1 : 0;
			ASSERT_THAT(AreEqual(MainIndex + 2, Pair.Value.Num()));
			const FCompositeCorePassProxy* FXAA = Pair.Value.Last();
			ASSERT_THAT(AreEqual(FFXAAPassProxy::GetTypeNameStatic(), FXAA->GetTypeName()));
			const FCompositeCorePassProxy* MaterialProxy = GetInputProxy(FXAA);
			ASSERT_THAT(IsNotNull(MaterialProxy));
			ASSERT_THAT(AreEqual(Pair.Value[MainIndex], GetInputProxy(MaterialProxy)));
		}
	}

	TEST_METHOD(OutputModesAndMergeOptionsSurviveProcessingAndSSRReconstruction)
	{
		using namespace RenderWorkTests;
		UCompositeLayerPlate* Plate = NewObject<UCompositeLayerPlate>(Actor);
		UCompositeLayerMainRender* Main = NewObject<UCompositeLayerMainRender>(Actor);
		Main->Operation = ECompositeCoreMergeOp::Under;
		Main->bUltimatteBlend = true;
		Actor->SetCompositeLayers({ MakeProcessing(), Main, Plate });
		for (bool bSSR : { false, true })
		{
			Actor->bEnableScreenSpaceReflections = bSSR;
			for (ECompositeMainRenderOutputMode Mode : { ECompositeMainRenderOutputMode::Default,
				ECompositeMainRenderOutputMode::FinalColorHDR, ECompositeMainRenderOutputMode::FinalToneCurveHDR })
			{
				Actor->MainRenderOutput = Mode;
				FRenderWork Work = Gather();
				ASSERT_THAT(AreEqual(Mode != ECompositeMainRenderOutputMode::Default, Work.MainRenderMode.IsSet()));
				if (Work.MainRenderMode.IsSet())
				{
					ASSERT_THAT(AreEqual(Mode == ECompositeMainRenderOutputMode::FinalColorHDR
						? SCS_FinalColorHDR : SCS_FinalToneCurveHDR, Work.MainRenderMode.GetValue()));
				}
				for (const auto& Pair : Work.FramePasses)
				{
					const int32 MainIndex = bSSR && Pair.Key == ELocation::Tonemap ? 0 : 1;
					ASSERT_THAT(IsTrue(Pair.Value.IsValidIndex(MainIndex)));
					const FMergePassProxy* Merge = GetMerge(Pair.Value[MainIndex]);
					ASSERT_THAT(IsNotNull(Merge));
					ASSERT_THAT(AreEqual(ECompositeCoreMergeOp::Under, Merge->MergeOp));
					ASSERT_THAT(IsTrue(Merge->bUltimatteBlend));
					ASSERT_THAT(AreEqual(ELensDistortionHandling::Enabled, Merge->bUseLensDistortion));
					ASSERT_THAT(AreEqual(ECompositeOutputMode::SceneColor, Merge->OutputMode));
					// The trailing Processing pass still follows conversion. Any earlier
					// merge (including the shared SSR prefix) must remain intermediate.
					ASSERT_THAT(IsTrue(MainIndex < Pair.Value.Num() - 1));
					ASSERT_THAT(IsNull(GetMerge(Pair.Value.Last())));
					if (MainIndex > 0)
					{
						const FMergePassProxy* EarlierMerge = GetMerge(Pair.Value[0]);
						ASSERT_THAT(IsNotNull(EarlierMerge));
						ASSERT_THAT(AreEqual(ECompositeOutputMode::Intermediate, EarlierMerge->OutputMode));
					}
				}
			}
		}
	}
};
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
