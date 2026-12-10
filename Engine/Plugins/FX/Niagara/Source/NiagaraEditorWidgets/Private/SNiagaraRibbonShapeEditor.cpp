// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SNiagaraRibbonShapeEditor.h"

#include "NiagaraRibbonRendererProperties.h"

#include "Editor.h"
#include "Engine/Texture2D.h"
#include "HAL/PlatformApplicationMisc.h"
#include "InputCoreTypes.h"
#include "PropertyCustomizationHelpers.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "UObject/UnrealType.h"

#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"

#include "Brushes/SlateColorBrush.h"
#include "Layout/Geometry.h"
#include "Rendering/DrawElements.h"
#include "Styling/AppStyle.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "NiagaraRibbonShapeEditor"

namespace NiagaraRibbonShapeEditorPrivate
{
	constexpr float CanvasSize = 256.0f;
	constexpr float Padding = 8.0f;
	constexpr float HandleRadius = 5.0f;
	constexpr float HandleHitRadius = 8.0f;
	constexpr float EdgeHitRadius = 8.0f;
	constexpr float NormalPixels = 16.0f;
	constexpr float MinViewExtent = 0.6f;
	constexpr float ViewMargin = 1.2f;

	// Normal as the renderer would interpret it: explicit when set, otherwise outward from origin.
	static FVector2f ResolveNormal(const FNiagaraRibbonShapeCustomVertex& Vert)
	{
		return Vert.Normal.IsNearlyZero() ? Vert.Position.GetSafeNormal() : Vert.Normal;
	}

	static float DistSquaredToSegment(const FVector2D& P, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D AB = B - A;
		const double LenSq = AB.SizeSquared();
		const double T = LenSq > UE_SMALL_NUMBER ? FMath::Clamp(FVector2D::DotProduct(P - A, AB) / LenSq, 0.0, 1.0) : 0.0;
		return (float)(P - (A + AB * T)).SizeSquared();
	}
}

/**
 * Inner canvas: paints the centered cross-section grid, the (open or closed) outline, per-vertex
 * normals, and selectable/draggable handles. Calls back into the owning editor to push edits.
 */
class SNiagaraRibbonShapeCanvas : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SNiagaraRibbonShapeCanvas) {}
		SLATE_ARGUMENT(TWeakPtr<SNiagaraRibbonShapeEditor>, Owner)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		WeakOwner = InArgs._Owner;
	}

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float) const override
	{
		return FVector2D(NiagaraRibbonShapeEditorPrivate::CanvasSize, NiagaraRibbonShapeEditorPrivate::CanvasSize);
	}

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& KeyEvent) override;
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseLeave(const FPointerEvent& MouseEvent) override;
	virtual void OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;

private:
	UNiagaraRibbonRendererProperties* GetProperties() const;
	FVector2D GetPlotOrigin(const FGeometry& Geometry) const;
	float GetPlotSize(const FGeometry& Geometry) const;
	FVector2D GetPlotCenter(const FGeometry& Geometry) const;
	void UpdateViewExtent() const;
	FVector2D ShapeToLocal(const FGeometry& Geometry, const FVector2f& Pos) const;
	FVector2f LocalToShape(const FGeometry& Geometry, const FVector2D& LocalPos) const;
	int32 HitTestVertex(const FGeometry& Geometry, const FVector2D& LocalPos) const;
	int32 HitTestEdge(const FGeometry& Geometry, const FVector2D& LocalPos) const;
	void ShowContextMenu(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent, int32 HitIndex);
	void EndDragTransaction();

	TWeakPtr<SNiagaraRibbonShapeEditor> WeakOwner;

	int32 DraggingVertex = INDEX_NONE;
	mutable int32 HoveredVertex = INDEX_NONE;
	mutable float ViewExtent = 1.0f;
	TUniquePtr<FScopedTransaction> ActiveTransaction;

	// Reference-image brush, rebuilt lazily when the chosen texture changes (OnPaint is const).
	mutable FSlateBrush ReferenceBrush;
	mutable TWeakObjectPtr<UTexture2D> CachedReferenceTexture;
};

// ---------- SNiagaraRibbonShapeEditor ----------

