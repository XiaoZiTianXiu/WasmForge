// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EaseCurveTool.h"
#include "Templates/SharedPointer.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class FText;
struct FKeyHandle;

namespace UE::EaseCurveTool
{

class FEaseCurveToolContextMenu;
class SEaseCurveEditor;
class SEaseCurvePreset;
class SEaseCurveTangents;

class SEaseCurveTool : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEaseCurveTool)
		: _ToolMode(EEaseCurveToolMode::DualKeyEdit)
		, _ToolOperation(EEaseCurveToolOperation::InOut)
		, _Host(EEaseCurveToolHost::Sidebar)
	{}
		SLATE_ATTRIBUTE(EEaseCurveToolMode, ToolMode)
		SLATE_ATTRIBUTE(EEaseCurveToolOperation, ToolOperation)
		SLATE_ARGUMENT(FEaseCurveTangents, InitialTangents)
		SLATE_ARGUMENT(EEaseCurveToolHost, Host)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<FEaseCurveTool>& InTool);

	void SetTangents(const FEaseCurveTangents& InTangents, EEaseCurveToolOperation InOperation,
		const bool bInSetEaseCurve, const bool bInBroadcastUpdate, const bool bInSetSequencerTangents) const;

	FEaseCurveTangents GetTangents() const;

	FKeyHandle GetSelectedKeyHandle() const;

	void ZoomToFit() const;

	void ResetTangentsAndNotify() const;

protected:
	TSharedRef<SWidget> ConstructCurveEditorPanel();

	FFrameRate GetDisplayRate() const;
	EEaseCurveToolOperation GetToolOperation() const;
	TOptional<FVector2D> GetEditorSize() const;

	bool GetGridSnap() const;
	int32 GetGridSize() const;
	bool GetAutoZoomToFit() const;

	bool CanEditCurve() const;
	TOptional<FText> GetErrorMessage() const;

	void HandleEditorTangentsChanged(const FEaseCurveTangents& InTangents) const;

	void OnStartTangentSpinBoxChanged(const double InNewValue) const;
	void OnStartTangentWeightSpinBoxChanged(const double InNewValue) const;
	void OnEndTangentSpinBoxChanged(const double InNewValue) const;
	void OnEndTangentWeightSpinBoxChanged(const double InNewValue) const;
	void OnBeginSliderMovement();
	void OnEndSliderMovement(const double InNewValue);

	void OnPresetChanged(const TSharedPtr<FEaseCurvePreset>& InPreset) const;
	void OnQuickPresetChanged(const TSharedPtr<FEaseCurvePreset>& InPreset) const;
	bool OnGetNewPresetTangents(FEaseCurveTangents& OutTangents) const;

	void OnEditorDragStart() const;
	void OnEditorDragEnd() const;

	FText GetStartText() const;
	FText GetStartTooltipText() const;
	FText GetEndText() const;
	FText GetEndTooltipText() const;

	//~ Begin SWidget
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	//~ End SWidget

	TWeakPtr<FEaseCurveTool> WeakTool;

	TAttribute<EEaseCurveToolMode> ToolMode;
	TAttribute<EEaseCurveToolOperation> ToolOperation;

	TSharedPtr<SEaseCurvePreset> CurvePresetWidget;
	TSharedPtr<SEaseCurveEditor> CurveEaseEditorWidget;
	TSharedPtr<SEaseCurveTangents> CurveTangentsWidget;

	TSharedPtr<FEaseCurveToolContextMenu> ContextMenu;

private:
	/** The host this widget was built for, fixed once the widget is built. The slot sizing is applied
	 * from it in Construct(), so anything that changed it later would leave that sizing behind. */
	EEaseCurveToolHost Host = EEaseCurveToolHost::Sidebar;
};

} // namespace UE::EaseCurveTool
