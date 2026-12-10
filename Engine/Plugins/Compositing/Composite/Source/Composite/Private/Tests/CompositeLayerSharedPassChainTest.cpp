// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Layers/CompositeLayerMainRender.h"
#include "Layers/CompositeLayerPlate.h"
#include "Layers/CompositeLayerShadowReflection.h"
#include "Passes/CompositeCorePassMergeProxy.h"
#include "Passes/CompositePassColorGrading.h"
#include "Passes/CompositePassMaterial.h"
#include "Passes/CompositePassMasking.h"
#include "Passes/CompositePassRenderTargetExtraction.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "CompositeActor.h"
#include "CompositeRenderWork.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"
#if WITH_EDITOR
#include "Components/ActorTestSpawner.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionEyeAdaptation.h"
#include "MaterialShared.h"
#include "Misc/ScopedCVar.h"
#endif
#endif

namespace UE::Composite::Tests
{
#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeLayerSharedPassChainTest,
	"Composite.UnitTests.Layer.SharedPassChain.Basics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCompositeLayerSharedPassChainTest::RunTest(const FString& Parameter)
{
	using namespace UE::CompositeCore;

	FRenderWork RenderWork;
	FSceneRenderingBulkObjectAllocator& Allocator = *RenderWork.FrameAllocator;
	const FPassInputDecl FirstBackground = MakeExternalInput(ResourceId::BuiltInEmpty);
	const FPassInputDecl SecondBackground = MakeExternalInput(ResourceId::BuiltInCRP);

	// A plate with a layer pass, registered for the SSR input location and then again for the tonemap branch.
	TStrongObjectPtr<UCompositeLayerPlate> Plate(NewObject<UCompositeLayerPlate>());
	Plate->LayerPasses.Add(NewObject<UCompositePassColorGrading>(Plate.Get()));
	{
		FCompositeTraversalContext Context;
		const FCompositeCorePassProxy* FirstMerge = Plate->GetProxy(FirstBackground, Context, Allocator);
		Context.ResetForAdditionalLocation();
		const FCompositeCorePassProxy* SecondMerge = Plate->GetProxy(SecondBackground, Context, Allocator);
		if (!TestNotNull(TEXT("First registration creates a merge"), FirstMerge) || !TestNotNull(TEXT("Second registration creates a merge"), SecondMerge))
		{
			return false;
		}

		const FPassInputDecl& FirstChain = FirstMerge->GetDeclaredInput(0);
		const FPassInputDecl& SecondChain = SecondMerge->GetDeclaredInput(0);
		if (TestTrue(TEXT("The plate chain is a layer pass proxy"), FirstChain.IsType<const FCompositeCorePassProxy*>() && SecondChain.IsType<const FCompositeCorePassProxy*>()))
		{
			TestEqual(TEXT("The second location reuses the layer pass proxy"),
				SecondChain.Get<const FCompositeCorePassProxy*>(), FirstChain.Get<const FCompositeCorePassProxy*>());
		}
		TestNotEqual(TEXT("Each location keeps its own merge"), SecondMerge, FirstMerge);
		const FPassInputDecl& SecondMergeBackground = SecondMerge->GetDeclaredInput(1);
		TestTrue(TEXT("The second merge uses its own location's background"),
			SecondMergeBackground.IsType<FPassExternalResourceDesc>() && SecondMergeBackground.Get<FPassExternalResourceDesc>().Id == ResourceId::BuiltInCRP);
		TestFalse(TEXT("Sharing does not mark scene textures"), Context.bNeedsSceneTextures);
	}

	// Chains that read the location's scene color are rebuilt at each location.
	{
		FCompositeTraversalContext Context;
		auto BuildInternal = [&Allocator]()
		{
			return MakePassInput(Allocator.Create<FMergePassProxy>(FPassInputDeclArray{ MakeInternalInput(), MakeExternalInput(ResourceId::BuiltInEmpty) }, ECompositeCoreMergeOp::Over, TEXT("Test")));
		};
		const FPassInputDecl First = Plate->GetSharedLayerPassChain(Context, BuildInternal);
		Context.ResetForAdditionalLocation();
		const FPassInputDecl Second = Plate->GetSharedLayerPassChain(Context, BuildInternal);
		TestNotEqual(TEXT("A chain with an internal input is not shared"),
			Second.Get<const FCompositeCorePassProxy*>(), First.Get<const FCompositeCorePassProxy*>());
	}

	// Chains whose passes need scene textures are rebuilt, and still report the dependency to the actor.
	{
		FCompositeTraversalContext Context;
		auto BuildSceneDependent = [&Allocator, &Context]()
		{
			Context.bNeedsSceneTextures = true;
			return MakePassInput(Allocator.Create<FMergePassProxy>(FPassInputDeclArray{ MakeExternalInput(ResourceId::BuiltInEmpty), MakeExternalInput(ResourceId::BuiltInEmpty) }, ECompositeCoreMergeOp::Over, TEXT("Test")));
		};
		const FPassInputDecl First = Plate->GetSharedLayerPassChain(Context, BuildSceneDependent);
		TestTrue(TEXT("A scene-dependent chain marks scene textures"), Context.bNeedsSceneTextures);
		Context.ResetForAdditionalLocation();
		const FPassInputDecl Second = Plate->GetSharedLayerPassChain(Context, BuildSceneDependent);
		TestNotEqual(TEXT("A scene-dependent chain is not shared"),
			Second.Get<const FCompositeCorePassProxy*>(), First.Get<const FCompositeCorePassProxy*>());
	}

	// A scene-texture flag set by an earlier layer is preserved, and does not prevent sharing this chain.
	{
		FCompositeTraversalContext Context;
		Context.bNeedsSceneTextures = true;
		auto BuildIndependent = [&Allocator]()
		{
			return MakePassInput(Allocator.Create<FMergePassProxy>(FPassInputDeclArray{ MakeExternalInput(ResourceId::BuiltInEmpty), MakeExternalInput(ResourceId::BuiltInEmpty) }, ECompositeCoreMergeOp::Over, TEXT("Test")));
		};
		const FPassInputDecl First = Plate->GetSharedLayerPassChain(Context, BuildIndependent);
		TestTrue(TEXT("An earlier layer's scene-texture flag is preserved"), Context.bNeedsSceneTextures);
		Context.ResetForAdditionalLocation();
		const FPassInputDecl Second = Plate->GetSharedLayerPassChain(Context, BuildIndependent);
		TestEqual(TEXT("A location-independent chain is shared"),
			Second.Get<const FCompositeCorePassProxy*>(), First.Get<const FCompositeCorePassProxy*>());
	}

#if WITH_EDITOR
	// The actor's real graph: with screen-space reflections, layers above Main Render are registered at both
	// locations. Layers that build their chain from capture targets reference the same chain at each location.
	{
		using ELocation = ISceneViewExtension::EPostProcessingPass;

		FActorTestSpawner Spawner;
		ACompositeActor& Actor = Spawner.SpawnActor<ACompositeActor>();
		AStaticMeshActor& CaughtActor = Spawner.SpawnActor<AStaticMeshActor>();
		Actor.bEnableScreenSpaceReflections = true;

		UCompositeLayerMainRender* Main = NewObject<UCompositeLayerMainRender>(&Actor);
		UCompositeLayerShadowReflection* ShadowReflection = NewObject<UCompositeLayerShadowReflection>(&Actor);
		ShadowReflection->LayerPasses.Add(NewObject<UCompositePassColorGrading>(ShadowReflection));
		UCompositeLayerPlate* ActorPlate = NewObject<UCompositeLayerPlate>(&Actor);
		ActorPlate->LayerPasses.Add(NewObject<UCompositePassColorGrading>(ActorPlate));

		// Authored top-down: Main Render at the bottom becomes the branch, so every layer runs at both locations.
		Actor.SetCompositeLayers({ ActorPlate, ShadowReflection, Main });
		ShadowReflection->SetActors({ &CaughtActor });

		const FRenderWork Work = UE::Composite::Private::GatherFrameRenderWork(Actor, {});
		const TArray<const FCompositeCorePassProxy*>* SSRPasses = Work.FramePasses.Find(ELocation::SSRInput);
		const TArray<const FCompositeCorePassProxy*>* TonemapPasses = Work.FramePasses.Find(ELocation::Tonemap);
		if (TestNotNull(TEXT("SSR input location has passes"), SSRPasses) && TestNotNull(TEXT("Tonemap location has passes"), TonemapPasses)
			&& TestEqual(TEXT("Both locations register every layer"), SSRPasses->Num(), 3) && TestEqual(TEXT("Tonemap registers every layer"), TonemapPasses->Num(), 3))
		{
			// Bottom-up: Main Render, Shadow Reflection, Plate.
			const TCHAR* LayerNames[] = { TEXT("Shadow Reflection"), TEXT("Plate") };
			for (int32 Index = 1; Index < 3; ++Index)
			{
				const FCompositeCorePassProxy* SSRMerge = (*SSRPasses)[Index];
				const FCompositeCorePassProxy* TonemapMerge = (*TonemapPasses)[Index];
				const FPassInputDecl& SSRChain = SSRMerge->GetDeclaredInput(0);
				const FPassInputDecl& TonemapChain = TonemapMerge->GetDeclaredInput(0);
				TestNotEqual(*FString::Printf(TEXT("%s keeps a merge per location"), LayerNames[Index - 1]), TonemapMerge, SSRMerge);
				TestTrue(*FString::Printf(TEXT("%s shares its pass chain between locations"), LayerNames[Index - 1]),
					SSRChain.IsType<const FCompositeCorePassProxy*>() && TonemapChain.IsType<const FCompositeCorePassProxy*>()
					&& SSRChain.Get<const FCompositeCorePassProxy*>() == TonemapChain.Get<const FCompositeCorePassProxy*>());
			}
		}

		Actor.SetCompositeLayers({});
	}
#endif // WITH_EDITOR

	return true;
}

#if WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeLayerSharedExternalWritesTest,
	"Composite.UnitTests.Layer.SharedPassChain.ExternalWrites",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeLayerSharedExternalWritesTest::RunTest(const FString& Parameter)
{
	using namespace UE::CompositeCore;
	using ELocation = ISceneViewExtension::EPostProcessingPass;

	FActorTestSpawner Spawner;
	ACompositeActor& Actor = Spawner.SpawnActor<ACompositeActor>();
	Actor.bEnableScreenSpaceReflections = true;
	TStrongObjectPtr<UTextureRenderTarget2D> Target(NewObject<UTextureRenderTarget2D>());
	Target->InitCustomFormat(4, 4, PF_FloatRGBA, true);
	Target->UpdateResourceImmediate(true);

	UCompositeLayerMainRender* Main = NewObject<UCompositeLayerMainRender>(&Actor);
	UCompositePassRenderTargetExtraction* MainExtraction = NewObject<UCompositePassRenderTargetExtraction>(Main);
	MainExtraction->RenderTarget = Target.Get();
	Main->LayerPasses.Add(MainExtraction);
	UCompositeLayerPlate* Plate = NewObject<UCompositeLayerPlate>(&Actor);
	UCompositePassMasking* Mask = NewObject<UCompositePassMasking>(Plate);
	Mask->SetMaskingMode(ECompositeMaskingMode::Texture);
	Mask->MaskTexture = Target.Get();
	Plate->LayerPasses.Add(Mask);

	auto CheckChains = [this, &Actor](const TCHAR* Scenario, int32 PlateIndex, bool bExpectSharing)
	{
		AddInfo(Scenario);
		const FRenderWork Work = UE::Composite::Private::GatherFrameRenderWork(Actor, {});
		const TArray<const FCompositeCorePassProxy*>* SSR = Work.FramePasses.Find(ELocation::SSRInput);
		const TArray<const FCompositeCorePassProxy*>* Tonemap = Work.FramePasses.Find(ELocation::Tonemap);
		if (!TestNotNull(TEXT("SSR graph exists"), SSR) || !TestNotNull(TEXT("Tonemap graph exists"), Tonemap)
			|| !TestEqual(TEXT("SSR registers both layers"), SSR->Num(), 2)
			|| !TestEqual(TEXT("Tonemap registers both layers"), Tonemap->Num(), 2))
		{
			return;
		}
		const FPassInputDecl& SSRChain = (*SSR)[PlateIndex]->GetDeclaredInput(0);
		const FPassInputDecl& TonemapChain = (*Tonemap)[PlateIndex]->GetDeclaredInput(0);
		if (TestTrue(TEXT("Both plate chains contain a pass proxy"),
			SSRChain.IsType<const FCompositeCorePassProxy*>() && TonemapChain.IsType<const FCompositeCorePassProxy*>()))
		{
			TestEqual(Scenario, SSRChain.Get<const FCompositeCorePassProxy*>() == TonemapChain.Get<const FCompositeCorePassProxy*>(), bExpectSharing);
		}
		if (bExpectSharing)
		{
			int32 ExtractionCount = 0;
			for (const auto& Pair : Work.PreprocessingPasses)
			{
				for (const FCompositeCorePassProxy* Pass : Pair.Value)
				{
					ExtractionCount += Pass->GetTypeName() == FName(TEXT("FRenderTargetExtractionPassProxy"));
				}
			}
			TestEqual(TEXT("Preprocessing extraction was registered exactly once"), ExtractionCount, 1);
		}
	};

	Actor.SetCompositeLayers({ Plate, Main });
	CheckChains(TEXT("A mask after an external write is rebuilt"), 1, false);
	Actor.SetCompositeLayers({ Main, Plate });
	CheckChains(TEXT("A mask before its writer is rebuilt, including the old shared prefix"), 0, false);

	UCompositePassRenderTargetExtraction* PlateExtraction = NewObject<UCompositePassRenderTargetExtraction>(Plate);
	PlateExtraction->RenderTarget = Target.Get();
	Plate->LayerPasses = { PlateExtraction };
	Actor.SetCompositeLayers({ Plate, Main });
	CheckChains(TEXT("Plate extraction runs again after Main Render's write"), 1, false);

	// A preprocessing-only extraction must not disable sharing of post-processing layer passes.
	Main->LayerPasses.Reset();
	UCompositePassRenderTargetExtraction* PreExtraction = NewObject<UCompositePassRenderTargetExtraction>(Plate);
	PreExtraction->RenderTarget = Target.Get();
	Plate->MediaPasses = { PreExtraction };
	Plate->Texture = Target.Get();
	Plate->LayerPasses = { NewObject<UCompositePassColorGrading>(Plate) };
	CheckChains(TEXT("Preprocessing-only writes preserve layer-chain sharing"), 1, true);
	Actor.SetCompositeLayers({});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeLayerSharedMaterialInputsTest,
	"Composite.UnitTests.Layer.SharedPassChain.MaterialInputs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeLayerSharedMaterialInputsTest::RunTest(const FString& Parameter)
{
	using namespace UE::CompositeCore;

	FScopedCVar<int32> TranslatorMode(TEXT("r.Material.Translator.EnableNew"), 1, "CompositeSharingMaterialInputsTest");

	struct FMaterialCase
	{
		bool bUseMIR;
		bool bUseEyeAdaptation;
	};
	const FMaterialCase Cases[] = { { false, false }, { false, true }, { true, false }, { true, true } };
	for (const FMaterialCase& Case : Cases)
	{
		AddInfo(FString::Printf(TEXT("MIR=%d, EyeAdaptation=%d"), Case.bUseMIR, Case.bUseEyeAdaptation));
		TStrongObjectPtr<UMaterial> Material(NewObject<UMaterial>());
		Material->MaterialDomain = MD_PostProcess;
		Material->bEnableNewHLSLGeneratorOverridden = true;
		Material->bEnableNewHLSLGenerator = Case.bUseMIR;
		TestEqual(TEXT("Material uses the requested translator"), Material->IsUsingNewHLSLGenerator(), Case.bUseMIR);
		UMaterialExpression* Expression = Case.bUseEyeAdaptation
			? static_cast<UMaterialExpression*>(NewObject<UMaterialExpressionEyeAdaptation>(Material.Get()))
			: NewObject<UMaterialExpressionConstant>(Material.Get());
		Material->GetExpressionCollection().AddExpression(Expression);
		Material->GetEditorOnlyData()->EmissiveColor.Connect(0, Expression);
		Material->PostEditChange();
		FMaterialResource* Resource = Material->GetMaterialResource(GMaxRHIShaderPlatform);
		if (!TestNotNull(TEXT("Material resource exists"), Resource))
		{
			return false;
		}
		Resource->FinishCacheShaders();
		const FMaterialShaderMap* ShaderMap = Resource->GetGameThreadShaderMap();
		if (!TestNotNull(TEXT("Material usage metadata is available"), ShaderMap))
		{
			return false;
		}
		TestFalse(TEXT("Material does not read scene textures"), ShaderMap->NeedsSceneTextures());
		if (!Case.bUseMIR)
		{
			TestEqual(TEXT("Legacy translator records eye-adaptation usage separately"), ShaderMap->UsesEyeAdaptation(), Case.bUseEyeAdaptation);
		}

		TStrongObjectPtr<UCompositePassMaterial> Pass(NewObject<UCompositePassMaterial>());
		Pass->PostProcessMaterial = Material.Get();
		FRenderWork Work;
		FCompositeTraversalContext Context;
		Pass->GetProxy(MakeExternalInput(ResourceId::BuiltInEmpty), Context, *Work.FrameAllocator);
		TestEqual(TEXT("MIR or eye adaptation prevents sharing across locations"), Context.bNeedsSceneTextures, Case.bUseMIR || Case.bUseEyeAdaptation);
		if (!Case.bUseMIR && !Case.bUseEyeAdaptation)
		{
			Material->BlendableLocation = BL_TranslucencyAfterDOF;
			Pass->GetProxy(MakeExternalInput(ResourceId::BuiltInEmpty), Context, *Work.FrameAllocator);
			TestTrue(TEXT("Separate translucency is location-dependent even without scene-texture usage"), Context.bNeedsSceneTextures);
		}
	}
	return true;
}
#endif // WITH_EDITOR

#endif // WITH_DEV_AUTOMATION_TESTS
} // namespace UE::Composite::Tests
