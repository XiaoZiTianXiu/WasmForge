// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Transform.h"
#include "Misc/Optional.h"
#include "Selection/DynamicMeshSelectables.h"
#include "Selection/DynamicMeshSelectionVisibilityBufferCache.h"
#include "Selection/GeometrySelectionVisualizer.h"
#include "Selections/GeometrySelection.h"
#include "Templates/SharedPointer.h"
#include "UObject/Object.h"

#include "DynamicMeshSelectionVisualizer.generated.h"

struct FDynamicMeshChangeInfo;

namespace UE::Geometry
{
	class FDynamicMeshSelectionSceneViewExtension;
}

UCLASS(Transient)
class UDynamicMeshSelectionVisualizer : public UObject, public IGeometrySelectionVisualizer
{
	GENERATED_BODY()

public:
	virtual void SetEnabled(bool bInEnabled) override;
	virtual void SetInActiveTransformation(bool bInInActiveTransformation) override;
	virtual void MarkDirty(UE::Geometry::EGeometrySelectionVisualizerDirtyFlags InFlags) override;
	virtual void SetStyle(const UE::Geometry::FGeometrySelectionVisualizerStyle& InStyle) override;
	virtual void SetShowBackFaces(bool bInShowBackFaces) override;
	virtual void SetMeshComponent(const UPrimitiveComponent* InMeshComponent) override;

	void Initialize(UWorld* InWorld, UE::Geometry::FDynamicMeshSelectionVisibilityBufferCacheRef InVisibilityBufferCache);
	void Shutdown();

	void HandleSelectablesChanged(
		const FDynamicMeshChangeInfo& InChangeInfo, UE::Geometry::FDynamicMeshSelectables& InOutSelectables);

	bool IsSelectionDirty() const;
	bool IsHoverDirty() const;
	bool IsMarqueePreviewDirty() const;

	void SetLocalToWorld(const FTransform& InLocalToWorld);
	void SetSelection(
		const UE::Geometry::FGeometrySelection& InSelection, UE::Geometry::FDynamicMeshSelectables& InOutSelectables);
	void SetHover(UE::Geometry::FDynamicMeshSelectableBitMaskGPUPtr InHoverMask);
	void SetMarqueePreview(
		UE::Geometry::FDynamicMeshSelectableBitMaskGPUPtr InSelectableInRegionMask, UE::Geometry::EGeometrySelectionChangeType InChangeType);

private:
	bool IsPresented() const
	{
		return bEnabled;
	}

	void SetSelectable(
		const UE::Geometry::FDynamicMeshSelectables::FSelectionMode& InMode,
		UE::Geometry::FDynamicMeshSelectables& InOutSelectables);

	TSharedPtr<UE::Geometry::FDynamicMeshSelectionSceneViewExtension, ESPMode::ThreadSafe> ViewExtension;
	TOptional<UE::Geometry::FDynamicMeshSelectables::FSelectionMode> CurrentSelectionMode;

	UE::Geometry::EGeometrySelectionVisualizerDirtyFlags DirtyFlags =
		UE::Geometry::EGeometrySelectionVisualizerDirtyFlags::None;

	bool bEnabled = false;
};
