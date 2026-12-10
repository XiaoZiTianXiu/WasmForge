// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "GameFramework/Actor.h"
#include "Components/PrimitiveComponent.h"
#include "BakedShallowWaterSimulationComponent.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/TextureRenderTarget2DArray.h"
#include "Chaos/HeightField.h"
#include "PhysicsEngine/BodyInstance.h"
#include "Physics/PhysicsInterfaceCore.h"
#include "ShallowWaterRiverActor.generated.h"

#define UE_API WATERADVANCED_API

class UNiagaraComponent;
class UNiagaraSystem;
class AWaterBody;
class AWaterZone;
class ALandscape;
class UBodySetup;
class UWaterBodyComponent;
class UMaterialInterface;

UENUM(BlueprintType)
enum EShallowWaterRenderState : int
{
	WaterComponent,
	WaterComponentWithBakedSim,
	LiveSim,
	BakedSim,
	DebugRenderBottomContour,
	DebugRenderFoam,
};

UENUM(BlueprintType)
enum class EWaterInputPaintChannel : uint8
{
	Acceleration,	// SimPaintRT.R - scales local flow magnitude
	Drag,			// SimPaintRT.G - damps fast areas
	Sink,			// SimPaintRT.B - drains water (B, not A: the canvas additive blend uses CW_RGB and cannot write alpha)
	NormalMask,		// MaterialPaintRT.R - render-time normal blend mask
};


UCLASS(MinimalAPI, BlueprintType, HideCategories = (Physics, Replication, Input, Collision))
class UShallowWaterRiverComponent : public UPrimitiveComponent
{
	GENERATED_UCLASS_BODY()

public:

	UPROPERTY(EditAnywhere, Category = "Simulation", meta = (DisplayName = "Niagara River Simulation"))
	TObjectPtr <class UNiagaraSystem> NiagaraRiverSimulation;

	UPROPERTY(EditAnywhere, Category = "Simulation", meta = (DisplayName = "Resolution Max Axis"))
	int ResolutionMaxAxis;

	UPROPERTY(EditAnywhere, Category = "Simulation", meta = (DisplayName = "Source Width"))
	float SourceSize;

	UPROPERTY(EditAnywhere, Category = "Simulation", meta = (DisplayName = "Speed"))
	float SimSpeed = 10.f;

	UPROPERTY(EditAnywhere, Category = "Simulation", meta = (DisplayName = "Num Substeps"))
	int NumSteps = 10;

	UPROPERTY(EditAnywhere, Category = "Simulation", meta = (DisplayName = "Match Spline"))
	bool bMatchSpline = true;

	UPROPERTY(EditAnywhere, Category = "Simulation", meta = (DisplayName = "Match Spline Height Amount", EditCondition = "bMatchSpline"))
	float MatchSplineHeightAmount = 2.;

	UPROPERTY(EditAnywhere, Category = "Simulation", meta = (DisplayName = "Remove Outside Spline Amount", EditCondition = "bMatchSpline"))
	float RemoveOutsideSplineAmount = 50.;

	UPROPERTY(EditAnywhere, Category = "Simulation")
	bool bDisableCPUThrottling = true;

	UPROPERTY(EditAnywhere, Category = "Water", meta = (DisplayName = "Source River Water Bodies"))
	TArray<TSoftObjectPtr<AWaterBody>> SourceRiverWaterBodies;

	UPROPERTY(EditAnywhere, Category = "Water", meta = (DisplayName = "Sink River Water Bodies"))
	TArray<TSoftObjectPtr<AWaterBody>> SinkRiverWaterBodies;

	UPROPERTY(EditAnywhere, Category = "Rendering", meta = (DisplayName = "Render State"))
	TEnumAsByte<EShallowWaterRenderState> RenderState = EShallowWaterRenderState::WaterComponent;
	
	UPROPERTY(EditAnywhere, Category = "Rendering", meta = (DisplayName = "Baked Sim Material"))
	TObjectPtr <class UMaterialInstance> BakedSimMaterial;

	UPROPERTY(EditAnywhere, Category = "Rendering", meta = (DisplayName = "Baked UnderWater Sim Material"))
	TObjectPtr <class UMaterialInstance> BakedSimUnderWaterMaterial;

	UPROPERTY(EditAnywhere, Category = "Rendering", meta = (DisplayName = "Baked Sim River To Lake Transition Material"))
	TObjectPtr <class UMaterialInstance> BakedSimRiverToLakeTransitionMaterial;

