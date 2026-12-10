// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SDynamicWindMassViewerPanel.h"

#include "Animation/DebugSkelMeshComponent.h"
#include "DynamicWindSkeletalData.h"
#include "EditorModeManager.h"
#include "Engine/SkeletalMesh.h"
#include "IPersonaPreviewScene.h"
#include "IPersonaToolkit.h"
#include "ISkeletalMeshEditor.h"
#include "ReferenceSkeleton.h"
#include "Styling/AppStyle.h"
#include "Framework/Docking/TabManager.h"
#include "Toolkits/AssetEditorToolkit.h"
#include "Widgets/Docking/SDockTab.h"
#include "HAL/PlatformApplicationMisc.h"
#include "HAL/IConsoleManager.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "DynamicWindMassViewer"

namespace DynamicWindMassViewer
{
	static FText FieldToText(EDynamicWindMassViewerField Field)
	{
		switch (Field)
		{
		case EDynamicWindMassViewerField::Subtree:
			return LOCTEXT("FieldSubtree", "Subtree (Aggregated)");
		case EDynamicWindMassViewerField::Self:
		default:
			return LOCTEXT("FieldSelf", "Self (Per-Bone)");
		}
	}

	static FText VectorText(const FVector3f& Value)
	{
		return FText::FromString(FString::Printf(TEXT("(%.1f, %.1f, %.1f) cm"), Value.X, Value.Y, Value.Z));
	}

	static FText HeatFieldToText(EDynamicWindHeatField Field)
	{
		switch (Field)
		{
		case EDynamicWindHeatField::ModalFrequency:
			return LOCTEXT("HeatModalFrequency", "Heat: Modal Frequency (Hz)");
		case EDynamicWindHeatField::Fallback:
			return LOCTEXT("HeatFallback", "Heat: Legacy Fallback Bones");
		case EDynamicWindHeatField::SettlingTime:
			return LOCTEXT("HeatSettling", "Heat: Settling Time");
		case EDynamicWindHeatField::BounceCount:
			return LOCTEXT("HeatBounces", "Heat: Bounces");
		case EDynamicWindHeatField::Mass:
			return LOCTEXT("HeatMass", "Heat: Mass (kg)");
		case EDynamicWindHeatField::DragArea:
			return LOCTEXT("HeatDragArea", "Heat: Drag Area (m2)");
		case EDynamicWindHeatField::Frequency:
		default:
			return LOCTEXT("HeatFrequency", "Heat: Frequency (Hz)");
		}
	}

	static FText CurveModeToText(EDynamicWindCurveMode Mode)
	{
		switch (Mode)
		{
		case EDynamicWindCurveMode::SettlingTime:
			return LOCTEXT("CurveSettling", "Graph: Settling Time vs Length");
		case EDynamicWindCurveMode::BounceCount:
			return LOCTEXT("CurveBounces", "Graph: Bounces vs Length");
		case EDynamicWindCurveMode::Frequency:
		default:
			return LOCTEXT("CurveFrequency", "Graph: Frequency vs Length");
		}
	}

	// From zero so short bones still fall inside the plot, out past the trunk knee band.
	static constexpr float SweepMinLength = 0.0f;
	static constexpr float SweepMaxLength = 30.0f;
	static constexpr int32 SweepSamples   = 96;

	static const FLinearColor BaseCurveColor(0.20f, 0.75f, 1.00f, 1.0f);
	static const FLinearColor TipCurveColor(1.00f, 0.85f, 0.25f, 1.0f);

	static float SampleForMode(const FDynamicWindResolvedBonePhysics& Resolved, EDynamicWindCurveMode Mode)
	{
		switch (Mode)
		{
		case EDynamicWindCurveMode::SettlingTime:
			return Resolved.SimulatedSettlingTimeSeconds;
		case EDynamicWindCurveMode::BounceCount:
			// Oscillations before the motion decays. The settling coupling holds this flat along the ramp, so a
			// slope here is a clamp biting rather than the gradient.
			return Resolved.FrequencyHz * Resolved.SimulatedSettlingTimeSeconds;
		case EDynamicWindCurveMode::Frequency:
		default:
			return Resolved.FrequencyHz;
		}
	}

	// Trunk and branch resolve from different defaults, so the curve is only meaningful with the group named.
	static FText AxisLabelForMode(EDynamicWindCurveMode Mode, bool bIsTrunkGroup)
	{
		const FText Group = bIsTrunkGroup
			? LOCTEXT("GroupTrunk", "trunk")
			: LOCTEXT("GroupBranch", "branch");

		switch (Mode)
		{
		case EDynamicWindCurveMode::SettlingTime:
			return FText::Format(LOCTEXT("AxisSettling", "{0}: seconds vs chain length (m)"), Group);
		case EDynamicWindCurveMode::BounceCount:
			return FText::Format(LOCTEXT("AxisBounces", "{0}: oscillations vs chain length (m)"), Group);
		case EDynamicWindCurveMode::Frequency:
		default:
			return FText::Format(LOCTEXT("AxisFrequency", "{0}: Hz vs chain length (m)"), Group);
		}
	}
}