void SNiagaraRibbonShapeEditor::Construct(const FArguments& InArgs)
{
	WeakProperties = InArgs._Properties;
	CustomVerticesHandle = InArgs._CustomVerticesHandle;
	ShapeClosedHandle = InArgs._ShapeClosedHandle;
	AutoGenerateVHandle = InArgs._AutoGenerateVHandle;
	AutoGenerateNormalsHandle = InArgs._AutoGenerateNormalsHandle;
	ReferenceTextureHandle = InArgs._ReferenceTextureHandle;
	ReferenceOpacityHandle = InArgs._ReferenceOpacityHandle;
	ReferenceExtentHandle = InArgs._ReferenceExtentHandle;
	ShowGridHandle = InArgs._ShowGridHandle;

	TSharedRef<SNiagaraRibbonShapeCanvas> CanvasRef = SNew(SNiagaraRibbonShapeCanvas)
		.Owner(SharedThis(this));

	SAssignNew(VertexRows, SVerticalBox);
	RebuildVertexRows();

	// Refresh when the array changes outside our own edits (reset to default, undo, paste at the property level).
	if (CustomVerticesHandle.IsValid())
	{
		const FSimpleDelegate OnVerticesChanged = FSimpleDelegate::CreateSP(this, &SNiagaraRibbonShapeEditor::OnExternalVerticesChanged);
		CustomVerticesHandle->SetOnPropertyValueChanged(OnVerticesChanged);
		CustomVerticesHandle->SetOnChildPropertyValueChanged(OnVerticesChanged);
	}

	auto MakeToolbarButton = [](const FText& Label, const FText& Tooltip, FOnClicked OnClicked, TAttribute<bool> Enabled = true) -> TSharedRef<SWidget>
	{
		return SNew(SButton)
			.Text(Label)
			.ToolTipText(Tooltip)
			.IsEnabled(Enabled)
			.OnClicked(OnClicked);
	};

	const TAttribute<bool> HasSelectionAttr = TAttribute<bool>::CreateSP(this, &SNiagaraRibbonShapeEditor::HasSelection);

	ChildSlot
	[
		SNew(SVerticalBox)

		// Row 1: presets
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0, 0, 0, 2)
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[
				MakeToolbarButton(
					LOCTEXT("PresetTriangle", "Triangle"),
					LOCTEXT("PresetTriangleTooltip", "Replace the cross-section with a 3-sided triangle."),
					FOnClicked::CreateSP(this, &SNiagaraRibbonShapeEditor::OnApplyTriangle))
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[
				MakeToolbarButton(
					LOCTEXT("PresetSquare", "Square"),
					LOCTEXT("PresetSquareTooltip", "Replace the cross-section with an axis-aligned square (box ribbon)."),
					FOnClicked::CreateSP(this, &SNiagaraRibbonShapeEditor::OnApplySquare))
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[
				SNew(SComboButton)
				.ToolTipText(LOCTEXT("PresetCircleTooltip", "Replace the cross-section with an evenly spaced circle; pick the segment count."))
				.OnGetMenuContent(this, &SNiagaraRibbonShapeEditor::BuildCircleSegmentsMenu)
				.ButtonContent()
				[
					SNew(STextBlock).Text(LOCTEXT("PresetCircle", "Circle"))
				]
			]

			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.HAlign(HAlign_Right)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text_Lambda(
					[this]()
					{
						const UNiagaraRibbonRendererProperties* Props = GetProperties();
						const int32 Num = Props ? Props->CustomVertices.Num() : 0;
						return FText::Format(LOCTEXT("VertexCountFmt", "{0}-vert"), FText::AsNumber(Num));
					}
				)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
		]

		// Row 2: structure (selection-relative)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0, 0, 0, 2)
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[
				MakeToolbarButton(
					LOCTEXT("AddBefore", "Add Before"),
					LOCTEXT("AddBeforeTooltip", "Insert a new vertex before the selected one."),
					FOnClicked::CreateLambda([this]() { AddBeforeSelected(); return FReply::Handled(); }),
					HasSelectionAttr)
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[
				MakeToolbarButton(
					LOCTEXT("AddAfter", "Add After"),
					LOCTEXT("AddAfterTooltip", "Insert a new vertex after the selected one."),
					FOnClicked::CreateLambda([this]() { AddAfterSelected(); return FReply::Handled(); }),
					HasSelectionAttr)
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[
				MakeToolbarButton(
					LOCTEXT("DeleteSel", "Delete"),
					LOCTEXT("DeleteSelTooltip", "Delete the selected vertex (or press Delete / right-click a handle)."),
					FOnClicked::CreateLambda([this]() { DeleteSelected(); return FReply::Handled(); }),
					HasSelectionAttr)
			]
		]

		// Row 3: data ops
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0, 0, 0, 4)
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[
				MakeToolbarButton(
					LOCTEXT("GenerateNormals", "Gen Normals"),
					LOCTEXT("GenerateNormalsTooltip", "Set each vertex normal to point outward from the cross-section origin."),
					FOnClicked::CreateSP(this, &SNiagaraRibbonShapeEditor::OnGenerateNormals),
					TAttribute<bool>::CreateLambda([this]() { return !IsAutoNormals(); }))
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[
				MakeToolbarButton(
					LOCTEXT("GenerateV", "Gen V"),
					LOCTEXT("GenerateVTooltip", "Set each vertex's V coordinate from its normalized distance along the cross-section."),
					FOnClicked::CreateSP(this, &SNiagaraRibbonShapeEditor::OnGenerateTextureV),
					TAttribute<bool>::CreateLambda([this]() { return !IsAutoV(); }))
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[
				MakeToolbarButton(
					LOCTEXT("CopyVerts", "Copy"),
					LOCTEXT("CopyVertsTooltip", "Copy the current cross-section vertices to the clipboard in UE's standard array format."),
					FOnClicked::CreateSP(this, &SNiagaraRibbonShapeEditor::OnCopyVertices))
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[
				MakeToolbarButton(
					LOCTEXT("PasteVerts", "Paste"),
					LOCTEXT("PasteVertsTooltip", "Paste cross-section vertices from the clipboard."),
					FOnClicked::CreateSP(this, &SNiagaraRibbonShapeEditor::OnPasteVertices),
					TAttribute<bool>::CreateSP(this, &SNiagaraRibbonShapeEditor::CanPasteVertices))
			]
		]

		// Toggles
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0, 0, 0, 4)
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 12, 0)
			[
				SNew(SCheckBox)
				.IsChecked(this, &SNiagaraRibbonShapeEditor::IsClosedChecked)
				.OnCheckStateChanged(this, &SNiagaraRibbonShapeEditor::OnClosedChanged)
				.ToolTipText(LOCTEXT("ClosedTooltip", "When checked the cross-section is a closed loop (last vertex connects back to the first). Uncheck for an open strip."))
				[
					SNew(STextBlock).Text(LOCTEXT("ClosedLabel", "Closed Loop"))
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 12, 0)
			[
				SNew(SCheckBox)
				.IsChecked(this, &SNiagaraRibbonShapeEditor::IsAutoNormalsChecked)
				.OnCheckStateChanged(this, &SNiagaraRibbonShapeEditor::OnAutoNormalsChanged)
				.ToolTipText(LOCTEXT("AutoNormalsTooltip", "When checked the vertex normals are kept pointing outward from the cross-section origin."))
				[
					SNew(STextBlock).Text(LOCTEXT("AutoNormalsLabel", "Auto Generate Normals"))
				]
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SCheckBox)
				.IsChecked(this, &SNiagaraRibbonShapeEditor::IsAutoVChecked)
				.OnCheckStateChanged(this, &SNiagaraRibbonShapeEditor::OnAutoVChanged)
				.ToolTipText(LOCTEXT("AutoVTooltip", "When checked the V coordinates are kept in sync with each vertex's normalized distance along the cross-section."))
				[
					SNew(STextBlock).Text(LOCTEXT("AutoVLabel", "Auto Generate V"))
				]
			]
		]

		// Reference image: pick a texture to trace around; opacity / scale / grid control how it reads behind the canvas.
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0, 0, 0, 4)
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 4, 0)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("ReferenceLabel", "Trace Image"))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center).Padding(0, 0, 8, 0)
			[
				SNew(SObjectPropertyEntryBox)
				.PropertyHandle(ReferenceTextureHandle)
				.AllowedClass(UTexture2D::StaticClass())
				.DisplayThumbnail(false)
				.ToolTipText(LOCTEXT("ReferenceTextureTooltip", "Reference image drawn behind the canvas so you can trace the cross-section around it. Authoring aid only — never used at runtime."))
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 4, 0)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("ReferenceOpacityLabel", "Opacity"))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)
			[
				SNew(SBox)
				.MinDesiredWidth(48)
				[
					SNew(SNumericEntryBox<float>)
					.AllowSpin(true)
					.MinValue(0.0f).MaxValue(1.0f).MinSliderValue(0.0f).MaxSliderValue(1.0f)
					.Delta(0.05f)
					.IsEnabled(this, &SNiagaraRibbonShapeEditor::HasReferenceImage)
					.Value_Lambda([this]() -> TOptional<float> { return ReadHandleFloat(ReferenceOpacityHandle); })
					.OnValueCommitted_Lambda([this](float NewValue, ETextCommit::Type) { WriteHandleFloat(ReferenceOpacityHandle, NewValue); })
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 4, 0)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("ReferenceScaleLabel", "Scale"))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 8, 0)
			[
				SNew(SBox)
				.MinDesiredWidth(48)
				[
					SNew(SNumericEntryBox<float>)
					.AllowSpin(true)
					.MinValue(0.05f).MinSliderValue(0.1f).MaxSliderValue(4.0f)
					.Delta(0.05f)
					.IsEnabled(this, &SNiagaraRibbonShapeEditor::HasReferenceImage)
					.ToolTipText(LOCTEXT("ReferenceScaleTooltip", "Half-extent in cross-section units the image spans. Locks the view scale so placed vertices stay aligned to the image while tracing."))
					.Value_Lambda([this]() -> TOptional<float> { return ReadHandleFloat(ReferenceExtentHandle); })
					.OnValueCommitted_Lambda([this](float NewValue, ETextCommit::Type) { WriteHandleFloat(ReferenceExtentHandle, NewValue); })
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SCheckBox)
				.IsChecked_Lambda([this]() { return IsGridVisible() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda(
					[this](ECheckBoxState NewState)
					{
						if (ShowGridHandle.IsValid())
						{
							ShowGridHandle->SetValue(NewState == ECheckBoxState::Checked);
						}
					})
				.ToolTipText(LOCTEXT("ShowGridTooltip", "Draw grid lines over the canvas (faint over a trace image)."))
				[
					SNew(STextBlock).Text(LOCTEXT("ShowGridLabel", "Grid"))
				]
			]
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SBox)
			.WidthOverride(NiagaraRibbonShapeEditorPrivate::CanvasSize)
			.HeightOverride(NiagaraRibbonShapeEditorPrivate::CanvasSize)
			[
				CanvasRef
			]
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0, 6, 0, 2)
		[
			BuildHeaderRow()
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			VertexRows.ToSharedRef()
		]
	];
}

