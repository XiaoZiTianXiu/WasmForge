// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "PrimitiveSceneProxy.h"
#include "PrimitiveViewRelevance.h"
#include "Rendering/NaniteResources.h"
#include "RayTracingInstance.h"
#include "RayTracingGeometry.h"
#include "LocalVertexFactory.h"
#include "Matrix3x4.h"
#include "SkinningSceneExtensionProxy.h"

struct FPerInstanceRenderData;
class UStaticMeshComponent;
class USkinnedMeshComponent;
class UInstancedStaticMeshComponent;
class UHierarchicalInstancedStaticMeshComponent;
class USkinnedAsset;
class FSkeletalMeshObject;
class FSkeletalMeshRenderData;
class FSkeletalMeshLODRenderData;
class FTextureResource;
class UWorld;
enum ECollisionTraceFlag : int;
enum EMaterialDomain : int;
struct FStaticMeshVertexFactories;
using FStaticMeshVertexFactoriesArray = TArray<FStaticMeshVertexFactories>;
struct FStaticMeshVertexBuffers;
struct FStaticMeshSection;
class FStaticMeshSectionArray;
struct FStaticMeshSceneProxyDesc;
struct FInstancedStaticMeshSceneProxyDesc;
struct FSkinnedMeshSceneProxyDesc;
struct FRayTracingWPOInputs;

namespace Nanite
{

struct FMaterialAuditEntry
{
	UMaterialInterface* Material = nullptr;

	FName MaterialSlotName;
	int32 MaterialIndex = INDEX_NONE;

	uint8 bHasAnyError					: 1;
	uint8 bHasNullMaterial				: 1;
	uint8 bHasWorldPositionOffset		: 1;
	uint8 bHasUnsupportedBlendMode		: 1;
	uint8 bHasUnsupportedShadingModel	: 1;
	uint8 bHasPixelDepthOffset			: 1;
	uint8 bHasTranslucency				: 1;
	uint8 bHasTessellationEnabled		: 1;
	uint8 bHasVertexInterpolator		: 1;
	uint8 bHasVertexUVs					: 1;
	uint8 bHasPerInstanceRandomID		: 1;
	uint8 bHasPerInstanceCustomData		: 1;
	uint8 bHasInvalidUsage				: 1;

	FVector4f LocalUVDensities;
};

struct FMaterialAudit
{
	FString AssetName;
	TArray<FMaterialAuditEntry, TInlineAllocator<4>> Entries;
	UMaterialInterface* FallbackMaterial;
	uint8 bHasAnyError : 1;
	uint8 bHasMasked : 1;
	uint8 bHasTranslucent : 1;
	uint8 bHasSky : 1;
	uint8 bCompatibleWithLumenCardSharing : 1;

	FMaterialAudit()
		: FallbackMaterial(nullptr)
		, bHasAnyError(false)
		, bHasMasked(false)
		, bHasTranslucent(false)
		, bHasSky(false)
		, bCompatibleWithLumenCardSharing(false)
	{}

	// bAllowTranslucent defaults on: callers outside the engine opt in, they don't get gated silently.
	inline bool IsValid(bool bAllowMasked, bool bAllowTranslucent = true) const
	{
		return !bHasAnyError && !bHasSky && (bAllowMasked || !bHasMasked) && (bAllowTranslucent || !bHasTranslucent);
	}

	inline UMaterialInterface* GetMaterial(int32 MaterialIndex) const
	{
		if (Entries.IsValidIndex(MaterialIndex))
		{
			return Entries[MaterialIndex].Material;
		}

		return nullptr;
	}

	inline UMaterialInterface* GetSafeMaterial(int32 MaterialIndex) const
	{
		if (Entries.IsValidIndex(MaterialIndex))
		{
			const FMaterialAuditEntry& AuditEntry = Entries[MaterialIndex];
			return AuditEntry.bHasAnyError ? FallbackMaterial : AuditEntry.Material;
		}

		return nullptr;
	}

	inline bool HasPerInstanceRandomID(int32 MaterialIndex) const
	{
		if (Entries.IsValidIndex(MaterialIndex))
		{
			return Entries[MaterialIndex].bHasPerInstanceRandomID;
		}

		return false;
	}

	inline bool HasPerInstanceCustomData(int32 MaterialIndex) const
	{
		if (Entries.IsValidIndex(MaterialIndex))
		{
			return Entries[MaterialIndex].bHasPerInstanceCustomData;
		}

		return false;
	}

	inline FVector4f GetLocalUVDensities(int32 MaterialIndex) const
	{
		if (Entries.IsValidIndex(MaterialIndex))
		{
			return Entries[MaterialIndex].LocalUVDensities;
		}
		return FVector4f(1.0f);
	}

