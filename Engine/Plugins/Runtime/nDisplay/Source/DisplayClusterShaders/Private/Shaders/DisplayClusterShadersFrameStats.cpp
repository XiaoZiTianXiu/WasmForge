// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Shaders/DisplayClusterShadersFrameStats.h"

#include "GlobalShader.h"
#include "PixelFormat.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RHIStaticStates.h"
#include "SceneView.h"
#include "ScreenPass.h"
#include "ShaderParameterStruct.h"
#include "SystemTextures.h"

#include "PostProcess/PostProcessMaterialInputs.h"


namespace UE::DisplayClusterShaders::Private
{
	static const FString FrameStatsShadersPath = TEXT("/Plugin/nDisplay/Private/FrameStats.usf");

	/**
	 * Size of the offscreen render target that holds a single instance of the stats text.
	 * The compositing pass wraps this texture over the entire output, so the stats show up as a repeating pattern.
	 */
	static const FIntPoint FrameStatsTextureSize(128, 64);

	/**
	 * Returns the mini-font atlas that the stats shader uses to rasterize characters.
	 * It may not be initialized (or available at all) on some platforms, in which case a dummy texture is returned
	 * so that the shader still gets a valid binding and simply renders no glyphs.
	 *
	 * Note: this duplicates ::GetMiniFontTexture() from ScreenPass.h, which is not exported from the Renderer module.
	 * The name differs on purpose, to keep it out of the overload set of the global one.
	 */
	static FRHITexture* GetDisplayClusterMiniFontTexture()
	{
		return GSystemTextures.AsciiTexture ? GSystemTextures.AsciiTexture->GetRHI() : GSystemTextures.WhiteDummy->GetRHI();
	}

	///////////////////////////////////////////////////////////////////////////////////
	// Frame stats text
	// Rasterizes the timecode and the frame number into the small offscreen render target.
	BEGIN_SHADER_PARAMETER_STRUCT(FDisplayClusterFrameStatsShaderParameters, )
		SHADER_PARAMETER_TEXTURE(Texture2D, MiniFontTexture)
		SHADER_PARAMETER(uint32, FrameCount)
		SHADER_PARAMETER(uint32, Timecode)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	class FDisplayClusterFrameStatsShader : public FGlobalShader
	{
	public:
		DECLARE_GLOBAL_SHADER(FDisplayClusterFrameStatsShader);
		SHADER_USE_PARAMETER_STRUCT(FDisplayClusterFrameStatsShader, FGlobalShader);

		using FParameters = FDisplayClusterFrameStatsShaderParameters;
	};

	IMPLEMENT_SHADER_TYPE(, FDisplayClusterFrameStatsShader, *FrameStatsShadersPath, TEXT("MainPS"), SF_Pixel);


	///////////////////////////////////////////////////////////////////////////////////
	// Frame stats output
	// Copies the scene color to the output and blends the tiled frame stats texture on top of it.
	BEGIN_SHADER_PARAMETER_STRUCT(FDisplayClusterFrameStatsOutputShaderParameters, )
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, InputTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, InputTextureSampler)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, FrameStatsTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, FrameStatsTextureSampler)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	class FDisplayClusterFrameStatsOutputShader : public FGlobalShader
	{
	public:
		DECLARE_GLOBAL_SHADER(FDisplayClusterFrameStatsOutputShader);
		SHADER_USE_PARAMETER_STRUCT(FDisplayClusterFrameStatsOutputShader, FGlobalShader);

		using FParameters = FDisplayClusterFrameStatsOutputShaderParameters;
	};

	IMPLEMENT_SHADER_TYPE(, FDisplayClusterFrameStatsOutputShader, *FrameStatsShadersPath, TEXT("MainOutputPS"), SF_Pixel);
}