FReply SNiagaraRibbonShapeEditor::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	if ((InKeyEvent.GetKey() == EKeys::Delete || InKeyEvent.GetKey() == EKeys::BackSpace) && HasSelection())
	{
		DeleteSelected();
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

void SNiagaraRibbonShapeEditor::OnExternalVerticesChanged()
{
	const UNiagaraRibbonRendererProperties* Props = GetProperties();
	const int32 Num = Props ? Props->CustomVertices.Num() : 0;

	// Drop a now-invalid selection so the canvas and toolbar don't reference a removed vertex.
	if (!Props || !Props->CustomVertices.IsValidIndex(SelectedVertex))
	{
		SelectedVertex = INDEX_NONE;
	}

	// Row values are read live; only the row count can fall out of sync (add/remove/reset), so rebuild just for that.
	const int32 NumRows = VertexRows.IsValid() ? VertexRows->GetChildren()->Num() : 0;
	if (Num != NumRows)
	{
		RebuildVertexRows();
	}
}

void SNiagaraRibbonShapeEditor::RebuildVertexRows()
{
	if (!VertexRows.IsValid())
	{
		return;
	}

	VertexRows->ClearChildren();

	const UNiagaraRibbonRendererProperties* Props = GetProperties();
	const int32 Num = Props ? Props->CustomVertices.Num() : 0;
	for (int32 Index = 0; Index < Num; ++Index)
	{
		VertexRows->AddSlot()
			.AutoHeight()
			.Padding(0, 1)
			[
				BuildVertexRow(Index)
			];
	}
}

TSharedRef<SWidget> SNiagaraRibbonShapeEditor::BuildHeaderRow()
{
	auto MakeHeader = [](const FText& Label) -> TSharedRef<SWidget>
	{
		return SNew(STextBlock)
			.Text(Label)
			.Justification(ETextJustify::Center)
			.ColorAndOpacity(FSlateColor::UseSubduedForeground());
	};

	return SNew(SHorizontalBox)

		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)
		[
			SNew(SBox).MinDesiredWidth(28)
		]
		+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0, 0, 4, 0).HAlign(HAlign_Center)[ MakeHeader(LOCTEXT("HdrX", "X")) ]
		+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0, 0, 4, 0).HAlign(HAlign_Center)[ MakeHeader(LOCTEXT("HdrY", "Y")) ]
		+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0, 0, 4, 0).HAlign(HAlign_Center)[ MakeHeader(LOCTEXT("HdrV", "V")) ]
		+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0, 0, 4, 0).HAlign(HAlign_Center)[ MakeHeader(LOCTEXT("HdrNX", "NX")) ]
		+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0, 0, 4, 0).HAlign(HAlign_Center)[ MakeHeader(LOCTEXT("HdrNY", "NY")) ]
		+ SHorizontalBox::Slot().AutoWidth()[ SNew(SBox).WidthOverride(20) ];
}

TSharedRef<SWidget> SNiagaraRibbonShapeEditor::BuildVertexRow(int32 Index)
{
	auto MakePosInput = [this, Index](int32 Axis) -> TSharedRef<SWidget>
	{
		return SNew(SNumericEntryBox<float>)
			.AllowSpin(true)
			.Delta(0.05f)
			.Value_Lambda(
				[this, Index, Axis]() -> TOptional<float>
				{
					if (UNiagaraRibbonRendererProperties* Props = GetProperties())
					{
						if (Props->CustomVertices.IsValidIndex(Index))
						{
							const FVector2f& P = Props->CustomVertices[Index].Position;
							return Axis == 0 ? P.X : P.Y;
						}
					}
					return TOptional<float>();
				}
			)
			.OnValueCommitted_Lambda(
				[this, Index, Axis](float NewValue, ETextCommit::Type)
				{
					SetVertexPosComponent(Index, Axis, NewValue);
				}
			);
	};

	auto MakeNormalInput = [this, Index](int32 Axis) -> TSharedRef<SWidget>
	{
		return SNew(SNumericEntryBox<float>)
			.AllowSpin(true)
			.Delta(0.05f)
			.IsEnabled_Lambda([this]() { return !IsAutoNormals(); })
			.ToolTipText(LOCTEXT("NormalTooltip", "Cross-section normal. Re-normalized on edit. Disabled while Auto Generate Normals is on."))
			.Value_Lambda(
				[this, Index, Axis]() -> TOptional<float>
				{
					if (UNiagaraRibbonRendererProperties* Props = GetProperties())
					{
						if (Props->CustomVertices.IsValidIndex(Index))
						{
							const FVector2f& N = Props->CustomVertices[Index].Normal;
							return Axis == 0 ? N.X : N.Y;
						}
					}
					return TOptional<float>();
				}
			)
			.OnValueCommitted_Lambda(
				[this, Index, Axis](float NewValue, ETextCommit::Type)
				{
					SetVertexNormalComponent(Index, Axis, NewValue);
				}
			);
	};

	return SNew(SHorizontalBox)

		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0, 0, 8, 0)
		[
			SNew(SButton)
			.ButtonStyle(FAppStyle::Get(), "NoBorder")
			.ToolTipText(LOCTEXT("SelectVertTooltip", "Select this vertex."))
			.OnClicked_Lambda([this, Index]() { SetSelectedVertex(Index); return FReply::Handled(); })
			[
				SNew(SBox)
				.MinDesiredWidth(28)
				[
					SNew(STextBlock)
					.Text(FText::Format(LOCTEXT("VertLabelFmt", "V{0}"), FText::AsNumber(Index)))
					.ColorAndOpacity_Lambda(
						[this, Index]()
						{
							return SelectedVertex == Index ? FSlateColor(FLinearColor(0.95f, 0.6f, 0.1f)) : FSlateColor::UseSubduedForeground();
						}
					)
				]
			]
		]
		+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0, 0, 4, 0)[ MakePosInput(0) ]
		+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0, 0, 4, 0)[ MakePosInput(1) ]
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.Padding(0, 0, 4, 0)
		[
			SNew(SNumericEntryBox<float>)
			.AllowSpin(true)
			.Delta(0.05f)
			.IsEnabled_Lambda([this]() { return !IsAutoV(); })
			.ToolTipText(LOCTEXT("TextureVTooltip", "V texture coordinate around the cross-section. Disabled while Auto Generate V is on."))
			.Value_Lambda(
				[this, Index]() -> TOptional<float>
				{
					if (UNiagaraRibbonRendererProperties* Props = GetProperties())
					{
						if (Props->CustomVertices.IsValidIndex(Index))
						{
							return Props->CustomVertices[Index].TextureV;
						}
					}
					return TOptional<float>();
				}
			)
			.OnValueCommitted_Lambda(
				[this, Index](float NewValue, ETextCommit::Type)
				{
					SetVertexTextureV(Index, NewValue);
				}
			)
		]
		+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0, 0, 4, 0)[ MakeNormalInput(0) ]
		+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0, 0, 4, 0)[ MakeNormalInput(1) ]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SButton)
			.Text(LOCTEXT("RemoveVert", "X"))
			.ToolTipText(LOCTEXT("RemoveVertTooltip", "Remove this vertex."))
			.OnClicked_Lambda([this, Index]() { RemoveVertex(Index); return FReply::Handled(); })
		];
}

void SNiagaraRibbonShapeEditor::SetVertexPosComponent(int32 Index, int32 Axis, float NewValue)
{
	UNiagaraRibbonRendererProperties* Props = GetProperties();
	if (!Props || !Props->CustomVertices.IsValidIndex(Index))
	{
		return;
	}

	FVector2f& P = Props->CustomVertices[Index].Position;
	const float Current = (Axis == 0) ? P.X : P.Y;
	if (FMath::IsNearlyEqual(NewValue, Current))
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("EditRibbonVert", "Edit Ribbon Vertex"));
	NotifyPreChange();
	if (Axis == 0)
	{
		P.X = NewValue;
	}
	else
	{
		P.Y = NewValue;
	}
	NotifyPostChange(EPropertyChangeType::ValueSet);
	NotifyFinished();
}

