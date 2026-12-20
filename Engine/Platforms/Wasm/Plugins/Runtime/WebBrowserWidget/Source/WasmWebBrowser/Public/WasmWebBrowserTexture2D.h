// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/Texture.h"
#include "TextureResource.h"
#include "WasmWebBrowserTexture2D.generated.h"

class FWasmWebBrowserTextureResource final : public FTextureResource
{
public:
	explicit FWasmWebBrowserTextureResource(class UWasmWebBrowserTexture2D* InOwner);
	virtual ~FWasmWebBrowserTextureResource() override = default;

	virtual void InitRHI(FRHICommandListBase& RHICmdList) override;
	virtual void ReleaseRHI() override;
	virtual uint32 GetSizeX() const override { return Width; }
	virtual uint32 GetSizeY() const override { return Height; }

	FRHITexture* EnsureTextureSize_RenderThread(FRHICommandListImmediate& RHICmdList, int32 NewWidth, int32 NewHeight);

private:
	void RecreateTexture(FRHICommandListBase& RHICmdList, uint32 NewWidth, uint32 NewHeight);

	FTextureReferenceRHIRef OwnerTextureReference;
	FName OwnerFName;
	uint32 Width = 1;
	uint32 Height = 1;
};

/**
 * Direct GPU-backed UTexture surface for Wasm WebBrowser 3D TextureCapture.
 * Updated via WebGPU copyExternalImageToTexture on the WebGPU executor thread with zero CPU readback.
 */
UCLASS(BlueprintType, hidecategories = (Adjustments, Compositing, LevelOfDetail, Object))
class WASMWEBBROWSER_API UWasmWebBrowserTexture2D : public UTexture
{
	GENERATED_BODY()

public:
	UWasmWebBrowserTexture2D(const FObjectInitializer& ObjectInitializer);

	UFUNCTION(BlueprintPure, Category = "Web Browser")
	int32 GetWidth() const { return Width; }

	UFUNCTION(BlueprintPure, Category = "Web Browser")
	int32 GetHeight() const { return Height; }

	void InitSurface(int32 InWidth = 1024, int32 InHeight = 768);
	void NotifyResized(int32 NewWidth, int32 NewHeight);

	//~ UTexture interface
	virtual FTextureResource* CreateResource() override;
	virtual EMaterialValueType GetMaterialType() const override { return MCT_Texture2D; }
	virtual float GetSurfaceWidth() const override { return static_cast<float>(Width); }
	virtual float GetSurfaceHeight() const override { return static_cast<float>(Height); }
	virtual float GetSurfaceDepth() const override { return 0.0f; }
	virtual uint32 GetSurfaceArraySize() const override { return 0; }
	virtual ETextureClass GetTextureClass() const override { return ETextureClass::TwoDDynamic; }

private:
	friend class FWasmWebBrowserTextureResource;

	int32 Width = 1;
	int32 Height = 1;
};