	inline bool HasTranslucency(int32 MaterialIndex) const
	{
		if (Entries.IsValidIndex(MaterialIndex))
		{
			return Entries[MaterialIndex].bHasTranslucency;
		}

		return false;
	}
};

ENGINE_API void AuditMaterials(const USkinnedMeshComponent* Component, FMaterialAudit& Audit, bool bSetMaterialUsage = true);
ENGINE_API void AuditMaterials(const UStaticMeshComponent* Component, FMaterialAudit& Audit, bool bSetMaterialUsage = true);
ENGINE_API void AuditMaterials(const FStaticMeshSceneProxyDesc* ProxyDesc, FMaterialAudit& Audit, bool bSetMaterialUsage = true);
ENGINE_API void AuditMaterials(const FSkinnedMeshSceneProxyDesc* ProxyDesc, FMaterialAudit& Audit, bool bSetMaterialUsage = true);

ENGINE_API bool IsSupportedBlendMode(EBlendMode Mode);
ENGINE_API bool IsSupportedBlendMode(const FMaterial& In);
ENGINE_API bool IsSupportedBlendMode(const FMaterialShaderParameters& In);
ENGINE_API bool IsSupportedBlendMode(const UMaterialInterface& In);
ENGINE_API bool IsSupportedMaterialDomain(EMaterialDomain Domain);
ENGINE_API bool IsSupportedShadingModel(FMaterialShadingModelField ShadingModelField);

ENGINE_API bool IsMaskingAllowed(UWorld* World, bool bForceNaniteForMasked);

/** Runtime switch (r.Nanite.AllowTranslucentMaterials) for whether meshes with translucent sections may render using Nanite. */
ENGINE_API bool IsTranslucencyAllowed();

enum EProxyRenderMode
{
	Allow,				//!< Fall back to rendering Nanite proxy meshes if Nanite is unsupported. (default)
	AllowForDebugging,	//!< Disable rendering if Nanite is enabled on a mesh but is unsupported, except for debug purpose
	Disallow			//!< Disable rendering if Nanite is enabled on a mesh but is unsupported.
};

ENGINE_API EProxyRenderMode GetProxyRenderMode();

struct FResourceMeshInfo
{
	TArray<uint32> SegmentMapping;

	uint32 NumClusters = 0;
	uint32 NumNodes = 0;
	uint32 NumVertices = 0;
	uint32 NumTriangles = 0;
	uint32 NumCurves = 0;
	uint32 NumMaterials = 0;
	uint32 NumSegments = 0;
	uint32 NumAssemblyTransforms = 0;

	uint32 NumResidentClusters = 0;
	uint32 MaxRayTracingCutClusters = 0;

	bool bAssembly = false;

	FDebugName DebugName;
};

struct FResourcePrimitiveInfo
{
	uint32 ResourceID = INDEX_NONE;
	uint32 HierarchyOffset = INDEX_NONE;
	uint32 AssemblyTransformOffset = INDEX_NONE;
	uint32 AssemblyTransformCount = 0;

	FResourcePrimitiveInfo() = default;
	ENGINE_API explicit FResourcePrimitiveInfo(const FResources& Resources);
};

enum class EFilterFlags : uint8
{
	None					= 0u,
	StaticMesh				= (1u << 0u),
	InstancedStaticMesh		= (1u << 1u),
	Foliage					= (1u << 2u),
	Grass					= (1u << 3u),
	Landscape				= (1u << 4u),
	StaticMobility			= (1u << 5u),
	NonStaticMobility		= (1u << 6u),
	SkeletalMesh			= (1u << 7u),
	All						= 0xFF
};

ENUM_CLASS_FLAGS(EFilterFlags)

class FSceneProxyBase : public FPrimitiveSceneProxy
{
public:
#if WITH_EDITOR
	enum class EHitProxyMode : uint8
	{
		MaterialSection,
		PerInstance,
	};
#endif

	struct FMaterialSection
	{
		FMaterialRenderProxy* RasterMaterialProxy = nullptr;
		FMaterialRenderProxy* ShadingMaterialProxy = nullptr;

	#if WITH_EDITOR
		HHitProxy* HitProxy = nullptr;
	#endif
		int32 MaterialIndex = INDEX_NONE;
		float MaxWPOExtent = 0.0f;

		FDisplacementScaling DisplacementScaling;
		FDisplacementFadeRange DisplacementFadeRange;

		FMaterialRelevance MaterialRelevance;
		FVector4f LocalUVDensities = FVector4f(1.0f);