	UPROPERTY(EditAnywhere, Category = "Rendering", meta = (DisplayName = "Baked Sim River To Ocean Transition Material"))
	TObjectPtr <class UMaterialInstance> BakedSimRiverToOceanTransitionMaterial;

	UPROPERTY(EditAnywhere, Category = "Rendering", meta = (DisplayName = "Spline River Material"))
	TObjectPtr <class UMaterialInstance> SplineRiverMaterial;

	UPROPERTY(EditAnywhere, Category = "Rendering", meta = (DisplayName = "Spline River To Lake Transition Material"))
	TObjectPtr <class UMaterialInstance> SplineRiverToLakeTransitionMaterial;

	UPROPERTY(EditAnywhere, Category = "Rendering", meta = (DisplayName = "Spline River To Ocean Transition Material"))
	TObjectPtr <class UMaterialInstance> SplineRiverToOceanTransitionMaterial;

	UPROPERTY(EditAnywhere, Category = "Rendering", meta = (DisplayName = "Spline River UnderWater Material"))
	TObjectPtr <class UMaterialInstance> SplineRiverUnderWaterMaterial;

	UPROPERTY(EditAnywhere, Category = "Rendering", meta = (DisplayName = "Smoothing Width"))
	int SmoothingWidth = 5;

	UPROPERTY(EditAnywhere, Category = "Rendering", meta = (DisplayName = "Smoothing Cutoff"))
	float SmoothingCutoff = 500.f;

	UPROPERTY()
	bool bUseVirtualTextures = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Rendering")
	bool bUseNormalMapVirtualTexture = true;

	UPROPERTY()
	FVector2D SimRes;

	UPROPERTY()
	float  SimDx;
	
	UPROPERTY()
	TObjectPtr<UTexture2D> BakedWaterSurfaceTexture;
	
	UPROPERTY()
	TObjectPtr<UTexture2D> BakedFoamTexture;

	UPROPERTY()
	TObjectPtr<UTexture2D> BakedWaterSurfaceNormalTexture;

	//UPROPERTY(EditAnywhere, Category = "Shallow Water")
	//TObjectPtr<UTexture2D> SignedDistanceToSplineTexture;

	// --- Input Painting (see ClaudeProjects/WaterInputPainting/SPEC.md) ---

	/** Resolution multiplier for the painted input textures, relative to the sim grid resolution. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Input Painting", meta = (ClampMin = "0.01", ClampMax = "1.0"))
	float InputPaintResolutionScale = 0.25f;

	/** Preview material bound to the water bodies while painting. Samples whichever canvas (SimPaintRT or
	 *  MaterialPaintRT) the active channel routes to via its PaintRT texture parameter, so one material
	 *  previews both the sim and material-mask channels. When left unset, a default is loaded transiently
	 *  (see DefaultPaintPreviewMaterial) without dirtying this serialized property. */
	UPROPERTY(EditAnywhere, Category = "Input Painting")
	TObjectPtr<UMaterialInterface> PaintPreviewMaterial;

	/** Object channel the paint brush line-traces against to find the water surface. Leave at the default
	 *  (ECC_WorldStatic) to auto-detect the water body's own object channel (e.g. FCC_Object_Water in
	 *  Fortnite); set explicitly only in projects that route water collision through a different channel. */
	UPROPERTY(EditAnywhere, AdvancedDisplay, Category = "Input Painting")
	TEnumAsByte<ECollisionChannel> InputPaintTraceChannel = ECC_WorldStatic;

	/** Runtime-resident: single-channel material paint mask sampled by the water material at render time.
	 *  Streamed as a virtual texture when bUseVirtualTextures is enabled. */
	UPROPERTY()
	TObjectPtr<UTexture2D> MaterialPaintTexture;

#if WITH_EDITORONLY_DATA
	/** Editor-only baked sim input texture (R=acceleration, G=drag, B=sink; alpha unused). Fed to the Niagara sim. */
	UPROPERTY()
	TObjectPtr<UTexture2D> SimPaintTexture;

	/** Editor-only non-virtual-texture companion to MaterialPaintTexture, baked only when that mask is a VT.
	 *  Used solely to re-seed MaterialPaintRT on paint re-entry, since a VT cannot be Canvas-sampled. */
	UPROPERTY()
	TObjectPtr<UTexture2D> MaterialPaintSeedTexture;

	/** Editor-only working canvas for the sim channels (RGBA16F). Transient: rebuilt when painting. */
	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> SimPaintRT;

