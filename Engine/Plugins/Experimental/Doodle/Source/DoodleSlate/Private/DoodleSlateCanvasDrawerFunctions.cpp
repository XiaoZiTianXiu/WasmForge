// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleSlateCanvasDrawerFunctions.h"
#include "Algo/AnyOf.h"
#include "Algo/IsSorted.h"
#include "Async/ParallelFor.h"
#include "BatchedElements.h"
#include "CanvasTypes.h"
#include "CommonRenderResources.h"
#include "DataDrivenShaderPlatformInfo.h"
#include "DoodleSlateEraseMask.h"
#include "DoodleSlateSceneDrawParams.h"
#include "DynamicRHI.h"
#include "Geometry/DoodleGeoScene.h"
#include "GlobalShader.h"
#include "HAL/IConsoleManager.h"
#include "HAL/UnrealMemory.h"
#include "Math/IntVector.h"
#include "Math/Vector2D.h"
#include "Math/Vector4.h"
#include "MeshPassProcessor.h"
#include "Misc/Zip.h"
#include "PipelineStateCache.h"
#include "Primitives/DoodleEraser.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "RHIBufferInitializer.h"
#include "RHICommandList.h"
#include "RHIResourceUtils.h"
#include "RHIStaticStates.h"
#include "RenderGraphBuilder.h"
#include "SceneView.h"
#include "ScreenPass.h"
#include "ShaderParameterStruct.h"
#include "Templates/Tuple.h"
#include "Templates/UniquePtr.h"

DEFINE_GPU_STAT(DoodleCanvas);

namespace UE::Doodle
{
namespace Private
{
namespace
{

bool bSlateElementsDebugWireframe = false;
FAutoConsoleVariableRef CVarSlateElementsDrawWireframe(TEXT("Doodle.Slate.DebugWireframe")
	, bSlateElementsDebugWireframe
	, TEXT("Debug draws a wireframe in the slate canvas instead of the shapes")
	, ECVF_RenderThreadSafe);

int32 SlateElementsMSAAQuality = 2;
FAutoConsoleVariableRef CVarSlateElementsMSAAQuality(TEXT("Doodle.Slate.MSAA.Quality")
	, SlateElementsMSAAQuality
	, TEXT("MSAA sample quality for Doodle Slate Elements. Values can be in the range [0, 3] where 0 disables MSAA and 3 is the highest quality MSAA.")
	, ECVF_RenderThreadSafe);

bool ShouldCompileShader(const FGlobalShaderPermutationParameters& InParameters)
{
	return IsFeatureLevelSupported(InParameters.Platform, ERHIFeatureLevel::SM5)
		&& !IsConsolePlatform(InParameters.Platform)
		&& !IsMobilePlatform(InParameters.Platform);
}

class FDoodleMSAAResolveColorPS : public FGlobalShader
{
public:
	DECLARE_GLOBAL_SHADER(FDoodleMSAAResolveColorPS);
	SHADER_USE_PARAMETER_STRUCT(FDoodleMSAAResolveColorPS, FGlobalShader);

	class FSampleCount : SHADER_PERMUTATION_SPARSE_INT("DOODLE_MSAA_SAMPLE_COUNT", 2, 4, 8);
	class FEraseMask : SHADER_PERMUTATION_BOOL("DOODLE_ERASE_MASK");
	using FPermutationDomain = TShaderPermutationDomain<FSampleCount, FEraseMask>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters,)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2DMS<float4>, ColorTextureMS)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float2>, EraseMaskTexture)
		SHADER_PARAMETER(float, Opacity)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return ShouldCompileShader(Parameters);
	}
};
IMPLEMENT_GLOBAL_SHADER(FDoodleMSAAResolveColorPS, "/Plugin/Doodle/Private/DoodleMSAAResolve.usf", "ResolveColorPS", SF_Pixel);

class FDoodleCompositeColorPS : public FGlobalShader
{
public:
	DECLARE_GLOBAL_SHADER(FDoodleCompositeColorPS);
	SHADER_USE_PARAMETER_STRUCT(FDoodleCompositeColorPS, FGlobalShader);

	class FEraseMask : SHADER_PERMUTATION_BOOL("DOODLE_ERASE_MASK");
	using FPermutationDomain = TShaderPermutationDomain<FEraseMask>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters,)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, ColorTexture)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float2>, EraseMaskTexture)
		SHADER_PARAMETER(float, Opacity)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return ShouldCompileShader(Parameters);
	}
};
IMPLEMENT_GLOBAL_SHADER(FDoodleCompositeColorPS, "/Plugin/Doodle/Private/DoodleMSAAResolve.usf", "CompositeColorPS", SF_Pixel);

class FDoodleMSAAResolveMaskPS : public FGlobalShader
{
public:
	DECLARE_GLOBAL_SHADER(FDoodleMSAAResolveMaskPS);
	SHADER_USE_PARAMETER_STRUCT(FDoodleMSAAResolveMaskPS, FGlobalShader);

	class FSampleCount : SHADER_PERMUTATION_SPARSE_INT("DOODLE_MSAA_SAMPLE_COUNT", 2, 4, 8);
	using FPermutationDomain = TShaderPermutationDomain<FSampleCount>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters,)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2DMS<float>, MaskTextureMS)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return ShouldCompileShader(Parameters);
	}
};
IMPLEMENT_GLOBAL_SHADER(FDoodleMSAAResolveMaskPS, "/Plugin/Doodle/Private/DoodleMSAAResolve.usf", "ResolveMaskPS", SF_Pixel);

BEGIN_SHADER_PARAMETER_STRUCT(FDoodleEraseMaskParameters,)
	SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FEraseMaskPoint>, Points)
	SHADER_PARAMETER(FVector2f, PointScale)
	SHADER_PARAMETER(FVector2f, PointOffset)
	SHADER_PARAMETER(float, RadiusScale)
	SHADER_PARAMETER(FVector2f, InvExtent)
	SHADER_PARAMETER(float, Opacity)
	SHADER_PARAMETER(float, Hardness)
	RENDER_TARGET_BINDING_SLOTS()
END_SHADER_PARAMETER_STRUCT()

class FDoodleEraseMaskVS : public FGlobalShader
{
public:
	DECLARE_GLOBAL_SHADER(FDoodleEraseMaskVS);
	using FParameters = FDoodleEraseMaskParameters;
	SHADER_USE_PARAMETER_STRUCT(FDoodleEraseMaskVS, FGlobalShader);

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return ShouldCompileShader(Parameters);
	}
};
IMPLEMENT_GLOBAL_SHADER(FDoodleEraseMaskVS, "/Plugin/Doodle/Private/DoodleEraseMask.usf", "MainVS", SF_Vertex);

class FDoodleEraseMaskPS : public FGlobalShader
{
public:
	DECLARE_GLOBAL_SHADER(FDoodleEraseMaskPS);
	using FParameters = FDoodleEraseMaskParameters;
	SHADER_USE_PARAMETER_STRUCT(FDoodleEraseMaskPS, FGlobalShader);

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return ShouldCompileShader(Parameters);
	}
};
IMPLEMENT_GLOBAL_SHADER(FDoodleEraseMaskPS, "/Plugin/Doodle/Private/DoodleEraseMask.usf", "MainPS", SF_Pixel);