		uint8 bHasPerInstanceRandomID		: 1 = false;
		uint8 bHasPerInstanceCustomData		: 1 = false;
		uint8 bHasVoxels					: 1	= false;
		uint8 bHasCurves					: 1	= false;
		uint8 bHidden						: 1 = false;
		uint8 bTranslucent					: 1 = false;
		uint8 bCastShadow					: 1 = false;
		uint8 bAlwaysEvaluateWPO			: 1 = false;
	#if WITH_EDITORONLY_DATA
		uint8 bSelected						: 1 = false;
	#endif

		ENGINE_API void ResetToDefaultMaterial(bool bShading = true, bool bRaster = true);

		inline bool IsProgrammableRaster(bool bEvaluateWPO) const
		{
			return IsVertexProgrammableRaster(bEvaluateWPO) || IsPixelProgrammableRaster();
		}

		inline bool IsVertexProgrammableRaster(bool bEvaluateWPO) const
		{
			const bool bEnableWPO = (bEvaluateWPO && MaterialRelevance.bUsesWorldPositionOffset);
			const bool bEnableVertexUVs = MaterialRelevance.bUsesCustomizedUVs && IsPixelProgrammableRaster();
			return bEnableWPO || bEnableVertexUVs || MaterialRelevance.bUsesDisplacement || MaterialRelevance.bUsesFirstPersonInterpolation;
		}

		inline bool IsPixelProgrammableRaster() const
		{
			// NOTE: MaterialRelevance.bTwoSided does not go into bHasPixelProgrammableRaster
			// because we want only want this flag to control culling, not a full raster bin
			return MaterialRelevance.bUsesPixelDepthOffset || MaterialRelevance.bMasked;
		}
	};

public:

	FSceneProxyBase(const FPrimitiveSceneProxyDesc& Desc)
	: FPrimitiveSceneProxy(Desc)
	{
		bIsNaniteMesh  = true;
		bIsAlwaysVisible = SupportsAlwaysVisible();
		bHasVertexProgrammableRaster = false;
		bHasPixelProgrammableRaster = false;
		bHasDynamicDisplacement = false;
		bHasVoxels = false;
		bHasCurves = false;
		bReverseCulling = false;
		bHasPerClusterDisplacementFallbackRaster = false;
		bImplementsStreamableAssetGathering = true;
	#if WITH_EDITOR
		bHasSelectedInstances = false;
	#endif
	}

	FSceneProxyBase(const UPrimitiveComponent* Component)
	: FPrimitiveSceneProxy(Component)
	{
		bIsNaniteMesh  = true;
		bIsAlwaysVisible = SupportsAlwaysVisible();
		bHasVertexProgrammableRaster = false;
		bHasPixelProgrammableRaster = false;
		bHasDynamicDisplacement = false;
		bHasVoxels = false;
		bHasCurves = false;
		bReverseCulling = false;
		bHasPerClusterDisplacementFallbackRaster = false;
		bImplementsStreamableAssetGathering = true;
	#if WITH_EDITOR
		bHasSelectedInstances = false;
	#endif
	}

	virtual ~FSceneProxyBase() = default;

#if WITH_EDITOR
	ENGINE_API virtual HHitProxy* CreateHitProxies(IPrimitiveComponent* Component, TArray<TRefCountPtr<HHitProxy>>& OutHitProxies) override;
	ENGINE_API virtual HHitProxy* CreateHitProxies(UPrimitiveComponent* Component, TArray<TRefCountPtr<HHitProxy>>& OutHitProxies) override;
#endif

	inline bool IsVisibleInNanite() const
	{
#if !WITH_EDITOR
		return IsDrawnInGame() || CastsHiddenShadow() || IsVisibleInLumenScene();
#else
		return true;
#endif
	}

	virtual bool IsUsingDistanceCullFade() const override
	{
		// Disable distance cull fading, as this is not supported anyways (and it has CPU overhead)
		return false;
	}

	virtual bool CanBeOccluded() const override
	{
		// Disable slow occlusion paths(Nanite does its own occlusion culling)
		return false;
	}

	inline bool HasVertexProgrammableRaster() const
	{
		return bHasVertexProgrammableRaster;
	}

	inline bool HasPixelProgrammableRaster() const
	{
		return bHasPixelProgrammableRaster;
	}

	inline bool HasProgrammableRaster() const
	{
		return HasVertexProgrammableRaster() || HasPixelProgrammableRaster();
	}

	inline bool HasDynamicDisplacement() const
	{
		return bHasDynamicDisplacement;
	}

	inline bool HasVoxels() const
	{
		return bHasVoxels;
	}

	inline bool HasCurves() const
	{
		return bHasCurves;
	}

	inline const TArray<FMaterialSection>& GetMaterialSections() const
	{
		return MaterialSections;
	}

#if WITH_EDITORONLY_DATA
	inline bool HasSelectedMaterialSections() const
	{
		return MaterialSections.ContainsByPredicate([](const FMaterialSection& Sec) {
			return Sec.bSelected;
		});
	}
#endif