FName SDynamicWindMassViewerPanel::TabId()
{
	static const FName Name(TEXT("DynamicWindMassViewer"));
	return Name;
}

TArray<TWeakPtr<SDynamicWindMassViewerPanel>> SDynamicWindMassViewerPanel::LivePanels;

void SDynamicWindMassViewerPanel::CloseAllTabs()
{
	// Iterated over a copy: closing a tab can destroy a panel, and the destructor mutates LivePanels.
	// Panels that survive stay tracked, so their destructors still find themselves.
	const TArray<TWeakPtr<SDynamicWindMassViewerPanel>> PanelsToClose = LivePanels;

	for (const TWeakPtr<SDynamicWindMassViewerPanel>& WeakPanel : PanelsToClose)
	{
		const TSharedPtr<SDynamicWindMassViewerPanel> Panel = WeakPanel.Pin();
		if (!Panel.IsValid())
		{
			continue;
		}
		const TSharedPtr<FAssetEditorToolkit> Toolkit = Panel->HostingApp.Pin();
		if (!Toolkit.IsValid())
		{
			continue;
		}

		// Deactivated here rather than left to the panel destructor, which Slate may defer past the
		// point where the mode type is unregistered.
		Toolkit->GetEditorModeManager().DeactivateMode(FDynamicWindMassDebugEditMode::ModeId);

		if (const TSharedPtr<FTabManager> TabManager = Toolkit->GetTabManager())
		{
			if (const TSharedPtr<SDockTab> Tab = TabManager->FindExistingLiveTab(FTabId(TabId())))
			{
				Tab->RequestCloseTab();
			}
		}
	}
}

SDynamicWindMassViewerPanel::~SDynamicWindMassViewerPanel()
{
	IConsoleManager::Get().UnregisterConsoleVariableSink_Handle(CVarSinkHandle);

	LivePanels.RemoveAll([](const TWeakPtr<SDynamicWindMassViewerPanel>& WeakPanel)
	{
		return !WeakPanel.IsValid();
	});

	if (ISkeletalMeshEditor* Editor = GetSkeletalMeshEditor())
	{
		FEditorModeTools& ModeManager = Editor->GetEditorModeManager();
		FDynamicWindMassDebugEditMode* Mode =
			static_cast<FDynamicWindMassDebugEditMode*>(ModeManager.GetActiveMode(FDynamicWindMassDebugEditMode::ModeId));
		if (Mode != nullptr && Mode->IsViewerState(ViewerState))
		{
			ModeManager.DeactivateMode(FDynamicWindMassDebugEditMode::ModeId);
		}
	}
}

