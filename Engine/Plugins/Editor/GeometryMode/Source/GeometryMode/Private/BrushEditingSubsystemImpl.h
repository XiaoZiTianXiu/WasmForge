// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Subsystems/BrushEditingSubsystem.h"

#include "BrushEditingSubsystemImpl.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogBrushEditing, Log, All);

struct HGeomPolyProxy;
struct HGeomEdgeProxy;
struct HGeomVertexProxy;

UCLASS()
class UBrushEditingSubsystemImpl : public UBrushEditingSubsystem
{
	GENERATED_BODY()

public:
	UBrushEditingSubsystemImpl();

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	virtual bool ProcessClickOnBrushGeometry(FEditorViewportClient* ViewportClient, HHitProxy* InHitProxy, const FViewportClick& Click) override;

	virtual void UpdateGeometryFromSelectedBrushes() override;
	virtual void UpdateGeometryFromBrush(ABrush* Brush) override;

	virtual bool IsGeometryEditorModeActive() const override;

	virtual void DeselectAllEditingGeometry() override;

	virtual bool HandleActorDelete() override;
private:

	bool ProcessClickOnGeomPoly(FEditorViewportClient* ViewportClient, HGeomPolyProxy* GeomHitProxy, const FViewportClick& Click);
	bool ProcessClickOnGeomEdge(FEditorViewportClient* ViewportClient, HGeomEdgeProxy* GeomHitProxy, const FViewportClick& Click);
	bool ProcessClickOnGeomVertex(FEditorViewportClient* ViewportClient, HGeomVertexProxy* GeomHitProxy, const FViewportClick& Click);

};
