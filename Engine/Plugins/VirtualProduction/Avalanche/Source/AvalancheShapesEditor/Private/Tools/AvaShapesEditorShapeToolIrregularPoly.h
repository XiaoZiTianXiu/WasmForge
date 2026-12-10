// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Tools/AvaShapesEditorShapeToolBase.h"
#include "AvaShapesEditorShapeToolIrregularPoly.generated.h"

UCLASS()
class UAvaShapesEditorShapeToolIrregularPoly : public UAvaShapesEditorShapeToolBase
{
	GENERATED_BODY()

public:
	UAvaShapesEditorShapeToolIrregularPoly();

protected:
	// The minimum dimension
	static constexpr float MinDim = 5;
	
	//~ Begin UAvaInteractiveToolsToolBase
	virtual void OnRegisterTool(IAvalancheInteractiveToolsModule* InAITModule) override;
	virtual void DrawHUD(FCanvas* InCanvas, IToolsContextRenderAPI* InRenderAPI) override;
	virtual void OnViewportPlannerUpdate() override;
	virtual void OnViewportPlannerComplete() override {} // Does nothing
	//~ End UAvaInteractiveToolsToolBase

	//~ Begin UAvaShapesEditorShapeToolBase
	virtual void SetShapeSize(AAvaShapeActor* InShapeActor, const FVector2D& InShapeSize) const override {}
	//~ End UAvaShapesEditorShapeToolBase

	int32 FindOverlappingPointIndex(const FVector2f& InPosition) const;

	void OnNewPointAdded();
	void UpdateTransientLineColor();
	void AddFinishedShape();
};