BEGIN_SHADER_PARAMETER_STRUCT(FDoodleGeometryParameters,)
	SHADER_PARAMETER(FMatrix44f, CanvasTransform)
	SHADER_PARAMETER_SRV(Buffer<float2>, PrimitiveTransforms)
	SHADER_PARAMETER(float, DisplayGamma)
	SHADER_PARAMETER(float, PrimitiveDepthStep)
	SHADER_PARAMETER(uint32, PrimitiveIndexOffset)
	SHADER_PARAMETER(uint32, EraseSampleCount)
	SHADER_PARAMETER(uint32, ErasePrimitiveCount)
	SHADER_PARAMETER(uint32, EraseSoftEnabled)
	SHADER_PARAMETER_SRV(Buffer<float4>, EraseGrids)
	SHADER_PARAMETER_SRV(Buffer<uint4>, EraseGridCells)
	SHADER_PARAMETER_SRV(StructuredBuffer<uint>, EraseCellStarts)
	SHADER_PARAMETER_SRV(StructuredBuffer<uint>, EraseEntries)
	SHADER_PARAMETER_SRV(StructuredBuffer<FErasePoint>, ErasePoints)
	SHADER_PARAMETER_SRV(StructuredBuffer<float2>, EraseStrokes)
	SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float2>, EraseMaskTexture)
	SHADER_PARAMETER_SAMPLER(SamplerState, EraseMaskSampler)
	SHADER_PARAMETER(FVector2f, EraseMaskInvExtent)
	RENDER_TARGET_BINDING_SLOTS()
END_SHADER_PARAMETER_STRUCT()

class FDoodleGeometryVS : public FGlobalShader
{
public:
	DECLARE_GLOBAL_SHADER(FDoodleGeometryVS);
	using FParameters = FDoodleGeometryParameters;
	SHADER_USE_PARAMETER_STRUCT(FDoodleGeometryVS, FGlobalShader);

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return ShouldCompileShader(Parameters);
	}
};
IMPLEMENT_GLOBAL_SHADER(FDoodleGeometryVS, "/Plugin/Doodle/Private/DoodleGeometry.usf", "MainVS", SF_Vertex);

class FDoodleGeometryPS : public FGlobalShader
{
public:
	DECLARE_GLOBAL_SHADER(FDoodleGeometryPS);
	using FParameters = FDoodleGeometryParameters;
	SHADER_USE_PARAMETER_STRUCT(FDoodleGeometryPS, FGlobalShader);

	/** Whether the draw erases its primitives */
	class FErase : SHADER_PERMUTATION_BOOL("DOODLE_ERASE");

	/** Whether the draw ignores the vertex colors for solid white */
	class FSolidColor : SHADER_PERMUTATION_BOOL("DOODLE_SOLID_COLOR");

	/** Whether an erase mask hides parts of the primitives */
	class FEraseMask : SHADER_PERMUTATION_BOOL("DOODLE_ERASE_MASK");

	using FPermutationDomain = TShaderPermutationDomain<FErase, FSolidColor, FEraseMask>;

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return ShouldCompileShader(Parameters);
	}
};
IMPLEMENT_GLOBAL_SHADER(FDoodleGeometryPS, "/Plugin/Doodle/Private/DoodleGeometry.usf", "MainPS", SF_Pixel);

/** Uploads the given array into a typed buffer for shaders to read */
template<typename InElementType>
FShaderResourceViewRHIRef CreateTypedBufferView(FRHICommandListBase& InRHICmdList, const TCHAR* InName, TConstArrayView<InElementType> InElements, EPixelFormat InFormat)
{
	constexpr EBufferUsageFlags BufferUsage = EBufferUsageFlags::Static | EBufferUsageFlags::ShaderResource;

	const FBufferRHIRef Buffer = RHIResourceUtils::CreateVertexBufferFromArray(InRHICmdList, InName, BufferUsage, InElements);

	return InRHICmdList.CreateShaderResourceView(Buffer
		, FRHIViewDesc::CreateBufferSRV()
			.SetType(FRHIViewDesc::EBufferType::Typed)
			.SetFormat(InFormat));
}

/** Uploads the given array into a structured buffer for shaders to read */
template<typename InElementType>
FShaderResourceViewRHIRef CreateStructuredBufferView(FRHICommandListBase& InRHICmdList, const TCHAR* InName, TConstArrayView<InElementType> InElements)
{
	constexpr EBufferUsageFlags BufferUsage = EBufferUsageFlags::StructuredBuffer | EBufferUsageFlags::Static | EBufferUsageFlags::ShaderResource;

	// A buffer can't be empty
	static const InElementType EmptyElement = InElementType();
	const TConstArrayView<InElementType> Elements = InElements.IsEmpty() ? MakeConstArrayView(&EmptyElement, 1) : InElements;

	const FBufferRHIRef Buffer = RHIResourceUtils::CreateBufferFromArray(InRHICmdList, InName, BufferUsage, Elements);

	return InRHICmdList.CreateShaderResourceView(Buffer
		, FRHIViewDesc::CreateBufferSRV()
			.SetType(FRHIViewDesc::EBufferType::Structured)
			.SetStride(sizeof(InElementType)));
}

class FGeometryVertexDeclaration : public FRenderResource
{
public:
	//~ Begin FRenderResource
	virtual void InitRHI(FRHICommandListBase& RHICmdList) override
	{
		FVertexDeclarationElementList Elements;
		Elements.Add(FVertexElement(/*StreamIndex*/0, /*Offset*/0, VET_Float2, /*AttributeIndex*/0, sizeof(FVector2f)));
		Elements.Add(FVertexElement(/*StreamIndex*/1, /*Offset*/0, VET_Float4, /*AttributeIndex*/1, sizeof(FLinearColor)));
		Elements.Add(FVertexElement(/*StreamIndex*/2, /*Offset*/0, VET_UInt, /*AttributeIndex*/2, sizeof(uint32)));
		VertexDeclarationRHI = PipelineStateCache::GetOrCreateVertexDeclaration(Elements);
	}
	virtual void ReleaseRHI() override
	{
		VertexDeclarationRHI.SafeRelease();
	}
	//~ End FRenderResource

	FVertexDeclarationRHIRef VertexDeclarationRHI;
};
TGlobalResource<FGeometryVertexDeclaration> GGeometryVertexDeclaration;

FMatrix44f MakeCanvasTransform(const FSlateSceneDrawParams& InDrawParams)
{
	const FMatrix GeometryToCanvas = FScaleMatrix(InDrawParams.GeometryScale)
		* FTranslationMatrix(FVector(InDrawParams.GeometryOffset.X, InDrawParams.GeometryOffset.Y, 0.f));

	const FMatrix CanvasToClip = FScaleMatrix(InDrawParams.DPIScale)
		* FCanvas::CalcBaseTransform2D(InDrawParams.CanvasRect.Width(), InDrawParams.CanvasRect.Height());

	return FMatrix44f(GeometryToCanvas * CanvasToClip);
}

FVector4f MakeVertexPosition(FVector2f InVertex, const FSlateSceneDrawParams& InDrawParams)
{
	const FVector2f Position = InVertex * InDrawParams.GeometryScale + InDrawParams.GeometryOffset;
	return FVector4f(Position.X, Position.Y, 0.f, 1.f);
}

/** Makes the description of a static vertex buffer holding the given number of elements, filled through an initializer */
template<typename InElementType>
FRHIBufferCreateDesc MakeVertexBufferDesc(const TCHAR* InName, int32 InCount)
{
	return FRHIBufferCreateDesc::CreateVertex<InElementType>(InName, static_cast<uint32>(InCount))
		.AddUsage(EBufferUsageFlags::Static)
		.DetermineInitialState()
		.SetInitActionInitializer();
}

/** Writable buffers of one chunk of a geometry scene, before they are finalized */
struct FChunkBufferInitializers
{
	TRHIBufferInitializer<FVector2f> Positions;
	TRHIBufferInitializer<FLinearColor> Colors;
	TRHIBufferInitializer<uint32> PrimitiveIndices;
	TRHIBufferInitializer<int32> Indices;
};

