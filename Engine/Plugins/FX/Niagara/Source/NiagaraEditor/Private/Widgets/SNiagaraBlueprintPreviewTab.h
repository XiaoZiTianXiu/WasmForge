// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class FNiagaraBlueprintPreviewController;
class IDetailsView;
class SNiagaraBlueprintPreviewViewport;
class UNiagaraSystem;
struct FPropertyAndParent;
struct FPropertyChangedEvent;

class SNiagaraBlueprintPreviewTab : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SNiagaraBlueprintPreviewTab) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UNiagaraSystem* InSystem);
	virtual ~SNiagaraBlueprintPreviewTab() override;

private:
	const UClass* GetPickedClass() const;
	void OnSetPickedClass(const UClass* NewClass);

	FReply OnResetClicked();
	FReply OnPlayPauseClicked();
	FReply OnEditBlueprintClicked();
	bool CanEditBlueprint() const;
	const FSlateBrush* GetPlayPauseBrush() const;
	FText GetPlayPauseTooltip() const;

	TSharedRef<SWidget> BuildSettingsMenu();

	bool GetAutoInjectSystem() const;
	void SetAutoInjectSystem(bool bNew);
	bool GetOverrideSystemReferences() const;
	void SetOverrideSystemReferences(bool bNew);
	bool GetOverrideComponentAssets() const;
	void SetOverrideComponentAssets(bool bNew);
	bool GetShowAdvancedProperties() const;
	void SetShowAdvancedProperties(bool bNew);

	bool IsPropertyVisible(const FPropertyAndParent& InPropertyAndParent) const;

	void ToggleAutoInjectSystem();
	void ToggleOverrideSystemReferences();
	void ToggleOverrideComponentAssets();
	void ToggleShowAdvancedProperties();
	void ClearOverridesAndReset();

	void OnFinishedChangingProperties(const FPropertyChangedEvent& PropertyChangedEvent);
	void ClearUserOverrides();
	struct FNiagaraSystemBlueprintPreviewSettings* GetMutableSettings() const;

	void OnSpawnedActorChanged();

	TSharedPtr<FNiagaraBlueprintPreviewController> Controller;
	TSharedPtr<IDetailsView> DetailsView;
	TSharedPtr<SNiagaraBlueprintPreviewViewport> Viewport;

	FDelegateHandle SpawnedActorChangedHandle;
};