	/** Editor-only working canvas for the material normal blend mask (R16F). Transient: rebuilt when painting. */
	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> MaterialPaintRT;

	/** Editor-only cached brush MID used to stamp into the paint canvases. */
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> InputPaintBrushMID;

	/** Transient fallback preview material, lazily loaded when PaintPreviewMaterial is unset. Kept separate
	 *  (and Transient) so defaulting the preview never writes into the serialized PaintPreviewMaterial and
	 *  dirties the user's level. */
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> DefaultPaintPreviewMaterial;

	/** Per-water-body restore state while paint preview is active (not reflected; weak ptrs are GC-safe). */
	struct FWaterBodyPaintPreviewState
	{
		TWeakObjectPtr<UWaterBodyComponent> WaterBodyComp;
		TWeakObjectPtr<UMaterialInterface> PriorMaterial;
		bool bPriorVisible = true;
	};
	TArray<FWaterBodyPaintPreviewState> InputPaintPreviewStates;
	bool bInputPaintPreviewActive = false;
	EWaterInputPaintChannel InputPaintPreviewChannel = EWaterInputPaintChannel::Acceleration;
	/** Render state to restore on exiting paint preview (preview forces WaterComponent to show the swap). */
	TEnumAsByte<EShallowWaterRenderState> InputPaintPriorRenderState = EShallowWaterRenderState::WaterComponent;
#endif // WITH_EDITORONLY_DATA

#if WITH_EDITORONLY_DATA
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Collisions")
	bool bUseCapture = true;

	/** When true, scene captures only run on initialization/reset instead of every frame. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Collisions")
	bool bCaptureOnlyOnReset = false;

	/** When true, the actor list is treated as an exclusion list (capture full scene minus listed actors) instead of a ShowOnly list. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Collisions")
	bool bBottomContourExclusionMode = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Collisions")
	bool bRecursivelyAddAttachedActors = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Collisions")
	TArray<TSoftObjectPtr<AActor>> BottomContourLandscapeActors;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Collisions", meta = (EditCondition = "!bBottomContourExclusionMode"))
	TArray<TSoftObjectPtr<AActor>> BottomContourActors;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Collisions", meta = (EditCondition = "!bBottomContourExclusionMode"))
	TArray<FName> BottomContourTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Collisions")
	float BottomContourCaptureOffset = 15000.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Collisions", meta = (DisplayName = "Scene Capture LOD Distance Factor"))
	float SceneCaptureLODDistanceFactor = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Collisions")
	TArray<TSoftObjectPtr<AActor>> DilatedBottomContourActors;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Collisions")
	TArray<FName> DilatedBottomContourTags;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Collisions")
	float BottomContourCollisionDilation = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Collisions", meta = (DisplayName = "Excluded Capture Actors", EditCondition = "bBottomContourExclusionMode"))
	TArray<TSoftObjectPtr<AActor>> ExcludedCaptureActors;
#endif // WITH_EDITORONLY_DATA

	/** When true, baking produces a heightfield collision surface instead of per-segment convex hulls. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Heightfield Collisions")
	bool bUseHeightfieldCollision = true;

	/** Resolution multiplier for heightfield collision (0-1). Lower values reduce detail but improve performance. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Heightfield Collisions", meta = (ClampMin = "0.01", ClampMax = "1.0"))
	float HeightfieldCollisionResolution = 0.5f;

	UE_API virtual void PostLoad() override;

	UE_API virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	UE_API virtual void BeginPlay() override;
	UE_API virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UE_API virtual void OnUnregister() override;

	UE_API void UpdateRenderState();

	UE_API void SetWaterMIDParameters(UMaterialInstanceDynamic* WaterMID);

	/** Compute the world-aligned, top-down transform of the sim region (world origin, world XY size,
	 *  and grid resolution) directly from the source/sink water bodies, without spinning up Niagara.
	 *  Lets the input-painting tool size/align its canvas before any sim runs. Returns false when there
	 *  are no valid water bodies or the region is degenerate. Mirrors the bounds/resolution math in Rebuild(). */
	UE_API bool ComputeSimTransform(FVector& OutOrigin, FVector2D& OutWorldSize, FIntPoint& OutRes) const;

#if WITH_EDITOR
	/** Build (or rebuild) the cached heightfield geometry from the baked sim and create the physics actor. */
	UE_API void BuildCollision();

	/** Expand convex collision on water body spline meshes to match the baked water surface height. */
	UE_API void ExpandConvexCollisionToWaterSurface();