	inline TArray<FMaterialSection>& GetMaterialSections()
	{
		return MaterialSections;
	}

	inline int32 GetMaterialMaxIndex() const
	{
		return MaterialMaxIndex;
	}

	inline EFilterFlags GetFilterFlags() const
	{
		return FilterFlags;
	}

	bool IsCullingReversedByComponent() const override
	{
#if SUPPORT_REVERSE_CULLING_IN_NANITE
		return bReverseCulling;
#else
		return false;
#endif
	}

	inline const FMaterialRelevance& GetCombinedMaterialRelevance() const
	{
		return CombinedMaterialRelevance;
	}

	virtual FResourceMeshInfo GetResourceMeshInfo() const = 0;
	virtual FResourcePrimitiveInfo GetResourcePrimitiveInfo() const = 0;

	inline void SetRayTracingId(uint32 InRayTracingId) { RayTracingId = InRayTracingId; }
	inline uint32 GetRayTracingId() const { return RayTracingId; }

	inline void SetRayTracingDataOffset(uint32 InRayTracingDataOffset) { RayTracingDataOffset = InRayTracingDataOffset; }
	inline uint32 GetRayTracingDataOffset() const { return RayTracingDataOffset; }

	ENGINE_API virtual void GetStreamableRenderAssetInfo(const FBoxSphereBounds& PrimitiveBounds, TArray<FStreamingRenderAssetPrimitiveInfo>& OutStreamableRenderAssets) const override;
#if WITH_EDITOR
	inline const TConstArrayView<const FHitProxyId> GetHitProxyIds() const
	{
		return HitProxyIds;
	}

	inline EHitProxyMode GetHitProxyMode() const
	{
		return HitProxyMode;
	}

	inline bool HasSelectedInstances() const
	{
		return bHasSelectedInstances;
	}
#endif

	// Nanite always uses LOD 0, and performs custom LOD streaming.
	virtual uint8 GetCurrentFirstLODIdx_RenderThread() const override { return 0; }

	inline float GetPixelProgrammableDistance() const
	{
		return HasPixelProgrammableRaster() ? PixelProgrammableDistance : 0.0f;
	}

	ENGINE_API float GetMaterialDisplacementFadeOutSize() const;

	inline bool HasPerClusterDisplacementFallbackRaster() const
	{
		return bHasPerClusterDisplacementFallbackRaster;
	}

protected:
	ENGINE_API void DrawStaticElementsInternal(FStaticPrimitiveDrawInterface* PDI, const FLightCacheInterface* LCI);
	ENGINE_API void OnMaterialsUpdated(bool bOverrideMaterialRelevance = false);
	ENGINE_API bool SupportsAlwaysVisible() const;

#if RHI_RAYTRACING
	ENGINE_API virtual void SetupRayTracingMaterials(TArray<FMeshBatch>& OutMaterials) const;
#endif

protected:
	TArray<FMaterialSection> MaterialSections;

#if WITH_EDITOR
	TArray<FHitProxyId> HitProxyIds;
	EHitProxyMode HitProxyMode = EHitProxyMode::MaterialSection;
#endif
	int32 MaterialMaxIndex = INDEX_NONE;
	uint32 InstanceWPODisableDistance = 0;
	float PixelProgrammableDistance = 0.0f;
	float MaterialDisplacementFadeOutSize = 0.0f;
	EFilterFlags FilterFlags = EFilterFlags::None;
	uint8 bHasVertexProgrammableRaster : 1;
	uint8 bHasPixelProgrammableRaster : 1;
	uint8 bHasDynamicDisplacement : 1;
	uint8 bHasVoxels : 1;
	uint8 bHasCurves : 1;
	uint8 bReverseCulling : 1;
	uint8 bHasPerClusterDisplacementFallbackRaster : 1;
#if WITH_EDITOR
	uint8 bHasSelectedInstances : 1;
#endif

private:
	uint32 RayTracingId = INDEX_NONE;
	uint32 RayTracingDataOffset = INDEX_NONE;
};

class FSceneProxy : public FSceneProxyBase
{
public:
	using Super = FSceneProxyBase;

	ENGINE_API FSceneProxy(const FMaterialAudit& MaterialAudit, const FStaticMeshSceneProxyDesc& ProxyDesc, const TSharedPtr<FInstanceDataSceneProxy, ESPMode::ThreadSafe>& InInstanceDataSceneProxy = {});
	ENGINE_API FSceneProxy(const FMaterialAudit& MaterialAudit, const FInstancedStaticMeshSceneProxyDesc& ProxyDesc);