void SNiagaraRibbonShapeEditor::SetVertexTextureV(int32 Index, float NewValue)
{
	UNiagaraRibbonRendererProperties* Props = GetProperties();
	if (!Props || !Props->CustomVertices.IsValidIndex(Index))
	{
		return;
	}

	float& TextureV = Props->CustomVertices[Index].TextureV;
	if (FMath::IsNearlyEqual(NewValue, TextureV))
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("EditRibbonTextureV", "Edit Ribbon Texture V"));
	NotifyPreChange();
	TextureV = NewValue;
	NotifyPostChange(EPropertyChangeType::ValueSet);
	NotifyFinished();
}

void SNiagaraRibbonShapeEditor::SetVertexNormalComponent(int32 Index, int32 Axis, float NewValue)
{
	UNiagaraRibbonRendererProperties* Props = GetProperties();
	if (!Props || !Props->CustomVertices.IsValidIndex(Index))
	{
		return;
	}

	FVector2f& N = Props->CustomVertices[Index].Normal;
	const float Current = (Axis == 0) ? N.X : N.Y;
	if (FMath::IsNearlyEqual(NewValue, Current))
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("EditRibbonNormal", "Edit Ribbon Normal"));
	NotifyPreChange();
	if (Axis == 0)
	{
		N.X = NewValue;
	}
	else
	{
		N.Y = NewValue;
	}
	// Keep normals unit-length; preserve direction, leave a zeroed normal as-is for the runtime to derive.
	const FVector2f Normalized = N.GetSafeNormal();
	if (!Normalized.IsZero())
	{
		N = Normalized;
	}
	NotifyPostChange(EPropertyChangeType::ValueSet);
	NotifyFinished();
}

UNiagaraRibbonRendererProperties* SNiagaraRibbonShapeEditor::GetProperties() const
{
	return WeakProperties.Get();
}

// ---------- Reference image ----------

UTexture2D* SNiagaraRibbonShapeEditor::GetReferenceTexture() const
{
	const UNiagaraRibbonRendererProperties* Props = GetProperties();
	return Props ? Props->CustomShapeReferenceTexture : nullptr;
}

bool SNiagaraRibbonShapeEditor::HasReferenceImage() const
{
	return GetReferenceTexture() != nullptr;
}

float SNiagaraRibbonShapeEditor::GetReferenceOpacity() const
{
	const UNiagaraRibbonRendererProperties* Props = GetProperties();
	return Props ? FMath::Clamp(Props->CustomShapeReferenceOpacity, 0.0f, 1.0f) : 1.0f;
}

float SNiagaraRibbonShapeEditor::GetReferenceExtent() const
{
	const UNiagaraRibbonRendererProperties* Props = GetProperties();
	return Props ? Props->CustomShapeReferenceExtent : 1.0f;
}

bool SNiagaraRibbonShapeEditor::IsGridVisible() const
{
	const UNiagaraRibbonRendererProperties* Props = GetProperties();
	return Props ? (Props->bShowCustomShapeGrid != 0) : true;
}

TOptional<float> SNiagaraRibbonShapeEditor::ReadHandleFloat(const TSharedPtr<IPropertyHandle>& Handle)
{
	float Value = 0.0f;
	if (Handle.IsValid() && Handle->GetValue(Value) == FPropertyAccess::Success)
	{
		return Value;
	}
	return TOptional<float>();
}

void SNiagaraRibbonShapeEditor::WriteHandleFloat(const TSharedPtr<IPropertyHandle>& Handle, float NewValue)
{
	if (Handle.IsValid())
	{
		Handle->SetValue(NewValue);
	}
}

// ---------- Selection ----------

bool SNiagaraRibbonShapeEditor::HasSelection() const
{
	const UNiagaraRibbonRendererProperties* Props = GetProperties();
	return Props && Props->CustomVertices.IsValidIndex(SelectedVertex);
}

void SNiagaraRibbonShapeEditor::SetSelectedVertex(int32 Index)
{
	const UNiagaraRibbonRendererProperties* Props = GetProperties();
	SelectedVertex = (Props && Props->CustomVertices.IsValidIndex(Index)) ? Index : INDEX_NONE;
}

// ---------- Structural edits ----------

void SNiagaraRibbonShapeEditor::AddVertexAt(const FVector2f& Position)
{
	const UNiagaraRibbonRendererProperties* Props = GetProperties();
	InsertVertexAt(Props ? Props->CustomVertices.Num() : 0, Position);
}

void SNiagaraRibbonShapeEditor::InsertVertexAt(int32 Index, const FVector2f& Position)
{
	UNiagaraRibbonRendererProperties* Props = GetProperties();
	if (!Props)
	{
		return;
	}

	Index = FMath::Clamp(Index, 0, Props->CustomVertices.Num());

	const FScopedTransaction Transaction(LOCTEXT("InsertRibbonVertex", "Insert Ribbon Vertex"));
	NotifyPreChange();
	FNiagaraRibbonShapeCustomVertex NewVert;
	NewVert.Position = Position;
	Props->CustomVertices.Insert(NewVert, Index);
	NotifyPostChange(EPropertyChangeType::ArrayAdd);
	NotifyFinished();
	SetSelectedVertex(Index);
	RebuildVertexRows();
}

void SNiagaraRibbonShapeEditor::AddBeforeSelected()
{
	UNiagaraRibbonRendererProperties* Props = GetProperties();
	if (!Props || !Props->CustomVertices.IsValidIndex(SelectedVertex))
	{
		return;
	}

	const TArray<FNiagaraRibbonShapeCustomVertex>& Verts = Props->CustomVertices;
	const int32 Num = Verts.Num();

	// Place the new vertex on the edge leading into the selected one.
	const FVector2f Cur = Verts[SelectedVertex].Position;
	FVector2f Prev;
	if (SelectedVertex > 0)
	{
		Prev = Verts[SelectedVertex - 1].Position;
	}
	else if (IsClosed())
	{
		Prev = Verts[Num - 1].Position;
	}
	else
	{
		Prev = Cur + FVector2f(-0.1f, 0.0f);
	}
	InsertVertexAt(SelectedVertex, (Prev + Cur) * 0.5f);
}

void SNiagaraRibbonShapeEditor::AddAfterSelected()
{
	UNiagaraRibbonRendererProperties* Props = GetProperties();
	if (!Props || !Props->CustomVertices.IsValidIndex(SelectedVertex))
	{
		return;
	}

	const TArray<FNiagaraRibbonShapeCustomVertex>& Verts = Props->CustomVertices;
	const int32 Num = Verts.Num();

	// Place the new vertex on the edge leaving the selected one.
	const FVector2f Cur = Verts[SelectedVertex].Position;
	FVector2f Next;
	if (SelectedVertex < Num - 1)
	{
		Next = Verts[SelectedVertex + 1].Position;
	}
	else if (IsClosed())
	{
		Next = Verts[0].Position;
	}
	else
	{
		Next = Cur + FVector2f(0.1f, 0.0f);
	}
	InsertVertexAt(SelectedVertex + 1, (Cur + Next) * 0.5f);
}

void SNiagaraRibbonShapeEditor::RemoveVertex(int32 Index)
{
	UNiagaraRibbonRendererProperties* Props = GetProperties();
	if (!Props || !Props->CustomVertices.IsValidIndex(Index))
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("RemoveRibbonVertex", "Remove Ribbon Vertex"));
	NotifyPreChange();
	Props->CustomVertices.RemoveAt(Index);
	NotifyPostChange(EPropertyChangeType::ArrayRemove);
	NotifyFinished();

	const int32 NewNum = Props->CustomVertices.Num();
	SetSelectedVertex(NewNum > 0 ? FMath::Clamp(Index, 0, NewNum - 1) : INDEX_NONE);
	RebuildVertexRows();
}

