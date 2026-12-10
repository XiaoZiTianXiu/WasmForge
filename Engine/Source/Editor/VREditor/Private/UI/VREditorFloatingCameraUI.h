// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Widgets/SWidget.h"
#include "UI/VREditorFloatingUI.h"
#include "VREditorFloatingCameraUI.generated.h"


PRAGMA_DISABLE_DEPRECATION_WARNINGS


class UVREditorBaseUserWidget;
class UVREditorUISystem;

typedef FName VREditorPanelID;

/**
 * Represents an interactive floating UI camera preview panel in the VR Editor
 */
UCLASS(Transient)
class AVREditorFloatingCameraUI : public AVREditorFloatingUI
{
	GENERATED_BODY()

public:

	/** The offset of this UI from its camera */
	UPROPERTY(EditDefaultsOnly, Category = "FloatingCameraUI")
	FVector OffsetFromCamera;

	AVREditorFloatingCameraUI(const FObjectInitializer& ObjectInitializer);
	void SetLinkedActor(class AActor* InActor);

	virtual FTransform MakeCustomUITransform() override;

private:
	UPROPERTY( )
	TWeakObjectPtr<AActor> LinkedActor;
};


PRAGMA_ENABLE_DEPRECATION_WARNINGS