	ENGINE_API FSceneProxy(const FMaterialAudit& MaterialAudit, UStaticMeshComponent* Component, const TSharedPtr<FInstanceDataSceneProxy, ESPMode::ThreadSafe>& InInstanceDataSceneProxy = {});
	ENGINE_API FSceneProxy(const FMaterialAudit& MaterialAudit, UInstancedStaticMeshComponent* Component);
	ENGINE_API FSceneProxy(const FMaterialAudit& MaterialAudit, UHierarchicalInstancedStaticMeshComponent* Component);

	ENGINE_API virtual ~FSceneProxy();

public:
	// FPrimitiveSceneProxy interface.
	ENGINE_API virtual SIZE_T GetTypeHash() const override;
	ENGINE_API virtual FPrimitiveViewRelevance	GetViewRelevance(const FSceneView* View) const override;
	ENGINE_API virtual void GetLightRelevance(const FLightSceneProxy* LightSceneProxy, bool& bDynamic, bool& bRelevant, bool& bLightMapped, bool& bShadowMapped) const override;
	ENGINE_API virtual void GetStreamableRenderAssetInfo(const FBoxSphereBounds& PrimitiveBounds, TArray<FStreamingRenderAssetPrimitiveInfo>& OutStreamableRenderAssets) const override;
	virtual bool CanApplyStreamableRenderAssetScaleFactor() const override { return true; }
	
#if WITH_EDITOR
	ENGINE_API virtual HHitProxy* CreateHitProxies(UPrimitiveComponent* Component,TArray<TRefCountPtr<HHitProxy> >& OutHitProxies) override;
	ENGINE_API virtual HHitProxy* CreateHitProxies(IPrimitiveComponent* ComponentInterface,TArray<TRefCountPtr<HHitProxy> >& OutHitProxies) override;
#endif
	ENGINE_API virtual void DrawStaticElements(FStaticPrimitiveDrawInterface* PDI) override;
	ENGINE_API virtual void GetDynamicMeshElements(const TArray<const FSceneView*>& Views, const FSceneViewFamily& ViewFamily, uint32 VisibilityMap, FMeshElementCollector& Collector) const override;

	ENGINE_API virtual void GetPreSkinnedLocalBounds(FBoxSphereBounds& OutBounds) const override;

#if NANITE_ENABLE_DEBUG_RENDERING
	/** Sets up a collision FMeshBatch for a specific LOD and element. */
	ENGINE_API virtual bool GetCollisionMeshElement(
		int32 LODIndex,
		int32 BatchIndex,
		int32 ElementIndex,
		uint8 InDepthPriorityGroup,
		const FMaterialRenderProxy* RenderProxy,
		FMeshBatch& OutMeshBatch) const;
#endif

#if RHI_RAYTRACING
	ENGINE_API virtual bool HasRayTracingRepresentation() const override;
	virtual bool IsRayTracingRelevant() const override { return true; }
	virtual bool IsRayTracingStaticRelevant() const override { return !bDynamicRayTracingGeometry; }
	ENGINE_API virtual void GetDynamicRayTracingInstances(FRayTracingInstanceCollector& Collector) override;
	ENGINE_API virtual ERayTracingPrimitiveFlags GetRayTracingPrimitiveFlags() override;
	ENGINE_API virtual void GetStaticRayTracingInstances(FStaticRayTracingInstances& OutRayTracingInstances) override;
	ENGINE_API virtual RayTracing::FGeometryGroupHandle GetRayTracingGeometryGroupHandle() const override;
#endif

	ENGINE_API virtual uint32 GetMemoryFootprint() const override;

	virtual void GetLCIs(FLCIArray& LCIs) override
	{
		FLightCacheInterface* LCI = &MeshInfo;
		LCIs.Add(LCI);
	}

	ENGINE_API virtual void GetDistanceFieldAtlasData(const FDistanceFieldVolumeData*& OutDistanceFieldData, float& SelfShadowBias) const override;
	ENGINE_API virtual bool HasDistanceFieldRepresentation() const override;

	ENGINE_API virtual const FCardRepresentationData* GetMeshCardRepresentation() const override;

	ENGINE_API virtual int32 GetLightMapCoordinateIndex() const override;

	ENGINE_API virtual FResourceMeshInfo GetResourceMeshInfo() const override;
	ENGINE_API virtual FResourcePrimitiveInfo GetResourcePrimitiveInfo() const override;

	ENGINE_API virtual bool GetInstanceDrawDistanceMinMax(FVector2f& OutCullRange) const override;
	ENGINE_API virtual bool GetInstanceWorldPositionOffsetDisableDistance(float& OutWPODisableDistance) const override;

