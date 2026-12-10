// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"
#include "DynamicWindMassDebugEditMode.h"
#include "SDynamicWindPhysicsCurveGraph.h"
#include "Templates/SharedPointer.h"
#include "Types/SlateEnums.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class FAssetEditorToolkit;
class ISkeletalMeshEditor;
class IPersonaPreviewScene;
class SVerticalBox;
template <typename ItemType> class SComboBox;

class SDynamicWindMassViewerPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SDynamicWindMassViewerPanel) {}
		SLATE_ARGUMENT(TWeakPtr<class FAssetEditorToolkit>, InHostingApp)
	SLATE_END_ARGS()

	virtual ~SDynamicWindMassViewerPanel() override;

	void Construct(const FArguments& InArgs);

	static FName TabId();
	static void CloseAllTabs();

private:
	ISkeletalMeshEditor* GetSkeletalMeshEditor() const;

	TSharedPtr<IPersonaPreviewScene> GetPreviewScene() const;

	void RebuildValues();

	void OnSelectedBonesChanged(const TArray<FName>& InBoneNames, ESelectInfo::Type InSelectInfo);

	void InvalidatePreview();

	void AddValueRow(const FText& Label, const FText& Value);

	FReply OnCopyValuesClicked();

	void OnFieldSelectionChanged(TSharedPtr<EDynamicWindMassViewerField> NewField, ESelectInfo::Type SelectInfo);
	FText GetFieldComboText() const;

	void OnConsoleVariablesChanged();

	void OnCurveModeSelectionChanged(TSharedPtr<EDynamicWindCurveMode> NewMode, ESelectInfo::Type SelectInfo);
	FText GetCurveModeComboText() const;

	void OnHeatFieldSelectionChanged(TSharedPtr<EDynamicWindHeatField> NewField, ESelectInfo::Type SelectInfo);
	FText GetHeatFieldComboText() const;

	/** Sweeps chain length through the shared resolve and pushes the sampled curves into the graph. */
	void RebuildCurveGraph(const class UDynamicWindSkeletalData* SkeletalData, int32 BoneIndex, bool bIsTrunkGroup, float BoneChainLength);

	TWeakPtr<FAssetEditorToolkit> HostingApp;

	static TArray<TWeakPtr<SDynamicWindMassViewerPanel>> LivePanels;

	TSharedPtr<FDynamicWindMassViewerState> ViewerState;

	TSharedPtr<SVerticalBox> ValueContainer;

	FString ValueClipboardText;
	TArray<TSharedPtr<EDynamicWindMassViewerField>> FieldOptions;
	TSharedPtr<SComboBox<TSharedPtr<EDynamicWindMassViewerField>>> FieldCombo;

	TArray<TSharedPtr<EDynamicWindCurveMode>> CurveModeOptions;
	TSharedPtr<SComboBox<TSharedPtr<EDynamicWindCurveMode>>> CurveModeCombo;
	bool bShowCurveGraph = false;

	TArray<TSharedPtr<EDynamicWindHeatField>> HeatFieldOptions;
	TSharedPtr<SComboBox<TSharedPtr<EDynamicWindHeatField>>> HeatFieldCombo;
	TSharedPtr<SDynamicWindPhysicsCurveGraph> CurveGraph;

	/** Rebuilds the graph when any console variable changes, since the defaults feed the resolve. */
	FConsoleVariableSinkHandle CVarSinkHandle;
};
