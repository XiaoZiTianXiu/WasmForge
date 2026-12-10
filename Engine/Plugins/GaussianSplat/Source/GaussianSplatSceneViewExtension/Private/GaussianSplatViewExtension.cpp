// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GaussianSplatViewExtension.h"
#include "GaussianSplatRenderResource.h"
#include "GaussianSplatRenderPipeline.h"
#include "GaussianSplatTransform.h"

#include "SceneView.h"
#include "SceneInterface.h"
#include "PrimitiveSceneInfo.h"

#include "ScreenPass.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include "GaussianSplatComponent.h"
#include "GaussianSplatInverseToneCurveLUT.h"
#include "GaussianSplatRenderStats.h"
#include "GaussianSplatSceneViewExtensionModule.h"
#include "GaussianSplatSubsystem.h"
#include "Engine/World.h"
#include "Containers/SortedMap.h"

#define INVALID_ID 0xFFFFFFFF

static TAutoConsoleVariable<int32> CVarGaussianSplatNumSplats(
	TEXT("r.GaussianSplat.NumSplats"),
	-1,
	TEXT("The maximum number of splats to support (default = -1 is unbounded)"),
	ECVF_RenderThreadSafe);

namespace
{
	static uint32 GetUniqueID(const UGaussianSplatComponent* Component)
	{
		return IsValid(Component->Asset) ? Component->GetUniqueID() : INVALID_ID;
	}
}

FGaussianSplatViewExtension::FGaussianSplatViewExtension(const FAutoRegister& AutoRegister, UWorld* InWorld)
	: FWorldSceneViewExtension(AutoRegister, InWorld)
{
}

FGaussianSplatViewExtension::~FGaussianSplatViewExtension()
{
	RenderProxy_RenderThread.Reset();
}

FMatrix44f GaussianSplat::GetComponentLocalToWorld(const UGaussianSplatComponent& Component)
{
	return FMatrix44f(Component.GetComponentTransform().ToMatrixWithScale());
}

FGaussianSplatRenderProxy* CreateRenderProxy(const UGaussianSplatComponent* Component)
{
	FGaussianSplatRenderProxy* Proxy = new FGaussianSplatRenderProxy();

	Proxy->SplatID = Component->GetUniqueID();
	UGaussianSplat* GaussianSplat = Component->Asset;
	TSharedPtr<FGaussianSplatRenderResource> Resource = GaussianSplat->GetResource();

	Proxy->SHDegree = Resource->GetSHDegree();
	Proxy->SHCoordinateSpace = GaussianSplat->GetSHCoordinateSpace();

	// Extract compression values
	const FSharedStruct& RuntimeData = Resource->GetRuntimeData();
	const FGaussianSplatFormatQuantized* QuantizedFormat = RuntimeData.GetPtr<FGaussianSplatFormatQuantized>();
	Proxy->BufferFormat = QuantizedFormat != nullptr ? 1u : 0u;
	if (QuantizedFormat)
	{
		Proxy->ScaleScale    = QuantizedFormat->ScaleScaleBias[0];
		Proxy->ScaleBias     = QuantizedFormat->ScaleScaleBias[1];
		Proxy->ColorScale    = QuantizedFormat->ColorScaleBias[0];
		Proxy->ColorBias     = QuantizedFormat->ColorScaleBias[1];
		Proxy->SHScale       = QuantizedFormat->SHScaleBias[0];
		Proxy->SHBias        = QuantizedFormat->SHScaleBias[1];
	}

	Proxy->LocalToWorld = GaussianSplat::GetComponentLocalToWorld(*Component);
	Proxy->WorldToLocal = Proxy->LocalToWorld.Inverse();

	Proxy->PointScaleFactor = Component->PointScaleFactor;
	Proxy->OpacityScale     = Component->OpacityScale;

	Proxy->InverseToneCurveStrength = Component->bInvertToneCurve ? Component->InverseToneCurveStrength : 0.0f;
	Proxy->bInvertExpandGamutLUT = Component->bInvertExpandGamut;

	return Proxy;
}

