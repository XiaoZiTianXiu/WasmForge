// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Components/StaticMeshComponent.h"
#include "CompositeMediaProfileConsumer.h"
#include "SceneRenderingAllocator.h"

#include "CompositeDepthMeshComponent.generated.h"

#define UE_API COMPOSITE_API

class ACompositeActor;
class UCompositePassBase;
class UTextureRenderTarget2D;
struct FCompositeTraversalContext;

UENUM(BlueprintType)
enum class ECompositeDepthTextureFilter : uint8
{
	Nearest,
	Bilinear
};

UENUM(BlueprintType)
enum class ECompositeDepthPrecision : uint8
{
	HalfFloat UMETA(DisplayName = "16-bit Float"),
	FullFloat UMETA(DisplayName = "32-bit Float")
};

UCLASS(MinimalAPI, ClassGroup = Composite, editinlinenew, HideCategories = (Transform, Tags, Cooking, Physics, LOD, AssetUserData, Navigation), PrioritizeCategories = ("Composite"), meta = (BlueprintSpawnableComponent))
class UCompositeDepthMeshComponent : public UStaticMeshComponent, public ICompositeMediaProfileConsumer
{
	GENERATED_UCLASS_BODY()

public:

	//~ Begin ICompositeMediaProfileConsumer interface
	UE_API virtual void GetActiveMediaProfileTextures(TArray<UTexture*>& OutTextures) const override;
	//~ End ICompositeMediaProfileConsumer interface

	//~ Begin UObject interface
	UE_API virtual void PostLoad() override;
	UE_API virtual void BeginDestroy() override;
	//~ End UObject interface

	//~ Begin UActorComponent interface
	UE_API virtual void OnComponentCreated() override;
	UE_API virtual void OnRegister() override;
	UE_API virtual void OnUnregister() override;
	UE_API virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	//~ End UActorComponent interface

#if WITH_EDITOR
	/**
	 * Does the assigned mesh's layout match GridResolution? Inferred from the asset name, where generation
	 * records the resolution. False for a generated grid built for another resolution, legacy uniform ones
	 * included, and for no mesh at all. A mesh from anywhere else reports true: it is an intentional override
	 * whose layout this component has no say over.
	 */
	UE_API bool IsGridMeshUpToDate() const;

	/**
	 * Build the grid mesh for the current GridResolution and assign it. Nothing is generated at the default
	 * resolution, which the plugin ships, or when a previously generated asset is found. Editing
	 * GridResolution leaves the mesh stale until this runs: generation is too expensive to redo per keystroke.
	 *
	 * @return False, leaving the assigned mesh alone, when GridResolution is over the grid vertex budget or the
	 *         asset could not be created. The reason is logged to LogComposite.
	 */
	UE_API bool GenerateGridMesh();

	UE_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	UE_API virtual void PostTransacted(const FTransactionObjectEvent& InTransactionEvent) override;
#endif

	/** Get the depth texture. */
	UFUNCTION(BlueprintGetter)
	UE_API UTexture* GetDepthTexture() const { return DepthTexture; }

	/** Set the depth texture, refresh media playback, and update the material. */
	UFUNCTION(BlueprintSetter)
	UE_API void SetDepthTexture(UTexture* InValue);

	/** Get the depth scale factor. */
	UFUNCTION(BlueprintGetter)
	UE_API float GetScaleFactor() const { return ScaleFactor; }

	/** Set the depth scale factor and immediately update the material. */
	UFUNCTION(BlueprintSetter)
	UE_API void SetScaleFactor(float InValue);

	/** Resolve the active Composite in this world. No plate association or separate camera reference is required. */
	UE_API ACompositeActor* ResolveCompositeActor() const;

	/** Build a depth-only preprocessing subgraph. Called by the resolved Composite when gathering frame work. */
	UE_API void AddPreprocessingPasses(FCompositeTraversalContext& InContext, FSceneRenderingBulkObjectAllocator& InFrameAllocator);

	/** Restore the unprocessed source, optionally only if its current output was produced by the specified Composite. */
	UE_API void ResetDepthProcessing(const ACompositeActor* InCompositeActor = nullptr);

	/** Diagnostic shown beside the stack, including unsupported passes inserted outside the editor. */
	UE_API FText GetDepthProcessingWarning() const;

	/** Class-level capability used by both editor menus and runtime validation. */
	UE_API static bool IsDepthPassClassSupported(const UClass* InClass);

	UFUNCTION()
	UE_API TArray<UClass*> GetAllowedDepthPassClasses() const;

	/**
	 * Depth input preprocessing, executed bottom-up like layer passes, before mesh rendering.
	 * Only depth-compatible passes are accepted. No decoding or alpha-to-depth masking is implicit.
	 * Post-process materials must output the depth representation expected by the mesh material.
	 */
	UPROPERTY(EditAnywhere, Instanced, BlueprintReadWrite, Category = "Composite", meta = (DisplayName = "Depth Processing", GetAllowedClasses = "GetAllowedDepthPassClasses"))
	TArray<TObjectPtr<UCompositePassBase>> DepthPasses;

	/** Resampling in depth distortion passes. Nearest avoids blending foreground/background depths; bilinear is opt-in. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Composite", AdvancedDisplay)
	ECompositeDepthTextureFilter DepthTextureFilter = ECompositeDepthTextureFilter::Nearest;

	/** Precision of intermediate and output textures. Defaults to 16F for media depth; select 32F when numeric range/precision requires it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Composite", AdvancedDisplay)
	ECompositeDepthPrecision DepthPrecision = ECompositeDepthPrecision::HalfFloat;

	/**
	 * Planar grid mesh cell counts. Lower resolutions trade reconstruction detail for performance.
	 *
	 * Raise this to the depth texture resolution when the material samples depth with nearest filtering.
	 * Vertices sit on cell centers, which coincide with texel centers only where the depth texture resolution
	 * divided by this resolution is odd; the default is half the plate, an even factor of two, whose vertices
	 * land back on texel boundaries where a nearest fetch resolves arbitrarily.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Composite", meta = (ClampMin = "1", UIMin = "1", ClampMax = "4096", UIMax = "4096"))
	FIntVector2 GridResolution;

	/* Depth texture sent to material. */
	UPROPERTY(EditAnywhere, BlueprintGetter = GetDepthTexture, BlueprintSetter = SetDepthTexture, Category = "Composite", meta = (AllowedClasses = "/Script/Engine.Texture2D, /Script/Engine.Texture2DDynamic, /Script/Engine.TextureRenderTarget2D, /Script/MediaAssets.MediaTexture"))
	TObjectPtr<UTexture> DepthTexture;

	/* Scale factor sent to material, to convert depth units into Unreal units. */
	UPROPERTY(EditAnywhere, BlueprintGetter = GetScaleFactor, BlueprintSetter = SetScaleFactor, Category = "Composite")
	float ScaleFactor = 1.0f;

protected:
	UE_API virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;

private:
	/** Persistent scene-material input. RGBA preserves numeric depth and any auxiliary channels. */
	UPROPERTY(Transient, DuplicateTransient, NonTransactional)
	TObjectPtr<UTextureRenderTarget2D> ProcessedDepthTexture;

	/** Source/context used to build the currently bound output; changes invalidate it even through direct property writes. */
	TWeakObjectPtr<UTexture> ProcessedSourceTexture;
	TWeakObjectPtr<ACompositeActor> ProcessedCompositeActor;

	/* Convert material to MID and update its parameters. */
	void UpdateMaterial();
};

#undef UE_API
