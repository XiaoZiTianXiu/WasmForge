// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SEditorViewport.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

class FNiagaraBlueprintPreviewController;
class FNiagaraBlueprintPreviewViewportClient;

class SNiagaraBlueprintPreviewViewport : public SEditorViewport
{
public:
	SLATE_BEGIN_ARGS(SNiagaraBlueprintPreviewViewport) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, TWeakPtr<FNiagaraBlueprintPreviewController> InController);
	virtual ~SNiagaraBlueprintPreviewViewport() override;

	TWeakPtr<FNiagaraBlueprintPreviewController> GetController() const { return ControllerWeak; }

	void FocusOnSpawnedActor(bool bInstant);

	void ToggleOrbit();
	bool IsOrbitChecked() const;

protected:
	//~BEGIN: SEditorViewport
	virtual TSharedRef<FEditorViewportClient> MakeEditorViewportClient() override;
	virtual TSharedPtr<SWidget> BuildViewportToolbar() override;
	virtual TSharedPtr<IPreviewProfileController> CreatePreviewProfileController() override;
	virtual void OnFocusViewportToSelection() override;
	virtual void BindCommands() override;
	//~END: SEditorViewport

private:
	TWeakPtr<FNiagaraBlueprintPreviewController> ControllerWeak;
	TSharedPtr<FNiagaraBlueprintPreviewViewportClient> ViewportClient;
};