void SDynamicWindMassViewerPanel::Construct(const FArguments& InArgs)
{
	HostingApp = InArgs._InHostingApp;
	ViewerState = MakeShared<FDynamicWindMassViewerState>();
	LivePanels.Add(SharedThis(this));

	FieldOptions.Add(MakeShared<EDynamicWindMassViewerField>(EDynamicWindMassViewerField::Self));
	FieldOptions.Add(MakeShared<EDynamicWindMassViewerField>(EDynamicWindMassViewerField::Subtree));

	CurveModeOptions.Add(MakeShared<EDynamicWindCurveMode>(EDynamicWindCurveMode::Frequency));
	CurveModeOptions.Add(MakeShared<EDynamicWindCurveMode>(EDynamicWindCurveMode::SettlingTime));
	CurveModeOptions.Add(MakeShared<EDynamicWindCurveMode>(EDynamicWindCurveMode::BounceCount));

	HeatFieldOptions.Add(MakeShared<EDynamicWindHeatField>(EDynamicWindHeatField::Frequency));
	HeatFieldOptions.Add(MakeShared<EDynamicWindHeatField>(EDynamicWindHeatField::ModalFrequency));
	HeatFieldOptions.Add(MakeShared<EDynamicWindHeatField>(EDynamicWindHeatField::Fallback));
	HeatFieldOptions.Add(MakeShared<EDynamicWindHeatField>(EDynamicWindHeatField::SettlingTime));
	HeatFieldOptions.Add(MakeShared<EDynamicWindHeatField>(EDynamicWindHeatField::BounceCount));
	HeatFieldOptions.Add(MakeShared<EDynamicWindHeatField>(EDynamicWindHeatField::Mass));
	HeatFieldOptions.Add(MakeShared<EDynamicWindHeatField>(EDynamicWindHeatField::DragArea));

	if (ISkeletalMeshEditor* Editor = GetSkeletalMeshEditor())
	{
		FEditorModeTools& ModeManager = Editor->GetEditorModeManager();
		ModeManager.ActivateMode(FDynamicWindMassDebugEditMode::ModeId);
		if (FDynamicWindMassDebugEditMode* Mode = static_cast<FDynamicWindMassDebugEditMode*>(ModeManager.GetActiveMode(FDynamicWindMassDebugEditMode::ModeId)))
		{
			Mode->SetViewerState(ViewerState);
		}
	}

	if (const TSharedPtr<IPersonaPreviewScene> PreviewScene = GetPreviewScene())
	{
		PreviewScene->RegisterOnSelectedBonesChanged(
			FOnSelectedBonesChanged::CreateSP(this, &SDynamicWindMassViewerPanel::OnSelectedBonesChanged));
	}

	// The resolve reads the default frequency and settling CVars, so a console edit has to redraw both views.
	CVarSinkHandle = IConsoleManager::Get().RegisterConsoleVariableSink_Handle(
		FConsoleCommandDelegate::CreateSP(this, &SDynamicWindMassViewerPanel::OnConsoleVariablesChanged));

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		.Padding(6.0f)
		[
			SNew(SVerticalBox)

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(2.0f)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("PanelTitle", "Dynamic Wind - Bone Mass / CoM / CoP"))
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(2.0f)
			[
				SAssignNew(FieldCombo, SComboBox<TSharedPtr<EDynamicWindMassViewerField>>)
				.OptionsSource(&FieldOptions)
				.InitiallySelectedItem(FieldOptions[0])
				.OnSelectionChanged(this, &SDynamicWindMassViewerPanel::OnFieldSelectionChanged)
				.OnGenerateWidget_Lambda([](TSharedPtr<EDynamicWindMassViewerField> InField)
				{
					return SNew(STextBlock).Text(DynamicWindMassViewer::FieldToText(*InField));
				})
				[
					SNew(STextBlock).Text(this, &SDynamicWindMassViewerPanel::GetFieldComboText)
				]
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(2.0f)
			[
				SNew(SBox)
				.Visibility_Lambda([this]() { return bShowCurveGraph ? EVisibility::Visible : EVisibility::Collapsed; })
				[
				SAssignNew(CurveModeCombo, SComboBox<TSharedPtr<EDynamicWindCurveMode>>)
				.OptionsSource(&CurveModeOptions)
				.InitiallySelectedItem(CurveModeOptions[0])
				.OnSelectionChanged(this, &SDynamicWindMassViewerPanel::OnCurveModeSelectionChanged)
				.OnGenerateWidget_Lambda([](TSharedPtr<EDynamicWindCurveMode> InMode)
				{
					return SNew(STextBlock).Text(DynamicWindMassViewer::CurveModeToText(*InMode));
				})
				[
					SNew(STextBlock).Text(this, &SDynamicWindMassViewerPanel::GetCurveModeComboText)
				]
				]
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(2.0f)
			[
				SNew(SBox)
				.Visibility_Lambda([this]() { return bShowCurveGraph ? EVisibility::Visible : EVisibility::Collapsed; })
				[
					SAssignNew(CurveGraph, SDynamicWindPhysicsCurveGraph)
				]
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(2.0f)
			[
				SAssignNew(HeatFieldCombo, SComboBox<TSharedPtr<EDynamicWindHeatField>>)
				.OptionsSource(&HeatFieldOptions)
				.InitiallySelectedItem(HeatFieldOptions[0])
				.IsEnabled_Lambda([this]() { return ViewerState->bShowHeatMap; })
				.OnSelectionChanged(this, &SDynamicWindMassViewerPanel::OnHeatFieldSelectionChanged)
				.OnGenerateWidget_Lambda([](TSharedPtr<EDynamicWindHeatField> InField)
				{
					return SNew(STextBlock).Text(DynamicWindMassViewer::HeatFieldToText(*InField));
				})
				[
					SNew(STextBlock).Text(this, &SDynamicWindMassViewerPanel::GetHeatFieldComboText)
				]
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(2.0f)
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([this]() { return ViewerState->bShowHeatMap ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this](ECheckBoxState NewState)
				{
					ViewerState->bShowHeatMap = (NewState == ECheckBoxState::Checked);
					InvalidatePreview();
				})
				[
					SNew(STextBlock).Text(LOCTEXT("ShowHeatMap", "Heat Map Overlay"))
				]
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(2.0f)
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 6.0f, 0.0f)
				[
					SNew(STextBlock).Text(LOCTEXT("HeatScaleLabel", "Heat scale: blue 0 to red"))
				]

				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				[
					SNew(SSpinBox<float>)
					.MinValue(0.01f)
					.MaxValue(100.0f)
					.MinSliderValue(0.5f)
					.MaxSliderValue(30.0f)
					.IsEnabled_Lambda([this]() { return ViewerState->bShowHeatMap; })
					.Value_Lambda([this]() { return ViewerState->GetHeatRangeMax(ViewerState->HeatField); })
					.OnValueChanged_Lambda([this](float NewValue)
					{
						ViewerState->GetHeatRangeMax(ViewerState->HeatField) = NewValue;
						InvalidatePreview();
					})
				]
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(2.0f)
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([this]() { return ViewerState->bShowCenterOfMass ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this](ECheckBoxState NewState)
				{
					ViewerState->bShowCenterOfMass = (NewState == ECheckBoxState::Checked);
					InvalidatePreview();
				})
				[
					SNew(STextBlock).Text(LOCTEXT("ShowCoM", "Show Center of Mass (sphere of the bone's own volume)"))
				]
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(2.0f)
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([this]() { return ViewerState->bShowDragAreaDisc ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this](ECheckBoxState NewState)
				{
					ViewerState->bShowDragAreaDisc = (NewState == ECheckBoxState::Checked);
					InvalidatePreview();
				})
				[
					SNew(STextBlock).Text(LOCTEXT("ShowDragDisc", "Show Drag Area Disc (true scale)"))
				]
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(2.0f)
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([this]() { return ViewerState->bShowDirectionalAreaFunction ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this](ECheckBoxState NewState)
				{
					ViewerState->bShowDirectionalAreaFunction = (NewState == ECheckBoxState::Checked);
					InvalidatePreview();
				})
				[
					SNew(STextBlock).Text(LOCTEXT("ShowDirectionalAreaFunction", "Show Directional SGGX Function"))
				]
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(2.0f)
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([this]() { return ViewerState->bShowDirectionalOcclusion ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this](ECheckBoxState NewState)
				{
					ViewerState->bShowDirectionalOcclusion = (NewState == ECheckBoxState::Checked);
					InvalidatePreview();
				})
				[
					SNew(STextBlock).Text(LOCTEXT("ShowDirectionalOcclusion", "Show Directional Occlusion (blue = sheltered, red = exposed)"))
				]
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(2.0f)
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([this]() { return ViewerState->bShowSectionRing ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this](ECheckBoxState NewState)
				{
					ViewerState->bShowSectionRing = (NewState == ECheckBoxState::Checked);
					InvalidatePreview();
				})
				[
					SNew(STextBlock).Text(LOCTEXT("ShowSectionRing", "Show Cross-Section Ring (true scale)"))
				]
			]


			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(2.0f)
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([this]() { return ViewerState->bShowCenterOfPressure ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this](ECheckBoxState NewState)
				{
					ViewerState->bShowCenterOfPressure = (NewState == ECheckBoxState::Checked);
					InvalidatePreview();
				})
				[
					SNew(STextBlock).Text(LOCTEXT("ShowCoP", "Show Center of Pressure"))
				]
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(2.0f)
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([this]() { return ViewerState->bShowAllBones ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([this](ECheckBoxState NewState)
				{
					ViewerState->bShowAllBones = (NewState == ECheckBoxState::Checked);
					InvalidatePreview();
				})
				[
					SNew(STextBlock).Text(LOCTEXT("ShowAll", "Show All Bones"))
				]
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(2.0f)
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(0.0f, 0.0f, 6.0f, 0.0f)
				[
					SNew(STextBlock).Text(LOCTEXT("SphereScale", "Gizmo Scale"))
				]

				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				[
					SNew(SSpinBox<float>)
					.MinValue(0.1f)
					.MaxValue(50.0f)
					.Value_Lambda([this]() { return ViewerState->SphereScale; })
					.OnValueChanged_Lambda([this](float NewValue)
					{
						ViewerState->SphereScale = NewValue;
						InvalidatePreview();
					})
				]
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 6.0f)
			[
				SNew(SSeparator)
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(2.0f)
			[
				SNew(SButton)
				.HAlign(HAlign_Center)
				.ToolTipText(LOCTEXT("CopyValuesTooltip", "Copy the selected bone's baked values to the clipboard as tab-separated text."))
				.IsEnabled_Lambda([this]() { return !ValueClipboardText.IsEmpty(); })
				.OnClicked(this, &SDynamicWindMassViewerPanel::OnCopyValuesClicked)
				[
					SNew(STextBlock).Text(LOCTEXT("CopyValues", "Copy Bone Data"))
				]
			]

			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				SNew(SScrollBox)

				+ SScrollBox::Slot()
				[
					SAssignNew(ValueContainer, SVerticalBox)
				]
			]
		]
	];

	RebuildValues();
}

ISkeletalMeshEditor* SDynamicWindMassViewerPanel::GetSkeletalMeshEditor() const
{
	return static_cast<ISkeletalMeshEditor*>(HostingApp.Pin().Get());
}

TSharedPtr<IPersonaPreviewScene> SDynamicWindMassViewerPanel::GetPreviewScene() const
{
	if (ISkeletalMeshEditor* Editor = GetSkeletalMeshEditor())
	{
		return Editor->GetPersonaToolkit()->GetPreviewScene();
	}
	return nullptr;
}

void SDynamicWindMassViewerPanel::OnSelectedBonesChanged(const TArray<FName>& InBoneNames, ESelectInfo::Type InSelectInfo)
{
	InvalidatePreview();
	RebuildValues();
}

void SDynamicWindMassViewerPanel::InvalidatePreview()
{
	if (const TSharedPtr<IPersonaPreviewScene> PreviewScene = GetPreviewScene())
	{
		PreviewScene->InvalidateViews();
	}
}

void SDynamicWindMassViewerPanel::OnFieldSelectionChanged(TSharedPtr<EDynamicWindMassViewerField> NewField, ESelectInfo::Type SelectInfo)
{
	if (NewField.IsValid())
	{
		ViewerState->Field = *NewField;
		InvalidatePreview();
		RebuildValues();
	}
}

FText SDynamicWindMassViewerPanel::GetFieldComboText() const
{
	return DynamicWindMassViewer::FieldToText(ViewerState->Field);
}

void SDynamicWindMassViewerPanel::OnConsoleVariablesChanged()
{
	RebuildValues();
	InvalidatePreview();
}

void SDynamicWindMassViewerPanel::OnCurveModeSelectionChanged(TSharedPtr<EDynamicWindCurveMode> NewMode, ESelectInfo::Type SelectInfo)
{
	if (NewMode.IsValid())
	{
		ViewerState->CurveMode = *NewMode;
		RebuildValues();
	}
}

FText SDynamicWindMassViewerPanel::GetCurveModeComboText() const
{
	return DynamicWindMassViewer::CurveModeToText(ViewerState->CurveMode);
}

void SDynamicWindMassViewerPanel::OnHeatFieldSelectionChanged(TSharedPtr<EDynamicWindHeatField> NewField, ESelectInfo::Type SelectInfo)
{
	if (NewField.IsValid())
	{
		ViewerState->HeatField = *NewField;
		InvalidatePreview();
	}
}

FText SDynamicWindMassViewerPanel::GetHeatFieldComboText() const
{
	return DynamicWindMassViewer::HeatFieldToText(ViewerState->HeatField);
}

void SDynamicWindMassViewerPanel::RebuildCurveGraph(
	const UDynamicWindSkeletalData* SkeletalData,
	const int32 BoneIndex,
	const bool bIsTrunkGroup,
	const float BoneChainLength)
{
	using namespace DynamicWindMassViewer;

	if (!CurveGraph.IsValid())
	{
		return;
	}

	if (SkeletalData == nullptr)
	{
		CurveGraph->SetCurves({}, -1.0f, FText::GetEmpty());
		return;
	}

	// An invalid index resolves to the group defaults with unit scales, so the graph still shows the model the
	// asset would inherit when nothing is selected.
	const bool bHasBone = BoneIndex != INDEX_NONE;

	TArray<FDynamicWindModalInputs> ModalInputs;
	DynamicWindBuildModalInputs(*SkeletalData, ModalInputs);
	const IConsoleVariable* ModalFrequencyCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("DynamicWind.Modal.UsePhysicalFrequency"));
	const bool bModalEnabled = ModalFrequencyCVar == nullptr || ModalFrequencyCVar->GetInt() != 0;
	const bool bSelectedBoneUsesModalData = ModalInputs.IsValidIndex(BoneIndex) && ModalInputs[BoneIndex].bUsesModalData;
	bShowCurveGraph = bHasBone && !(bModalEnabled && bSelectedBoneUsesModalData);
	if (!bShowCurveGraph)
	{
		CurveGraph->SetCurves({}, -1.0f, FText::GetEmpty());
		return;
	}

	// Endpoint parameters do not depend on chain length, so they resolve once for the whole sweep.
	const FDynamicWindBonePhysicsParameters ParamsAtBase = SkeletalData->ResolveBonePhysicsParameters(BoneIndex, 0.0f);
	const FDynamicWindBonePhysicsParameters ParamsAtTip  = SkeletalData->ResolveBonePhysicsParameters(BoneIndex, 1.0f);

	SDynamicWindPhysicsCurveGraph::FCurve BaseCurve;
	BaseCurve.Color = BaseCurveColor;
	BaseCurve.Label = LOCTEXT("CurveLabelBase", "chain base");
	BaseCurve.Points.Reserve(SweepSamples);

	SDynamicWindPhysicsCurveGraph::FCurve TipCurve;
	TipCurve.Color = TipCurveColor;
	TipCurve.Label = LOCTEXT("CurveLabelTip", "chain tip");
	TipCurve.Points.Reserve(SweepSamples);

	for (int32 Sample = 0; Sample < SweepSamples; ++Sample)
	{
		const float Alpha  = float(Sample) / float(SweepSamples - 1);
		const float Length = FMath::Lerp(SweepMinLength, SweepMaxLength, Alpha);

		const FDynamicWindResolvedBonePhysics ResolvedBase =
			DynamicWindResolveBonePhysics(ParamsAtBase, ParamsAtBase, ParamsAtTip, Length, bIsTrunkGroup);
		const FDynamicWindResolvedBonePhysics ResolvedTip =
			DynamicWindResolveBonePhysics(ParamsAtTip, ParamsAtBase, ParamsAtTip, Length, bIsTrunkGroup);

		BaseCurve.Points.Emplace(Length, SampleForMode(ResolvedBase, ViewerState->CurveMode));
		TipCurve.Points.Emplace(Length, SampleForMode(ResolvedTip, ViewerState->CurveMode));
	}

	CurveGraph->SetCurves({ MoveTemp(BaseCurve), MoveTemp(TipCurve) }, BoneChainLength,
		AxisLabelForMode(ViewerState->CurveMode, bIsTrunkGroup));
}