	ENGINE_API virtual void SetWorldPositionOffsetDisableDistance_GameThread(int32 NewValue) override;

	ENGINE_API virtual void SetEvaluateWorldPositionOffsetInRayTracing(FRHICommandListBase& RHICmdList, bool bEvaluate);

	ENGINE_API virtual void SetInstanceCullDistance_RenderThread(float StartCullDistance, float EndCullDistance) override;

	ENGINE_API virtual FInstanceDataUpdateTaskInfo *GetInstanceDataUpdateTaskInfo() const override;

	virtual FUintVector2 GetMeshPaintTextureDescriptor() const override { return MeshPaintTextureDescriptor; }

	const UStaticMesh* GetStaticMesh() const
	{
		return StaticMesh;
	}

protected:
	ENGINE_API virtual void CreateRenderThreadResources(FRHICommandListBase& RHICmdList) override;
	
	ENGINE_API virtual void OnEvaluateWorldPositionOffsetChanged_RenderThread() override;

#if RHI_RAYTRACING
	FRayTracingWPOInputs GetRayTracingWPOInputs(bool bEvaluateWorldPositionOffsetInRayTracing) const;
#endif

	class FMeshInfo : public FLightCacheInterface
	{
	public:
		FMeshInfo(const FStaticMeshSceneProxyDesc& InProxyDesc);

		// FLightCacheInterface.
		ENGINE_API virtual FLightInteraction GetInteraction(const FLightSceneProxy* LightSceneProxy) const override;

	private:
		TArray<FGuid> IrrelevantLights;
	};

	ENGINE_API bool IsCollisionView(const FEngineShowFlags& EngineShowFlags, bool& bDrawSimpleCollision, bool& bDrawComplexCollision) const;

#if RHI_RAYTRACING
	ENGINE_API int32 GetFirstValidRaytracingGeometryLODIndex(ERayTracingMode RayTracingMode, bool bForDynamicUpdate = false) const;
	ENGINE_API virtual void SetupFallbackRayTracingMaterials(int32 LODIndex, TArray<FMeshBatch>& OutMaterials) const;
	ENGINE_API void GetDynamicRayTracingInstances_Internal(FRayTracingInstanceCollector& Collector, FRWBuffer* DynamicVertexBuffer = nullptr, bool bUpdateRayTracingGeometry = true);
#endif // RHI_RAYTRACING

#if RHI_RAYTRACING || NANITE_ENABLE_DEBUG_RENDERING
	ENGINE_API bool IsReversedCullingNeeded(bool bUseReversedIndices) const;
#endif

protected:
	FMeshInfo MeshInfo;

	const FResources* Resources = nullptr;

	const FStaticMeshRenderData* RenderData;
	const FDistanceFieldVolumeData* DistanceFieldData;
	const FCardRepresentationData* CardRepresentationData;
	
	/** Whether CardRepresentationData is generated at runtime */
	uint32 bHasRuntimeCardRepresentationData : 1;
	uint32 bHasMaterialErrors : 1;
	
	uint32 MeshPaintTextureCoordinateIndex : 2;

	const UStaticMesh* StaticMesh = nullptr;

	/** Untransformed bounds of the static mesh */
	FBoxSphereBounds StaticMeshBounds;

	FTextureResource* MeshPaintTextureResource = nullptr;
	FUintVector2 MeshPaintTextureDescriptor = FUintVector2(0, 0);

	uint32 MinDrawDistance = 0;
	uint32 EndCullDistance = 0;

	/** Minimum LOD index to use.  Clamped to valid range [0, NumLODs - 1]. */
	int32 ClampedMinLOD;

#if RHI_RAYTRACING
	ENGINE_API void CreateDynamicRayTracingGeometries(FRHICommandListBase& RHICmdList);
	ENGINE_API void ReleaseDynamicRayTracingGeometries();

	TArray<FRayTracingGeometry> DynamicRayTracingGeometries;
	UE_DEPRECATED(5.8, "Coarse Mesh Streaming is deprecated.")
	Nanite::CoarseMeshStreamingHandle CoarseMeshStreamingHandle = INDEX_NONE;
	TArray<FMeshBatch> CachedRayTracingMaterials;
	int16 CachedRayTracingMaterialsLODIndex = INDEX_NONE;

	bool bSupportRayTracing : 1 = false;
	bool bHasRayTracingRepresentation : 1 = false;
	bool bDynamicRayTracingGeometry : 1 = false;
#endif

	TSharedPtr<FInstanceDataSceneProxy, ESPMode::ThreadSafe> InstanceDataSceneProxy; 

#if NANITE_ENABLE_DEBUG_RENDERING
	UObject* Owner;

	/** LightMap resolution used for VMI_LightmapDensity */
	int32 LightMapResolution;