//////////////////////////////////////////////////////////////////////////////////////////////
// FDisplayClusterShadersFrameStats
//////////////////////////////////////////////////////////////////////////////////////////////
FScreenPassTexture FDisplayClusterShadersFrameStats::PostProcessPassAfterTonemap_RenderThread(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs, uint32 EncodedTimecode)
{
	using namespace UE::DisplayClusterShaders::Private;

	const FScreenPassTexture SceneColor = FScreenPassTexture::CopyFromSlice(GraphBuilder, Inputs.GetInput(EPostProcessMaterialInput::SceneColor));
	check(SceneColor.IsValid());

	FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(View.GetShaderPlatform());
	TShaderMapRef<FScreenPassVS> VertexShader(ShaderMap);

	FRDGTextureDesc TextureFrameStatsDesc = FRDGTextureDesc::Create2D(FrameStatsTextureSize, PF_R8G8B8A8, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_RenderTargetable);
	FRDGTexture* TextureFrameStats = GraphBuilder.CreateTexture(TextureFrameStatsDesc, TEXT("DisplayCluster.FrameStatsRT"));

	// Render frame stats to a small render target to minimize shader costs
	// Note: As a further optimization, this could be renderered once per view family.
	if (VertexShader.IsValid())
	{
		// Always check if shaders are available on the current platform and hardware

		const FScreenPassTextureViewport Viewport(TextureFrameStats);
		FRenderTargetBinding FrameStatsRenderTargetBinding(TextureFrameStats, ERenderTargetLoadAction::EClear);

		TShaderMapRef<FDisplayClusterFrameStatsShader> FrameStatsPixelShader(ShaderMap);
		FDisplayClusterFrameStatsShaderParameters* Parameters = GraphBuilder.AllocParameters<FDisplayClusterFrameStatsShaderParameters>();
		Parameters->MiniFontTexture = GetDisplayClusterMiniFontTexture();
		Parameters->RenderTargets[0] = FrameStatsRenderTargetBinding;
		Parameters->FrameCount = View.Family->FrameCounter; // Copy of GFrameCounter
		Parameters->Timecode = EncodedTimecode;

		AddDrawScreenPass(GraphBuilder, RDG_EVENT_NAME("DisplayClusterViewportFrameStatsPass"), View, Viewport, Viewport, VertexShader, FrameStatsPixelShader, Parameters);
	}

	FScreenPassRenderTarget Output = Inputs.OverrideOutput;
	if (!Output.IsValid())
	{
		Output = FScreenPassRenderTarget::CreateFromInput(GraphBuilder, SceneColor, View.GetOverwriteLoadAction(), TEXT("DisplayCluster.FrameStatsOutput"));
	}

	TShaderMapRef<FDisplayClusterFrameStatsOutputShader> OutputPixelShader(ShaderMap);
	if (!VertexShader.IsValid() || !OutputPixelShader.IsValid())
	{
		// Always check if shaders are available on the current platform and hardware
		return Output;
	}

	// Render output composited with frame stats texture
	{
		const FScreenPassTextureViewport InputViewport(SceneColor);
		const FScreenPassTextureViewport OutputViewport(Output);

		FDisplayClusterFrameStatsOutputShaderParameters* Parameters = GraphBuilder.AllocParameters<FDisplayClusterFrameStatsOutputShaderParameters>();
		Parameters->InputTexture = SceneColor.Texture;
		Parameters->InputTextureSampler = TStaticSamplerState<>::GetRHI();
		Parameters->FrameStatsTexture = TextureFrameStats;
		Parameters->FrameStatsTextureSampler = TStaticSamplerState<SF_Point, AM_Wrap, AM_Wrap>::GetRHI();
		Parameters->RenderTargets[0] = Output.GetRenderTargetBinding();

		AddDrawScreenPass(GraphBuilder, RDG_EVENT_NAME("DisplayClusterViewportFrameStatsOutputPass"), View, OutputViewport, InputViewport, VertexShader, OutputPixelShader, Parameters);
	}

	return Output;
}
