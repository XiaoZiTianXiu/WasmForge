// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "CompositeDistortionLUTCache.h"
#include "Math/Float16Color.h"
#include "Passes/CompositePassDistortion.h"
#include "RenderGraphUtils.h"
#include "RHIGPUReadback.h"
#include "SystemTextures.h"
#include "Tests/CompositeTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeDepthDistortionTest, "Composite.UnitTests.DepthDistortionMissingCalibration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeDepthDistortionTest::RunTest(const FString& Parameters)
{
	using namespace UE::CompositeCore;
	using namespace UE::Composite::Tests;

	TStrongObjectPtr<UCompositePassDistortion> Pass(NewObject<UCompositePassDistortion>());
	FSceneRenderingBulkObjectAllocator Allocator;
	FCompositeTraversalContext Context;
	Context.bIsPreprocessing = true;
	Context.bIsDepthProcessing = true;
	// No source camera. FCompositeTestView is not FViewInfo, so attempting to read its LUT (or Panini)
	// would also assert. Depth must instead copy the source, independent of the triggering viewport.
	const FCompositeCorePassProxy* Proxies[2];
	Context.DepthOutputFormat = PF_FloatRGBA;
	Proxies[0] = Pass->GetProxy(MakeInternalInput(), Context, Allocator);
	Context.DepthOutputFormat = PF_A32B32G32R32F;
	Proxies[1] = Pass->GetProxy(MakeInternalInput(), Context, Allocator);

	FLinearColor Results[2];
	bool bReadbackValid[2] = {};
	FRHIGPUTextureReadback Readbacks[2] = { FRHIGPUTextureReadback(TEXT("DepthDistortion.HalfFloat")), FRHIGPUTextureReadback(TEXT("DepthDistortion.FullFloat")) };
	EPixelFormat Formats[2] = { PF_Unknown, PF_Unknown };
	const FLinearColor Expected[2] = {
		FLinearColor(256.5f, 0.25f, 0.5f, 0.75f),
		FLinearColor(70000.125f, 0.250125f, 0.5f, 0.75f) };
	FCompositeTestView View;
	DispatchAndWait(View.Get(), [&Proxies, &Readbacks, &Formats, &Expected](FRDGBuilder& GraphBuilder, const FSceneView& InView)
	{
		for (int32 Index = 0; Index < 2; ++Index)
		{
			FRDGTextureRef InputTexture = GraphBuilder.CreateTexture(FRDGTextureDesc::Create2D(
				GTestViewSize, Index == 0 ? PF_FloatRGBA : PF_A32B32G32R32F, FClearValueBinding::Black,
				ETextureCreateFlags::RenderTargetable | ETextureCreateFlags::ShaderResource), TEXT("DepthDistortion.Input"));
			AddClearRenderTargetPass(GraphBuilder, InputTexture, Expected[Index]);
			FPassInputArray Inputs;
			FPassInput& Input = Inputs.GetInputs().AddDefaulted_GetRef();
			Input.Texture = FScreenPassTexture(InputTexture);
			Input.Metadata.Filter = SF_Point;
			FPassContext PassContext;
			PassContext.OutputViewRect = FIntRect(FIntPoint::ZeroValue, GTestViewSize);
			const FPassTexture Output = Proxies[Index]->Add(GraphBuilder, InView, Inputs, PassContext);
			Formats[Index] = Output.Texture.Texture->Desc.Format;

			AddEnqueueCopyPass(GraphBuilder, &Readbacks[Index], Output.Texture.Texture);
		}
	}, [&Readbacks, &Results, &bReadbackValid](FRHICommandListImmediate&)
	{
		for (int32 Index = 0; Index < 2; ++Index)
		{
			int32 RowPitchInPixels = 0;
			const void* Data = Readbacks[Index].Lock(RowPitchInPixels);
			bReadbackValid[Index] = Data != nullptr;
			if (Data)
			{
				Results[Index] = Index == 0 ? static_cast<const FFloat16Color*>(Data)->GetFloats()
					: *static_cast<const FLinearColor*>(Data);
				Readbacks[Index].Unlock();
			}
		}
	});

	TestEqual(TEXT("Default intermediate precision"), Formats[0], PF_FloatRGBA);
	TestEqual(TEXT("Full-float intermediate precision"), Formats[1], PF_A32B32G32R32F);
	for (int32 Index = 0; Index < 2; ++Index)
	{
		if (TestTrue(TEXT("GPU readback is available"), bReadbackValid[Index]))
		{
			TestTrue(TEXT("Missing calibration preserves numeric depth and all auxiliary channels"), Results[Index].Equals(Expected[Index], 0.00001f));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeDistortionLUTCacheTest, "Composite.UnitTests.DistortionLUTCache",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeDistortionLUTCacheTest::RunTest(const FString& Parameters)
{
	using namespace UE::Composite::Private;
	using namespace UE::Composite::Tests;

	int32 GenerationCount = 0;
	int32 MissingCalibrationCount = 0;
	FCompositeTestView View;
	for (int32 GraphIndex = 0; GraphIndex < 2; ++GraphIndex)
	{
		bool bReusedLUT = false;
		bool bSeparateCamera = false;
		bool bMissingCalibration = false;
		DispatchAndWait(View.Get(), [&](FRDGBuilder& GraphBuilder, const FSceneView&)
		{
			auto& Cache = GraphBuilder.Blackboard.GetOrCreate<FDistortionLUTCache>();
			auto CreateLUT = [&]
			{
				++GenerationCount;
				FLensDistortionLUT LUT;
				LUT.DistortingDisplacementTexture = GSystemTextures.GetBlackDummy(GraphBuilder);
				LUT.UndistortingDisplacementTexture = LUT.DistortingDisplacementTexture;
				LUT.DistortionOverscan = float(GenerationCount);
				return LUT;
			};
			const FLensDistortionLUT First = Cache.GetOrCreate(1, CreateLUT);
			const FLensDistortionLUT Repeated = Cache.GetOrCreate(1, CreateLUT);
			bReusedLUT = First.IsEnabled() && Repeated.IsEnabled()
				&& First.DistortingDisplacementTexture == Repeated.DistortingDisplacementTexture
				&& First.UndistortingDisplacementTexture == Repeated.UndistortingDisplacementTexture
				&& First.DistortionOverscan == Repeated.DistortionOverscan;
			const FLensDistortionLUT OtherCamera = Cache.GetOrCreate(2, CreateLUT);
			bSeparateCamera = OtherCamera.DistortionOverscan != First.DistortionOverscan;
			auto MissingCalibration = [&]
			{
				++MissingCalibrationCount;
				return FLensDistortionLUT{};
			};
			const FLensDistortionLUT Missing = Cache.GetOrCreate(3, MissingCalibration);
			const FLensDistortionLUT RepeatedMissing = Cache.GetOrCreate(3, MissingCalibration);
			bMissingCalibration = !Missing.IsEnabled() && !RepeatedMissing.IsEnabled();
		});
		TestTrue(TEXT("Passes for the same camera share the complete LUT"), bReusedLUT);
		TestTrue(TEXT("Different source cameras have separate cache entries"), bSeparateCamera);
		TestTrue(TEXT("Missing calibration stays disabled"), bMissingCalibration);
		TestEqual(TEXT("Each graph generates each camera LUT once"), GenerationCount, 2 * (GraphIndex + 1));
		TestEqual(TEXT("Each graph looks up missing calibration once"), MissingCalibrationCount, GraphIndex + 1);
	}
	return true;
}

#endif