void FGaussianSplatViewExtension::SetupViewFamily(FSceneViewFamily& InViewFamily)
{
	ENQUEUE_RENDER_COMMAND(FUpdateGaussianSplatStatsRegistration)([](FRHICommandList&)
	{
		FModuleManager::GetModuleChecked<FGaussianSplatSceneViewExtensionModule>("GaussianSplatSceneViewExtension").GetRenderStats_RenderThread().UpdateRegistration();
	});

	// Update render-thread transform data
	for (const UGaussianSplatComponent* Component : RegisteredComponents)
	{
		const uint32 UniqueID = GetUniqueID(Component);
		if (UniqueID != INVALID_ID)
		{
			FMatrix44f LocalToWorld = GaussianSplat::GetComponentLocalToWorld(*Component);
			FMatrix44f WorldToLocal = FMatrix44f(Component->GetComponentTransform().ToMatrixWithScale().Inverse());
			bool bVisible = Component->ShouldRender();
			const float PointScaleFactor = Component->PointScaleFactor;
			const float OpacityScale = Component->OpacityScale;
			float InverseToneCurveStrength = Component->bInvertToneCurve ? Component->InverseToneCurveStrength : 0.0f;
			bool bInvertExpandGamutLUT = Component->bInvertExpandGamut;

			ENQUEUE_RENDER_COMMAND(FCreateGaussianSplatRenderProxy)(
				[
					WeakThis = AsWeak(),
					UniqueID,
					LocalToWorld,
					WorldToLocal,
					bVisible,
					PointScaleFactor,
					OpacityScale,
					InverseToneCurveStrength,
					bInvertExpandGamutLUT
				](FRHICommandList& RHICmdList)
				{
					TSharedPtr<FGaussianSplatViewExtension> This = StaticCastWeakPtr<FGaussianSplatViewExtension>(WeakThis).Pin();
					if (This.IsValid())
					{
						if (TUniquePtr<FGaussianSplatRenderProxy>* Proxy = This->RenderProxy_RenderThread.Find(UniqueID))
						{
							(*Proxy)->LocalToWorld = LocalToWorld;
							(*Proxy)->WorldToLocal = WorldToLocal;
							(*Proxy)->bVisible = bVisible;
							(*Proxy)->PointScaleFactor = PointScaleFactor;
							(*Proxy)->OpacityScale = OpacityScale;
							(*Proxy)->InverseToneCurveStrength = InverseToneCurveStrength;
							(*Proxy)->bInvertExpandGamutLUT = bInvertExpandGamutLUT;
						}
					}
				}
			);
		}
	}
}

void FGaussianSplatViewExtension::SubscribeToPostProcessingPass(EPostProcessingPass PassId, const FSceneView& View, FAfterPassCallbackDelegateArray& InOutPassCallbacks, bool bIsPassEnabled)
{
	//if (PassId == EPostProcessingPass::VisualizeDepthOfField)
	if (PassId == EPostProcessingPass::BeforeDOF)
	{
		if (GaussianSplat::IsEnabled() && View.Family && View.Family->Scene)
		{
			InOutPassCallbacks.Add(FAfterPassCallbackDelegate::CreateRaw(this, &FGaussianSplatViewExtension::PostProcessPass_RenderThread));
		}
	}
}

bool FGaussianSplatViewExtension::IsActiveThisFrame_Internal(const FSceneViewExtensionContext& Context) const
{
	if (!FWorldSceneViewExtension::IsActiveThisFrame_Internal(Context))
	{
		return false;
	}

	return true;
}