	UE_API void Rebuild();

	UE_API void AddActorsToRawArray(const TArray<TSoftObjectPtr<AActor>>& ActorsArray, TArray<AActor*>& BottomContourActorsRawPtr);

	UE_API void AddTaggedActorsToArray(TArray<FName>& TagsToUse, TArray<AActor*>& BottomContourActorsRawPtr);

	UE_API void Bake();

	// --- Input Painting (editor-only; see ClaudeProjects/WaterInputPainting/SPEC.md) ---

	/** Allocate (or resize) the working paint canvases from ComputeSimTransform()*InputPaintResolutionScale,
	 *  seeding them from the baked input textures when present. Returns false if the region is invalid. */
	UE_API bool EnsureInputPaintCanvases();

	/** Ensure the river has a surface the paint brush can line-trace against (the heightfield physics
	 *  actor when bUseHeightfieldCollision, otherwise the water bodies' spline-mesh convex collision).
	 *  Re-registering the component (Render State edits, PIE round-trips) tears the heightfield down
	 *  without rebuilding it, leaving paint mode with nothing to hit; call this when painting starts. */
	UE_API void EnsureInputPaintCollision();

	/** Stamp the brush into the canvas/channel routed by Channel, at top-down UV with per-axis UV radius.
	 *  When bErase is true, the active channel is driven toward 0 (modulate) instead of accumulated. */
	UE_API void StampInputPaint(EWaterInputPaintChannel Channel, const FVector2D& UV, const FVector2D& RadiusUV, float Strength, bool bErase = false);

	/** Clear the canvas that owns Channel (the whole RGBA sim canvas, or the material canvas). */
	UE_API void ClearInputPaintCanvas(EWaterInputPaintChannel Channel);

	/** Bake the working canvases into SimPaintTexture (editor-only) and MaterialPaintTexture (runtime). */
	UE_API void BakeInputPaintTextures();

	/** True if HitActor is one of this river's source/sink water bodies (clamps painting to water). */
	UE_API bool IsPaintableWaterBody(const AActor* HitActor) const;

	/** Bind a preview material to the river's water bodies so painted strokes are visible live. */
	UE_API void BeginInputPaintPreview(EWaterInputPaintChannel Channel);

	/** Restore the water bodies' original materials/visibility after previewing. */
	UE_API void EndInputPaintPreview();

	/** Update the live preview to reflect the channel currently being painted (re-binds material if it crosses canvases). */
	UE_API void SetInputPaintPreviewChannel(EWaterInputPaintChannel Channel);

	UE_API void InitializeVirtualTexture(TObjectPtr<UTexture2D> InTexture);	

	UE_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;

	UFUNCTION()
	UE_API void OnWaterInfoTextureArrayCreated(const UTextureRenderTarget2DArray* InWaterInfoTexture);

	bool ShouldDisableCPUThrottling() { return true; }
#endif // WITH_EDITOR

	UFUNCTION(BlueprintCallable, Category = "Shallow Water River")
	UE_API void SetPaused(bool Pause);

	/**
	 * Returns the parameters needed to sample the baked water surface simulation texture.
	 * @param OutSystemPos					World-space reference point of the simulation grid (XY centre, Z bottom).
	 * @param OutWorldGridSize				World-space size of the simulation grid (X, Y).
	 * @param OutBakedWaterSurfaceTexture	The baked water surface texture to sample.
	 */
	UFUNCTION(BlueprintPure, Category = "Shallow Water River")
	UE_API void GetBakedWaterSimTextureSampleParameters(FVector& OutSystemPos, FVector2D& OutWorldGridSize, UTexture2D*& OutBakedWaterSurfaceTexture) const;

	/**
	 * Sets the baked water surface sample parameters (location, size and texture) on the given material
	 * instance dynamic, using the same parameter names this component uses when driving its water materials.
	 * @param MID	The material instance dynamic to write the parameters into.
	 */
	UFUNCTION(BlueprintCallable, Category = "Shallow Water River")
	UE_API void SetBakedWaterSimTextureSampleParametersOnMID(UMaterialInstanceDynamic* MID) const;

protected:
	// Asset can be set in Project Settings - Plugins - Water ShallowWaterSimulation
	UPROPERTY(BlueprintReadOnly, VisibleDefaultsOnly, Category = "Shallow Water")
	TObjectPtr<UNiagaraComponent> RiverSimSystem;