void SNiagaraRibbonShapeEditor::DeleteSelected()
{
	if (HasSelection())
	{
		RemoveVertex(SelectedVertex);
	}
}

void SNiagaraRibbonShapeEditor::ApplyVertices(const TArray<FNiagaraRibbonShapeCustomVertex>& NewVerts)
{
	UNiagaraRibbonRendererProperties* Props = GetProperties();
	if (!Props)
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("ApplyRibbonVerts", "Set Ribbon Cross-Section"));
	NotifyPreChange();
	Props->CustomVertices = NewVerts;
	NotifyPostChange(EPropertyChangeType::ValueSet);
	NotifyFinished();
	SetSelectedVertex(INDEX_NONE);
	RebuildVertexRows();
}

void SNiagaraRibbonShapeEditor::ApplyRegularPolygon(int32 NumSides, float StartAngleRadians)
{
	NumSides = FMath::Max(NumSides, 3);

	TArray<FNiagaraRibbonShapeCustomVertex> Verts;
	Verts.Reserve(NumSides);
	for (int32 Index = 0; Index < NumSides; ++Index)
	{
		const float Angle = StartAngleRadians + 2.0f * UE_PI * (float)Index / (float)NumSides;
		const FVector2f Dir(FMath::Cos(Angle), FMath::Sin(Angle));

		FNiagaraRibbonShapeCustomVertex& Vert = Verts.AddDefaulted_GetRef();
		Vert.Position = Dir * 0.5f;
		Vert.Normal = Dir;
		Vert.TextureV = 0.0f;
	}

	if (ShapeClosedHandle.IsValid())
	{
		ShapeClosedHandle->SetValue(true);
	}
	ApplyVertices(Verts);
}

FReply SNiagaraRibbonShapeEditor::OnApplyTriangle()
{
	// Point up.
	ApplyRegularPolygon(3, UE_PI * 0.5f);
	return FReply::Handled();
}

FReply SNiagaraRibbonShapeEditor::OnApplySquare()
{
	// 45-degree offset makes the edges axis-aligned.
	ApplyRegularPolygon(4, UE_PI * 0.25f);
	return FReply::Handled();
}

FReply SNiagaraRibbonShapeEditor::OnApplyCircle()
{
	ApplyRegularPolygon(CircleSegments, 0.0f);
	return FReply::Handled();
}

TSharedRef<SWidget> SNiagaraRibbonShapeEditor::BuildCircleSegmentsMenu()
{
	static const int32 SegmentOptions[] = { 6, 8, 12, 16, 24, 32, 48, 64 };

	FMenuBuilder MenuBuilder(/*bShouldCloseWindowAfterMenuSelection=*/true, nullptr);
	for (const int32 Count : SegmentOptions)
	{
		MenuBuilder.AddMenuEntry(
			FText::AsNumber(Count),
			FText::Format(LOCTEXT("CircleSegmentsEntryTooltip", "Build a {0}-segment circle."), FText::AsNumber(Count)),
			FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateSP(this, &SNiagaraRibbonShapeEditor::SetCircleSegments, Count),
				FCanExecuteAction(),
				FIsActionChecked::CreateLambda([this, Count]() { return CircleSegments == Count; })
			),
			NAME_None,
			EUserInterfaceActionType::RadioButton);
	}
	return MenuBuilder.MakeWidget();
}

void SNiagaraRibbonShapeEditor::SetCircleSegments(int32 NumSegments)
{
	CircleSegments = FMath::Max(NumSegments, 3);
	OnApplyCircle();
}

FReply SNiagaraRibbonShapeEditor::OnGenerateNormals()
{
	UNiagaraRibbonRendererProperties* Props = GetProperties();
	if (!Props || Props->CustomVertices.Num() == 0)
	{
		return FReply::Handled();
	}

	const FScopedTransaction Transaction(LOCTEXT("RecomputeRibbonNormals", "Generate Ribbon Normals"));
	NotifyPreChange();
	Props->GenerateCustomShapeNormals();
	NotifyPostChange(EPropertyChangeType::ValueSet);
	NotifyFinished();
	return FReply::Handled();
}

FReply SNiagaraRibbonShapeEditor::OnGenerateTextureV()
{
	UNiagaraRibbonRendererProperties* Props = GetProperties();
	if (!Props || Props->CustomVertices.Num() == 0)
	{
		return FReply::Handled();
	}

	const FScopedTransaction Transaction(LOCTEXT("GenerateRibbonV", "Generate Ribbon Texture V"));
	NotifyPreChange();
	Props->GenerateCustomShapeTextureV();
	NotifyPostChange(EPropertyChangeType::ValueSet);
	NotifyFinished();
	return FReply::Handled();
}

FReply SNiagaraRibbonShapeEditor::OnCopyVertices()
{
	if (CustomVerticesHandle.IsValid())
	{
		FString OutString;
		if (CustomVerticesHandle->GetValueAsFormattedString(OutString) == FPropertyAccess::Success)
		{
			FPlatformApplicationMisc::ClipboardCopy(*OutString);
		}
	}
	return FReply::Handled();
}

bool SNiagaraRibbonShapeEditor::CanPasteVertices() const
{
	FString PasteStr;
	FPlatformApplicationMisc::ClipboardPaste(PasteStr);
	return !PasteStr.IsEmpty();
}

FReply SNiagaraRibbonShapeEditor::OnPasteVertices()
{
	if (!CustomVerticesHandle.IsValid())
	{
		return FReply::Handled();
	}

	FArrayProperty* ArrayProp = CastField<FArrayProperty>(CustomVerticesHandle->GetProperty());
	UNiagaraRibbonRendererProperties* Props = GetProperties();
	if (!ArrayProp || !Props)
	{
		return FReply::Handled();
	}

	FString PasteStr;
	FPlatformApplicationMisc::ClipboardPaste(PasteStr);
	if (PasteStr.IsEmpty())
	{
		return FReply::Handled();
	}

	// Validate against a scratch array so a malformed payload never mutates real data.
	TArray<FNiagaraRibbonShapeCustomVertex> Parsed;
	const TCHAR* Result = ArrayProp->ImportText_Direct(*PasteStr, &Parsed, Props, PPF_None);
	if (Result == nullptr || Parsed.Num() < 2)
	{
		UE_LOG(LogTemp, Warning, TEXT("Ribbon shape paste rejected: clipboard is not an array of at least 2 cross-section vertices."));
		return FReply::Handled();
	}

	ApplyVertices(Parsed);
	return FReply::Handled();
}

// ---------- Toggles ----------

bool SNiagaraRibbonShapeEditor::IsClosed() const
{
	const UNiagaraRibbonRendererProperties* Props = GetProperties();
	return Props ? (Props->bCustomShapeClosed != 0) : true;
}

