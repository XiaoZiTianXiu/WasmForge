// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PCGTextureReadback.h"

#include "PCGComputeModule.h"

#include "GlobalShader.h"
#include "PixelShaderUtils.h"
#include "RHIGPUReadback.h"
#include "RHIStaticStates.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "Async/Async.h"

#define LOCTEXT_NAMESPACE "PCGCompute"

class FPCGTextureReadbackPS : public FGlobalShader
{
public:
	DECLARE_GLOBAL_SHADER(FPCGTextureReadbackPS);
	SHADER_USE_PARAMETER_STRUCT(FPCGTextureReadbackPS, FGlobalShader);

	class FArraySource : SHADER_PERMUTATION_BOOL("ARRAY_SOURCE");
	using FPermutationDomain = TShaderPermutationDomain<FArraySource>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D, SourceTexture)
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2DArray, SourceTextureArray)
		SHADER_PARAMETER_SAMPLER(SamplerState, SourceSampler)
		SHADER_PARAMETER(FVector2f, SourceDimensions)
		SHADER_PARAMETER(int32, SourceTextureIndex)
		SHADER_PARAMETER(FUintVector2, DestCellOffset)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()
};

IMPLEMENT_GLOBAL_SHADER(FPCGTextureReadbackPS, "/PCGComputeShaders/PCGTextureReadback.usf", "PCGTextureReadbackPS", SF_Pixel);

FIntPoint FPCGTextureReadbackInterface::GetAtlasGridDimensions(int32 NumSlices)
{
	const int32 SafeSlices = FMath::Max(1, NumSlices);
	const int32 Cols = FMath::CeilToInt(FMath::Sqrt((float)SafeSlices)); // SafeSlices >= 1, so Cols >= 1.
	return FIntPoint(Cols, FMath::DivideAndRoundUp(SafeSlices, Cols));
}