	/** Body setup for collision debug rendering */
	UBodySetup* BodySetup;

	/** Collision trace flags */
	ECollisionTraceFlag CollisionTraceFlag;

	/** Collision Response of this component */
	FCollisionResponseContainer CollisionResponse;

	/**
	 * The ForcedLOD set in the static mesh editor, copied from the mesh component
	 */
	int32 ForcedLodModel;

	/** LOD used for collision */
	int32 LODForCollision;

	/** Draw mesh collision if used for complex collision */
	uint32 bDrawMeshCollisionIfComplex : 1;

	/** Draw mesh collision if used for simple collision */
	uint32 bDrawMeshCollisionIfSimple : 1;
#endif

#if RHI_RAYTRACING || NANITE_ENABLE_DEBUG_RENDERING
	class FFallbackLODInfo
	{
	public:
		/** Information about an element of a LOD. */
		struct FSectionInfo
		{
			/** Default constructor. */
			FSectionInfo()
				: MaterialProxy(nullptr)
			#if WITH_EDITOR
				, bSelected(false)
				, HitProxy(nullptr)
			#endif
			{}

			/** The material with which to render this section. */
			FMaterialRenderProxy* MaterialProxy;

		#if WITH_EDITOR
			/** True if this section should be rendered as selected (editor only). */
			bool bSelected;

			/** The editor needs to be able to individual sub-mesh hit detection, so we store a hit proxy on each mesh. */
			HHitProxy* HitProxy;
		#endif

		#if WITH_EDITORONLY_DATA
			// The material index from the component. Used by the texture streaming accuracy viewmodes.
			int32 MaterialIndex;
		#endif
		};

		/** Per-section information. */
		TArray<FSectionInfo, TInlineAllocator<1>> Sections;

		/** Vertex color data for this LOD (or NULL when not overridden), FStaticMeshComponentLODInfo handles the release of the memory */
		FColorVertexBuffer* OverrideColorVertexBuffer;

		TUniformBufferRef<FLocalVertexFactoryUniformShaderParameters> OverrideColorVFUniformBuffer;

