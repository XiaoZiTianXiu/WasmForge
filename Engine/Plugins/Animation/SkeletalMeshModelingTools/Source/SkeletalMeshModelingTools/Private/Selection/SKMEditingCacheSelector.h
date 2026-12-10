// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Selection/DynamicMeshSelector.h"
#include "Selection/DynamicMeshPolygroupTransformer.h"
#include "Templates/PimplPtr.h"

#define UE_API SKELETALMESHMODELINGTOOLS_API

namespace UE::Geometry
{
	struct FDynamicSubmesh3;
	class FGroupTopology;
}

class USkeletalMeshEditingCache;
class USkeletalMeshModelingToolsEditorMode;

/**
 * Custom transformers that remap selection from editing-mesh space to preview-mesh space
 * before delegating to the base class. Only BeginTransform is overridden.
 */
class FSkeletalMeshEditingCacheSelectionTransformer : public FBasicDynamicMeshSelectionTransformer
{
public:
	const UE::Geometry::FDynamicSubmesh3* IsolationSubmeshMapping = nullptr;
	const UE::Geometry::FGroupTopology* PreviewGroupTopology = nullptr;
	UE_API virtual void BeginTransform(const UE::Geometry::FGeometrySelection& Selection) override;
	UE_API TArray<int32> GetTransformedEditingMeshVertices() const;
};

class FSkeletalMeshEditingCachePolygroupTransformer : public FDynamicMeshPolygroupTransformer
{
public:
	const UE::Geometry::FDynamicSubmesh3* IsolationSubmeshMapping = nullptr;
	const UE::Geometry::FGroupTopology* PreviewGroupTopology = nullptr;
	UE_API virtual void BeginTransform(const UE::Geometry::FGeometrySelection& Selection) override;
	UE_API TArray<int32> GetTransformedEditingMeshVertices() const;
};


/**
 * Dual-mesh selector for skeletal mesh editing.
 *
 * Base-class TargetMesh is the posed preview mesh (from UPreviewMesh's DynamicMeshComponent).
 * Spatial queries, hit testing, transformers, and rendering all use the preview mesh naturally.
 *
 * Selection IDs are always stored in editing-mesh (full mesh) space. When geometry isolation is
 * active, the preview mesh is a submesh with different IDs, so the selector remaps between the
 * two spaces via FDynamicSubmesh3 mappings. When no isolation is active, IDs are identical and
 * no remapping is needed.
 *
 * A separate EditingMesh reference provides access to the full unposed mesh for topology queries
 * and selection ID construction.
 */
class FSkeletalMeshEditingCacheSelector : public FBaseDynamicMeshSelector
{
public:
	UE_API virtual ~FSkeletalMeshEditingCacheSelector();

	/** Initialize from an editing cache. TargetMesh = preview mesh, stores editing mesh separately. */
	UE_API void InitializeFromEditingCache(
		FGeometryIdentifier InSourceGeometryIdentifier,
		USkeletalMeshEditingCache* InEditingCache,
		TFunction<FName()> InGetEditingMorphTargetFunc);

	/** Set the active submesh mapping for ID remapping. nullptr when isolation is not active. */
	UE_API void SetActiveSubmeshMapping(const UE::Geometry::FDynamicSubmesh3* InSubmeshMapping);

	// --- Lifecycle ---

	UE_API virtual void Shutdown() override;
	UE_API virtual bool Restore() override;

	// --- Selection topology overrides (use EditingMesh) ---

	UE_API virtual void InitializeSelectionFromPredicate(
		FGeometrySelection& SelectionInOut,
		TFunctionRef<bool(UE::Geometry::FGeoSelectionID)> SelectionIDPredicate,
		EInitializeSelectionMode InitializeMode = EInitializeSelectionMode::All,
		const FGeometrySelection* ReferenceSelection = nullptr) override;

	UE_API virtual void UpdateSelectionFromSelection(
		const FGeometrySelection& FromSelection,
		bool bAllowConversion,
		FGeometrySelectionEditor& SelectionEditor,
		const FGeometrySelectionUpdateConfig& UpdateConfig,
		UE::Geometry::FGeometrySelectionDelta* SelectionDelta = nullptr) override;

	UE_API virtual bool ConvertSelection(
		const FGeometrySelection& FromSelectionIn,
		FGeometrySelection& ToSelectionOut,
		const UE::Geometry::EEnumerateSelectionConversionParams ConversionParams) override;

	PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
	UE_EXPERIMENTAL(5.8, "Soft Selection is experimental while the API is under active development.")
	UE_API virtual void UpdateSoftSelection(
		FGeometrySelection& Selection,
		const FUpdateSoftSelectionConfig& InSoftSelectionConfig) override;
	PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS

	// --- Rendering overrides (remap editing IDs to preview IDs for visualization) ---

	/** Also passes the preview mesh component, which is what the visualizer draws over. */
	UE_API virtual TScriptInterface<IGeometrySelectionVisualizer> CreateVisualizer(UObject* Outer, UWorld* World) override;

	UE_API virtual void UpdateVisualizerSelection(
		IGeometrySelectionVisualizer* InVisualizer,
		const FGeometrySelection& Selection) override;

	UE_API virtual void UpdateVisualizerHover(
		IGeometrySelectionVisualizer* InVisualizer,
		const TOptional<FInputDeviceRayQueryInfo>& HoverRayInfo,
		const FGeometrySelection& CurrentSelection) override;

	UE_API virtual void AccumulateSelectionBounds(
		const FGeometrySelection& Selection,
		FGeometrySelectionBounds& BoundsInOut,
		bool bTransformToWorld) override;

	UE_API virtual void GetSelectionFrame(
		const FGeometrySelection& Selection,
		UE::Geometry::FFrame3d& SelectionFrame,
		bool bTransformToWorld) override;

