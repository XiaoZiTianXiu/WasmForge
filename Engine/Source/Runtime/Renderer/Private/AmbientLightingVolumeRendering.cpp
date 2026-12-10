// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AmbientLightingVolumeRendering.h"
#include "ScenePrivate.h"
#include "RendererUtils.h"
#include "ScreenPass.h"
#include "PixelShaderUtils.h"
#include "AmbientLightingVolumeSceneProxy.h"
#include "Engine/Engine.h"
#include "CanvasTypes.h"


// The runtime ON/OFF toggle
static TAutoConsoleVariable<bool> CVarAmbientLightingVolume(
	TEXT("r.AmbientLightingVolume"), 1,
	TEXT("Project settings enabling the rendering of Ambient Lighting Volumes."),
	ECVF_RenderThreadSafe);

// The project setting (disable runtime and shader code)
static TAutoConsoleVariable<bool> CVarSupportAmbientLightingVolumes(
	TEXT("r.SupportAmbientLightingVolumes"),
	1,
	TEXT("Enables ambient lighting volume rendering and shader code."),
	ECVF_ReadOnly | ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarAmbientLightingVolumeTilePixelSize(
	TEXT("r.AmbientLightingVolume.TilePixelSize"), 128,
	TEXT("Tile size on screen in pixel at which we cull the ambient lighting volumes."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarAmbientLightingVolumeTileMaxInstanceCount(
	TEXT("r.AmbientLightingVolume.TileMaxInstanceCount"), 32,
	TEXT("Maximum number of ambient lighting volumes to account for per view (and per tile for consistency)."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarAmbientLightingVolumeTileCullingUseAsync(
	TEXT("r.AmbientLightingVolume.TileCullingUseAsync"), 1,
	TEXT("Enables running the ambient lighting volume culling process on the async compute pipe."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarAmbientLightingVolumeTileDebug(
	TEXT("r.AmbientLightingVolume.TileDebug"), 0,
	TEXT("Debug the ambient lighting volume tiled rendering data complexity. 1: show per tile ALV count as color ; 2: same as one but also show the effect of pixel discard/clipping."),
	ECVF_RenderThreadSafe);


static uint32 GetAmbientLightingVolumeTilePixelSize()
{
	return FMath::Max(8u, FMath::Min(512u, (uint32)CVarAmbientLightingVolumeTilePixelSize.GetValueOnRenderThread()));
}

static bool GetAmbientLightingVolumeTileCullingUseAsync()
{
	return GSupportsEfficientAsyncCompute && CVarAmbientLightingVolumeTileCullingUseAsync.GetValueOnRenderThread() > 0;
}

static uint32 GetAmbientLightingVolumeTileMaxInstanceCount()
{
	// We do not allow more than 255 instances since culled indices might be stored as u8 values.
	return FMath::Max(1u, FMath::Min(255u, (uint32)CVarAmbientLightingVolumeTileMaxInstanceCount.GetValueOnRenderThread()));
}

static int32 GetAmbientLightingVolumeTileDebugMode(const FEngineShowFlags& EngineShowFlags)
{
	return EngineShowFlags.VisualizeAmbientLightingVolumes ? 2 : FMath::Clamp(CVarAmbientLightingVolumeTileDebug.GetValueOnRenderThread(), 0, 2);
}


bool ProjectSupportsAmbientLightingVolumes()
{
	static bool bSupportsAmbientLightingVolumes = CVarSupportAmbientLightingVolumes.GetValueOnAnyThread();
	return bSupportsAmbientLightingVolumes;
}

bool ShouldRenderAmbientLightingVolume(const FScene* Scene, const FSceneViewFamily& SceneViewFamily)
{
	if (Scene && Scene->HasAnyAmbientLightingVolume() && !SceneViewFamily.UseDebugViewPS())
	{
		return ProjectSupportsAmbientLightingVolumes() && CVarAmbientLightingVolume.GetValueOnRenderThread();
	}
	return false;
}

bool ShouldRenderAmbientLightingVolumeVisualizationPass(const FScene* Scene, const FSceneViewFamily& SceneViewFamily)
{
	if (ShouldRenderAmbientLightingVolume(Scene, SceneViewFamily)
		&& !SceneViewFamily.EngineShowFlags.VisualizeAmbientLightingVolumes)	// When this is set, the debug is rendered using the post process chain.
	{
		const FEngineShowFlags& EngineShowFlags = SceneViewFamily.EngineShowFlags;
		return GetAmbientLightingVolumeTileDebugMode(EngineShowFlags) > 0;
	}
	return false;
}

DECLARE_GPU_STAT(AmbientLightingVolumes);

static const uint32 SizeOfUintVec4_ALV = sizeof(FUintVector4);
static const uint32 UintVec4CountInAmbientLightingVolumeGPUInstanceData = sizeof(FAmbientLightingVolumeGPUInstanceData) / SizeOfUintVec4_ALV;

void SetDummyAmbientLightingVolumeForView(FRDGBuilder& GraphBuilder, FViewInfo& View)
{
	// The size of the structure must be a multiple of FUintVector4.
	static_assert(sizeof(FAmbientLightingVolumeGPUInstanceData) == UintVec4CountInAmbientLightingVolumeGPUInstanceData * SizeOfUintVec4_ALV);

	View.AmbientLightingVolumeViewData.GPUInstanceCount = 0;

	static FAmbientLightingVolumeGPUInstanceData DummyData;
	View.AmbientLightingVolumeViewData.GPUInstanceDataBuffer = CreateVertexBuffer(GraphBuilder, TEXT("DUMMYAmbientLightingVolumeGPUInstanceDataBuffer"),
		FRDGBufferDesc::CreateBufferDesc(SizeOfUintVec4_ALV, UintVec4CountInAmbientLightingVolumeGPUInstanceData), &DummyData, sizeof(FAmbientLightingVolumeGPUInstanceData) * 1, ERDGInitialDataFlags::NoCopy);
	View.AmbientLightingVolumeViewData.GPUInstanceDataBufferSRV = GraphBuilder.CreateSRV(View.AmbientLightingVolumeViewData.GPUInstanceDataBuffer, PF_A32B32G32R32F);

	static FVector4f DummyCullingData(EForceInit::ForceInitToZero);
	View.AmbientLightingVolumeViewData.GPUInstanceCullingDataBuffer = CreateVertexBuffer(GraphBuilder, TEXT("DUMMYAmbientLightingVolumeGPUInstanceCullingDataBuffer"),
		FRDGBufferDesc::CreateBufferDesc(sizeof(FVector4f), 1), &DummyCullingData, sizeof(FVector4f) * 1, ERDGInitialDataFlags::NoCopy);
	View.AmbientLightingVolumeViewData.GPUInstanceCullingDataBufferSRV = GraphBuilder.CreateSRV(View.AmbientLightingVolumeViewData.GPUInstanceCullingDataBuffer, PF_A32B32G32R32F);

	View.AmbientLightingVolumeViewData.TileDataTextureArray		= GSystemTextures.GetZeroUIntArrayDummy(GraphBuilder);
	View.AmbientLightingVolumeViewData.TileDataTextureArraySRV	= GraphBuilder.CreateSRV(View.AmbientLightingVolumeViewData.TileDataTextureArray);
	View.AmbientLightingVolumeViewData.TileDataTextureArrayUAV	= nullptr;

	View.AmbientLightingVolumeViewData.UniformParametersStruct.AmbientLightingVolumeCommon.AmbientLightingVolumeTileDataTextureResolution = FUintVector2(1, 1);
	View.AmbientLightingVolumeViewData.UniformParametersStruct.AmbientLightingVolumeCommon.AmbientLightingVolumeInstanceCount = View.AmbientLightingVolumeViewData.GPUInstanceCount;
	View.AmbientLightingVolumeViewData.UniformParametersStruct.AmbientLightingVolumeCommon.AmbientLightingVolumeTilePixelSize = GetAmbientLightingVolumeTilePixelSize();
	View.AmbientLightingVolumeViewData.UniformParametersStruct.AmbientLightingVolumeCommon.AmbientLightingVolumeInstances = View.AmbientLightingVolumeViewData.GPUInstanceDataBufferSRV;
	View.AmbientLightingVolumeViewData.UniformParametersStruct.AmbientLightingVolumeTileDataTexture = View.AmbientLightingVolumeViewData.TileDataTextureArraySRV;
	View.AmbientLightingVolumeViewData.UniformBuffer = GraphBuilder.CreateUniformBuffer(&View.AmbientLightingVolumeViewData.UniformParametersStruct);
}

void SetDummyAmbientLightingVolumeForViews(FRDGBuilder& GraphBuilder, TArray<FViewInfo>& Views)
{
	for (FViewInfo& View : Views)
	{
		SetDummyAmbientLightingVolumeForView(GraphBuilder, View);
	}
}

void SetDummyAmbientLightingVolumeForViews(FRDGBuilder& GraphBuilder, TArray<FViewInfo*>& Views)
{
	for (FViewInfo* View : Views)
	{
		SetDummyAmbientLightingVolumeForView(GraphBuilder, *View);
	}
}


/*=============================================================================
	FScene functions
=============================================================================*/

void FScene::AddAmbientLightingVolume(class FAmbientLightingVolumeSceneProxy* VolumeProxy)
{
	check(VolumeProxy);
	FScene* Scene = this;

	if (!ProjectSupportsAmbientLightingVolumes())
	{
		return; // Skip adding anything to skip later culling, rendering, etc.
	}

	ENQUEUE_RENDER_COMMAND(FAddAmbientLightingVolumeCommand)(
		[Scene, VolumeProxy](FRHICommandListImmediate& RHICmdList)
		{
			check(!Scene->AmbientLightingVolumes.Contains(VolumeProxy));
			Scene->AmbientLightingVolumes.Push(VolumeProxy);
		});
}

void FScene::RemoveAmbientLightingVolume(class FAmbientLightingVolumeSceneProxy* VolumeProxy)
{
	check(VolumeProxy);
	FScene* Scene = this;

	if (!ProjectSupportsAmbientLightingVolumes())
	{
		return;
	}

	ENQUEUE_RENDER_COMMAND(FRemoveAmbientLightingVolumeCommand)(
		[Scene, VolumeProxy](FRHICommandListImmediate& RHICmdList)
		{
			Scene->AmbientLightingVolumes.RemoveSingle(VolumeProxy);
		});
}

bool FScene::HasAnyAmbientLightingVolume() const
{
	return AmbientLightingVolumes.Num() > 0;
}


/*=============================================================================
	Ambient lighting volume tiled culling
=============================================================================*/

class FAmbientLightingVolumeTiledCullingCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FAmbientLightingVolumeTiledCullingCS);
	SHADER_USE_PARAMETER_STRUCT(FAmbientLightingVolumeTiledCullingCS, FGlobalShader);

public:
	const static uint32 GroupSize = 8;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER_STRUCT(FAmbientLightingVolumeCommonParameters, ALV)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2DArray<uint>, AmbientLightingVolumeTileDataTextureUAV)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<float4>, AmbientLightingVolumeCullingDataBuffer)
		SHADER_PARAMETER(FVector4f, LeftPlane)
		SHADER_PARAMETER(FVector4f, RightPlane)
		SHADER_PARAMETER(FVector4f, TopPlane)
		SHADER_PARAMETER(FVector4f, BottomPlane)
		SHADER_PARAMETER(FVector4f, NearPlane)
		SHADER_PARAMETER(FVector2f, ViewToTileSpaceRatio)
	END_SHADER_PARAMETER_STRUCT()

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE"), GroupSize);
	}
};
IMPLEMENT_GLOBAL_SHADER(FAmbientLightingVolumeTiledCullingCS, "/Engine/Private/AmbientLightingVolumes/AmbientLightingVolumeTiledCulling.usf", "AmbientLightingVolumeTiledCullingCS", SF_Compute);

static void AmbientLightingVolumeViewTiledCullingPass(FViewInfo& View, FRDGBuilder& GraphBuilder)
{
	check(View.AmbientLightingVolumeViewData.GPUInstanceCount > 0);
	FIntVector TileDataTextureSize = View.AmbientLightingVolumeViewData.TileDataTextureArray->Desc.GetSize();

	FAmbientLightingVolumeTiledCullingCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FAmbientLightingVolumeTiledCullingCS::FParameters>();
	PassParameters->View								= View.ViewUniformBuffer;
	PassParameters->ALV								= View.AmbientLightingVolumeViewData.UniformParametersStruct.AmbientLightingVolumeCommon;
	PassParameters->AmbientLightingVolumeCullingDataBuffer= View.AmbientLightingVolumeViewData.GPUInstanceCullingDataBufferSRV;
	PassParameters->AmbientLightingVolumeTileDataTextureUAV = View.AmbientLightingVolumeViewData.TileDataTextureArrayUAV;

	auto ConvertPlaneToVector4f = [&](FVector4f& OutVec4f, auto& Plane, bool bFlipPlane)
	{
		OutVec4f.X = Plane.X;
		OutVec4f.Y = Plane.Y;
		OutVec4f.Z = Plane.Z;
		OutVec4f.W = Plane.W;
		if (bFlipPlane)
		{
			// We swap some of the planes normal so that they are lerpable while avoiding potential null normal and precision issue at the middle of the frustum.
			OutVec4f.X *= -1.0f;
			OutVec4f.Y *= -1.0f;
			OutVec4f.Z *= -1.0f;
			OutVec4f.W *= -1.0f;
		}
	};

	if (View.ViewFrustum.Planes.Num() >= 4)
	{
		ConvertPlaneToVector4f(PassParameters->LeftPlane,	View.ViewFrustum.Planes[0],	false);
		ConvertPlaneToVector4f(PassParameters->RightPlane,	View.ViewFrustum.Planes[1],	true);
		ConvertPlaneToVector4f(PassParameters->TopPlane,		View.ViewFrustum.Planes[2],	true);
		ConvertPlaneToVector4f(PassParameters->BottomPlane,	View.ViewFrustum.Planes[3],	false);
	}
	else
	{
		// Disable culling and make each volume visible.
		PassParameters->LeftPlane	= FVector4f::Zero();
		PassParameters->RightPlane	= FVector4f::Zero();
		PassParameters->TopPlane	= FVector4f::Zero();
		PassParameters->BottomPlane	= FVector4f::Zero();
	}
	ConvertPlaneToVector4f(PassParameters->NearPlane,	View.NearClippingPlane,			false);

	float TileCoveredResolutionX = View.AmbientLightingVolumeViewData.UniformParametersStruct.AmbientLightingVolumeCommon.AmbientLightingVolumeTilePixelSize * View.AmbientLightingVolumeViewData.UniformParametersStruct.AmbientLightingVolumeCommon.AmbientLightingVolumeTileDataTextureResolution.X;
	float TileCoveredResolutionY = View.AmbientLightingVolumeViewData.UniformParametersStruct.AmbientLightingVolumeCommon.AmbientLightingVolumeTilePixelSize * View.AmbientLightingVolumeViewData.UniformParametersStruct.AmbientLightingVolumeCommon.AmbientLightingVolumeTileDataTextureResolution.Y;
	PassParameters->ViewToTileSpaceRatio = FVector2f(TileCoveredResolutionX * View.CachedViewUniformShaderParameters->ViewSizeAndInvSize.Z, TileCoveredResolutionY * View.CachedViewUniformShaderParameters->ViewSizeAndInvSize.W);

	ERDGPassFlags PassFlag = GetAmbientLightingVolumeTileCullingUseAsync() ? ERDGPassFlags::AsyncCompute : ERDGPassFlags::Compute;

	TileDataTextureSize.Z = 1;
	const FIntVector NumGroups = FIntVector::DivideAndRoundUp(TileDataTextureSize, FAmbientLightingVolumeTiledCullingCS::GroupSize);

	TShaderMapRef<FAmbientLightingVolumeTiledCullingCS> ComputeShader(View.ShaderMap);
	FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("AmbientLightingVolume.TiledCulling"), PassFlag, ComputeShader, PassParameters, NumGroups);
}


/*=============================================================================
	Ambient lighting volume visualization shader
=============================================================================*/

class FAmbientLightingVolumeVisualisePS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FAmbientLightingVolumeVisualisePS);
	SHADER_USE_PARAMETER_STRUCT(FAmbientLightingVolumeVisualisePS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER_STRUCT(FAmbientLightingVolumeUniformParameters, ALV)
		SHADER_PARAMETER(int32, AmbientLightingVolumeTileDebug)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	using FPermutationDomain = TShaderPermutationDomain<>;

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		if (IsMobilePlatform(Parameters.Platform))
		{
			return false;
		}
		return true;
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("ALV_TILED_PS"), 1);
	}
};
IMPLEMENT_GLOBAL_SHADER(FAmbientLightingVolumeVisualisePS, "/Engine/Private/AmbientLightingVolumes/AmbientLightingVolumeVis.usf", "AmbientLightingVolumeVisualisePS", SF_Pixel);