namespace
{
	void GetSceneDepthAndVelocityTextures(
		const FPostProcessMaterialInputs& Inputs,
		FRDGTextureRef& OutSceneDepthTexture,
		FRDGTextureRef& OutSceneVelocityTexture)
	{
		OutSceneDepthTexture = nullptr;
		OutSceneVelocityTexture = nullptr;

		if (Inputs.SceneTextures.SceneTextures)
		{
			const FSceneTextureUniformParameters* Contents = Inputs.SceneTextures.SceneTextures->GetContents();
			OutSceneDepthTexture = Contents->SceneDepthTexture;
			OutSceneVelocityTexture = Contents->GBufferVelocityTexture;
		}
		else if (Inputs.SceneTextures.MobileSceneTextures)
		{
			const FMobileSceneTextureUniformParameters* Contents = Inputs.SceneTextures.MobileSceneTextures->GetContents();
			OutSceneDepthTexture = Contents->SceneDepthTexture;
			OutSceneVelocityTexture = Contents->SceneVelocityTexture;
		}
	}
}

FScreenPassTexture FGaussianSplatViewExtension::PostProcessPass_RenderThread(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& InOutInputs)
{
	FScreenPassTextureSlice SceneColorSlice = InOutInputs.GetInput(EPostProcessMaterialInput::SceneColor);
	check(SceneColorSlice.IsValid());

	FScreenPassTexture SceneColor(SceneColorSlice);

	FScreenPassRenderTarget Output = InOutInputs.OverrideOutput;

	if (GaussianSplat::IsHardwareRasterization(View.GetShaderPlatform()))
	{
		if (!Output.IsValid())
		{
			Output = FScreenPassRenderTarget(SceneColor.Texture, SceneColor.ViewRect, View.GetOverwriteLoadAction());
		}
		else
		{
			AddDrawTexturePass(GraphBuilder, View, SceneColorSlice, Output);
		}

		FRDGTextureRef SceneDepthTexture = nullptr;
		FRDGTextureRef SceneVelocityTexture = nullptr;
		GetSceneDepthAndVelocityTextures(InOutInputs, SceneDepthTexture, SceneVelocityTexture);
		Render(GraphBuilder, View, Output, SceneDepthTexture, SceneVelocityTexture);
	}
	else
	{
		FRDGTextureDesc ColorDesc = FRDGTextureDesc::Create2D(
			SceneColor.Texture->Desc.Extent,
			SceneColor.Texture->Desc.Format,
			//FClearValueBinding::Black,
			FClearValueBinding::Transparent,
			TexCreate_ShaderResource | TexCreate_RenderTargetable | TexCreate_UAV);
		FRDGTextureRef ColorTexture = GraphBuilder.CreateTexture(ColorDesc, TEXT("GaussianSplat.Color"));
		// Copy SceneColor into the intermediate so splats composite on top of the scene.
		AddCopyTexturePass(GraphBuilder, SceneColor.Texture, ColorTexture);

		FScreenPassRenderTarget ColorRT(ColorTexture, SceneColor.ViewRect, ERenderTargetLoadAction::ELoad);

		FRDGTextureRef SceneDepthTexture = nullptr;
		FRDGTextureRef SceneVelocityTexture = nullptr;
		GetSceneDepthAndVelocityTextures(InOutInputs, SceneDepthTexture, SceneVelocityTexture);
		Render(GraphBuilder, View, ColorRT, SceneDepthTexture, SceneVelocityTexture);

		// Write the composited result to the engine's expected output.
		if (Output.IsValid())
		{
			AddDrawTexturePass(GraphBuilder, View, FScreenPassTextureSlice::CreateFromScreenPassTexture(GraphBuilder, FScreenPassTexture(ColorTexture, SceneColor.ViewRect)), Output);
		}
		else
		{
			Output = ColorRT;
		}
	}

	return MoveTemp(Output);
}