/** Makes the writable buffers of the given chunk */
TUniquePtr<FChunkBufferInitializers> MakeChunkBufferInitializers(FRHICommandListBase& InRHICmdList, const FGeometrySceneChunk& InChunk)
{
	const FRHIBufferCreateDesc IndicesDesc = FRHIBufferCreateDesc::CreateIndex<int32>(TEXT("DoodleGeometryIndices"), static_cast<uint32>(InChunk.Triangles.Num() * 3))
		.AddUsage(EBufferUsageFlags::Static)
		.DetermineInitialState()
		.SetInitActionInitializer();

	const int32 VertexCount = InChunk.Vertices.Num();
	return MakeUnique<FChunkBufferInitializers>(FChunkBufferInitializers
		{
			.Positions = InRHICmdList.CreateBufferInitializer(MakeVertexBufferDesc<FVector2f>(TEXT("DoodleGeometryPositions"), VertexCount)),
			.Colors = InRHICmdList.CreateBufferInitializer(MakeVertexBufferDesc<FLinearColor>(TEXT("DoodleGeometryColors"), VertexCount)),
			.PrimitiveIndices = InRHICmdList.CreateBufferInitializer(MakeVertexBufferDesc<uint32>(TEXT("DoodleGeometryPrimitiveIndices"), VertexCount)),
			.Indices = InRHICmdList.CreateBufferInitializer(IndicesDesc),
		});
}

/** Writes the given chunk into its writable buffers */
void FillChunkBuffers(FChunkBufferInitializers& InOutInitializers, const FGeometrySceneChunk& InChunk)
{
	const TArrayView<FVector2f> Positions = InOutInitializers.Positions.GetWriteView();
	const TArrayView<FLinearColor> Colors = InOutInitializers.Colors.GetWriteView();
	const TArrayView<uint32> PrimitiveIndices = InOutInitializers.PrimitiveIndices.GetWriteView();
	const TArrayView<int32> Indices = InOutInitializers.Indices.GetWriteView();

	const int32 VertexCount = InChunk.Vertices.Num();
	if (!ensure(Positions.Num() == VertexCount && Colors.Num() == VertexCount && PrimitiveIndices.Num() == VertexCount))
	{
		return;
	}

	FMemory::Memcpy(Positions.GetData(), InChunk.Vertices.GetData(), VertexCount * sizeof(FVector2f));

	for (int32 PrimitiveIndex = 0; PrimitiveIndex < InChunk.Num(); ++PrimitiveIndex)
	{
		const FVertexColors& VertexColors = InChunk.PrimitiveColors[PrimitiveIndex];

		// Clamped, so that bad vertex starts can't write outside the buffers
		const int32 VertexStart = FMath::Clamp(InChunk.PrimitiveVertexStarts[PrimitiveIndex], 0, VertexCount);
		const int32 VertexEnd = InChunk.PrimitiveVertexStarts.IsValidIndex(PrimitiveIndex + 1)
			? FMath::Clamp(InChunk.PrimitiveVertexStarts[PrimitiveIndex + 1], VertexStart, VertexCount)
			: VertexCount;
		const int32 FillVertexStart = InChunk.PrimitiveFillVertexStarts[PrimitiveIndex];

		for (int32 VertexIndex = VertexStart; VertexIndex < VertexEnd; ++VertexIndex)
		{
			Colors[VertexIndex] = VertexIndex < FillVertexStart ? VertexColors.Stroke : VertexColors.Fill;
			PrimitiveIndices[VertexIndex] = static_cast<uint32>(PrimitiveIndex);
		}
	}

	for (int32 TriangleIndex = 0; TriangleIndex < InChunk.Triangles.Num(); ++TriangleIndex)
	{
		const FGeometryPrimitiveMesh::FTriangle& Triangle = InChunk.Triangles[TriangleIndex];
		Indices[TriangleIndex * 3 + 0] = Triangle.A;
		Indices[TriangleIndex * 3 + 1] = Triangle.B;
		Indices[TriangleIndex * 3 + 2] = Triangle.C;
	}
}

/** Creates a depth stencil the size of the target */
FRDGTexture* CreateDepthStencil(FRDGBuilder& InGraphBuilder, FRDGTexture* InTargetTexture, uint16 InSampleCount, const TCHAR* InName)
{
	const FRDGTextureDesc DepthStencilDesc = FRDGTextureDesc::Create2D(InTargetTexture->Desc.Extent
		, PF_DepthStencil
		, FClearValueBinding::DepthZero
		, TexCreate_DepthStencilTargetable
		, /*NumMips*/1
		, InSampleCount);

	return InGraphBuilder.CreateTexture(DepthStencilDesc, InName);
}

} // Anonymous namespace
} // Private

uint16 GetMSAASampleCount()
{
	const uint16 RequestedSampleCount = 1 << FMath::Clamp(Private::SlateElementsMSAAQuality, 0, 3);
	const uint16 PlatformMaxSampleCount = GDynamicRHI ? FMath::Max(GDynamicRHI->RHIGetPlatformTextureMaxSampleCount(), (uint16)1) : 1;
	return FMath::Min(RequestedSampleCount, PlatformMaxSampleCount);
}

bool IsDebugWireframeEnabled()
{
	return Private::bSlateElementsDebugWireframe;
}

FRHIBlendState* GetSceneBlendState()
{
	return TStaticBlendState<CW_RGBA, BO_Add, BF_SourceAlpha, BF_InverseSourceAlpha, BO_Add, BF_One, BF_InverseSourceAlpha>::GetRHI();
}

FRHIDepthStencilState* GetPrimitiveDepthStencilState()
{
	constexpr bool bEnableDepthWrite = true;
	return TStaticDepthStencilState<bEnableDepthWrite, CF_Greater>::GetRHI();
}

FRDGTexture* CreateSceneColor(FRDGBuilder& InGraphBuilder, FRDGTexture* InOutputTexture, uint16 InSampleCount)
{
	const FRDGTextureDesc SceneColorDesc = FRDGTextureDesc::Create2D(InOutputTexture->Desc.Extent
		, PF_FloatRGBA
		, FClearValueBinding::Transparent
		, TexCreate_RenderTargetable | TexCreate_ShaderResource
		, /*NumMips*/1
		, InSampleCount);

	FRDGTexture* const SceneColor = InGraphBuilder.CreateTexture(SceneColorDesc, InSampleCount > 1 ? TEXT("DoodleColorMS") : TEXT("DoodleColor"));

	FRDGTextureClearInfo ClearInfo;
	ClearInfo.ClearColor = FLinearColor::Transparent;
	AddClearRenderTargetPass(InGraphBuilder, SceneColor, ClearInfo);

	return SceneColor;
}

FSceneView* CreateProxySceneView(FRDGBuilder& InGraphBuilder, const FSlateSceneDrawParams& InDrawParams)
{
	const FIntRect CanvasRect = InDrawParams.CanvasRect;
	const FIntRect ProxyViewRect(0, 0, CanvasRect.Width(), CanvasRect.Height());
	const FMatrix ViewProjection = FScaleMatrix(InDrawParams.DPIScale) * FCanvas::CalcBaseTransform2D(CanvasRect.Width(), CanvasRect.Height());
	return InGraphBuilder.AllocObject<FSceneView>(FBatchedElements::CreateProxySceneView(ViewProjection, ProxyViewRect, GMaxRHIShaderPlatform));
}

FRDGTexture* CreateMSAACoverageStencil(FRDGBuilder& InGraphBuilder, FRDGTexture* InTargetTexture, uint16 InMSAASampleCount)
{
	return InMSAASampleCount > 1
		? Private::CreateDepthStencil(InGraphBuilder, InTargetTexture, InMSAASampleCount, TEXT("DoodleMSAACoverageStencil"))
		: nullptr;
}

