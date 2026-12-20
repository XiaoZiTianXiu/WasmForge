// Copyright Epic Games, Inc. All Rights Reserved.

#include "WasmWebBrowserTexture2D.h"
#include "RHI.h"
#include "RHICommandList.h"
#include "RenderingThread.h"

FWasmWebBrowserTextureResource::FWasmWebBrowserTextureResource(UWasmWebBrowserTexture2D* InOwner)
	: OwnerTextureReference(InOwner->TextureReference.TextureReferenceRHI)
	, OwnerFName(InOwner->GetFName())
	, Width(FMath::Max(1, InOwner->GetWidth()))
	, Height(FMath::Max(1, InOwner->GetHeight()))
{
	bGreyScaleFormat = false;
	bIgnoreGammaConversions = true;
}

void FWasmWebBrowserTextureResource::InitRHI(FRHICommandListBase& RHICmdList)
{
	FSamplerStateInitializerRHI SamplerStateInitializer(SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp);
	SamplerStateRHI = GetOrCreateSamplerState(SamplerStateInitializer);
	RecreateTexture(RHICmdList, Width, Height);
}

void FWasmWebBrowserTextureResource::ReleaseRHI()
{
	if (OwnerTextureReference.IsValid())
	{
		FRHICommandListImmediate::Get().UpdateTextureReference(OwnerTextureReference, nullptr);
	}
	FTextureResource::ReleaseRHI();
}

void FWasmWebBrowserTextureResource::RecreateTexture(FRHICommandListBase& RHICmdList, uint32 NewWidth, uint32 NewHeight)
{
	Width = FMath::Clamp(NewWidth, 1u, 4096u);
	Height = FMath::Clamp(NewHeight, 1u, 4096u);

	const FRHITextureCreateDesc Desc =
		FRHITextureCreateDesc::Create2D(TEXT("WasmWebBrowserTexture2D"), Width, Height, PF_B8G8R8A8)
		.SetFlags(ETextureCreateFlags::ShaderResource | ETextureCreateFlags::RenderTargetable);

	TextureRHI = RHICmdList.CreateTexture(Desc);
	if (TextureRHI.IsValid())
	{
		TextureRHI->SetName(OwnerFName);
		if (OwnerTextureReference.IsValid())
		{
			RHICmdList.UpdateTextureReference(OwnerTextureReference, TextureRHI);
		}
	}
}

FRHITexture* FWasmWebBrowserTextureResource::EnsureTextureSize_RenderThread(FRHICommandListImmediate& RHICmdList, int32 NewWidth, int32 NewHeight)
{
	check(IsInRenderingThread());
	const uint32 ClampedW = static_cast<uint32>(FMath::Clamp(NewWidth, 1, 4096));
	const uint32 ClampedH = static_cast<uint32>(FMath::Clamp(NewHeight, 1, 4096));
	if (!TextureRHI.IsValid() || Width != ClampedW || Height != ClampedH)
	{
		RecreateTexture(RHICmdList, ClampedW, ClampedH);
	}
	return TextureRHI.GetReference();
}

UWasmWebBrowserTexture2D::UWasmWebBrowserTexture2D(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	NeverStream = true;
	SRGB = false;
}

void UWasmWebBrowserTexture2D::InitSurface(int32 InWidth, int32 InHeight)
{
	Width = FMath::Clamp(InWidth, 1, 4096);
	Height = FMath::Clamp(InHeight, 1, 4096);
	UpdateResource();
}

void UWasmWebBrowserTexture2D::NotifyResized(int32 NewWidth, int32 NewHeight)
{
	Width = FMath::Clamp(NewWidth, 1, 4096);
	Height = FMath::Clamp(NewHeight, 1, 4096);
}

FTextureResource* UWasmWebBrowserTexture2D::CreateResource()
{
	return new FWasmWebBrowserTextureResource(this);
}
