// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CompositePassBase.h"

#include "CompositePassMaterial.generated.h"

#define UE_API COMPOSITE_API

class UMaterialInterface;

/**
 * Runs a post-process material on the layer input.
 * Input0 is mapped to the material's PostprocessInput0 SceneTexture.
 */
UCLASS(MinimalAPI, BlueprintType, Blueprintable, EditInlineNew, CollapseCategories, meta = (DisplayName = "Post-Process Material"))
class UCompositePassMaterial : public UCompositePassBase
{
	GENERATED_BODY()

public:
	/** Constructor */
	UE_API UCompositePassMaterial(const FObjectInitializer& ObjectInitializer);

	/** Destructor */
	UE_API ~UCompositePassMaterial();

	UE_API virtual bool GetIsActive() const override;

	virtual bool SupportsDepthProcessing() const override { return true; }

	/** Whether the assigned material uses a scene-color output without automatic pre-exposure scaling. */
	UE_API bool CanProcessDepth() const;

	UE_API virtual FCompositeCorePassProxy* GetProxy(const UE::CompositeCore::FPassInputDecl& InputDecl, FCompositeTraversalContext& InContext, FSceneRenderingBulkObjectAllocator& InFrameAllocator) const override;

public:
	/**
	 * Post-process material to execute. Input0 is connected to SceneTexture's PostprocessInput0.
	 * In depth preprocessing, output numeric depth in the channels expected by the mesh material; alpha is
	 * not a depth mask. Scene depth/GBuffer are unavailable. Use Input0 UVs, not rendering-view camera data.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Composite")
	TObjectPtr<UMaterialInterface> PostProcessMaterial;
};

#undef UE_API