FRDGTexture* CreatePrimitiveDepth(FRDGBuilder& InGraphBuilder, FRDGTexture* InTargetTexture, uint16 InSampleCount)
{
	return Private::CreateDepthStencil(InGraphBuilder, InTargetTexture, InSampleCount, TEXT("DoodlePrimitiveDepth"));
}

void AddBatchedElementsPass_RenderThread(FRDGBuilder& InGraphBuilder
	, FRDGEventName&& InPassName
	, FBatchedElements* InBatchedElements
	, FRDGTexture* InTargetTexture
	, const FMeshPassProcessorRenderState& InRenderState
	, const FSceneView* InView
	, const FSlateSceneDrawParams& InDrawParams
	, float InDisplayGamma)
{
	FRenderTargetParameters* const PassParams = InGraphBuilder.AllocParameters<FRenderTargetParameters>();
	PassParams->RenderTargets[0] = FRenderTargetBinding(InTargetTexture, ERenderTargetLoadAction::ELoad);

	InGraphBuilder.AddPass(MoveTemp(InPassName), PassParams, ERDGPassFlags::Raster,
		[InBatchedElements, InView, InRenderState, CanvasRect = InDrawParams.CanvasRect, ClippingRect = InDrawParams.ClippingRect, InDisplayGamma](FRDGAsyncTask, FRHICommandList& RHICmdList)
		{
			RHICmdList.SetViewport(CanvasRect.Min.X, CanvasRect.Min.Y, 0.f, CanvasRect.Max.X, CanvasRect.Max.Y, 1.f);
			RHICmdList.SetScissorRect(/*bEnable*/true, ClippingRect.Min.X, ClippingRect.Min.Y, ClippingRect.Max.X, ClippingRect.Max.Y);

			// FBatchedElements takes the inverse of the display gamma
			InBatchedElements->Draw(RHICmdList, InRenderState, *InView, /*bHitTesting*/false, 1.f / InDisplayGamma);
		});
}

void AddMSAACompositePass_RenderThread(FRDGBuilder& InGraphBuilder, FRDGTexture* InSceneColorMSAA, FRDGTexture* InOutputTexture, const FSlateSceneDrawParams& InDrawParams, float InOpacity, FRDGTexture* InEraseMask)
{
	Private::FDoodleMSAAResolveColorPS::FPermutationDomain PermutationVector;
	PermutationVector.Set<Private::FDoodleMSAAResolveColorPS::FSampleCount>(InSceneColorMSAA->Desc.NumSamples);
	PermutationVector.Set<Private::FDoodleMSAAResolveColorPS::FEraseMask>(InEraseMask != nullptr);

	FGlobalShaderMap* const GlobalShaderMap = GetGlobalShaderMap(GMaxRHIShaderPlatform);

	TShaderMapRef<FScreenPassVS> VertexShader(GlobalShaderMap);
	TShaderMapRef<Private::FDoodleMSAAResolveColorPS> PixelShader(GlobalShaderMap, PermutationVector);

	Private::FDoodleMSAAResolveColorPS::FParameters* const Parameters = InGraphBuilder.AllocParameters<Private::FDoodleMSAAResolveColorPS::FParameters>();
	Parameters->ColorTextureMS = InSceneColorMSAA;
	Parameters->EraseMaskTexture = InEraseMask;
	Parameters->Opacity = InOpacity;
	Parameters->RenderTargets[0] = FRenderTargetBinding(InOutputTexture, ERenderTargetLoadAction::ELoad);

	const FScreenPassTextureViewport InputViewport(InSceneColorMSAA->Desc.Extent, InDrawParams.ClippingRect);
	const FScreenPassTextureViewport OutputViewport(InOutputTexture->Desc.Extent, InDrawParams.ClippingRect);

	FRHIBlendState* const PremultipliedAlpha = TStaticBlendState<CW_RGBA, BO_Add, BF_One, BF_InverseSourceAlpha, BO_Add, BF_One, BF_InverseSourceAlpha>::GetRHI();

	AddDrawScreenPass(InGraphBuilder
		, RDG_EVENT_NAME("DoodleMSAAComposite")
		, FScreenPassViewInfo()
		, OutputViewport
		, InputViewport
		, VertexShader
		, PixelShader
		, PremultipliedAlpha
		, Parameters);
}

void AddCompositePass_RenderThread(FRDGBuilder& InGraphBuilder, FRDGTexture* InSceneColor, FRDGTexture* InOutputTexture, const FSlateSceneDrawParams& InDrawParams, float InOpacity, FRDGTexture* InEraseMask)
{
	Private::FDoodleCompositeColorPS::FPermutationDomain PermutationVector;
	PermutationVector.Set<Private::FDoodleCompositeColorPS::FEraseMask>(InEraseMask != nullptr);

	FGlobalShaderMap* const GlobalShaderMap = GetGlobalShaderMap(GMaxRHIShaderPlatform);

	TShaderMapRef<FScreenPassVS> VertexShader(GlobalShaderMap);
	TShaderMapRef<Private::FDoodleCompositeColorPS> PixelShader(GlobalShaderMap, PermutationVector);

	Private::FDoodleCompositeColorPS::FParameters* const Parameters = InGraphBuilder.AllocParameters<Private::FDoodleCompositeColorPS::FParameters>();
	Parameters->ColorTexture = InSceneColor;
	Parameters->EraseMaskTexture = InEraseMask;
	Parameters->Opacity = InOpacity;
	Parameters->RenderTargets[0] = FRenderTargetBinding(InOutputTexture, ERenderTargetLoadAction::ELoad);

	const FScreenPassTextureViewport InputViewport(InSceneColor->Desc.Extent, InDrawParams.ClippingRect);
	const FScreenPassTextureViewport OutputViewport(InOutputTexture->Desc.Extent, InDrawParams.ClippingRect);

	FRHIBlendState* const PremultipliedAlpha = TStaticBlendState<CW_RGBA, BO_Add, BF_One, BF_InverseSourceAlpha, BO_Add, BF_One, BF_InverseSourceAlpha>::GetRHI();

	AddDrawScreenPass(InGraphBuilder
		, RDG_EVENT_NAME("DoodleComposite")
		, FScreenPassViewInfo()
		, OutputViewport
		, InputViewport
		, VertexShader
		, PixelShader
		, PremultipliedAlpha
		, Parameters);
}

FRDGTexture* AddMSAAMaskResolvePass_RenderThread(FRDGBuilder& InGraphBuilder, FRDGTexture* InMaskMSAA, const FSlateSceneDrawParams& InDrawParams)
{
	const FRDGTextureDesc ResolveDesc = FRDGTextureDesc::Create2D(InMaskMSAA->Desc.Extent
		, InMaskMSAA->Desc.Format
		, FClearValueBinding::Black
		, TexCreate_RenderTargetable | TexCreate_ShaderResource);

	FRDGTexture* const MaskResolve = InGraphBuilder.CreateTexture(ResolveDesc, TEXT("DoodleSelectionMaskResolve"));
	AddClearRenderTargetPass(InGraphBuilder, MaskResolve);

	Private::FDoodleMSAAResolveMaskPS::FPermutationDomain PermutationVector;
	PermutationVector.Set<Private::FDoodleMSAAResolveMaskPS::FSampleCount>(InMaskMSAA->Desc.NumSamples);

	FGlobalShaderMap* const GlobalShaderMap = GetGlobalShaderMap(GMaxRHIShaderPlatform);

	TShaderMapRef<FScreenPassVS> VertexShader(GlobalShaderMap);
	TShaderMapRef<Private::FDoodleMSAAResolveMaskPS> PixelShader(GlobalShaderMap, PermutationVector);

	Private::FDoodleMSAAResolveMaskPS::FParameters* const Parameters = InGraphBuilder.AllocParameters<Private::FDoodleMSAAResolveMaskPS::FParameters>();
	Parameters->MaskTextureMS = InMaskMSAA;
	Parameters->RenderTargets[0] = FRenderTargetBinding(MaskResolve, ERenderTargetLoadAction::ELoad);

	const FScreenPassTextureViewport InputViewport(InMaskMSAA->Desc.Extent, InDrawParams.ClippingRect);
	const FScreenPassTextureViewport OutputViewport(ResolveDesc.Extent, InDrawParams.ClippingRect);

	AddDrawScreenPass(InGraphBuilder
		, RDG_EVENT_NAME("DoodleSelectionMaskMSAAResolve")
		, FScreenPassViewInfo()
		, OutputViewport
		, InputViewport
		, VertexShader
		, PixelShader
		, TStaticBlendState<>::GetRHI()
		, Parameters);

	return MaskResolve;
}