		FFallbackLODInfo(
			const FStaticMeshSceneProxyDesc& InProxyDesc,
			const FStaticMeshVertexBuffers& InVertexBuffers,
			const FStaticMeshSectionArray& InSections,
			const FStaticMeshVertexFactories& InVertexFactories,
			int32 InLODIndex,
			int32 InClampedMinLOD
		);
	};

#endif

#if RHI_RAYTRACING
	TArray<FFallbackLODInfo> RayTracingFallbackLODs;
#endif

#if NANITE_ENABLE_DEBUG_RENDERING
	TArray<FFallbackLODInfo> FallbackLODs;
#endif
};

class FSkinnedSceneProxy
	: public FSceneProxyBase
{
public:
	using Super = FSceneProxyBase;
	
	ENGINE_API FSkinnedSceneProxy(
		const FMaterialAudit& MaterialAudit,
		const USkinnedMeshComponent* InComponent,
		FSkeletalMeshRenderData* InRenderData,
		bool bAllowScaling = true
	);

	ENGINE_API FSkinnedSceneProxy(
		const FMaterialAudit& MaterialAudit,
		const FSkinnedMeshSceneProxyDesc& InMeshDesc,
		FSkeletalMeshRenderData* InRenderData,
		bool bAllowScaling = true
	);

	ENGINE_API virtual ~FSkinnedSceneProxy();

public:
	// FPrimitiveSceneProxy interface.
	ENGINE_API virtual void CreateRenderThreadResources(FRHICommandListBase& RHICmdList) override;
	ENGINE_API virtual void DestroyRenderThreadResources() override;
	ENGINE_API virtual SIZE_T GetTypeHash() const override;
	ENGINE_API virtual FPrimitiveViewRelevance	GetViewRelevance(const FSceneView* View) const override;
#if WITH_EDITOR
	ENGINE_API virtual HHitProxy* CreateHitProxies(UPrimitiveComponent* Component, TArray<TRefCountPtr<HHitProxy> >& OutHitProxies) override;
#endif
	ENGINE_API virtual void DrawStaticElements(FStaticPrimitiveDrawInterface* PDI) override;
	ENGINE_API virtual void GetDynamicMeshElements(const TArray<const FSceneView*>& Views, const FSceneViewFamily& ViewFamily, uint32 VisibilityMap, FMeshElementCollector& Collector) const override;

	ENGINE_API virtual void GetPreSkinnedLocalBounds(FBoxSphereBounds& OutBounds) const override;

	virtual bool CanApplyStreamableRenderAssetScaleFactor() const override { return true; }

	/** Render the bones of the skeleton for debug display */
	ENGINE_API void DebugDrawSkeleton(int32 ViewIndex, FMeshElementCollector& Collector, const FEngineShowFlags& EngineShowFlags) const;

	ENGINE_API virtual uint32 GetMemoryFootprint() const override;

	ENGINE_API virtual FResourceMeshInfo GetResourceMeshInfo() const override;
	ENGINE_API virtual FResourcePrimitiveInfo GetResourcePrimitiveInfo() const override;

	ENGINE_API virtual bool GetInstanceWorldPositionOffsetDisableDistance(float& OutWPODisableDistance) const override;
	ENGINE_API virtual void SetWorldPositionOffsetDisableDistance_GameThread(int32 NewValue) override;

	FSkinningSceneExtensionProxy* GetSkinningSceneExtensionProxy() const override final
	{
		if (IsVisibleInNanite())
		{
			return SceneExtensionProxy.Get();
		}
		return nullptr;
	}
	
	FSkeletalMeshObject* GetMeshObject() const
	{
		return MeshObject;
	}

	USkinnedAsset* GetSkinnedAsset() const
	{
		return SkinnedAsset;
	}

	ENGINE_API virtual FDesiredLODLevel GetDesiredLODLevel_RenderThread(const FSceneView* View) const final override;

	ENGINE_API virtual uint8 GetCurrentFirstLODIdx_RenderThread() const final override;

#if RHI_RAYTRACING
	int32 GetFirstValidStaticRayTracingGeometryLODIndex() const;

	ENGINE_API virtual void SetupFallbackRayTracingMaterials(int32 LODIndex, bool bUseStaticRayTracingGeometry, bool bWillCacheInstance, TArray<FMeshBatch>& OutMaterials) const;

	virtual bool HasRayTracingRepresentation() const override { return bHasRayTracingRepresentation; }
	virtual bool IsRayTracingRelevant() const override { return true; }
	virtual bool IsRayTracingStaticRelevant() const override { return !bDynamicRayTracingGeometry; }
	ENGINE_API virtual void GetDynamicRayTracingInstances(FRayTracingInstanceCollector& Collector) override;
	ENGINE_API virtual ERayTracingPrimitiveFlags GetRayTracingPrimitiveFlags() override;
	ENGINE_API virtual void GetStaticRayTracingInstances(FStaticRayTracingInstances& OutRayTracingInstances) override;
	ENGINE_API virtual RayTracing::FGeometryGroupHandle GetRayTracingGeometryGroupHandle() const override;
	ENGINE_API virtual TArray<FRayTracingGeometry*> GetStaticRayTracingGeometries() const override;
#endif

	ENGINE_API virtual const FCardRepresentationData* GetMeshCardRepresentation() const override;

protected:

	ENGINE_API void UpdateLumenCardsFromBounds(bool bMostlyTwoSided);

	const FResources* Resources = nullptr;
	FSkeletalMeshObject* MeshObject = nullptr;
	USkinnedAsset* SkinnedAsset = nullptr;
	TUniquePtr<FSkinningSceneExtensionProxy> SceneExtensionProxy;
	FSkeletalMeshRenderData* RenderData = nullptr;

	FBoxSphereBounds PreSkinnedLocalBounds;

	FCardRepresentationData* CardRepresentationData = nullptr;

#if RHI_RAYTRACING
	TArray<FMeshBatch> CachedRayTracingMaterials;
	int16 CachedRayTracingMaterialsLODIndex = INDEX_NONE;

	struct FSkinnedFallbackLODInfo
	{
		struct FSectionInfo
		{
			const FMaterialRenderProxy* MaterialProxy = nullptr;
		};

		TArray<FSectionInfo, TInlineAllocator<1>> Sections;
	};

	TArray<FSkinnedFallbackLODInfo> RayTracingFallbackLODs;
#endif

	uint32 NaniteResourceID = INDEX_NONE;
	uint32 NaniteHierarchyOffset = INDEX_NONE;

	uint32 InstanceWPODisableDistance = 0;

	uint16 NumLODs = 1;

	uint8 bDynamicRayTracingGeometry : 1 = true;
	uint8 bHasRayTracingRepresentation : 1 = true;

#if !(UE_BUILD_SHIPPING || UE_BUILD_TEST)
	TOptional<FLinearColor> DebugDrawColor;
	uint8 bDrawDebugSkeleton : 1;
#endif
};

struct FSkinnedSceneProxyDelegates
{
	ENGINE_API static TMulticastDelegate<void(const FSkinnedSceneProxy*)> OnCreateRenderThreadResources;
	ENGINE_API static TMulticastDelegate<void(const FSkinnedSceneProxy*)> OnDestroyRenderThreadResources;
};

} // namespace Nanite