/*=============================================================================
	GPU instance buffer creation + culling dispatch
=============================================================================*/

static void CreateViewAmbientLightingVolumeBufferSRV(const FScene* Scene, FViewInfo& View, FRDGBuilder& GraphBuilder)
{
	const uint32 InstanceCount = (uint32)Scene->AmbientLightingVolumes.Num();
	if (InstanceCount == 0)
	{
		SetDummyAmbientLightingVolumeForView(GraphBuilder, View);
		return;
	}

	// Temporary unsorted GPU instance data and per-instance world-space center positions, used while we build the sort keys.
	FAmbientLightingVolumeGPUInstanceData* UnsortedInstanceData = (FAmbientLightingVolumeGPUInstanceData*)GraphBuilder.Alloc(sizeof(FAmbientLightingVolumeGPUInstanceData) * InstanceCount, 16);
	FVector* UnsortedCenterPos = (FVector*)GraphBuilder.Alloc(sizeof(FVector) * InstanceCount, 16);
	TArray<FAmbientLightingVolumeSortKey> SortKeys;
	SortKeys.SetNumUninitialized(InstanceCount);

	auto AsUint32 = [](float X)
	{
		union { float F; uint32 U; } FU = { X };
		return FU.U;
	};

	uint32 FinalCount = 0;
	for (FAmbientLightingVolumeSceneProxy* Proxy : Scene->AmbientLightingVolumes)
	{
		if(Proxy->Tint.R == 1.0f && Proxy->Tint.G == 1.0f && Proxy->Tint.B == 1.0f)
		{
			continue;	// Skip volumes that will not have any visual impact.
		}

		FAmbientLightingVolumeGPUInstanceData* It = &UnsortedInstanceData[FinalCount];

		const FVector3f TranslatedWorldPosition(View.ViewMatrices.GetPreViewTranslation() + Proxy->VolumeTransform.GetTranslation());

		FVector XAxis = Proxy->VolumeTransform.GetUnitAxis(EAxis::X);
		FVector YAxis = Proxy->VolumeTransform.GetUnitAxis(EAxis::Y);
		FVector ZAxis = Proxy->VolumeTransform.GetUnitAxis(EAxis::Z);
		FVector Scales= Proxy->VolumeTransform.GetScale3D();

		// Data0.xyz = XAxis.xyz, Data0.w = TranslatedWorldPosition.x
		It->Data0[0] = AsUint32(XAxis.X);
		It->Data0[1] = AsUint32(XAxis.Y);
		It->Data0[2] = AsUint32(XAxis.Z);
		It->Data0[3] = AsUint32(TranslatedWorldPosition.X);

		// Data1.xyz = YAxis.xyz, Data1.w = TranslatedWorldPosition.y
		It->Data1[0] = AsUint32(YAxis.X);
		It->Data1[1] = AsUint32(YAxis.Y);
		It->Data1[2] = AsUint32(YAxis.Z);
		It->Data1[3] = AsUint32(TranslatedWorldPosition.Y);

		// Data2.xyz = ZAxis.xyz, Data2.w = TranslatedWorldPosition.z
		It->Data2[0] = AsUint32(ZAxis.X);
		It->Data2[1] = AsUint32(ZAxis.Y);
		It->Data2[2] = AsUint32(ZAxis.Z);
		It->Data2[3] = AsUint32(TranslatedWorldPosition.Z);

		// Data3.xyz = Scales, Data3.w = SoftTransitionDistance
		It->Data3[0] = AsUint32(Scales.X);
		It->Data3[1] = AsUint32(Scales.Y);
		It->Data3[2] = AsUint32(Scales.Z);
		It->Data3[3] = AsUint32(Proxy->SoftTransitionDistance);

		// Data4.xyz = Tint RGB, Data4.w = Volume shape
		It->Data4[0] = AsUint32(Proxy->Tint.R);
		It->Data4[1] = AsUint32(Proxy->Tint.G);
		It->Data4[2] = AsUint32(Proxy->Tint.B);
		It->Data4[3] = uint32(Proxy->VolumeShape); // Volume shape 0 or 1 as uint32, we can pack more bits in there if we need to.

		// Cache the world-space center so we can compute the per-view distance for sorting below.
		UnsortedCenterPos[FinalCount] = Proxy->VolumeTransform.GetTranslation();

		FAmbientLightingVolumeSortKey* SortKey	= &SortKeys[FinalCount];
		SortKey->AmbientLightVolume.Index			= FinalCount;
		SortKey->AmbientLightVolume.Distance		= 0;	// Filled up right before sorting according to a view
		SortKey->AmbientLightVolume.Priority		= Proxy->VolumeSortPriority;

		FinalCount++;
	}

	if (FinalCount == 0)
	{
		SetDummyAmbientLightingVolumeForView(GraphBuilder, View);
		return;
	}

	// Shrink the array to only what is needed in order for the sort to correctly work on only what is needed.
	SortKeys.SetNum(FinalCount, EAllowShrinking::No);

	// 1. Sort all the volumes by priority then distance (analogous to FLocalFogVolumeSortKey sorting).
	const FVector ViewOrigin = View.ViewMatrices.GetViewOrigin();
	for (uint32 i = 0; i < FinalCount; ++i)
	{
		const uint64 Index = SortKeys[i].AmbientLightVolume.Index;
		const float DistanceToView = float((UnsortedCenterPos[Index] - ViewOrigin).Size());
		SortKeys[i].AmbientLightVolume.Distance = BitCast<uint32>(DistanceToView);
	}
	SortKeys.Sort();

	// We limit the instance count to the maximum of instance we can have per tile. Lower priority/back-most volumes are discarded first.
	const uint32 AmbientLightingVolumeTileMaxInstanceCount = GetAmbientLightingVolumeTileMaxInstanceCount();
	const uint32 DiscardedOffset = (uint32)FMath::Max(0, int32(FinalCount) - int32(AmbientLightingVolumeTileMaxInstanceCount));
	FinalCount = FMath::Min(FinalCount, AmbientLightingVolumeTileMaxInstanceCount);

	// 2. Build the final GPU buffers in sorted order.
	FAmbientLightingVolumeGPUInstanceData* InstanceData = (FAmbientLightingVolumeGPUInstanceData*)GraphBuilder.Alloc(sizeof(FAmbientLightingVolumeGPUInstanceData) * FinalCount, 16);
	FVector4f* CullingData = (FVector4f*)GraphBuilder.Alloc(sizeof(FVector4f) * FinalCount, 16);
	for (uint32 i = 0; i < FinalCount; ++i)
	{
		const FAmbientLightingVolumeSortKey SortedKey = SortKeys[i + DiscardedOffset];
		InstanceData[i] = UnsortedInstanceData[SortedKey.AmbientLightVolume.Index];

		// Culling data is a bounding sphere (center in world space, radius = maximum axis scale).
		const FVector& WorldCenter = UnsortedCenterPos[SortedKey.AmbientLightVolume.Index];
		CullingData[i] = FVector4f((float)WorldCenter.X, (float)WorldCenter.Y, (float)WorldCenter.Z, InstanceData[i].GetMaximumScale());
	}

	const uint32 AllBytes = sizeof(FAmbientLightingVolumeGPUInstanceData) * FinalCount;

	View.AmbientLightingVolumeViewData.GPUInstanceCount = FinalCount;
	View.AmbientLightingVolumeViewData.GPUInstanceDataBuffer = CreateVertexBuffer(
		GraphBuilder, TEXT("AmbientLightingVolume.GPUInstanceDataBuffer"),
		FRDGBufferDesc::CreateBufferDesc(SizeOfUintVec4_ALV, FinalCount * UintVec4CountInAmbientLightingVolumeGPUInstanceData),
		InstanceData, AllBytes, ERDGInitialDataFlags::NoCopy);
	View.AmbientLightingVolumeViewData.GPUInstanceDataBufferSRV = GraphBuilder.CreateSRV(View.AmbientLightingVolumeViewData.GPUInstanceDataBuffer, PF_A32B32G32R32F);

	View.AmbientLightingVolumeViewData.GPUInstanceCullingDataBuffer = CreateVertexBuffer(
		GraphBuilder, TEXT("AmbientLightingVolume.GPUInstanceCullingDataBuffer"),
		FRDGBufferDesc::CreateBufferDesc(sizeof(FVector4f), FinalCount),
		CullingData, FinalCount * sizeof(FVector4f), ERDGInitialDataFlags::NoCopy);
	View.AmbientLightingVolumeViewData.GPUInstanceCullingDataBufferSRV = GraphBuilder.CreateSRV(View.AmbientLightingVolumeViewData.GPUInstanceCullingDataBuffer, PF_A32B32G32R32F);

	// Create the texture that will contain the tiled culled result: count in the first slice, indices in remaining slices.
	const uint32 AmbientLightingVolumeTilePixelSize = GetAmbientLightingVolumeTilePixelSize();

	const FIntPoint TileDataTextureResolutionUnsafe	= FIntPoint::DivideAndRoundUp(View.ViewRect.Size(), FIntPoint(AmbientLightingVolumeTilePixelSize, AmbientLightingVolumeTilePixelSize));
	const FIntPoint TileDataTextureResolution		= FIntPoint(FMath::Max(1, TileDataTextureResolutionUnsafe.X), FMath::Max(1, TileDataTextureResolutionUnsafe.Y));
	const uint32 TileDataTextureSliceCount			= AmbientLightingVolumeTileMaxInstanceCount + 1; // +1 because the first slice is the culled instance count

	EPixelFormat TileDataFormat = PF_R8_UINT;
	if (!UE::PixelFormat::HasCapabilities(TileDataFormat, EPixelFormatCapabilities::UAV))
	{
		// Some mobile platforms do not support UAV onto R8. A 32bit format is required.
		TileDataFormat = PF_R8G8B8A8_UINT;
		check(UE::PixelFormat::HasCapabilities(TileDataFormat, EPixelFormatCapabilities::UAV));
	}

	FRDGTextureDesc Texture2DArrayDesc(FRDGTextureDesc::Create2DArray(TileDataTextureResolution, TileDataFormat, FClearValueBinding(EClearBinding::ENoneBound), TexCreate_ShaderResource | TexCreate_UAV | TexCreate_ReduceMemoryWithTilingMode | TexCreate_3DTiling, TileDataTextureSliceCount));

	View.AmbientLightingVolumeViewData.TileDataTextureArray		= GraphBuilder.CreateTexture(Texture2DArrayDesc, TEXT("AmbientLightingVolume.CullingDataTexture"));
	View.AmbientLightingVolumeViewData.TileDataTextureArraySRV	= GraphBuilder.CreateSRV(FRDGTextureSRVDesc::Create(View.AmbientLightingVolumeViewData.TileDataTextureArray));
	View.AmbientLightingVolumeViewData.TileDataTextureArrayUAV	= GraphBuilder.CreateUAV(FRDGTextureUAVDesc(View.AmbientLightingVolumeViewData.TileDataTextureArray));

	View.AmbientLightingVolumeViewData.UniformParametersStruct.AmbientLightingVolumeCommon.AmbientLightingVolumeTileDataTextureResolution = FUintVector2(TileDataTextureResolution.X, TileDataTextureResolution.Y);
	View.AmbientLightingVolumeViewData.UniformParametersStruct.AmbientLightingVolumeCommon.AmbientLightingVolumeInstanceCount = View.AmbientLightingVolumeViewData.GPUInstanceCount;
	View.AmbientLightingVolumeViewData.UniformParametersStruct.AmbientLightingVolumeCommon.AmbientLightingVolumeTilePixelSize = AmbientLightingVolumeTilePixelSize;
	View.AmbientLightingVolumeViewData.UniformParametersStruct.AmbientLightingVolumeCommon.AmbientLightingVolumeInstances = View.AmbientLightingVolumeViewData.GPUInstanceDataBufferSRV;

	View.AmbientLightingVolumeViewData.UniformParametersStruct.AmbientLightingVolumeTileDataTexture = View.AmbientLightingVolumeViewData.TileDataTextureArraySRV;
	View.AmbientLightingVolumeViewData.UniformBuffer = GraphBuilder.CreateUniformBuffer(&View.AmbientLightingVolumeViewData.UniformParametersStruct);
}