void FGaussianSplatViewExtension::Render(FRDGBuilder& GraphBuilder, const FSceneView& View, const FScreenPassRenderTarget& Output, FRDGTexture* SceneDepthTexture, FRDGTexture* SceneVelocityTexture)
{
	FGaussianSplatSceneViewExtensionModule& Module = FModuleManager::GetModuleChecked<FGaussianSplatSceneViewExtensionModule>("GaussianSplatSceneViewExtension");

	// Registered components first, then whatever external sources build into this frame's graph.
	TArray<const FGaussianSplatRenderProxy*> Proxies;
	Proxies.Reserve(RenderProxy_RenderThread.Num());
	for (auto Itr = RenderProxy_RenderThread.CreateIterator(); Itr; ++Itr)
	{
		Proxies.Add(Itr.Value().Get());
	}
	ExternalProxySources_RenderThread.Broadcast(GraphBuilder, View, Proxies);

	TSortedMap<GaussianSplat::EInverseToneCurveLUTVariant, FRHITexture*> LUTRHI;
	TArray<FGaussianSplatRenderItem> RenderItems;
	RenderItems.Reserve(Proxies.Num());
	for (const FGaussianSplatRenderProxy* RenderProxy : Proxies)
	{
		if (!RenderProxy->bVisible || !RenderProxy->GpuBuffer.IsValid())
		{
			continue;
		}

		FRHITexture* ProxyLUTRHI = nullptr;
		if (RenderProxy->InverseToneCurveStrength > 0.0f)
		{
			const GaussianSplat::EInverseToneCurveLUTVariant Variant = static_cast<GaussianSplat::EInverseToneCurveLUTVariant>(RenderProxy->bInvertExpandGamutLUT);
			FRHITexture*& CachedLUTRHI = LUTRHI.FindOrAdd(Variant);
			if (CachedLUTRHI == nullptr)
			{
				CachedLUTRHI = Module.GetInverseToneCurveLUTRHI_RenderThread(RenderProxy->bInvertExpandGamutLUT);
			}
			ProxyLUTRHI = CachedLUTRHI;
		}

		RenderItems.Add({ RenderProxy, ProxyLUTRHI });
	}

	// Sort by bounding box centroid
	const FVector ViewOrigin = View.ViewMatrices.GetViewOrigin();
	const FVector ViewDirection = View.GetViewDirection();
	auto GetSortDistance = [&ViewOrigin, &ViewDirection](const FGaussianSplatRenderProxy& Proxy)
	{
		// Proxies without bounds are drawn last
		if (!Proxy.LocalBounds.IsValid)
		{
			return TNumericLimits<double>::Lowest();
		}

		const FVector Center = FVector(FVector3f(Proxy.LocalToWorld.TransformPosition(Proxy.LocalBounds.GetCenter())));
		const FVector Distance = Center - ViewOrigin;
		const double SortDistance = FVector::DotProduct(Distance, ViewDirection);

		// A NaN distance is treated similarly to a proxy without bounds
		return FMath::IsFinite(SortDistance) ? SortDistance : TNumericLimits<double>::Lowest();
	};
	RenderItems.StableSort([&GetSortDistance](const FGaussianSplatRenderItem& A, const FGaussianSplatRenderItem& B)
	{
		return GetSortDistance(*A.Proxy) > GetSortDistance(*B.Proxy);
	});

	GaussianSplat::FRenderStats& RenderStats = Module.GetRenderStats_RenderThread();
	GaussianSplat::Render(GraphBuilder, View, RenderItems, RenderStats, Output, SceneDepthTexture, SceneVelocityTexture);
}

