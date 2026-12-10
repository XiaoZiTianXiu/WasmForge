// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialRenderProxy.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "MaterialShared.h"
#include "Math/Float16Color.h"
#include "Misc/AutomationTest.h"
#include "Passes/CompositePassMaterial.h"
#include "RenderGraphUtils.h"
#include "ShaderCompiler.h"
#include "RHIGPUReadback.h"
#include "RendererInterface.h"
#include "EngineModule.h"
#include "Tests/CompositeTestHelpers.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCompositeDepthMaterialTest, "Composite.UnitTests.DepthMaterialOutputs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FCompositeDepthMaterialTest::RunTest(const FString& Parameters)
{
	using namespace UE::CompositeCore;
	using namespace UE::Composite::Tests;

	const FLinearColor ExpectedOutput(70000.125f, 0.250125f, 0.5f, 0.375f);
	TStrongObjectPtr<UMaterial> Material(NewObject<UMaterial>());
	Material->MaterialDomain = MD_PostProcess;
	Material->BlendableLocation = BL_SceneColorBeforeDOF;
	Material->bDisablePreExposureScale = true;
	Material->BlendableOutputAlpha = true;
	UMaterialExpressionConstant3Vector* Color = NewObject<UMaterialExpressionConstant3Vector>(Material.Get());
	Color->Constant = ExpectedOutput;
	UMaterialExpressionConstant* Alpha = NewObject<UMaterialExpressionConstant>(Material.Get());
	Alpha->R = ExpectedOutput.A;
	Material->GetExpressionCollection().AddExpression(Color);
	Material->GetExpressionCollection().AddExpression(Alpha);
	Material->GetEditorOnlyData()->EmissiveColor.Connect(0, Color);
	Material->GetEditorOnlyData()->Opacity.Connect(0, Alpha);
	Material->PostEditChange();
	FMaterialResource* MaterialResource = Material->GetMaterialResource(GMaxRHIShaderPlatform);
	if (!TestNotNull(TEXT("Numeric depth material resource is available"), MaterialResource))
	{
		return false;
	}
	if (!TestNotNull(TEXT("Numeric depth material shader map is available"), MaterialResource->GetGameThreadShaderMap()))
	{
		return false;
	}
	// A shader map created on demand may contain metadata without the shaders used by this draw.
	FShaderType* VertexShaderType = FindShaderTypeByName(TEXT("FPostProcessMaterialVS"));
	FShaderType* PixelShaderType = FindShaderTypeByName(TEXT("FPostProcessMaterialPS"));
	if (!TestNotNull(TEXT("Post-process vertex shader type is available"), VertexShaderType)
		|| !TestNotNull(TEXT("Post-process pixel shader type is available"), PixelShaderType))
	{
		return false;
	}
	MaterialResource->CacheGivenTypes({ nullptr, nullptr }, { nullptr, nullptr }, { VertexShaderType, PixelShaderType });
	GShaderCompilingManager->FinishAllCompilation();
	TestTrue(TEXT("Numeric material vertex shader is compiled"), MaterialResource->GetGameThreadShaderMap()->GetShader(VertexShaderType).IsValid());
	TestTrue(TEXT("Numeric material pixel shader is compiled"), MaterialResource->GetGameThreadShaderMap()->GetShader(PixelShaderType).IsValid());

	TStrongObjectPtr<UCompositePassMaterial> Pass(NewObject<UCompositePassMaterial>());
	Pass->PostProcessMaterial = Material.Get();
	FCompositeTraversalContext Context;
	Context.bIsPreprocessing = true;
	Context.bIsDepthProcessing = true;
	Context.DepthOutputFormat = PF_A32B32G32R32F;
	FSceneRenderingBulkObjectAllocator Allocator;
	const FCompositeCorePassProxy* Proxy = Pass->GetProxy(MakeInternalInput(), Context, Allocator);
	FCompositeTestView View;
	// Material rendering requires a real FViewInfo. Use the renderer's public factory, and keep its
	// owning family alive until after DispatchAndWait executes the graph.
	FSceneViewFamilyContext MaterialViewFamily(FSceneViewFamily::ConstructionValues(
		nullptr, nullptr, FEngineShowFlags(ESFIM_Game)).SetTime(FGameTime()));
	EPixelFormat IntermediateFormat = PF_Unknown;
	bool bSeparateIntermediate = false;
	bool bUsedOverride = false;
	bool bRenderShadersAvailable = false;
	FLinearColor SourceAfter;
	FLinearColor IntermediateAfter;
	FLinearColor FinalAfter;
	bool bReadbackValid[3] = {};
	FRHIGPUTextureReadback SourceReadback(TEXT("DepthMaterial.SourceReadback"));
	FRHIGPUTextureReadback IntermediateReadback(TEXT("DepthMaterial.IntermediateReadback"));
	FRHIGPUTextureReadback FinalReadback(TEXT("DepthMaterial.FinalReadback"));
	const FLinearColor SourceValue(256.5f, 0.25f, 0.5f, 0.75f);
	const FMaterialRenderProxy* MaterialRenderProxy = Material->GetRenderProxy();
	DispatchAndWait(View.Get(), [Proxy, MaterialRenderProxy, VertexShaderType, PixelShaderType, &bRenderShadersAvailable, &MaterialViewFamily, &IntermediateFormat, &bSeparateIntermediate, &bUsedOverride,
		&SourceReadback, &IntermediateReadback, &FinalReadback, SourceValue](FRDGBuilder& GraphBuilder, const FSceneView&)
	{
		const FIntRect Rect(FIntPoint::ZeroValue, GTestViewSize);
		FSceneViewInitOptions ViewOptions;
		ViewOptions.ViewFamily = &MaterialViewFamily;
		ViewOptions.SetViewRectangle(Rect);
		ViewOptions.ViewOrigin = FVector::ZeroVector;
		ViewOptions.ViewRotationMatrix = FMatrix::Identity;
		ViewOptions.ProjectionMatrix = FMatrix::Identity;
		GetRendererModule().CreateAndInitSingleView(GraphBuilder.RHICmdList, &MaterialViewFamily, &ViewOptions);
		FSceneView& InView = *const_cast<FSceneView*>(MaterialViewFamily.Views[0]);
		// This isolated draw bypasses the renderer's usual material-uniform cache update.
		MaterialRenderProxy->UpdateUniformExpressionCacheIfNeeded(GraphBuilder.RHICmdList, InView.GetFeatureLevel());
		const FMaterial* RenderMaterial = MaterialRenderProxy->GetMaterialNoFallback(InView.GetFeatureLevel());
		const FMaterialShaderMap* RenderShaderMap = RenderMaterial ? RenderMaterial->GetRenderingThreadShaderMap() : nullptr;
		bRenderShadersAvailable = RenderShaderMap && RenderShaderMap->GetShader(VertexShaderType).IsValid() && RenderShaderMap->GetShader(PixelShaderType).IsValid();
		FViewUniformShaderParameters ViewParameters;
		const float Width = static_cast<float>(GTestViewSize.X);
		const float Height = static_cast<float>(GTestViewSize.Y);
		ViewParameters.ViewSizeAndInvSize = FVector4f(Width, Height, 1.0f / Width, 1.0f / Height);
		ViewParameters.BufferSizeAndInvSize = ViewParameters.ViewSizeAndInvSize;
		ViewParameters.PreExposure = 4.0f;
		ViewParameters.OneOverPreExposure = 0.25f;
		InView.ViewUniformBuffer = TUniformBufferRef<FViewUniformShaderParameters>::CreateUniformBufferImmediate(ViewParameters, UniformBuffer_SingleFrame);
		FRDGTextureRef Source = GraphBuilder.CreateTexture(FRDGTextureDesc::Create2D(
			GTestViewSize, PF_FloatRGBA, FClearValueBinding::Black,
			TexCreate_RenderTargetable | TexCreate_ShaderResource), TEXT("DepthMaterial.Source"));
		AddClearRenderTargetPass(GraphBuilder, Source, SourceValue);
		FPassInputArray Inputs;
		Inputs.GetInputs().AddDefaulted_GetRef().Texture = FScreenPassTexture(Source);
		FPassContext PassContext;
		PassContext.OutputViewRect = Rect;

		const FPassTexture Intermediate = Proxy->Add(GraphBuilder, InView, Inputs, PassContext);
		IntermediateFormat = Intermediate.Texture.Texture->Desc.Format;
		bSeparateIntermediate = Intermediate.Texture.Texture != Source;

		FRDGTextureRef Target = GraphBuilder.CreateTexture(FRDGTextureDesc::Create2D(
			GTestViewSize, PF_A32B32G32R32F, FClearValueBinding::Black,
			TexCreate_RenderTargetable | TexCreate_ShaderResource), TEXT("DepthMaterial.Output"));
		Inputs.OverrideOutput = FScreenPassRenderTarget(Target, Rect, ERenderTargetLoadAction::ENoAction);
		const FPassTexture Final = Proxy->Add(GraphBuilder, InView, Inputs, PassContext);
		bUsedOverride = Final.Texture.Texture == Target;

		// Keep both material draws alive, not just their source.
		AddEnqueueCopyPass(GraphBuilder, &SourceReadback, Source);
		AddEnqueueCopyPass(GraphBuilder, &IntermediateReadback, Intermediate.Texture.Texture);
		AddEnqueueCopyPass(GraphBuilder, &FinalReadback, Final.Texture.Texture);
	}, [&SourceReadback, &IntermediateReadback, &FinalReadback, &SourceAfter, &IntermediateAfter, &FinalAfter, &bReadbackValid](FRHICommandListImmediate&)
	{
		FRHIGPUTextureReadback* Readbacks[3] = { &SourceReadback, &IntermediateReadback, &FinalReadback };
		FLinearColor* Results[3] = { &SourceAfter, &IntermediateAfter, &FinalAfter };
		for (int32 Index = 0; Index < 3; ++Index)
		{
			int32 RowPitchInPixels = 0;
			const void* Data = Readbacks[Index]->Lock(RowPitchInPixels);
			bReadbackValid[Index] = Data != nullptr;
			if (Data)
			{
				*Results[Index] = Index == 0 ? static_cast<const FFloat16Color*>(Data)->GetFloats() : *static_cast<const FLinearColor*>(Data);
				Readbacks[Index]->Unlock();
			}
		}
	});
	TestEqual(TEXT("Depth material intermediate honors full-float precision"), IntermediateFormat, PF_A32B32G32R32F);
	TestTrue(TEXT("Numeric material shaders are available on the rendering thread"), bRenderShadersAvailable);
	TestTrue(TEXT("Depth material never aliases the shared source"), bSeparateIntermediate);
	TestTrue(TEXT("Final pass writes the requested persistent target"), bUsedOverride);
	if (TestTrue(TEXT("Source readback is available"), bReadbackValid[0]))
	{
		TestTrue(TEXT("Source data survives material processing"), SourceAfter.Equals(SourceValue, 0.001f));
	}
	if (TestTrue(TEXT("Intermediate readback is available"), bReadbackValid[1]))
	{
		TestTrue(FString::Printf(TEXT("Intermediate output %s matches numeric material output %s despite view pre-exposure"), *IntermediateAfter.ToString(), *ExpectedOutput.ToString()), IntermediateAfter.Equals(ExpectedOutput, 0.00001f));
	}
	if (TestTrue(TEXT("Final readback is available"), bReadbackValid[2]))
	{
		TestTrue(FString::Printf(TEXT("Override output %s matches numeric material output %s"), *FinalAfter.ToString(), *ExpectedOutput.ToString()), FinalAfter.Equals(ExpectedOutput, 0.00001f));
	}
	return true;
}

#endif