ECheckBoxState SNiagaraRibbonShapeEditor::IsClosedChecked() const
{
	return IsClosed() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void SNiagaraRibbonShapeEditor::OnClosedChanged(ECheckBoxState NewState)
{
	if (ShapeClosedHandle.IsValid())
	{
		ShapeClosedHandle->SetValue(NewState == ECheckBoxState::Checked);
	}
}

bool SNiagaraRibbonShapeEditor::IsAutoV() const
{
	const UNiagaraRibbonRendererProperties* Props = GetProperties();
	return Props ? (Props->bAutoGenerateCustomTextureV != 0) : false;
}

ECheckBoxState SNiagaraRibbonShapeEditor::IsAutoVChecked() const
{
	return IsAutoV() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void SNiagaraRibbonShapeEditor::OnAutoVChanged(ECheckBoxState NewState)
{
	if (AutoGenerateVHandle.IsValid())
	{
		AutoGenerateVHandle->SetValue(NewState == ECheckBoxState::Checked);
	}
}

bool SNiagaraRibbonShapeEditor::IsAutoNormals() const
{
	const UNiagaraRibbonRendererProperties* Props = GetProperties();
	return Props ? (Props->bAutoGenerateCustomNormals != 0) : false;
}

ECheckBoxState SNiagaraRibbonShapeEditor::IsAutoNormalsChecked() const
{
	return IsAutoNormals() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void SNiagaraRibbonShapeEditor::OnAutoNormalsChanged(ECheckBoxState NewState)
{
	if (AutoGenerateNormalsHandle.IsValid())
	{
		AutoGenerateNormalsHandle->SetValue(NewState == ECheckBoxState::Checked);
	}
}

// ---------- Change notification ----------

void SNiagaraRibbonShapeEditor::NotifyPreChange()
{
	if (CustomVerticesHandle.IsValid())
	{
		CustomVerticesHandle->NotifyPreChange();
	}
	else if (UNiagaraRibbonRendererProperties* Props = GetProperties())
	{
		Props->Modify();
	}
}

void SNiagaraRibbonShapeEditor::NotifyPostChange(EPropertyChangeType::Type ChangeType)
{
	if (CustomVerticesHandle.IsValid())
	{
		CustomVerticesHandle->NotifyPostChange(ChangeType);
	}
	else if (UNiagaraRibbonRendererProperties* Props = GetProperties())
	{
		// The properties apply auto generation on a custom vertex change.
		FPropertyChangedEvent ChangedEvent(UNiagaraRibbonRendererProperties::StaticClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(UNiagaraRibbonRendererProperties, CustomVertices)), ChangeType);
		Props->PostEditChangeProperty(ChangedEvent);
	}
}

void SNiagaraRibbonShapeEditor::NotifyFinished()
{
	if (CustomVerticesHandle.IsValid())
	{
		CustomVerticesHandle->NotifyFinishedChangingProperties();
	}
}

// ---------- SNiagaraRibbonShapeCanvas ----------

UNiagaraRibbonRendererProperties* SNiagaraRibbonShapeCanvas::GetProperties() const
{
	if (TSharedPtr<SNiagaraRibbonShapeEditor> Owner = WeakOwner.Pin())
	{
		return Owner->GetProperties();
	}
	return nullptr;
}

FVector2D SNiagaraRibbonShapeCanvas::GetPlotOrigin(const FGeometry& Geometry) const
{
	const float Pad = NiagaraRibbonShapeEditorPrivate::Padding;
	return FVector2D(Pad, Pad);
}

float SNiagaraRibbonShapeCanvas::GetPlotSize(const FGeometry& Geometry) const
{
	const FVector2D LocalSize = Geometry.GetLocalSize();
	const float Pad = NiagaraRibbonShapeEditorPrivate::Padding;
	return FMath::Max(0.0f, FMath::Min(LocalSize.X, LocalSize.Y) - 2.0f * Pad);
}

FVector2D SNiagaraRibbonShapeCanvas::GetPlotCenter(const FGeometry& Geometry) const
{
	const float Size = GetPlotSize(Geometry);
	return GetPlotOrigin(Geometry) + FVector2D(Size * 0.5, Size * 0.5);
}

void SNiagaraRibbonShapeCanvas::UpdateViewExtent() const
{
	using namespace NiagaraRibbonShapeEditorPrivate;

	// With a reference image, lock the view to its extent so placed vertices stay aligned to the image instead of auto-fitting.
	if (TSharedPtr<SNiagaraRibbonShapeEditor> Owner = WeakOwner.Pin())
	{
		if (Owner->HasReferenceImage())
		{
			ViewExtent = FMath::Max(Owner->GetReferenceExtent(), MinViewExtent);
			return;
		}
	}

	float Extent = MinViewExtent;
	if (const UNiagaraRibbonRendererProperties* Props = GetProperties())
	{
		for (const FNiagaraRibbonShapeCustomVertex& Vert : Props->CustomVertices)
		{
			Extent = FMath::Max3(Extent, FMath::Abs(Vert.Position.X), FMath::Abs(Vert.Position.Y));
		}
	}
	ViewExtent = Extent * ViewMargin;
}

FVector2D SNiagaraRibbonShapeCanvas::ShapeToLocal(const FGeometry& Geometry, const FVector2f& Pos) const
{
	const FVector2D Center = GetPlotCenter(Geometry);
	const float HalfSize = GetPlotSize(Geometry) * 0.5f;
	const float Scale = ViewExtent > UE_SMALL_NUMBER ? (HalfSize / ViewExtent) : 0.0f;
	// Flip Y so positive Y points up, matching how a cross-section reads.
	return Center + FVector2D(Pos.X * Scale, -Pos.Y * Scale);
}

FVector2f SNiagaraRibbonShapeCanvas::LocalToShape(const FGeometry& Geometry, const FVector2D& LocalPos) const
{
	const FVector2D Center = GetPlotCenter(Geometry);
	const float HalfSize = GetPlotSize(Geometry) * 0.5f;
	if (HalfSize <= UE_SMALL_NUMBER)
	{
		return FVector2f::ZeroVector;
	}
	const FVector2D Delta = LocalPos - Center;
	return FVector2f((float)Delta.X / HalfSize * ViewExtent, -(float)Delta.Y / HalfSize * ViewExtent);
}

int32 SNiagaraRibbonShapeCanvas::HitTestVertex(const FGeometry& Geometry, const FVector2D& LocalPos) const
{
	UNiagaraRibbonRendererProperties* Props = GetProperties();
	if (!Props)
	{
		return INDEX_NONE;
	}

	const float HitRadiusSq = FMath::Square(NiagaraRibbonShapeEditorPrivate::HandleHitRadius);

	int32 BestIndex = INDEX_NONE;
	float BestDistSq = HitRadiusSq;
	for (int32 Index = 0; Index < Props->CustomVertices.Num(); ++Index)
	{
		const FVector2D HandlePos = ShapeToLocal(Geometry, Props->CustomVertices[Index].Position);
		const float DistSq = (LocalPos - HandlePos).SizeSquared();
		if (DistSq <= BestDistSq)
		{
			BestDistSq = DistSq;
			BestIndex = Index;
		}
	}
	return BestIndex;
}

int32 SNiagaraRibbonShapeCanvas::HitTestEdge(const FGeometry& Geometry, const FVector2D& LocalPos) const
{
	using namespace NiagaraRibbonShapeEditorPrivate;
	UNiagaraRibbonRendererProperties* Props = GetProperties();
	if (!Props)
	{
		return INDEX_NONE;
	}

	const TArray<FNiagaraRibbonShapeCustomVertex>& Verts = Props->CustomVertices;
	const int32 Num = Verts.Num();
	if (Num < 2)
	{
		return INDEX_NONE;
	}

	const bool bClosed = Props->bCustomShapeClosed != 0;
	const int32 NumEdges = bClosed ? Num : (Num - 1);
	const float HitRadiusSq = FMath::Square(EdgeHitRadius);

	int32 BestInsertIndex = INDEX_NONE;
	float BestDistSq = HitRadiusSq;
	for (int32 Edge = 0; Edge < NumEdges; ++Edge)
	{
		const FVector2D A = ShapeToLocal(Geometry, Verts[Edge].Position);
		const FVector2D B = ShapeToLocal(Geometry, Verts[(Edge + 1) % Num].Position);
		const float DistSq = DistSquaredToSegment(LocalPos, A, B);
		if (DistSq <= BestDistSq)
		{
			BestDistSq = DistSq;
			BestInsertIndex = Edge + 1;
		}
	}
	return BestInsertIndex;
}

void SNiagaraRibbonShapeCanvas::ShowContextMenu(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent, int32 HitIndex)
{
	TSharedPtr<SNiagaraRibbonShapeEditor> Owner = WeakOwner.Pin();
	if (!Owner.IsValid())
	{
		return;
	}

	const FVector2D LocalPos = MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition());
	const FVector2f ShapePos = LocalToShape(MyGeometry, LocalPos);
	TWeakPtr<SNiagaraRibbonShapeEditor> WeakEditor = Owner;

	FMenuBuilder MenuBuilder(/*bShouldCloseWindowAfterMenuSelection=*/true, nullptr);
	if (HitIndex != INDEX_NONE)
	{
		MenuBuilder.BeginSection(NAME_None, LOCTEXT("VertexSection", "Vertex"));
		MenuBuilder.AddMenuEntry(
			LOCTEXT("CtxAddBefore", "Add Before"),
			LOCTEXT("CtxAddBeforeTooltip", "Insert a new vertex before this one."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda(
				[WeakEditor]()
				{
					if (TSharedPtr<SNiagaraRibbonShapeEditor> E = WeakEditor.Pin()) { E->AddBeforeSelected(); }
				}
			)));
		MenuBuilder.AddMenuEntry(
			LOCTEXT("CtxAddAfter", "Add After"),
			LOCTEXT("CtxAddAfterTooltip", "Insert a new vertex after this one."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda(
				[WeakEditor]()
				{
					if (TSharedPtr<SNiagaraRibbonShapeEditor> E = WeakEditor.Pin()) { E->AddAfterSelected(); }
				}
			)));
		MenuBuilder.AddMenuEntry(
			LOCTEXT("CtxDelete", "Delete"),
			LOCTEXT("CtxDeleteTooltip", "Delete this vertex."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda(
				[WeakEditor]()
				{
					if (TSharedPtr<SNiagaraRibbonShapeEditor> E = WeakEditor.Pin()) { E->DeleteSelected(); }
				}
			)));
		MenuBuilder.EndSection();
	}
	else
	{
		// Off a handle: insert on the nearest edge if there is one, otherwise append.
		const int32 EdgeInsert = HitTestEdge(MyGeometry, LocalPos);
		UNiagaraRibbonRendererProperties* Props = Owner->GetProperties();
		const int32 InsertIndex = (EdgeInsert != INDEX_NONE) ? EdgeInsert : (Props ? Props->CustomVertices.Num() : 0);
		MenuBuilder.AddMenuEntry(
			LOCTEXT("CtxAddPoint", "Add Point"),
			LOCTEXT("CtxAddPointTooltip", "Add a vertex here (on the line if over one, otherwise at the end)."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda(
				[WeakEditor, InsertIndex, ShapePos]()
				{
					if (TSharedPtr<SNiagaraRibbonShapeEditor> E = WeakEditor.Pin()) { E->InsertVertexAt(InsertIndex, ShapePos); }
				}
			)));
	}

	FSlateApplication::Get().PushMenu(
		SharedThis(this),
		FWidgetPath(),
		MenuBuilder.MakeWidget(),
		MouseEvent.GetScreenSpacePosition(),
		FPopupTransitionEffect(FPopupTransitionEffect::ContextMenu));
}

void SNiagaraRibbonShapeCanvas::EndDragTransaction()
{
	// Idempotent: safe from the normal mouse-up path and from capture-loss / abnormal exits.
	if (!ActiveTransaction.IsValid())
	{
		DraggingVertex = INDEX_NONE;
		return;
	}

	if (TSharedPtr<SNiagaraRibbonShapeEditor> Owner = WeakOwner.Pin())
	{
		Owner->NotifyPostChange(EPropertyChangeType::ValueSet);
		Owner->NotifyFinished();
	}

	ActiveTransaction.Reset();
	DraggingVertex = INDEX_NONE;
}

int32 SNiagaraRibbonShapeCanvas::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	using namespace NiagaraRibbonShapeEditorPrivate;

	// Keep the view framing stable while dragging; auto-fit otherwise.
	if (DraggingVertex == INDEX_NONE)
	{
		UpdateViewExtent();
	}

	const int32 SelectedVertex = WeakOwner.IsValid() ? WeakOwner.Pin()->GetSelectedVertex() : INDEX_NONE;

	const FVector2D Origin = GetPlotOrigin(AllottedGeometry);
	const float Size = GetPlotSize(AllottedGeometry);
	const FSlateBrush* WhiteBrush = FAppStyle::GetBrush("WhiteBrush");
	const FLinearColor BackgroundColor(0.04f, 0.04f, 0.04f, 1.0f);
	const FLinearColor MinorGridColor(0.18f, 0.18f, 0.18f, 1.0f);
	const FLinearColor MajorGridColor(0.35f, 0.35f, 0.35f, 1.0f);
	const FLinearColor AxisColor(0.50f, 0.50f, 0.50f, 1.0f);
	const FLinearColor PolygonColor(0.95f, 0.85f, 0.20f, 1.0f);
	const FLinearColor NormalColor(1.0f, 0.0f, 0.0f, 1.0f);
	const FLinearColor HandleColor(1.0f, 1.0f, 1.0f, 1.0f);
	const FLinearColor HandleHoverColor(0.40f, 0.85f, 1.0f, 1.0f);
	const FLinearColor HandleSelectedColor(0.95f, 0.6f, 0.1f, 1.0f);

	TSharedPtr<SNiagaraRibbonShapeEditor> Owner = WeakOwner.Pin();

	// Background
	FSlateDrawElement::MakeBox(
		OutDrawElements,
		LayerId,
		AllottedGeometry.ToPaintGeometry(FVector2D(Size, Size), FSlateLayoutTransform(Origin)),
		WhiteBrush,
		ESlateDrawEffect::None,
		BackgroundColor);

	// Reference image: drawn aspect-correct (letterboxed) inside the plot so the user can trace around it.
	UTexture2D* ReferenceTexture = Owner.IsValid() ? Owner->GetReferenceTexture() : nullptr;
	const bool bHasReference = ReferenceTexture != nullptr;
	if (bHasReference)
	{
		if (CachedReferenceTexture.Get() != ReferenceTexture)
		{
			ReferenceBrush = FSlateBrush();
			ReferenceBrush.SetResourceObject(ReferenceTexture);
			ReferenceBrush.ImageSize = FVector2f((float)ReferenceTexture->GetSizeX(), (float)ReferenceTexture->GetSizeY());
			ReferenceBrush.DrawAs = ESlateBrushDrawType::Image;
			CachedReferenceTexture = ReferenceTexture;
		}

		const float TexW = (float)ReferenceTexture->GetSizeX();
		const float TexH = (float)ReferenceTexture->GetSizeY();
		FVector2D DrawSize(Size, Size);
		if (TexW > 0.0f && TexH > 0.0f)
		{
			const float Aspect = TexW / TexH;
			DrawSize = (Aspect >= 1.0f) ? FVector2D(Size, Size / Aspect) : FVector2D(Size * Aspect, Size);
		}
		const FVector2D DrawOffset = Origin + (FVector2D(Size, Size) - DrawSize) * 0.5;

		FSlateDrawElement::MakeBox(
			OutDrawElements,
			LayerId + 1,
			AllottedGeometry.ToPaintGeometry(DrawSize, FSlateLayoutTransform(DrawOffset)),
			&ReferenceBrush,
			ESlateDrawEffect::None,
			FLinearColor(1.0f, 1.0f, 1.0f, Owner->GetReferenceOpacity()));
	}

	// Grid + frame + center axes (faint when overlaid on a reference image; hidden when the grid toggle is off)
	if (!Owner.IsValid() || Owner->IsGridVisible())
	{
		const float GridAlpha = bHasReference ? 0.35f : 1.0f;
		const int32 Divisions = 8;
		TArray<FVector2D> LinePoints;
		LinePoints.SetNumUninitialized(2);
		for (int32 i = 1; i < Divisions; ++i)
		{
			const float T = (float)i / (float)Divisions;
			const FLinearColor BaseColor = (i == Divisions / 2) ? AxisColor : MinorGridColor;
			const FLinearColor LineColor = BaseColor.CopyWithNewOpacity(BaseColor.A * GridAlpha);

			LinePoints[0] = Origin + FVector2D(T * Size, 0);
			LinePoints[1] = Origin + FVector2D(T * Size, Size);
			FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 2, AllottedGeometry.ToPaintGeometry(), LinePoints, ESlateDrawEffect::None, LineColor, true, 1.0f);

			LinePoints[0] = Origin + FVector2D(0, T * Size);
			LinePoints[1] = Origin + FVector2D(Size, T * Size);
			FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 2, AllottedGeometry.ToPaintGeometry(), LinePoints, ESlateDrawEffect::None, LineColor, true, 1.0f);
		}

		TArray<FVector2D> Frame;
		Frame.Add(Origin + FVector2D(0,    0));
		Frame.Add(Origin + FVector2D(Size, 0));
		Frame.Add(Origin + FVector2D(Size, Size));
		Frame.Add(Origin + FVector2D(0,    Size));
		Frame.Add(Origin + FVector2D(0,    0));
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 2, AllottedGeometry.ToPaintGeometry(), Frame, ESlateDrawEffect::None, MajorGridColor.CopyWithNewOpacity(MajorGridColor.A * GridAlpha), true, 1.0f);
	}

	if (UNiagaraRibbonRendererProperties* Props = GetProperties())
	{
		const TArray<FNiagaraRibbonShapeCustomVertex>& Verts = Props->CustomVertices;
		const bool bClosed = Props->bCustomShapeClosed != 0;

		// Outline
		if (Verts.Num() >= 2)
		{
			TArray<FVector2D> Polyline;
			Polyline.Reserve(Verts.Num() + 1);
			for (const FNiagaraRibbonShapeCustomVertex& V : Verts)
			{
				Polyline.Add(ShapeToLocal(AllottedGeometry, V.Position));
			}
			if (bClosed)
			{
				Polyline.Add(ShapeToLocal(AllottedGeometry, Verts[0].Position));
			}

			FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 3, AllottedGeometry.ToPaintGeometry(), Polyline, ESlateDrawEffect::None, PolygonColor, true, 2.0f);
		}

		// Normals
		for (const FNiagaraRibbonShapeCustomVertex& V : Verts)
		{
			const FVector2f Normal = ResolveNormal(V);
			if (Normal.IsNearlyZero())
			{
				continue;
			}
			const FVector2D Start = ShapeToLocal(AllottedGeometry, V.Position);
			const FVector2D Dir = FVector2D(Normal.X, -Normal.Y).GetSafeNormal() * NormalPixels;
			TArray<FVector2D> NormalLine = { Start, Start + Dir };
			FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 4, AllottedGeometry.ToPaintGeometry(), NormalLine, ESlateDrawEffect::None, NormalColor, true, 1.0f);
		}

		// Handles (selected handle drawn larger)
		for (int32 Index = 0; Index < Verts.Num(); ++Index)
		{
			const FVector2D HandleCenter = ShapeToLocal(AllottedGeometry, Verts[Index].Position);

			FLinearColor Color = HandleColor;
			float Radius = HandleRadius;
			if (Index == SelectedVertex)
			{
				Color = HandleSelectedColor;
				Radius = HandleRadius + 1.5f;
			}
			else if (Index == DraggingVertex || Index == HoveredVertex)
			{
				Color = HandleHoverColor;
			}

			const FVector2D HandleExtent(Radius * 2.0f, Radius * 2.0f);
			FSlateDrawElement::MakeBox(
				OutDrawElements,
				LayerId + 5,
				AllottedGeometry.ToPaintGeometry(HandleExtent, FSlateLayoutTransform(HandleCenter - FVector2D(Radius, Radius))),
				WhiteBrush,
				ESlateDrawEffect::None,
				Color);
		}
	}

	return LayerId + 6;
}