	// --- Raycast overrides (hit preview mesh, emit editing-mesh IDs) ---

	UE_API virtual void UpdateSelectionViaRaycast(
		const FInputDeviceRayQueryInfo& RayInfo,
		FGeometrySelectionEditor& SelectionEditor,
		const FGeometrySelectionUpdateConfig& UpdateConfig,
		FGeometrySelectionUpdateResult& ResultOut) override;

	UE_DEPRECATED_OVERRIDE(5.9, "Use UpdateVisualizerHover to drive hover highlighting instead.")
	UE_API virtual void GetSelectionPreviewForRaycast(
		const FInputDeviceRayQueryInfo& RayInfo,
		FGeometrySelectionEditor& PreviewEditor) override;

	UE_API virtual void UpdateSelectionViaShape(
		const FWorldShapeQueryInfo& ShapeInfo,
		FGeometrySelectionEditor& SelectionEditor,
		const FGeometrySelectionUpdateConfig& UpdateConfig,
		FGeometrySelectionUpdateResult& ResultOut) override;

	UE_API virtual void UpdateSelectionViaRectangleMarquee(
		const FRectangleMarqueeQueryInfo& RectangleMarqueeInfo,
		FGeometrySelectionEditor& SelectionEditor,
		const FGeometrySelectionUpdateConfig& UpdateConfig,
		FGeometrySelectionUpdateResult& ResultOut) override;

	UE_API virtual void UpdateSelectionViaPolyLassoMarquee(
		const FPolyLassoMarqueeQueryInfo& PolyLassoMarqueeInfo,
		FGeometrySelectionEditor& SelectionEditor,
		const FGeometrySelectionUpdateConfig& UpdateConfig,
		FGeometrySelectionUpdateResult& ResultOut) override;

	// --- Loop override (walks the preview mesh while isolated, emits editing-mesh IDs) ---

	PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
	UE_EXPERIMENTAL(5.9, "Loop selection is experimental while the API is under active development.")
	UE_API virtual void UpdateSelectionViaLoop(
		uint64 FromElement,
		uint64 ToElement,
		FGeometrySelectionEditor& SelectionEditor,
		FGeometrySelectionUpdateResult& ResultOut) override;
	PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS

	// --- Transformation ---

	UE_API virtual IGeometrySelectionTransformer* InitializeTransformation(const FGeometrySelection& Selection) override;
	UE_API virtual void ShutdownTransformation(IGeometrySelectionTransformer* Transformer) override;

protected:
	// --- Editing Mesh State ---

	TWeakObjectPtr<UDynamicMesh> EditingMesh;
	FDelegateHandle EditingMesh_OnMeshChangedHandle;
	FGeometryIdentifier EditingMeshIdentifier;
	TPimplPtr<UE::Geometry::FGroupTopology> EditingGroupTopology;
	// Set while CommitMeshTransform writes to the editing mesh; such commits never change topology.
	bool bCommittingVertexOnlyEdit = false;

	UE_API const UE::Geometry::FGroupTopology* GetEditingMeshGroupTopology();
	UE_API void InvalidateEditingMeshCaches();

	// --- Preview Group Topology ---

	/** Replaces the base class preview mesh-changed binding so the preview group topology is rebuilt right after it is reset. */
	UE_API void BindPreviewMeshChangedHandler();
	/** While isolated, fills an empty preview group topology with the editing mesh corners forced, keeping corners and group edges one-to-one with the editing topology. */
	UE_API void RebuildPreviewGroupTopologyIfNeeded();

	// --- Submesh Mapping ---

	/** Non-owning pointer to the submesh mapping. nullptr when isolation is not active. */
	const UE::Geometry::FDynamicSubmesh3* ActiveSubmeshMapping = nullptr;

	// --- ID Remapping Helpers ---

	/** Remap from preview-mesh space to editing-mesh space. Identity when no submesh mapping active. */
	int32 RemapVertexToEditingMesh(int32 PreviewVertexID) const;
	int32 RemapTriangleToEditingMesh(int32 PreviewTriangleID) const;
	int32 RemapEdgeToEditingMesh(int32 PreviewEdgeID) const;

	/** Remap from editing-mesh space to preview-mesh space. Returns InvalidID if not in submesh. */
	int32 RemapVertexToPreviewMesh(int32 EditingVertexID) const;
	int32 RemapTriangleToPreviewMesh(int32 EditingTriangleID) const;

	// --- Isolation Change Handling ---

	FDelegateHandle OnIsolationChangedHandle;
	UE_API void HandleIsolationChanged();

	// --- Transformation State ---

	TWeakObjectPtr<USkeletalMeshEditingCache> WeakEditingCache;
	TFunction<FName()> GetEditingMorphTargetFunc;
	TSharedPtr<FBasicDynamicMeshSelectionTransformer> ActiveTransformer;
	UE_API void CommitMeshTransform(const TArray<int32>& TransformedEditingMeshVertices);

	friend class FSkeletalMeshEditingCacheSelectorFactory;
};


/**
 * Factory that constructs FSkeletalMeshEditingCacheSelector instances.
 */
class FSkeletalMeshEditingCacheSelectorFactory : public IGeometrySelectorFactory
{
public:
	UE_API void Init(USkeletalMeshModelingToolsEditorMode* InEditorMode);

	UE_API virtual bool CanBuildForTarget(FGeometryIdentifier TargetIdentifier) const override;
	UE_API virtual TUniquePtr<IGeometrySelector> BuildForTarget(FGeometryIdentifier TargetIdentifier) const override;

protected:
	TWeakObjectPtr<USkeletalMeshModelingToolsEditorMode> WeakEditorMode;
};

#undef UE_API