void FPCGTextureReadbackInterface::Dispatch_RenderThread(FRHICommandListImmediate& RHICmdList, const FPCGTextureReadbackDispatchParams& Params, const TFunction<void(void* OutBuffer, int32 ReadbackWidth, int32 ReadbackHeight)>& AsyncCallback)
{
	LLM_SCOPE_BYTAG(PCGCompute);
	check(Params.SourceTexture && Params.SourceSampler);

	const bool bIsTextureArray = Params.SourceTexture->GetDesc().Dimension == ETextureDimension::Texture2DArray;

	// Clamp NumSlices to the array bounds so we don't sample missing slices or over-size the staging texture.
	int32 NumSlices = 1;
	if (bIsTextureArray)
	{
		const int32 ArraySize = (int32)Params.SourceTexture->GetDesc().ArraySize;
		const int32 FirstSlice = (int32)Params.SourceTextureIndex;

		if (FirstSlice < 0 || FirstSlice >= ArraySize)
		{
			// Nothing valid to read; fail via the callback so callers run their readback-failed path.
			UE_LOGF(LogPCGCompute, Error, "PCGTextureReadback: first slice %d out of range for a %d-slice array; aborting.", FirstSlice, ArraySize);
			AsyncCallback(nullptr, 0, 0);
			return;
		}

		const int32 RequestedSlices = FMath::Max(1, (int32)Params.NumSlices);
		const int32 AvailableSlices = ArraySize - FirstSlice;
		NumSlices = FMath::Min(RequestedSlices, AvailableSlices);

		if (RequestedSlices > AvailableSlices)
		{
			UE_LOGF(LogPCGCompute, Warning, "PCGTextureReadback: requested %d slices, only %d available; clamping to %d.", RequestedSlices, AvailableSlices, NumSlices);
		}
	}
	else if (Params.NumSlices > 1)
	{
		// A multi-slice request only makes sense for a texture array; a plain 2D texture has one image.
		UE_LOGF(LogPCGCompute, Warning, "PCGTextureReadback: NumSlices=%u requested for a non-array texture; reading a single slice.", Params.NumSlices);
	}

	// Atlas the slices into a roughly-square Cols x Rows grid so we spend both texture dimensions, not just one tall strip. The single FRHIGPUTextureReadback / Lock path is preserved.
	const FIntPoint AtlasGrid = FPCGTextureReadbackInterface::GetAtlasGridDimensions(NumSlices);
	const FIntPoint AtlasResolution = Params.SourceDimensions * AtlasGrid;
	if (AtlasResolution.X > (int32)GetMax2DTextureDimension() || AtlasResolution.Y > (int32)GetMax2DTextureDimension())
	{
		// Over-sized 2D texture would fail to create; bail via null callback so callers run their readback-failed path.
		UE_LOGF(LogPCGCompute, Error, "PCGTextureReadback: atlas %dx%d exceeds max 2D dimension %u; aborting.", AtlasResolution.X, AtlasResolution.Y, GetMax2DTextureDimension());
		AsyncCallback(nullptr, 0, 0);
		return;
	}

	TUniquePtr<FRHIGPUTextureReadback> GPUTextureReadback = MakeUnique<FRHIGPUTextureReadback>(TEXT("PCGTextureReadbackCopy"));

	{
		FRDGBuilder GraphBuilder(RHICmdList);

		FRDGTextureRef SourceRDG = RegisterExternalTexture(GraphBuilder, Params.SourceTexture, TEXT("PCGTextureReadback.Source"));

		const FRDGTextureDesc TargetDesc = FRDGTextureDesc::Create2D(
			AtlasResolution,
			Params.OutputFormat,
			FClearValueBinding::None,
			ETextureCreateFlags::RenderTargetable | ETextureCreateFlags::ShaderResource | ETextureCreateFlags::NoTiling);
		FRDGTextureRef TargetRDG = GraphBuilder.CreateTexture(TargetDesc, TEXT("PCGTextureReadback.Target"));

		// Each slice draws into its own sub-rect of this single 2D atlas surface, so clear the whole target up front and load-preserve per slice.
		AddClearRenderTargetPass(GraphBuilder, TargetRDG, FLinearColor::Black);

		const FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(GMaxRHIShaderPlatform);

		FPCGTextureReadbackPS::FPermutationDomain PermutationVector;
		PermutationVector.Set<FPCGTextureReadbackPS::FArraySource>(bIsTextureArray);
		TShaderMapRef<FPCGTextureReadbackPS> PixelShader(ShaderMap, PermutationVector);

		// Bind the full source SRV once; the slice is selected in-shader. Avoids creating a single-slice SRV view, which is unsupported on OpenGL.
		FRDGTextureSRVRef SourceSRV = GraphBuilder.CreateSRV(FRDGTextureSRVDesc::Create(SourceRDG));

		const int32 Cols = AtlasGrid.X;

		for (int32 Slice = 0; Slice < NumSlices; ++Slice)
		{
			const int32 CellOriginX = (Slice % Cols) * Params.SourceDimensions.X;
			const int32 CellOriginY = (Slice / Cols) * Params.SourceDimensions.Y;

			FPCGTextureReadbackPS::FParameters* PassParameters = GraphBuilder.AllocParameters<FPCGTextureReadbackPS::FParameters>();
			PassParameters->SourceSampler = Params.SourceSampler;
			PassParameters->SourceDimensions = FVector2f((float)Params.SourceDimensions.X, (float)Params.SourceDimensions.Y);
			PassParameters->DestCellOffset = FUintVector2((uint32)CellOriginX, (uint32)CellOriginY);
			PassParameters->RenderTargets[0] = FRenderTargetBinding(TargetRDG, ERenderTargetLoadAction::ELoad);

			if (bIsTextureArray)
			{
				PassParameters->SourceTextureArray = SourceSRV;
				PassParameters->SourceTextureIndex = (int32)Params.SourceTextureIndex + Slice;
			}
			else
			{
				PassParameters->SourceTexture = SourceSRV;
				PassParameters->SourceTextureIndex = -1;
			}

			const FIntRect ViewRect(CellOriginX, CellOriginY, CellOriginX + Params.SourceDimensions.X, CellOriginY + Params.SourceDimensions.Y);

			FPixelShaderUtils::AddFullscreenPass(GraphBuilder, ShaderMap,
				RDG_EVENT_NAME("PCGTextureReadback (Slice %d)", Slice),
				PixelShader, PassParameters, ViewRect);
		}

		AddEnqueueCopyPass(GraphBuilder, GPUTextureReadback.Get(), TargetRDG);

		GraphBuilder.Execute();
	}

	auto ExecuteAsync = [](auto&& RunnerFunc) -> void
	{
		if (IsInActualRenderingThread())
		{
			AsyncTask(ENamedThreads::ActualRenderingThread, [RunnerFunc]()
			{
				RunnerFunc(RunnerFunc);
			});
		}
		else
		{
			// In specific cases (Server, -onethread, etc) the RenderingThread is actually the same as the GameThread.
			// When this happens we want to avoid calling AsyncTask which could put us in a infinite task execution loop.
			// Instead delay to GameThread with ExecuteOnGameThread.
			ExecuteOnGameThread(UE_SOURCE_LOCATION, [RunnerFunc]()
			{
				RunnerFunc(RunnerFunc);
			});
		}
	};

	auto RunnerFunc = [GPUTextureReadBackPtr = GPUTextureReadback.Release(), AsyncCallback, ExecuteAsync](auto&& RunnerFunc) -> void
	{
		LLM_SCOPE_BYTAG(PCGCompute);

		if (GPUTextureReadBackPtr->IsReady())
		{
			// NOTE: Lock() returns the row pitch in pixels as ReadbackWidth, which may be larger than the source texture width due to GPU alignment (e.g. D3D12 256-byte row pitch).
			// Call sites must capture SourceDimensions and use ReadbackWidth only as a row stride when unpacking the buffer.
			// See PCGTextureData and PCGSaveTextureToAsset for examples.
			int32 ReadbackWidth = 0, ReadbackHeight = 0;
			void* OutBuffer = GPUTextureReadBackPtr->Lock(ReadbackWidth, &ReadbackHeight);

			AsyncCallback(OutBuffer, ReadbackWidth, ReadbackHeight);

			GPUTextureReadBackPtr->Unlock();
			delete GPUTextureReadBackPtr;
		}
		else
		{
			ExecuteAsync(RunnerFunc);
		}
	};

	ExecuteAsync(RunnerFunc);
}

void FPCGTextureReadbackInterface::Dispatch_GameThread(const FPCGTextureReadbackDispatchParams& Params, const TFunction<void(void* OutBuffer, int32 ReadbackWidth, int32 ReadbackHeight)>& AsyncCallback)
{
	ENQUEUE_RENDER_COMMAND(SceneDrawCompletion)(
		[Params, AsyncCallback](FRHICommandListImmediate& RHICmdList)
		{
			Dispatch_RenderThread(RHICmdList, Params, AsyncCallback);
		});
}

void FPCGTextureReadbackInterface::Dispatch(const FPCGTextureReadbackDispatchParams& Params, const TFunction<void(void* OutBuffer, int32 ReadbackWidth, int32 ReadbackHeight)>& AsyncCallback)
{
	if (IsInRenderingThread())
	{
		Dispatch_RenderThread(FRHICommandListImmediate::Get(), Params, AsyncCallback);
	}
	else
	{
		Dispatch_GameThread(Params, AsyncCallback);
	}
}

#undef LOCTEXT_NAMESPACE
