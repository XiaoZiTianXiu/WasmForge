// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorDragTools/FrustumSelectInteraction.h"
#include "ControlRigFrustumSelectInteraction.generated.h"

/**
 * Similar to its base class, this marquee select tool switches between LMB only and Ctrl + Alt + LMB to activate marquee selection.
 * Could potentially be used to add other custom logic.
 */
UCLASS(MinimalAPI, Transient)
class UControlRigFrustumSelectInteraction : public UFrustumSelectInteraction
{
	GENERATED_BODY()

public:
	UControlRigFrustumSelectInteraction();

	virtual void Initialize(UViewportInteractionsBehaviorSource* const InViewportInteractionsBehaviorSource) override;
	virtual void BeginDestroy() override;

	virtual TArray<FEditorModeID> GetUnsupportedModes() const override {return {};}

private:
	void OnControlRigEditorSettingChanged(UObject* InSettingsChanged, FPropertyChangedEvent& InPropertyChangedEvent);
	void UpdateBindings();
};