void FGaussianSplatViewExtension::RegisterComponent(const UGaussianSplatComponent* Component)
{
	if (!Component->HasValidSplatData() || RegisteredComponents.Contains(Component))
	{
		return;
	}
	RegisteredComponents.Add(Component);

	// Create render proxy on render thread
	const uint32 UniqueID = GetUniqueID(Component);
	if (UniqueID != INVALID_ID)
	{
		TUniquePtr<FGaussianSplatRenderProxy> RenderProxy(CreateRenderProxy(Component));
		TSharedPtr<FGaussianSplatRenderResource> Resource = Component->Asset->GetResource();
		const int32 NumSplatsCVar = CVarGaussianSplatNumSplats.GetValueOnGameThread();

		ENQUEUE_RENDER_COMMAND(FAddGaussianSplatRenderProxy)(
			[
				WeakThis = AsWeak(),
				UniqueID,
				RenderProxy = MoveTemp(RenderProxy),
				Resource,
				NumSplatsCVar
			](FRHICommandList& RHICmdList) mutable
			{
				RenderProxy->NumSplats = uint32(Resource->GetNumSplats());
				RenderProxy->FinestLODLevel = Resource->GetFinestLODLevel();
				RenderProxy->LODSplatCounts = Resource->GetLODSplatCounts();
				RenderProxy->FinestResidentSplatOffset = Resource->GetFinestGPULODLevel().SplatOffset;
				RenderProxy->LocalBounds = Resource->GetBounds();

				if (NumSplatsCVar > 0 && uint32(NumSplatsCVar) < RenderProxy->NumSplats)
				{
					RenderProxy->NumSplats = FMath::Min(uint32(NumSplatsCVar), RenderProxy->GetNumSplats(RenderProxy->GetFinestLODLevel()));
					RenderProxy->LODSplatCounts.SetNum(RenderProxy->GetFinestLODLevel() + 1);
					RenderProxy->LODSplatCounts[RenderProxy->GetFinestLODLevel()] = RenderProxy->NumSplats;
				}

				RenderProxy->GpuBuffer = Resource->GetSplatBuffer();
				RenderProxy->GpuDataStride = Resource->GetSplatStride();
				RenderProxy->ClusterBuffer = Resource->GetClusterBuffer();
				RenderProxy->NumClusters = Resource->GetNumClusters();

				TSharedPtr<FGaussianSplatViewExtension> This = StaticCastWeakPtr<FGaussianSplatViewExtension>(WeakThis).Pin();
				if (This.IsValid())
				{
					This->RenderProxy_RenderThread.Add(UniqueID, MoveTemp(RenderProxy));
				}
			}
		);
	}
}

void FGaussianSplatViewExtension::UnregisterComponent(const UGaussianSplatComponent* Component)
{
	RegisteredComponents.Remove(Component);

	// Remove render proxy on render thread
	const uint32 UniqueID = Component->GetUniqueID(); // bypass asset check
	ENQUEUE_RENDER_COMMAND(FRemoveGaussianSplatRenderProxy)(
		[
			WeakThis = AsWeak(),
			UniqueID
		](FRHICommandList& RHICmdList)
		{
			TSharedPtr<FGaussianSplatViewExtension> This = StaticCastWeakPtr<FGaussianSplatViewExtension>(WeakThis).Pin();
			if (This.IsValid())
			{
				This->RenderProxy_RenderThread.Remove(UniqueID); // auto-deletes via TUniquePtr
			}
		}
	);
}

void FGaussianSplatViewExtension::AddExternalProxySource(FOnCollectGaussianSplatProxies::FDelegate&& InSource)
{
	ENQUEUE_RENDER_COMMAND(FAddGaussianSplatExternalProxySource)(
		[WeakThis = AsWeak(), Source = MoveTemp(InSource)](FRHICommandList&) mutable
		{
			if (TSharedPtr<FGaussianSplatViewExtension> This = StaticCastWeakPtr<FGaussianSplatViewExtension>(WeakThis).Pin())
			{
				This->ExternalProxySources_RenderThread.Add(MoveTemp(Source));
			}
		}
	);
}

FGaussianSplatViewExtension* GaussianSplat::FindViewExtension(UWorld* World)
{
	UGaussianSplatSubsystem* Subsystem = UWorld::GetSubsystem<UGaussianSplatSubsystem>(World);
	return (IsValid(Subsystem) && Subsystem->SceneViewExtension.IsValid()) ? Subsystem->SceneViewExtension.Get() : nullptr;
}

void GaussianSplat::RegisterExternalProxySource(UWorld* World, FOnCollectGaussianSplatProxies::FDelegate&& Source)
{
	if (FGaussianSplatViewExtension* Extension = FindViewExtension(World))
	{
		Extension->AddExternalProxySource(MoveTemp(Source));
	}
}
