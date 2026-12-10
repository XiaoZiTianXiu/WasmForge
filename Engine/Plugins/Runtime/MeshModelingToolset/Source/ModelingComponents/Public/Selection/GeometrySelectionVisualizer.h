// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Color.h"
#include "Misc/EnumClassFlags.h"
#include "UObject/Interface.h"

#include "GeometrySelectionVisualizer.generated.h"

class IToolsContextRenderAPI;
class UPrimitiveComponent;
class UWorld;

namespace UE
{
namespace Geometry
{

enum class EGeometrySelectionVisualizerDirtyFlags : uint8
{
	None = 0,

	Selection = 1 << 0,
	Selectable = 1 << 1,
	Hover = 1 << 2,
	SoftSelection = 1 << 3,
	MarqueePreview = 1 << 4,

	All = Selection | Selectable | Hover | SoftSelection | MarqueePreview,
};
ENUM_CLASS_FLAGS(EGeometrySelectionVisualizerDirtyFlags);

/** Defaults match UModelingToolsModeCustomizationSettings. */
struct FGeometrySelectionVisualizerStyle
{
	FLinearColor Unselected = FLinearColor(.068478f, 0.56478f, 0.708376f, .5f);
	FLinearColor Selected = FLinearColor(0.982251f, 0.672443f, 0.029557f, .5f);
	FLinearColor HoverOverSelected = FLinearColor(1.0f, 0.943014f, 0.74f);
	FLinearColor HoverOverUnselected = FLinearColor(1.0f, 0.25f, 0.712328f, .5f);
	FLinearColor SoftSelected = FLinearColor::Red;
};

} // end namespace Geometry
} // end namespace UE

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UGeometrySelectionVisualizer : public UInterface
{
	GENERATED_BODY()
};

class IGeometrySelectionVisualizer
{
	GENERATED_BODY()

public:
	virtual void SetEnabled(bool bEnabled) = 0;

	virtual void SetInActiveTransformation(bool bInActiveTransformation) = 0;

	virtual void MarkDirty(UE::Geometry::EGeometrySelectionVisualizerDirtyFlags Flags) = 0;

	virtual void SetStyle(const UE::Geometry::FGeometrySelectionVisualizerStyle& Style) = 0;

	virtual void SetShowBackFaces(bool bShowBackFaces) { }

	/**
	 * Set the component that renders the selected geometry. Visualizers that draw the geometry's edges may hide it in
	 * wireframe view modes while they are shown.
	 */
	virtual void SetMeshComponent(const UPrimitiveComponent* MeshComponent) { }

	virtual void Render(IToolsContextRenderAPI* RenderAPI) { }
};