void InitAmbientLightingVolumesForViews(
	const FScene* Scene,
	TArray<FViewInfo>& Views,
	const FSceneViewFamily& SceneViewFamily,
	FRDGBuilder& GraphBuilder)
{
	const uint32 InstanceCount = Scene ? (uint32)Scene->AmbientLightingVolumes.Num() : 0;
	const bool bShouldRender = ShouldRenderAmbientLightingVolume(Scene, SceneViewFamily);
	if (InstanceCount > 0 && bShouldRender)
	{
		RDG_EVENT_SCOPE_STAT(GraphBuilder, AmbientLightingVolumes, "AmbientLightingVolumes");

		for (FViewInfo& View : Views)
		{
			CreateViewAmbientLightingVolumeBufferSRV(Scene, View, GraphBuilder);

			if (View.AmbientLightingVolumeViewData.GPUInstanceCount > 0)
			{
				AmbientLightingVolumeViewTiledCullingPass(View, GraphBuilder);
			}
		}
	}
	else
	{
		SetDummyAmbientLightingVolumeForViews(GraphBuilder, Views);
	}
}


/*=============================================================================
	Ambient lighting volume visualization rendering
=============================================================================*/

FScreenPassTexture RenderAmbientLightingVolumeVisualizationPostProcess(
	FRDGBuilder& GraphBuilder,
	const FViewInfo& View,
	const FScreenPassTexture& ScreenPassSceneColor,
	const FScreenPassTexture& SceneDepth,
	const FScreenPassRenderTarget& OverrideOutput)
{
	FScreenPassRenderTarget OutputRT = OverrideOutput;

#if WITH_EDITOR

	if (!OutputRT.IsValid())
	{
		OutputRT = FScreenPassRenderTarget::CreateFromInput(GraphBuilder, ScreenPassSceneColor, View.GetOverwriteLoadAction(), TEXT("VisualizeAmbientLightingVolumes"));
	}

	if (ScreenPassSceneColor.Texture != OutputRT.GetRenderTargetBinding().GetTexture())
	{
		// Copy the scene color because below we do not write and copy all the view pixel. We only stamp the atlas and its tiles on top.
		AddDrawTexturePass(
			GraphBuilder,
			View,
			ScreenPassSceneColor.Texture,
			OutputRT.GetRenderTargetBinding().GetTexture(),
			FIntPoint::ZeroValue,
			OutputRT.GetRenderTargetBinding().GetTexture()->Desc.Extent,
			FIntPoint::ZeroValue,
			OutputRT.GetRenderTargetBinding().GetTexture()->Desc.Extent);
	}

	check(View.Family);

	if (View.AmbientLightingVolumeViewData.GPUInstanceCount == 0)
	{
		return OutputRT;
	}

	RDG_EVENT_SCOPE_STAT(GraphBuilder, AmbientLightingVolumes, "AmbientLightingVolume.Visualization");

	FRDGTextureRef SceneColorTexture = OutputRT.Texture;
	const int32 AmbientLightingVolumeTileDebugMode = GetAmbientLightingVolumeTileDebugMode(View.Family->EngineShowFlags);

	FAmbientLightingVolumeVisualisePS::FParameters* PassParameters = GraphBuilder.AllocParameters<FAmbientLightingVolumeVisualisePS::FParameters>();
	PassParameters->View = GetShaderBinding(View.ViewUniformBuffer);
	PassParameters->ALV = View.AmbientLightingVolumeViewData.UniformParametersStruct;
	PassParameters->AmbientLightingVolumeTileDebug = AmbientLightingVolumeTileDebugMode;
	PassParameters->RenderTargets[0] = FRenderTargetBinding(SceneColorTexture, ERenderTargetLoadAction::ELoad);

	FAmbientLightingVolumeVisualisePS::FPermutationDomain PsPermutationVector;
	TShaderMapRef<FAmbientLightingVolumeVisualisePS> PixelShader(View.ShaderMap, PsPermutationVector);

	FPixelShaderUtils::AddFullscreenPass(
		GraphBuilder,
		View.ShaderMap,
		RDG_EVENT_NAME("AmbientLightingVolume.Visualize"),
		PixelShader,
		PassParameters,
		View.ViewRect,
		TStaticBlendState<CW_RGBA, BO_Add, BF_One, BF_SourceAlpha, BO_Add, BF_Zero, BF_SourceAlpha>::GetRHI());

	// Debug overlay text.
	AddDrawCanvasPass(GraphBuilder, {}, View, FScreenPassRenderTarget(SceneColorTexture, ERenderTargetLoadAction::ELoad),
		[&View](FCanvas& Canvas)
		{
			const float DPIScale = Canvas.GetDPIScale();
			Canvas.SetBaseTransform(FMatrix(FScaleMatrix(DPIScale) * Canvas.CalcBaseTransform2D(Canvas.GetViewRect().Width(), Canvas.GetViewRect().Height())));

			Canvas.DrawShadowedString(50.0, 50.0, TEXT("AMBIENT LIGHTING VOLUME DEBUG VIEW"), GEngine->GetLargeFont(), FLinearColor::White);

			const uint32 InstanceCount = View.AmbientLightingVolumeViewData.GPUInstanceCount;
			FString Text = FString::Printf(TEXT("= %u"), InstanceCount);
			Canvas.DrawShadowedString(50.0, 70.0, TEXT("Visible Instance Count"), GEngine->GetLargeFont(), FLinearColor::White);
			Canvas.DrawShadowedString(220.0, 70.0, *Text, GEngine->GetLargeFont(), FLinearColor::White);
		});

#endif

	return OutputRT;
}