void AddEraseMaskPass_RenderThread(FRDGBuilder& InGraphBuilder, FRDGTexture* InMaskTexture, TConstArrayView<FSlateEraseMaskPoint> InPath, const FSlateEraseMaskPlacement& InPlacement, const FEraserStyle& InStyle)
{
	if (InPath.IsEmpty())
	{
		return;
	}

	static_assert(sizeof(FSlateEraseMaskPoint) == 3 * sizeof(float), "FSlateEraseMaskPoint has to be laid out as DoodleEraseMask.usf reads it");

	FRDGBuffer* const PointBuffer = CreateStructuredBuffer(InGraphBuilder
		, TEXT("DoodleEraseMaskPoints")
		, sizeof(FSlateEraseMaskPoint)
		, InPath.Num()
		, InPath.GetData()
		, InPath.NumBytes());

	const FIntPoint Extent = InMaskTexture->Desc.Extent;

	FGlobalShaderMap* const GlobalShaderMap = GetGlobalShaderMap(GMaxRHIShaderPlatform);

	const TShaderMapRef<Private::FDoodleEraseMaskVS> VertexShader(GlobalShaderMap);
	const TShaderMapRef<Private::FDoodleEraseMaskPS> PixelShader(GlobalShaderMap);

	Private::FDoodleEraseMaskParameters* const PassParams = InGraphBuilder.AllocParameters<Private::FDoodleEraseMaskParameters>();
	PassParams->Points = InGraphBuilder.CreateSRV(PointBuffer);
	PassParams->PointScale = InPlacement.PointScale;
	PassParams->PointOffset = InPlacement.PointOffset;
	PassParams->RadiusScale = InPlacement.RadiusScale;
	PassParams->InvExtent = FVector2f::UnitVector / FVector2f(Extent);
	PassParams->Opacity = InStyle.Tip.Opacity;
	PassParams->Hardness = InStyle.Tip.Hardness;
	PassParams->RenderTargets[0] = FRenderTargetBinding(InMaskTexture, ERenderTargetLoadAction::EClear);

	const uint32 PointCount = static_cast<uint32>(InPath.Num());

	InGraphBuilder.AddPass(RDG_EVENT_NAME("DoodleEraseMask"), PassParams, ERDGPassFlags::Raster,
		[PassParams, VertexShader, PixelShader, Extent, PointCount](FRDGAsyncTask, FRHICommandList& RHICmdList)
		{
			RHICmdList.SetViewport(0.f, 0.f, 0.f, static_cast<float>(Extent.X), static_cast<float>(Extent.Y), 1.f);

			FGraphicsPipelineStateInitializer PSOInit;
			RHICmdList.ApplyCachedRenderTargets(PSOInit);

			// Where segments overlap, the smallest value wins in both channels. Red keeps the distance to the closest edge, and green keeps the most faded value.
			PSOInit.BlendState = TStaticBlendState<CW_RG, BO_Min, BF_One, BF_One>::GetRHI();
			PSOInit.DepthStencilState = TStaticDepthStencilState</*DepthWrite*/false, CF_Always>::GetRHI();
			PSOInit.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
			PSOInit.PrimitiveType = PT_TriangleList;
			PSOInit.BoundShaderState.VertexDeclarationRHI = GEmptyVertexDeclaration.VertexDeclarationRHI;
			PSOInit.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
			PSOInit.BoundShaderState.PixelShaderRHI  = PixelShader.GetPixelShader();

			SetGraphicsPipelineState(RHICmdList, PSOInit, /*StencilRef*/0);

			SetShaderParameters(RHICmdList, VertexShader, VertexShader.GetVertexShader(), *PassParams);
			SetShaderParameters(RHICmdList, PixelShader, PixelShader.GetPixelShader(), *PassParams);

			// Two triangles around the segment that ends at each point
			RHICmdList.DrawPrimitive(/*BaseVertexIndex*/0, /*NumPrimitives*/2, /*NumInstances*/PointCount);
		});
}

void AddPrimitivesWireframe_RenderThread(FBatchedElements* InBatchedElements, const FGeometryScene& InGeometryScene, TConstArrayView<FTransform2f> InPrimitiveTransforms, const FSlateSceneDrawParams& InDrawParams)
{
	InBatchedElements->AddReserveLines(InGeometryScene.TriangleCount * 3); // 3 lines per triangle

	constexpr FLinearColor WireframeColor(0.5f, 0.5f, 0.5f, 1.f);

	for (int32 ChunkIndex = 0; ChunkIndex < InGeometryScene.Chunks.Num(); ++ChunkIndex)
	{
		const FGeometrySceneChunk& Chunk = *InGeometryScene.Chunks[ChunkIndex];
		const int32 PrimitiveStart = InGeometryScene.ChunkPrimitiveStarts[ChunkIndex];

		for (int32 ChunkPrimitiveIndex = 0; ChunkPrimitiveIndex < Chunk.Num(); ++ChunkPrimitiveIndex)
		{
			if (!InPrimitiveTransforms.IsValidIndex(PrimitiveStart + ChunkPrimitiveIndex))
			{
				return;
			}

			const FTransform2f& Transform = InPrimitiveTransforms[PrimitiveStart + ChunkPrimitiveIndex];

			auto GetPoint = [&InDrawParams, &Chunk, &Transform](int32 InIndex)
				{
					const FVector4f Position = Private::MakeVertexPosition(Transform.TransformPoint(Chunk.Vertices[InIndex]), InDrawParams);
					return FVector(Position.X, Position.Y, 0.f);
				};

			for (const FGeometryPrimitiveMesh::FTriangle& Triangle : Chunk.GetPrimitiveTriangles(ChunkPrimitiveIndex))
			{
				InBatchedElements->AddLine(GetPoint(Triangle.A), GetPoint(Triangle.B), WireframeColor, FHitProxyId());
				InBatchedElements->AddLine(GetPoint(Triangle.B), GetPoint(Triangle.C), WireframeColor, FHitProxyId());
				InBatchedElements->AddLine(GetPoint(Triangle.C), GetPoint(Triangle.A), WireframeColor, FHitProxyId());
			}
		}
	}
}

