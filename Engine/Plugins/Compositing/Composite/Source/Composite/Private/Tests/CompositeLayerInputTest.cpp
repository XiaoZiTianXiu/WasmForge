// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Layers/CompositeLayerMainRender.h"
#include "Layers/CompositeLayerProcessing.h"
#include "Passes/CompositeCorePassFXAAProxy.h"
#include "Passes/CompositePassColorGrading.h"
#include "Passes/CompositePassFXAA.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

namespace UE::Composite::Tests
{
#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeLayerSuppliedInputTest,
	"Composite.UnitTests.Layer.SuppliedAccumulatedInput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCompositeLayerSuppliedInputTest::RunTest(const FString& Parameter)
{
	using namespace UE::CompositeCore;

	FRenderWork RenderWork;
	FCompositeTraversalContext Context;
	// Deliberately contradict the supplied input to verify legacy state is ignored.
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	Context.bIsFirstPass = true;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	const FPassInputDecl Background = MakeExternalInput(ResourceId::BuiltInCRP);
	UCompositeLayerMainRender* Layer = NewObject<UCompositeLayerMainRender>();
	FCompositeCorePassProxy* Proxy = Layer->GetProxy(Background, Context, *RenderWork.FrameAllocator);
	if (!TestNotNull(TEXT("Main Render creates a merge proxy"), Proxy))
	{
		return false;
	}

	const FPassInputDecl& Source = Proxy->GetDeclaredInput(0);
	const FPassInputDecl& SuppliedBackground = Proxy->GetDeclaredInput(1);
	if (TestTrue(TEXT("Main Render source is an internal resource"), Source.IsType<FPassInternalResourceDesc>()))
	{
		TestTrue(TEXT("Main Render source remains original scene color"), Source.Get<FPassInternalResourceDesc>().bOriginalCopyBeforePasses);
	}
	if (TestTrue(TEXT("Main Render merge background is an external resource"), SuppliedBackground.IsType<FPassExternalResourceDesc>()))
	{
		TestEqual(TEXT("Main Render merge background is the exact supplied resource"), SuppliedBackground.Get<FPassExternalResourceDesc>().Id, ResourceId::BuiltInCRP);
	}
	UCompositePassFXAA* PredecessorPass = NewObject<UCompositePassFXAA>();
	FCompositeCorePassProxy* Predecessor = PredecessorPass->GetProxy(Background, Context, *RenderWork.FrameAllocator);
	if (!TestNotNull(TEXT("FXAA creates a predecessor proxy"), Predecessor))
	{
		return false;
	}

	FCompositeCorePassProxy* ChainedProxy = Layer->GetProxy(MakePassInput(Predecessor), Context, *RenderWork.FrameAllocator);
	if (TestNotNull(TEXT("Main Render accepts a predecessor proxy"), ChainedProxy))
	{
		const FPassInputDecl& ChainedBackground = ChainedProxy->GetDeclaredInput(1);
		if (TestTrue(TEXT("Main Render background retains a proxy reference"), ChainedBackground.IsType<const FCompositeCorePassProxy*>()))
		{
			TestEqual(TEXT("Main Render retains the exact predecessor proxy"), ChainedBackground.Get<const FCompositeCorePassProxy*>(), static_cast<const FCompositeCorePassProxy*>(Predecessor));
		}
		if (TestEqual(TEXT("Main Render remains a merge proxy"), ChainedProxy->GetTypeName(), FMergePassProxy::GetTypeNameStatic()))
		{
			TestEqual(TEXT("Normal merge operation is preserved"), static_cast<const FMergePassProxy*>(ChainedProxy)->MergeOp, ECompositeCoreMergeOp::Over);
		}
	}

	Context.bIsSolo = true;
	FCompositeCorePassProxy* SoloProxy = Layer->GetProxy(Background, Context, *RenderWork.FrameAllocator);
	if (TestNotNull(TEXT("Solo Main Render creates a merge proxy"), SoloProxy) && TestEqual(TEXT("Solo Main Render remains a merge proxy"), SoloProxy->GetTypeName(), FMergePassProxy::GetTypeNameStatic()))
	{
		TestEqual(TEXT("Solo merge operation remains None"), static_cast<const FMergePassProxy*>(SoloProxy)->MergeOp, ECompositeCoreMergeOp::None);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeProcessingSuppliedInputTest,
	"Composite.UnitTests.Layer.ProcessingSuppliedAccumulatedInput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCompositeProcessingSuppliedInputTest::RunTest(const FString& Parameter)
{
	using namespace UE::CompositeCore;

	FRenderWork RenderWork;
	FCompositeTraversalContext Context;
	// Deliberately contradict the supplied input to verify legacy state is ignored.
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	Context.bIsFirstPass = false;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	UCompositeLayerProcessing* Layer = NewObject<UCompositeLayerProcessing>();
	Layer->LayerPasses.Add(NewObject<UCompositePassColorGrading>(Layer));
	Layer->LayerPasses.Add(nullptr);
	Layer->LayerPasses.Add(NewObject<UCompositePassFXAA>(Layer));
	UCompositePassFXAA* DisabledPass = NewObject<UCompositePassFXAA>(Layer);
	DisabledPass->SetIsEnabled(false);
	Layer->LayerPasses.Add(DisabledPass);
	const FPassInputDecl Seed = MakeExternalInput(ResourceId::BuiltInCRP);
	FCompositeCorePassProxy* FinalProxy = Layer->GetProxy(Seed, Context, *RenderWork.FrameAllocator);
	if (!TestNotNull(TEXT("Processing with enabled children returns its final child proxy"), FinalProxy))
	{
		return false;
	}

	TestEqual(TEXT("Reverse traversal makes Color Grading the final child"), FinalProxy->GetTypeName(), UE::Composite::Private::FColorGradingCompositePassProxy::GetTypeNameStatic());
	const FPassInputDecl& FinalInput = FinalProxy->GetDeclaredInput(0);
	if (TestTrue(TEXT("Final child consumes the prior child output"), FinalInput.IsType<const FCompositeCorePassProxy*>()))
	{
		const FCompositeCorePassProxy* FirstProxy = FinalInput.Get<const FCompositeCorePassProxy*>();
		if (TestNotNull(TEXT("Prior enabled child is retained"), FirstProxy))
		{
			TestEqual(TEXT("Reverse traversal runs FXAA before Color Grading"), FirstProxy->GetTypeName(), FFXAAPassProxy::GetTypeNameStatic());
			const FPassInputDecl& FirstInput = FirstProxy->GetDeclaredInput(0);
			if (TestTrue(TEXT("First child consumes an external supplied seed"), FirstInput.IsType<FPassExternalResourceDesc>()))
			{
				TestEqual(TEXT("First child receives the exact supplied seed"), FirstInput.Get<FPassExternalResourceDesc>().Id, ResourceId::BuiltInCRP);
			}
		}
	}

	UCompositeLayerProcessing* EmptyLayer = NewObject<UCompositeLayerProcessing>();
	TestNull(TEXT("Empty Processing produces no proxy"), EmptyLayer->GetProxy(Seed, Context, *RenderWork.FrameAllocator));
	return true;
}
#endif
} // namespace UE::Composite::Tests