FReply SNiagaraRibbonShapeCanvas::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& KeyEvent)
{
	if (KeyEvent.GetKey() == EKeys::Delete || KeyEvent.GetKey() == EKeys::BackSpace)
	{
		if (TSharedPtr<SNiagaraRibbonShapeEditor> Owner = WeakOwner.Pin())
		{
			if (Owner->HasSelection())
			{
				Owner->DeleteSelected();
				return FReply::Handled();
			}
		}
	}
	return FReply::Unhandled();
}

FReply SNiagaraRibbonShapeCanvas::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	TSharedPtr<SNiagaraRibbonShapeEditor> Owner = WeakOwner.Pin();
	UNiagaraRibbonRendererProperties* Props = GetProperties();
	if (!Owner.IsValid() || !Props)
	{
		return FReply::Unhandled();
	}

	const FVector2D LocalPos = MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition());
	const int32 HitIndex = HitTestVertex(MyGeometry, LocalPos);

	if (MouseEvent.GetEffectingButton() == EKeys::RightMouseButton)
	{
		// Select now, but summon the menu on button-up: a menu pushed on button-down is dismissed
		// by the up event that immediately follows.
		if (HitIndex != INDEX_NONE)
		{
			Owner->SetSelectedVertex(HitIndex);
		}
		return FReply::Handled().SetUserFocus(SharedThis(this), EFocusCause::Mouse);
	}

	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}

	// Left-click on empty space just clears the selection; on a handle, selects and begins a drag.
	if (HitIndex == INDEX_NONE)
	{
		Owner->SetSelectedVertex(INDEX_NONE);
		return FReply::Handled().SetUserFocus(SharedThis(this), EFocusCause::Mouse);
	}

	Owner->SetSelectedVertex(HitIndex);
	DraggingVertex = HitIndex;
	ActiveTransaction = MakeUnique<FScopedTransaction>(LOCTEXT("DragRibbonVertex", "Move Ribbon Vertex"));
	Owner->NotifyPreChange();

	return FReply::Handled().CaptureMouse(SharedThis(this)).SetUserFocus(SharedThis(this), EFocusCause::Mouse);
}