TArray<FGeometryChunkBuffers> CreateGeometryChunkBuffers(FRHICommandListBase& InRHICmdList, TConstArrayView<const FGeometrySceneChunk*> InChunks)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UE::Doodle::CreateGeometryChunkBuffers);

	// The command list makes and finalizes the buffers on this thread. Only writing into them runs on other threads.
	TArray<TUniquePtr<Private::FChunkBufferInitializers>> Initializers;
	Initializers.Reserve(InChunks.Num());
	for (const FGeometrySceneChunk* Chunk : InChunks)
	{
		TUniquePtr<Private::FChunkBufferInitializers>& ChunkInitializers = Initializers.AddDefaulted_GetRef();
		if (Chunk && !Chunk->Triangles.IsEmpty())
		{
			ChunkInitializers = Private::MakeChunkBufferInitializers(InRHICmdList, *Chunk);
		}
	}

	// Chunks differ a lot in size, so the work is unbalanced
	ParallelFor(TEXT("UE::Doodle::CreateGeometryChunkBuffers"), InChunks.Num(), /*MinBatchSize*/1,
		[&Initializers, &InChunks](int32 InChunkIndex)
		{
			if (Initializers[InChunkIndex])
			{
				Private::FillChunkBuffers(*Initializers[InChunkIndex], *InChunks[InChunkIndex]);
			}
		}
		, EParallelForFlags::Unbalanced);

	TArray<FGeometryChunkBuffers> Buffers;
	Buffers.SetNum(InChunks.Num());
	for (int32 ChunkIndex = 0; ChunkIndex < InChunks.Num(); ++ChunkIndex)
	{
		if (Private::FChunkBufferInitializers* const ChunkInitializers = Initializers[ChunkIndex].Get())
		{
			FGeometryChunkBuffers& ChunkBuffers = Buffers[ChunkIndex];
			ChunkBuffers.Positions = ChunkInitializers->Positions.Finalize();
			ChunkBuffers.Colors = ChunkInitializers->Colors.Finalize();
			ChunkBuffers.PrimitiveIndices = ChunkInitializers->PrimitiveIndices.Finalize();
			ChunkBuffers.Indices = ChunkInitializers->Indices.Finalize();
			ChunkBuffers.NumVertices = static_cast<uint32>(InChunks[ChunkIndex]->Vertices.Num());
		}
	}
	return Buffers;
}

FGeometryEraseBuffers CreateGeometryEraseBuffers(FRHICommandListBase& InRHICmdList, const FGeometrySceneErase& InGeometryErase)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UE::Doodle::CreateGeometryEraseBuffers);

	const TConstArrayView<TSharedPtr<const FGeometryPrimitiveErase>> Primitives = InGeometryErase.Primitives;
	int32 CellStartCount = 0;
	int32 EntryCount = 0;
	int32 PointCount = 0;
	int32 StrokeCount = 0;
	for (const TSharedPtr<const FGeometryPrimitiveErase>& Erase : Primitives)
	{
		if (Erase.IsValid())
		{
			CellStartCount += Erase->CellStarts.Num();
			EntryCount += Erase->Entries.Num();
			PointCount += Erase->Points.Num();
			StrokeCount += Erase->Strokes.Num();
		}
	}

	// Without erase data, nothing is erased
	if (CellStartCount == 0)
	{
		return {};
	}

	// The layout must match DoodleErase.ush. Each primitive has its grid, where its data starts, its size in cells and its flags.
	static_assert(sizeof(FGeometryErasePoint) == 4 * sizeof(float), "DoodleErase.ush reads FGeometryErasePoint as three floats and a stroke index");
	constexpr int32 MaxGridSize = 0xFFF;
	constexpr uint32 GridHeightShift = 12;
	constexpr uint32 GridTestsCoverage = 1u << 24;
	constexpr uint32 GridSoft = 1u << 25;

	// Flags in the cell starts and entries that let the shaders skip work
	constexpr uint32 CellSoft = 1u << 29;
	constexpr uint32 CellFullOpacity = 1u << 30;
	constexpr uint32 EntryHard = 1u << 30;
	constexpr uint32 EntryPartialOpacity = 1u << 31;

	TArray<FVector4f> Grids;
	TArray<FUintVector4> GridCells;
	TArray<uint32> CellStarts;
	TArray<uint32> Entries;
	TArray<FGeometryErasePoint> Points;
	TArray<FVector2f> Strokes;

	Grids.Reserve(Primitives.Num());
	GridCells.Reserve(Primitives.Num());
	CellStarts.Reserve(CellStartCount);
	Entries.Reserve(EntryCount);
	Points.Reserve(PointCount);
	Strokes.Reserve(StrokeCount);

	for (int32 PrimitiveIndex = 0; PrimitiveIndex < Primitives.Num(); ++PrimitiveIndex)
	{
		const FGeometryPrimitiveErase* const Erase = Primitives[PrimitiveIndex].Get();
		if (!Erase || !ensureMsgf(Erase->Width <= MaxGridSize && Erase->Height <= MaxGridSize, TEXT("Erase grid of %d by %d cells is too large to upload"), Erase->Width, Erase->Height))
		{
			Grids.Add(FVector4f::Zero());
			GridCells.Add(FUintVector4(0u, 0u, 0u, 0u));
			continue;
		}

		// Only geometry with erased parts needs the test at each sample
		const EGeometryEraseState PrimitiveState = InGeometryErase.PrimitiveEraseStates.IsValidIndex(PrimitiveIndex)
			? InGeometryErase.PrimitiveEraseStates[PrimitiveIndex]
			: EGeometryEraseState::Any;

		// Only strokes at full opacity and erased cells hide samples
		const bool bHasFullOpacityStroke = Algo::AnyOf(Erase->Strokes,
			[](const FEraserTip& InStroke)
			{
				return InStroke.Opacity >= 1.f;
			});

		// A stroke is dropped once all the cells it reaches are erased, so the erased cells are checked too
		const bool bHasErasedCell = Algo::AnyOf(Erase->CellStarts,
			[](uint32 InCellStart)
			{
				return (InCellStart & FGeometryPrimitiveErase::ErasedCell) != 0;
			});

		// Only soft and partial strokes fade the geometry
		const bool bHasSoft = Algo::AnyOf(Erase->Strokes,
			[](const FEraserTip& InStroke)
			{
				return !InStroke.IsHard();
			});

		const bool bCanHideSamples = bHasFullOpacityStroke || bHasErasedCell;

		uint32 Flags = 0;
		if (PrimitiveState != EGeometryEraseState::Shown && bCanHideSamples)
		{
			Flags |= GridTestsCoverage;
		}

		if (bHasSoft)
		{
			Flags |= GridSoft;
		}

		Grids.Emplace(Erase->Origin.X, Erase->Origin.Y, 1.f / Erase->CellSize, 0.f);

		// The low 12 bits of w hold the width in cells. The next 12 bits hold the height. The grid flags are above them.
		GridCells.Emplace(CellStarts.Num(), Entries.Num(), Points.Num(), static_cast<uint32>(Erase->Width) | (static_cast<uint32>(Erase->Height) << GridHeightShift) | Flags);

		// Cell starts and entries count from the primitive's own first entry and point, so they are copied as they are. Flags are added that say what their strokes do.
		auto GetEntryFlags =
			[Erase, EntryPartialOpacity, EntryHard](int32 InEntry)
			{
				const FEraserTip& Stroke = Erase->Strokes[Erase->Points[InEntry].Stroke];

				uint32 EntryFlags = 0;
				if (Stroke.Opacity < 1.f)
				{
					EntryFlags |= EntryPartialOpacity;
				}

				if (Stroke.IsHard())
				{
					EntryFlags |= EntryHard;
				}
				return EntryFlags;
			};

		const int32 CellCount = Erase->Width * Erase->Height;
		for (int32 CellIndex = 0; CellIndex < CellCount; ++CellIndex)
		{
			uint32 CellFlags = 0;
			for (const int32 Entry : Erase->GetCellEntries(CellIndex))
			{
				const uint32 EntryFlags = GetEntryFlags(Entry);
				if ((EntryFlags & EntryPartialOpacity) == 0)
				{
					CellFlags |= CellFullOpacity;
				}

				if ((EntryFlags & EntryHard) == 0)
				{
					CellFlags |= CellSoft;
				}
			}
			CellStarts.Add(Erase->CellStarts[CellIndex] | CellFlags);
		}
		CellStarts.Add(Erase->CellStarts[CellCount]);

		for (const int32 Entry : Erase->Entries)
		{
			Entries.Add(static_cast<uint32>(Entry) | GetEntryFlags(Entry));
		}

		// The points' stroke indices count from the primitive's first stroke. They are changed to count from the first stroke in the buffer.
		const int32 FirstStroke = Strokes.Num();
		for (const FGeometryErasePoint& Point : Erase->Points)
		{
			Points.Add_GetRef(Point).Stroke += FirstStroke;
		}
		for (const FEraserTip& Stroke : Erase->Strokes)
		{
			Strokes.Emplace(Stroke.Opacity, Stroke.Hardness);
		}
	}

	FGeometryEraseBuffers Buffers;
	Buffers.Grids = Private::CreateTypedBufferView(InRHICmdList, TEXT("DoodleEraseGrids"), MakeConstArrayView(Grids), PF_A32B32G32R32F);
	Buffers.GridCells = Private::CreateTypedBufferView(InRHICmdList, TEXT("DoodleEraseGridCells"), MakeConstArrayView(GridCells), PF_R32G32B32A32_UINT);
	Buffers.CellStarts = Private::CreateStructuredBufferView(InRHICmdList, TEXT("DoodleEraseCellStarts"), MakeConstArrayView(CellStarts));
	Buffers.Entries = Private::CreateStructuredBufferView(InRHICmdList, TEXT("DoodleEraseEntries"), MakeConstArrayView(Entries));
	Buffers.Points = Private::CreateStructuredBufferView(InRHICmdList, TEXT("DoodleErasePoints"), MakeConstArrayView(Points));
	Buffers.Strokes = Private::CreateStructuredBufferView(InRHICmdList, TEXT("DoodleEraseStrokes"), MakeConstArrayView(Strokes));
	Buffers.PrimitiveCount = static_cast<uint32>(Primitives.Num());
	return Buffers;
}