	UPROPERTY(BlueprintReadOnly, VisibleDefaultsOnly, Category = "Shallow Water")
	TObjectPtr<const UTextureRenderTarget2DArray> WaterInfoTexture;

	UPROPERTY(BlueprintReadOnly, VisibleDefaultsOnly, Category = "Shallow Water")
	TObjectPtr<UTextureRenderTarget2D> BakedWaterSurfaceRT;

	UPROPERTY(BlueprintReadOnly, VisibleDefaultsOnly, Category = "Shallow Water")
	TObjectPtr<UTextureRenderTarget2D> BakedFoamRT;

	UPROPERTY(BlueprintReadOnly, VisibleDefaultsOnly, Category = "Shallow Water")
	TObjectPtr<UTextureRenderTarget2D> BakedWaterSurfaceNormalRT;

	UPROPERTY(BlueprintReadOnly, VisibleDefaultsOnly, Category = "Shallow Water")
	TObjectPtr<UBakedShallowWaterSimulationComponent> BakedSim;

	UE_API bool QueryWaterAtSplinePoint(TSoftObjectPtr<AWaterBody> WaterBody, int SplinePoint, FVector& OutPos, FVector& OutTangent, float& OutWidth, float& OutDepth);
	UE_API void ConvertToVirtualTextures();

private:
	bool bIsInitialized;	
	bool bTickInitialize;
	bool bRenderStateTickInitialize;
	bool bCollisionBuiltThisSession;

	UPROPERTY()
	TSet <TSoftObjectPtr<AWaterBody>> AllWaterBodies;

	UPROPERTY()
	FVector2D WorldGridSize;

	UPROPERTY()
	FVector SystemPos;
	
	UPROPERTY()
	TObjectPtr<UTextureRenderTarget2D> NormalDetailRT;

	UPROPERTY()
	TObjectPtr<class UNiagaraSystem> OceanPatchSystem;

	/** Cached heightfield geometry, built once after baking. */
	Chaos::FHeightFieldPtr CachedHeightField;
	FVector CachedHeightFieldOrigin = FVector::ZeroVector;

	/** Heightfield physics actor - owned by this component, wired to resolve
	 *  as the first source water body for traces/overlaps. */
	FPhysicsActorHandle HeightfieldPhysicsActor;

	UPROPERTY(Transient)
	TObjectPtr<UBodySetup> HeightfieldBodySetup;

	FBodyInstance HeightfieldBodyInstance;
	bool bHeightfieldPhysicsActive = false;

	/** Build CachedHeightField geometry from BakedSim data at the given resolution multiplier. */
	void BuildHeightfieldGeometry(float ResolutionMultiplier);

	/** Create the Chaos heightfield physics actor from CachedHeightField.
	 *  Rebuilds geometry from BakedSim if not already cached.
	 *  Wires BodyInstance.OwnerComponent to the first water body's river component
	 *  so traces resolve to AWaterBody. */
	void CreateHeightfieldPhysicsActor();

	/** Destroy the heightfield physics actor and clean up. */
	void DestroyHeightfieldPhysicsActor();

	FDelegateHandle ShouldDisableCPUThrottlingDelegateHandle;

	// Find/create the level set renderer singleton actor as required. Return whether the found or created actor.
	TObjectPtr<UTextureRenderTarget2D> GetSharedFFTOceanPatchNormalRTFromSubsystem(UWorld* World);

#if WITH_EDITOR
	FBoxSphereBounds InitializeCaptureDI(const FName &DIName, TArray<AActor*> RawActorPtrArray, bool bExclusionMode = false);

	/** (Re)bind the preview material + params on the cached water bodies for the current preview channel. */
	void ApplyInputPaintPreview();

	/** RGBA selector for a paint channel (1 in the channel's canvas component, 0 elsewhere): Acceleration->R,
	 *  Drag->G, Sink->B, NormalMask->R (the material canvas is single-channel R). */
	static FLinearColor WaterInputPaintChannelMask(EWaterInputPaintChannel Channel);
#endif // WITH_EDITOR
	
	
};

UCLASS(MinimalAPI, BlueprintType, HideCategories = (Physics, Replication, Input, Collision))
class AShallowWaterRiver : public AActor
{
	GENERATED_UCLASS_BODY()

private:
	// Asset can be set in Project Settings - Plugins - Water ShallowWaterSimulation
	UPROPERTY(VisibleAnywhere, Category = "Shallow Water")
	TObjectPtr<UShallowWaterRiverComponent> ShallowWaterRiverComponent;
};

#undef UE_API
