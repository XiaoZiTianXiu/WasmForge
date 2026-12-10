// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IDetailCustomization.h"
#include "Input/Reply.h"
#include "Templates/SharedPointer.h"
#include "UnrealCanvasVersionManager.h"
#include "Widgets/Input/SComboBox.h"

class IPropertyHandle;

// Customizes the UUnrealCanvasBridgeSettings details panel in Editor Preferences >
// Plugins > Unreal Canvas Bridge with a Version Selection category (pinned-version
// dropdown, build server status, refresh button), and leaves out the build settings
// that hold no choice on this engine (UnrealCanvasSettingsVisibility.h).
class FUnrealCanvasBridgeSettingsCustomization : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance();

	FUnrealCanvasBridgeSettingsCustomization();
	virtual ~FUnrealCanvasBridgeSettingsCustomization() override;

	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;

private:
	/** Add the Version Selection category with its pinned-version dropdown, build server status and refresh button. */
	void AddVersionSelectionRows(IDetailLayoutBuilder& DetailBuilder);

	void OnVersionPickedFromSettings(TSharedPtr<FUnrealCanvasVersionInfo> NewVersion);
	FReply HandleRefreshVersionsClicked();

	/** Repopulate the pinned-version dropdown from the module's current version list. */
	void RebuildVersionOptions();

	TSharedPtr<IPropertyHandle> PinHandle;
	TSharedPtr<IPropertyHandle> ModeHandle;
	TSharedPtr<IPropertyHandle> ShowPreviewHandle;
	TArray<TSharedPtr<FUnrealCanvasVersionInfo>> VersionOptions;
	TSharedPtr<SComboBox<TSharedPtr<FUnrealCanvasVersionInfo>>> VersionCombo;

	/** "(use project default)" + discovered Config/<SharedFolderName>/ folder names. */
	TArray<TSharedPtr<FString>> OverrideOptions;
	TSharedPtr<SComboBox<TSharedPtr<FString>>> OverrideCombo;
	TSharedPtr<IPropertyHandle> OverrideHandle;

	FDelegateHandle OnRemoteVersionsChangedHandle;
};