FShaderResourceViewRHIRef CreatePrimitiveTransformsBuffer(FRHICommandListBase& InRHICmdList, TConstArrayView<FTransform2f> InPrimitiveTransforms)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UE::Doodle::CreatePrimitiveTransformsBuffer);

	if (InPrimitiveTransforms.IsEmpty())
	{
		return {};
	}

	// Laid out as DoodleGeometry.usf reads PrimitiveTransforms, which only has a translation per primitive
	TArray<FVector2f> PackedTransforms;
	PackedTransforms.Reserve(InPrimitiveTransforms.Num());

	for (const FTransform2f& Transform : InPrimitiveTransforms)
	{
		ensureMsgf(Transform.GetMatrix().IsIdentity(), TEXT("Doodle primitive transforms are uploaded as translations only. Upload their matrix too, and read it in DoodleGeometry.usf."));
		PackedTransforms.Emplace(Transform.GetTranslation());
	}

	const FBufferRHIRef Buffer = RHIResourceUtils::CreateVertexBufferFromArray(InRHICmdList
		, TEXT("DoodlePrimitiveTransforms")
		, EBufferUsageFlags::Static | EBufferUsageFlags::ShaderResource
		, MakeConstArrayView(PackedTransforms));

	return InRHICmdList.CreateShaderResourceView(Buffer
		, FRHIViewDesc::CreateBufferSRV()
			.SetType(FRHIViewDesc::EBufferType::Typed)
			.SetFormat(PF_G32R32F));
}

TConstArrayView<FGeometryIndexRange> MakeSceneIndexRanges(FRDGBuilder& InGraphBuilder, const FGeometryScene& InGeometryScene)
{
	if (InGeometryScene.TriangleCount <= 0)
	{
		return {};
	}

	FGeometryIndexRange* const Ranges = InGraphBuilder.AllocPODArray<FGeometryIndexRange>(InGeometryScene.Chunks.Num());
	int32 RangeCount = 0;

	for (int32 ChunkIndex = 0; ChunkIndex < InGeometryScene.Chunks.Num(); ++ChunkIndex)
	{
		const int32 TriangleCount = InGeometryScene.Chunks[ChunkIndex]->Triangles.Num();
		if (TriangleCount > 0)
		{
			Ranges[RangeCount++] = FGeometryIndexRange
				{
					.Chunk = ChunkIndex,
					.PrimitiveIndexOffset = static_cast<uint32>(InGeometryScene.ChunkPrimitiveStarts[ChunkIndex]),
					.StartIndex = 0,
					.NumPrimitives = static_cast<uint32>(TriangleCount),
				};
		}
	}

	return TConstArrayView<FGeometryIndexRange>(Ranges, RangeCount);
}

TConstArrayView<FGeometryIndexRange> MakePrimitiveIndexRanges(FRDGBuilder& InGraphBuilder, const FGeometryScene& InGeometryScene, TConstArrayView<int32> InPrimitiveIndices)
{
	if (InPrimitiveIndices.IsEmpty())
	{
		return {};
	}

	// Sorted, so drawing by depth works and neighbors merge into one range
	TArray<int32> SortedIndices(InPrimitiveIndices);
	SortedIndices.Sort();

	FGeometryIndexRange* const Ranges = InGraphBuilder.AllocPODArray<FGeometryIndexRange>(SortedIndices.Num());
	int32 RangeCount = 0;

	for (const int32 PrimitiveIndex : SortedIndices)
	{
		const int32 ChunkIndex = InGeometryScene.FindChunk(PrimitiveIndex);
		if (ChunkIndex == INDEX_NONE)
		{
			continue;
		}

		const FGeometrySceneChunk& Chunk = *InGeometryScene.Chunks[ChunkIndex];
		const int32 ChunkPrimitiveIndex = PrimitiveIndex - InGeometryScene.ChunkPrimitiveStarts[ChunkIndex];
		const int32 TriangleCount = Chunk.GetPrimitiveTriangles(ChunkPrimitiveIndex).Num();
		if (TriangleCount <= 0)
		{
			continue;
		}

		const uint32 StartIndex = static_cast<uint32>(Chunk.PrimitiveTriangleStarts[ChunkPrimitiveIndex]) * 3;

		// Primitives next to each other in a chunk have their triangles next to each other, so they draw as one range
		if (RangeCount > 0)
		{
			FGeometryIndexRange& LastRange = Ranges[RangeCount - 1];
			if (LastRange.Chunk == ChunkIndex && LastRange.StartIndex + LastRange.NumPrimitives * 3 == StartIndex)
			{
				LastRange.NumPrimitives += static_cast<uint32>(TriangleCount);
				continue;
			}
		}

		Ranges[RangeCount++] = FGeometryIndexRange
			{
				.Chunk = ChunkIndex,
				.PrimitiveIndexOffset = static_cast<uint32>(InGeometryScene.ChunkPrimitiveStarts[ChunkIndex]),
				.StartIndex = StartIndex,
				.NumPrimitives = static_cast<uint32>(TriangleCount),
			};
	}

	return TConstArrayView<FGeometryIndexRange>(Ranges, RangeCount);
}