void SDynamicWindMassViewerPanel::AddValueRow(const FText& Label, const FText& Value)
{
	if (!ValueContainer.IsValid())
	{
		return;
	}

	ValueClipboardText += FString::Printf(TEXT("%s\t%s\n"), *Label.ToString(), *Value.ToString());

	ValueContainer->AddSlot()
	.AutoHeight()
	.Padding(2.0f, 1.0f)
	[
		SNew(SHorizontalBox)

		+ SHorizontalBox::Slot()
		.FillWidth(0.5f)
		[
			SNew(STextBlock).Text(Label)
		]

		+ SHorizontalBox::Slot()
		.FillWidth(0.5f)
		[
			SNew(STextBlock)
			.Text(Value)
			.Justification(ETextJustify::Right)
		]
	];
}

FReply SDynamicWindMassViewerPanel::OnCopyValuesClicked()
{
	if (!ValueClipboardText.IsEmpty())
	{
		FPlatformApplicationMisc::ClipboardCopy(*ValueClipboardText);
	}
	return FReply::Handled();
}

void SDynamicWindMassViewerPanel::RebuildValues()
{
	if (!ValueContainer.IsValid())
	{
		return;
	}

	ValueContainer->ClearChildren();
	ValueClipboardText.Reset();

	const TSharedPtr<IPersonaPreviewScene> PreviewScene = GetPreviewScene();
	if (!PreviewScene.IsValid())
	{
		return;
	}

	const UDebugSkelMeshComponent* PreviewComponent = PreviewScene->GetPreviewMeshComponent();
	USkeletalMesh* Mesh = PreviewComponent ? PreviewComponent->GetSkeletalMeshAsset() : nullptr;
	const UDynamicWindSkeletalData* SkeletalData = Mesh ? Mesh->GetAssetUserData<UDynamicWindSkeletalData>() : nullptr;

	const int32 SelectedBoneIndex = PreviewScene->GetSelectedBoneIndex();
	if (SkeletalData == nullptr || !SkeletalData->MeshBoneData.IsValidIndex(SelectedBoneIndex))
	{
		AddValueRow(LOCTEXT("NoSelection", "Selection"), LOCTEXT("NoSelectionValue", "(no wind bone selected)"));
		ValueClipboardText.Reset();
		RebuildCurveGraph(SkeletalData, INDEX_NONE, false, -1.0f);
		return;
	}

	const FDynamicWindMeshBoneData& BoneData = SkeletalData->MeshBoneData[SelectedBoneIndex];

	const FReferenceSkeleton& RefSkeleton = Mesh->GetRefSkeleton();
	const FName BoneName = (SelectedBoneIndex < RefSkeleton.GetNum()) ? RefSkeleton.GetBoneName(SelectedBoneIndex) : NAME_None;
	AddValueRow(LOCTEXT("BoneLabel", "Bone"), FText::FromName(BoneName));

	const int32 SimulationGroupIndex = SkeletalData->GetBoneSimulationGroupIndex(SelectedBoneIndex);
	const bool bIsTrunkGroup = SkeletalData->IsTrunkBone(SelectedBoneIndex);
	if (SkeletalData->SimulationGroups.IsValidIndex(SimulationGroupIndex))
	{
		AddValueRow(LOCTEXT("GroupLabel", "Sim Group"),
			FText::FromString(FString::Printf(TEXT("%d%s"), SimulationGroupIndex, bIsTrunkGroup ? TEXT(" (Trunk)") : TEXT(""))));
	}
	else
	{
		AddValueRow(LOCTEXT("GroupLabel", "Sim Group"), LOCTEXT("GroupNone", "(none)"));
	}

	// Frequency and settling time are authored as scales, so report what they resolve to at the chain ends.
	{
		const FDynamicWindBonePhysicsParameters ParamsAtBase =
			SkeletalData->ResolveBonePhysicsParameters(SelectedBoneIndex, 0.0f);
		const FDynamicWindBonePhysicsParameters ParamsAtTip =
			SkeletalData->ResolveBonePhysicsParameters(SelectedBoneIndex, 1.0f);

		TArray<FDynamicWindModalInputs> ModalInputsForPanel;
		DynamicWindBuildModalInputs(*SkeletalData, ModalInputsForPanel);
		const FDynamicWindModalInputs SelectedModalRamp = ModalInputsForPanel.IsValidIndex(SelectedBoneIndex)
			? ModalInputsForPanel[SelectedBoneIndex] : FDynamicWindModalInputs{};
		const IConsoleVariable* ModalFrequencyCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("DynamicWind.Modal.UsePhysicalFrequency"));
		const bool bUsePhysicalModalFrequency = ModalFrequencyCVar == nullptr || ModalFrequencyCVar->GetInt() != 0;
		const bool bModalModeActive = SelectedModalRamp.bUsesModalData && bUsePhysicalModalFrequency;

		const FDynamicWindResolvedBonePhysics ResolvedBase = DynamicWindResolveBonePhysics(
			ParamsAtBase, ParamsAtBase, ParamsAtTip, BoneData.LongestPathArcLength, bIsTrunkGroup);
		const FDynamicWindResolvedBonePhysics ResolvedTip = DynamicWindResolveBonePhysics(
			ParamsAtTip, ParamsAtBase, ParamsAtTip, BoneData.LongestPathArcLength, bIsTrunkGroup);

		if (!bModalModeActive)
		{
			AddValueRow(LOCTEXT("FrequencyResolved", "Frequency (base -> tip)"),
				FText::FromString(FString::Printf(TEXT("%.2f -> %.2f Hz"),
					ResolvedBase.FrequencyHz, ResolvedTip.FrequencyHz)));
			AddValueRow(LOCTEXT("SettlingResolved", "Settling (base -> tip)"),
				FText::FromString(FString::Printf(TEXT("%.2f -> %.2f s"),
					ResolvedBase.SimulatedSettlingTimeSeconds, ResolvedTip.SimulatedSettlingTimeSeconds)));
			AddValueRow(LOCTEXT("CurvatureGainResolved", "Amplitude Gain"),
				FText::FromString(FString::Printf(TEXT("%.2fx"), ResolvedBase.CurvatureGain)));

		}

		// The base/tip bracket above is a synthetic ratio sweep -- it has no chain anchor of its own, so it
		// cannot reflect physical modal frequency or physical damping; those depend on the selected bone's baked radius, inertia, and real chain.
		// This resolves the selected bone against its own actual position and chain, so the modal frequency,
		// the radius the modal estimate actually used, and the physical modal frequency would produce are all visible
		// regardless of whether physical modal frequency is currently enabled.
		const int32 NumSkeletonBones = RefSkeleton.GetNum();
		float SkeletonHeightForRamp = 0.0f;
		for (int32 Index = 0; Index < NumSkeletonBones; ++Index)
		{
			SkeletonHeightForRamp = FMath::Max(
				SkeletonHeightForRamp,
				float(RefSkeleton.GetBoneAbsoluteTransform(Index).GetLocation().Z));
		}
		FDynamicWindDampingInputs SelectedDampingInputs;
		SelectedDampingInputs.SubtreeDragArea = BoneData.SubtreeDragArea;
		SelectedDampingInputs.SubtreeLeafFraction = BoneData.SubtreeLeafFraction;
		SelectedDampingInputs.SubtreeMass = BoneData.SubtreeMass;

		const float SelectedBindPoseHeight = (SelectedBoneIndex < RefSkeleton.GetNum())
			? float(RefSkeleton.GetBoneAbsoluteTransform(SelectedBoneIndex).GetLocation().Z)
			: 0.0f;
		const float SelectedTaperRatio = bIsTrunkGroup
			? ((SkeletonHeightForRamp > 0.0f)
				? FMath::Clamp(SelectedBindPoseHeight / SkeletonHeightForRamp, 0.0f, 1.0f)
				: 0.0f)
			: SkeletalData->GetBoneChainRatio(SelectedBoneIndex);
		const FDynamicWindBonePhysicsParameters ParamsAtSelected =
			SkeletalData->ResolveBonePhysicsParameters(SelectedBoneIndex, SelectedTaperRatio);

		const FDynamicWindResolvedBonePhysics ResolvedSelected = DynamicWindResolveBonePhysics(
			ParamsAtSelected, ParamsAtBase, ParamsAtTip, BoneData.LongestPathArcLength, bIsTrunkGroup,
			SelectedModalRamp, SelectedDampingInputs);

		if (bModalModeActive)
		{
			AddValueRow(LOCTEXT("FrequencyActual", "Modal Frequency"),
				FText::FromString(FString::Printf(TEXT("%.3f Hz"), ResolvedSelected.ModalFrequencyHz)));
			AddValueRow(LOCTEXT("DampingActual", "Modal Damping Ratio"),
				FText::FromString(FString::Printf(TEXT("%.3f"), ResolvedSelected.DampingRatio)));
			AddValueRow(LOCTEXT("EffectiveRadiusActual", "Modal Effective Radius"),
				FText::FromString(FString::Printf(TEXT("%.2f mm"), ResolvedSelected.EffectiveRadiusM * 1000.0f)));
			AddValueRow(LOCTEXT("ModalAmplitudeGain", "Modal Amplitude Gain"),
				FText::FromString(FString::Printf(TEXT("%.2fx"), ResolvedSelected.CurvatureGain)));
		}

		const FDynamicWindBonePhysicsParameters SelectedParams = ParamsAtSelected;
		AddValueRow(LOCTEXT("StiffnessCompensationScale", "Stiffness Compensation Scale"),
			FText::FromString(FString::Printf(TEXT("%.2fx"), SelectedParams.StiffnessCompensationScale)));
	}

	RebuildCurveGraph(SkeletalData, SelectedBoneIndex, bIsTrunkGroup, BoneData.LongestPathArcLength);

	AddValueRow(LOCTEXT("MassSelf", "Mass (self)"), FText::FromString(FString::Printf(TEXT("%.3f kg"), BoneData.Mass)));
	AddValueRow(LOCTEXT("AreaSelf", "Drag Area (self)"), FText::FromString(FString::Printf(TEXT("%.4f m2"), BoneData.DragArea)));
	AddValueRow(LOCTEXT("Inertia", "Rod Inertia (about CoM)"), FText::FromString(FString::Printf(TEXT("%.4f kg*m2"), BoneData.GetRodInertiaAboutCenterOfMass())));
	AddValueRow(LOCTEXT("Length", "Bone Length"), FText::FromString(FString::Printf(TEXT("%.3f m"), BoneData.LengthInMeters)));
	AddValueRow(LOCTEXT("CoMOffset", "CoM Offset"), DynamicWindMassViewer::VectorText(BoneData.CenterOfMassOffset));
	AddValueRow(LOCTEXT("CoPOffset", "CoP Offset"), DynamicWindMassViewer::VectorText(BoneData.CenterOfPressureOffset));

	AddValueRow(LOCTEXT("MassSubtree", "Mass (subtree)"), FText::FromString(FString::Printf(TEXT("%.3f kg"), BoneData.SubtreeMass)));
	AddValueRow(LOCTEXT("AreaSubtree", "Drag Area (subtree)"), FText::FromString(FString::Printf(TEXT("%.4f m2"), BoneData.SubtreeDragArea)));
	AddValueRow(LOCTEXT("InertiaSubtree", "Inertia about CoM (subtree)"), FText::FromString(FString::Printf(TEXT("%.4f kg*m2"), BoneData.SubtreeInertiaAboutCOM)));

	AddValueRow(LOCTEXT("SectionRadius", "Cross-Section Radius"), FText::FromString(FString::Printf(TEXT("%.2f mm"), BoneData.CrossSectionRadius * 1000.0f)));
	AddValueRow(LOCTEXT("ArcLength", "Longest Path Arc Length"), FText::FromString(FString::Printf(TEXT("%.3f m"), BoneData.LongestPathArcLength)));
	AddValueRow(LOCTEXT("Shedding", "Shedding Coefficient"), FText::FromString(FString::Printf(TEXT("%.3f"),
		BoneData.GetSheddingCoefficient(SkeletalData->IsTrunkBone(SelectedBoneIndex)))));
}

#undef LOCTEXT_NAMESPACE
