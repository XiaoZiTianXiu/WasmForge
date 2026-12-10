// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Dataflow/DataflowPendingWidgetFocus.h"
#include "SBaseCharacterFXEditorViewport.h"
#include "SCommonEditorViewportToolbarBase.h"
#include "Widgets/Notifications/SErrorText.h"

class UDataflowEditorMode;
class FDataflowConstructionScene;
class FDataflowConstructionViewportClient;
class SRichTextBlock;
class SErrorText;

struct FToolMenuSection;

// ----------------------------------------------------------------------------------

class SDataflowConstructionViewport : public SBaseCharacterFXEditorViewport, public ICommonEditorViewportToolbarInfoProvider
{
public:
	SLATE_BEGIN_ARGS(SDataflowConstructionViewport) {}
	SLATE_ARGUMENT(TSharedPtr<FDataflowConstructionViewportClient>, ViewportClient)
	SLATE_END_ARGS()

	SDataflowConstructionViewport();

	void Construct(const FArguments& InArgs, const FAssetEditorViewportConstructionArgs& InViewportConstructionArgs);

	// SWidget
	virtual void OnMouseEnter(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseLeave(const FPointerEvent& MouseEvent) override;

	// SEditorViewport
	virtual void BindCommands() override;
	virtual TSharedPtr<SWidget> BuildViewportToolbar() override;
	virtual TSharedPtr<IPreviewProfileController> CreatePreviewProfileController() override;
	virtual bool IsVisible() const override;
	virtual void OnFocusViewportToSelection() override;

	// ICommonEditorViewportToolbarInfoProvider
	virtual TSharedRef<class SEditorViewport> GetViewportWidget() override;
	virtual TSharedPtr<FExtender> GetExtenders() const override;
	virtual void OnFloatingButtonClicked() override;
	virtual void PopulateViewportOverlays(TSharedRef<SOverlay> Overlay) override;

	FText GetOverlayText() const;
	bool HasEditorModeMessage() const;
	FText GetEditorModeMessage() const;
	EVisibility GetEditorModeMessageVisibility() const;
	void FocusViewportToSelection(bool bInstant);

	TSharedPtr<FDataflowConstructionViewportClient> GetDataflowClient() const { return DataflowClient; }

private:
	static void BuildVisualizationMenu(FToolMenuSection& MenuSection);
	static void BuildViewMenu(FToolMenuSection& MenuSection);

	TWeakPtr<FDataflowConstructionScene> GetConstructionScene() const;

	TSharedPtr<FDataflowConstructionViewportClient> DataflowClient;

	/** Lets hovering this viewport give it the keyboard focus, see FDataflowPendingWidgetFocus. */
	FDataflowPendingWidgetFocus PendingFocus;

	/** Pointer to the box into which the overlay text items are added */
	TSharedPtr<SRichTextBlock> OverlayText;
	TSharedPtr<SErrorText> MessageWidget;

	UDataflowEditorMode* GetEdMode() const;
};