void AddGeometryPass_RenderThread(FRDGBuilder& InGraphBuilder
	, FRDGEventName&& InPassName
	, const FGeometryDraw& InDraw
	, FRDGTexture* InTargetTexture
	, FRDGTexture* InDepthStencilTexture
	, const FGeometryRenderState& InRenderState
	, const FSlateSceneDrawParams& InDrawParams
	, float InDisplayGamma)
{
	if (!InDraw.ChunkBuffers.IsValid() || InDraw.ChunkBuffers->IsEmpty() || !InDraw.PrimitiveTransforms.IsValid() || InDraw.Ranges.IsEmpty())
	{
		return;
	}

	const bool bWritesPrimitiveDepth = InRenderState.DepthPrimitiveCount > 0;
	ensureMsgf(!bWritesPrimitiveDepth || InDepthStencilTexture, TEXT("Doodle geometry pass ordering primitives by depth has no depth target bound"));

	const bool bRangesInOrder = Algo::IsSortedBy(InDraw.Ranges,
		[](const FGeometryIndexRange& InRange)
		{
			return MakeTuple(InRange.Chunk, InRange.StartIndex);
		});
	ensureMsgf(!bWritesPrimitiveDepth || bRangesInOrder, TEXT("Doodle geometry pass ordering primitives by depth has to draw its ranges in order"));

	constexpr int32 MaxDepthPrimitiveCount = 1 << 22;
	ensureMsgf(InRenderState.DepthPrimitiveCount < MaxDepthPrimitiveCount, TEXT("Doodle geometry pass orders by depth. There are %d, more than the %d a float can tell apart"), InRenderState.DepthPrimitiveCount, MaxDepthPrimitiveCount);

	FGlobalShaderMap* const GlobalShaderMap = GetGlobalShaderMap(GMaxRHIShaderPlatform);

	Private::FDoodleGeometryPS::FPermutationDomain PixelShaderPermutation;
	PixelShaderPermutation.Set<Private::FDoodleGeometryPS::FErase>(InDraw.EraseBuffers.IsValid());
	PixelShaderPermutation.Set<Private::FDoodleGeometryPS::FSolidColor>(InDraw.bSolidColor);
	PixelShaderPermutation.Set<Private::FDoodleGeometryPS::FEraseMask>(InDraw.EraseMask != nullptr);

	const TShaderMapRef<Private::FDoodleGeometryVS> VertexShader(GlobalShaderMap);
	const TShaderMapRef<Private::FDoodleGeometryPS> PixelShader(GlobalShaderMap, PixelShaderPermutation);

	Private::FDoodleGeometryParameters* const PassParams = InGraphBuilder.AllocParameters<Private::FDoodleGeometryParameters>();
	PassParams->CanvasTransform = Private::MakeCanvasTransform(InDrawParams);
	PassParams->PrimitiveTransforms = InDraw.PrimitiveTransforms.GetReference();
	PassParams->DisplayGamma = InDisplayGamma;
	PassParams->PrimitiveDepthStep = bWritesPrimitiveDepth ? 1.f / static_cast<float>(InRenderState.DepthPrimitiveCount + 1) : 0.f;
	PassParams->RenderTargets[0] = FRenderTargetBinding(InTargetTexture, ERenderTargetLoadAction::ELoad);

	// Null for draws without erase data, whose pixel shader permutation doesn't read them
	const FGeometryEraseBuffers& EraseBuffers = InDraw.EraseBuffers;
	PassParams->EraseSampleCount = InTargetTexture->Desc.NumSamples;
	PassParams->ErasePrimitiveCount = EraseBuffers.PrimitiveCount;
	PassParams->EraseGrids = EraseBuffers.Grids.GetReference();
	PassParams->EraseGridCells = EraseBuffers.GridCells.GetReference();
	PassParams->EraseCellStarts = EraseBuffers.CellStarts.GetReference();
	PassParams->EraseEntries = EraseBuffers.Entries.GetReference();
	PassParams->ErasePoints = EraseBuffers.Points.GetReference();
	PassParams->EraseStrokes = EraseBuffers.Strokes.GetReference();
	PassParams->EraseSoftEnabled = InDraw.bSoftErase ? 1u : 0u;

	// Null for draws without an erase mask, whose pixel shader permutation doesn't read it
	PassParams->EraseMaskTexture = InDraw.EraseMask;
	PassParams->EraseMaskSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp>::GetRHI();
	PassParams->EraseMaskInvExtent = InDraw.EraseMask ? FVector2f::UnitVector / FVector2f(InDraw.EraseMask->Desc.Extent) : FVector2f::ZeroVector;

	if (InDepthStencilTexture)
	{
		// The primitive depths only order the primitives of this pass
		PassParams->RenderTargets.DepthStencil = FDepthStencilBinding(InDepthStencilTexture
			, bWritesPrimitiveDepth ? ERenderTargetLoadAction::EClear : ERenderTargetLoadAction::ENoAction
			, bWritesPrimitiveDepth ? ERenderTargetLoadAction::ENoAction : ERenderTargetLoadAction::EClear
			, bWritesPrimitiveDepth ? FExclusiveDepthStencil::DepthWrite_StencilNop : FExclusiveDepthStencil::DepthNop_StencilWrite);
	}

	InGraphBuilder.AddPass(MoveTemp(InPassName), PassParams, ERDGPassFlags::Raster,
		[PassParams, VertexShader, PixelShader, InDraw, InRenderState, CanvasRect = InDrawParams.CanvasRect, ClippingRect = InDrawParams.ClippingRect](FRDGAsyncTask, FRHICommandList& RHICmdList)
		{
			RHICmdList.SetViewport(CanvasRect.Min.X, CanvasRect.Min.Y, 0.f, CanvasRect.Max.X, CanvasRect.Max.Y, 1.f);
			RHICmdList.SetScissorRect(/*bEnable*/true, ClippingRect.Min.X, ClippingRect.Min.Y, ClippingRect.Max.X, ClippingRect.Max.Y);

			FGraphicsPipelineStateInitializer PSOInit;
			RHICmdList.ApplyCachedRenderTargets(PSOInit);
			PSOInit.BlendState = InRenderState.BlendState;
			PSOInit.DepthStencilState = InRenderState.DepthStencilState;
			PSOInit.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
			PSOInit.PrimitiveType = PT_TriangleList;
			PSOInit.BoundShaderState.VertexDeclarationRHI = Private::GGeometryVertexDeclaration.VertexDeclarationRHI;
			PSOInit.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
			PSOInit.BoundShaderState.PixelShaderRHI  = PixelShader.GetPixelShader();

			SetGraphicsPipelineState(RHICmdList, PSOInit, /*StencilRef*/0);

			SetShaderParameters(RHICmdList, PixelShader, PixelShader.GetPixelShader(), *PassParams);

			// Each chunk has buffers of its own, and its vertices hold the index of their primitive in the chunk
			Private::FDoodleGeometryParameters ChunkParams = *PassParams;
			int32 CurrentChunk = INDEX_NONE;

			const TArray<FGeometryChunkBuffers>& ChunkBuffers = *InDraw.ChunkBuffers;
			for (const FGeometryIndexRange& Range : InDraw.Ranges)
			{
				if (!ChunkBuffers.IsValidIndex(Range.Chunk) || !ChunkBuffers[Range.Chunk].IsValid())
				{
					continue;
				}

				const FGeometryChunkBuffers& Buffers = ChunkBuffers[Range.Chunk];
				if (Range.Chunk != CurrentChunk)
				{
					CurrentChunk = Range.Chunk;
					ChunkParams.PrimitiveIndexOffset = Range.PrimitiveIndexOffset;
					SetShaderParameters(RHICmdList, VertexShader, VertexShader.GetVertexShader(), ChunkParams);

					RHICmdList.SetStreamSource(/*StreamIndex*/0, Buffers.Positions, /*Offset*/0);
					RHICmdList.SetStreamSource(/*StreamIndex*/1, Buffers.Colors, /*Offset*/0);
					RHICmdList.SetStreamSource(/*StreamIndex*/2, Buffers.PrimitiveIndices, /*Offset*/0);
				}

				RHICmdList.DrawIndexedPrimitive(Buffers.Indices
					, /*BaseVertexIndex*/0
					, /*FirstInstance*/0
					, Buffers.NumVertices
					, Range.StartIndex
					, Range.NumPrimitives
					, /*NumInstances*/1);
			}
		});
}

} // UE::Doodle
