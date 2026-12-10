// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Tools/AvaShapesEditorShapeToolBase.h"
#include "AvaShapesEditorShapeAreaToolBase.generated.h"

class AActor;
class AAvaShapeActor;

UCLASS(Abstract)
class UAvaShapesEditorShapeAreaToolBase : public UAvaShapesEditorShapeToolBase
{
	GENERATED_BODY()

	using UAvaShapesEditorShapeToolBase::SpawnActor;

public:
	UAvaShapesEditorShapeAreaToolBase();

	//~ Begin UAvaInteractiveToolsToolBase
	virtual void OnViewportPlannerUpdate() override;
	virtual void OnViewportPlannerComplete() override;
	//~ End UAvaInteractiveToolsToolBase

protected:
	void UpdateShapeSize(AAvaShapeActor* InShapeActor) const;

	//~ Begin UAvaInteractiveToolsToolBase
	virtual AActor* SpawnActor(TSubclassOf<AActor> InActorClass, EAvaViewportStatus InViewportStatus, const FVector2f& InViewportPosition, bool bInPreview, FString* InActorLabelOverride = nullptr) override;
	//~ End UAvaInteractiveToolsToolBase
};