FReply SNiagaraRibbonShapeCanvas::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() == EKeys::RightMouseButton)
	{
		const FVector2D LocalPos = MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition());
		ShowContextMenu(MyGeometry, MouseEvent, HitTestVertex(MyGeometry, LocalPos));
		return FReply::Handled();
	}

	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton || DraggingVertex == INDEX_NONE)
	{
		return FReply::Unhandled();
	}

	EndDragTransaction();
	return FReply::Handled().ReleaseMouseCapture();
}

void SNiagaraRibbonShapeCanvas::OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	EndDragTransaction();
}

FReply SNiagaraRibbonShapeCanvas::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	const FVector2D LocalPos = MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition());

	if (DraggingVertex == INDEX_NONE)
	{
		// Track hover for handle highlighting.
		HoveredVertex = HitTestVertex(MyGeometry, LocalPos);
		return FReply::Unhandled();
	}

	UNiagaraRibbonRendererProperties* Props = GetProperties();
	TSharedPtr<SNiagaraRibbonShapeEditor> Owner = WeakOwner.Pin();
	if (!Props || !Owner.IsValid())
	{
		return FReply::Unhandled();
	}

	if (!Props->CustomVertices.IsValidIndex(DraggingVertex))
	{
		EndDragTransaction();
		return FReply::Handled().ReleaseMouseCapture();
	}

	Props->CustomVertices[DraggingVertex].Position = LocalToShape(MyGeometry, LocalPos);
	Owner->NotifyPostChange(EPropertyChangeType::Interactive);

	return FReply::Handled();
}

void SNiagaraRibbonShapeCanvas::OnMouseLeave(const FPointerEvent& MouseEvent)
{
	HoveredVertex = INDEX_NONE;
}

#undef LOCTEXT_NAMESPACE
