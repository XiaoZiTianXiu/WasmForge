// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SNiagaraSpriteCutoutEditor.h"

#include "NiagaraSpriteRendererProperties.h"

#include "Editor.h"
#include "HAL/PlatformApplicationMisc.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "UObject/UnrealType.h"

#include "Brushes/SlateColorBrush.h"
#include "Layout/Geometry.h"
#include "Rendering/DrawElements.h"
#include "Styling/AppStyle.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "NiagaraSpriteCutoutEditor"

namespace NiagaraSpriteCutoutEditorPrivate
{
	constexpr float CanvasSize = 256.0f;
	constexpr float Padding = 8.0f;
	constexpr float HandleRadius = 5.0f;
	constexpr float HandleHitRadius = 8.0f;
}

/**
 * Inner canvas: paints the [0,1] UV grid, the polygon, and draggable vertex handles.
 * Calls back into the owning editor to push edits through the property handle.
 */
class SNiagaraSpriteCutoutCanvas : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SNiagaraSpriteCutoutCanvas) {}
		SLATE_ARGUMENT(TWeakPtr<SNiagaraSpriteCutoutEditor>, Owner)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		WeakOwner = InArgs._Owner;
	}

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float) const override
	{
		return FVector2D(NiagaraSpriteCutoutEditorPrivate::CanvasSize, NiagaraSpriteCutoutEditorPrivate::CanvasSize);
	}

	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void OnMouseLeave(const FPointerEvent& MouseEvent) override;
	virtual void OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;

private:
	UNiagaraSpriteRendererProperties* GetProperties() const;
	FVector2D GetPlotOrigin(const FGeometry& Geometry) const;
	float GetPlotSize(const FGeometry& Geometry) const;
	FVector2D UVToLocal(const FGeometry& Geometry, const FVector2f& UV) const;
	FVector2f LocalToUV(const FGeometry& Geometry, const FVector2D& LocalPos) const;
	int32 HitTestVertex(const FGeometry& Geometry, const FVector2D& LocalPos) const;
	void EndDragTransaction();

	TWeakPtr<SNiagaraSpriteCutoutEditor> WeakOwner;

	int32 DraggingVertex = INDEX_NONE;
	TUniquePtr<FScopedTransaction> ActiveTransaction;
};

// ---------- SNiagaraSpriteCutoutEditor ----------

void SNiagaraSpriteCutoutEditor::Construct(const FArguments& InArgs)
{
	WeakProperties = InArgs._Properties;
	CutoutVerticesHandle = InArgs._CutoutVerticesHandle;

	TSharedRef<SNiagaraSpriteCutoutCanvas> CanvasRef = SNew(SNiagaraSpriteCutoutCanvas)
		.Owner(SharedThis(this));

	ChildSlot
	[
		SNew(SVerticalBox)

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0, 0, 0, 4)
		[
			SNew(SHorizontalBox)

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0, 0, 4, 0)
			[
				SNew(SButton)
				.Text(LOCTEXT("PresetQuad", "Quad"))
				.ToolTipText(LOCTEXT("PresetQuadTooltip", "Replace custom vertices with a 4-vert quad covering the full UV space."))
				.OnClicked(this, &SNiagaraSpriteCutoutEditor::OnApplyQuad)
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0, 0, 4, 0)
			[
				SNew(SButton)
				.Text(LOCTEXT("PresetOctagon", "Octagon"))
				.ToolTipText(LOCTEXT("PresetOctagonTooltip", "Replace custom vertices with a regular octagon inscribed in the UV space (requires Bounding Mode = Eight Vertices)."))
				.IsEnabled(this, &SNiagaraSpriteCutoutEditor::IsOctagonEnabled)
				.OnClicked(this, &SNiagaraSpriteCutoutEditor::OnApplyOctagon)
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0, 0, 4, 0)
			[
				SNew(SButton)
				.Text(LOCTEXT("CopyVerts", "Copy"))
				.ToolTipText(LOCTEXT("CopyVertsTooltip", "Copy the current cutout vertices to the clipboard in UE's standard array format."))
				.OnClicked(this, &SNiagaraSpriteCutoutEditor::OnCopyVertices)
			]

			+ SHorizontalBox::Slot()
			.AutoWidth()
			.Padding(0, 0, 4, 0)
			[
				SNew(SButton)
				.Text(LOCTEXT("PasteVerts", "Paste"))
				.ToolTipText(LOCTEXT("PasteVertsTooltip", "Paste cutout vertices from the clipboard. Bounding Mode is auto-switched to match the pasted vertex count (4 or 8)."))
				.IsEnabled(this, &SNiagaraSpriteCutoutEditor::CanPasteVertices)
				.OnClicked(this, &SNiagaraSpriteCutoutEditor::OnPasteVertices)
			]

			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.HAlign(HAlign_Right)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text_Lambda([this]()
				{
					const int32 Expected = GetExpectedVertexCount();
					return FText::Format(LOCTEXT("VertexCountFmt", "{0}-vert"), FText::AsNumber(Expected));
				})
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SBox)
			.WidthOverride(NiagaraSpriteCutoutEditorPrivate::CanvasSize)
			.HeightOverride(NiagaraSpriteCutoutEditorPrivate::CanvasSize)
			[
				CanvasRef
			]
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0, 6, 0, 0)
		[
			BuildVertexRow(0)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 1)[ BuildVertexRow(1) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 1)[ BuildVertexRow(2) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 1)[ BuildVertexRow(3) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 1)[ BuildVertexRow(4) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 1)[ BuildVertexRow(5) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 1)[ BuildVertexRow(6) ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 1)[ BuildVertexRow(7) ]
	];
}

TSharedRef<SWidget> SNiagaraSpriteCutoutEditor::BuildVertexRow(int32 Index)
{
	auto MakeAxisInput = [this, Index](int32 Axis) -> TSharedRef<SWidget>
	{
		return SNew(SNumericEntryBox<float>)
			.AllowSpin(true)
			.MinValue(0.0f)
			.MaxValue(1.0f)
			.MinSliderValue(0.0f)
			.MaxSliderValue(1.0f)
			.Delta(0.01f)
			.Value_Lambda(
				[this, Index, Axis]() -> TOptional<float>
				{
					if (UNiagaraSpriteRendererProperties* Props = GetProperties())
					{
						if (Props->CutoutCustomVertices.IsValidIndex(Index))
						{
							const FVector2f& V = Props->CutoutCustomVertices[Index];
							return Axis == 0 ? V.X : V.Y;
						}
					}
					return TOptional<float>();
				}
			)
			.OnValueCommitted_Lambda(
				[this, Index, Axis](float NewValue, ETextCommit::Type)
				{
					SetVertexComponent(Index, Axis, NewValue);
				}
			);
	};

	return SNew(SHorizontalBox)
		.Visibility_Lambda(
			[this, Index]()
			{
				if (UNiagaraSpriteRendererProperties* Props = GetProperties())
				{
					return Index < Props->CutoutCustomVertices.Num() ? EVisibility::Visible : EVisibility::Collapsed;
				}
				return EVisibility::Collapsed;
			}
		)
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		.Padding(0, 0, 8, 0)
		[
			SNew(SBox)
			.MinDesiredWidth(28)
			[
				SNew(STextBlock)
				.Text(FText::Format(LOCTEXT("VertLabelFmt", "V{0}"), FText::AsNumber(Index)))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			]
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.Padding(0, 0, 4, 0)
		[
			MakeAxisInput(0)
		]
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		[
			MakeAxisInput(1)
		];
}

void SNiagaraSpriteCutoutEditor::SetVertexComponent(int32 Index, int32 Axis, float NewValue)
{
#if WITH_EDITORONLY_DATA
	UNiagaraSpriteRendererProperties* Props = GetProperties();
	if (!Props || !Props->CutoutCustomVertices.IsValidIndex(Index))
	{
		return;
	}

	FVector2f& V = Props->CutoutCustomVertices[Index];
	const float Clamped = FMath::Clamp(NewValue, 0.0f, 1.0f);
	const float Current = (Axis == 0) ? V.X : V.Y;
	if (FMath::IsNearlyEqual(Clamped, Current))
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("EditCutoutVert", "Edit Cutout Vertex"));
	NotifyPreChange();
	if (Axis == 0)
	{
		V.X = Clamped;
	}
	else
	{
		V.Y = Clamped;
	}
	NotifyPostChange(EPropertyChangeType::ValueSet);
	NotifyFinished();
#endif
}

UNiagaraSpriteRendererProperties* SNiagaraSpriteCutoutEditor::GetProperties() const
{
	return WeakProperties.Get();
}

int32 SNiagaraSpriteCutoutEditor::GetExpectedVertexCount() const
{
#if WITH_EDITORONLY_DATA
	if (UNiagaraSpriteRendererProperties* Props = GetProperties())
	{
		return Props->BoundingMode == BVC_FourVertices ? 4 : 8;
	}
#endif
	return 4;
}

bool SNiagaraSpriteCutoutEditor::IsOctagonEnabled() const
{
#if WITH_EDITORONLY_DATA
	if (UNiagaraSpriteRendererProperties* Props = GetProperties())
	{
		return Props->BoundingMode == BVC_EightVertices;
	}
#endif
	return false;
}

FReply SNiagaraSpriteCutoutEditor::OnApplyQuad()
{
	TArray<FVector2f> Verts;
	UNiagaraSpriteRendererProperties::GetDefaultCutoutQuad(Verts);
	ApplyPresetVertices(Verts);
	return FReply::Handled();
}

FReply SNiagaraSpriteCutoutEditor::OnApplyOctagon()
{
	TArray<FVector2f> Verts;
	UNiagaraSpriteRendererProperties::GetDefaultCutoutOctagon(Verts);
	ApplyPresetVertices(Verts);
	return FReply::Handled();
}

FReply SNiagaraSpriteCutoutEditor::OnCopyVertices()
{
	if (CutoutVerticesHandle.IsValid())
	{
		FString OutString;
		if (CutoutVerticesHandle->GetValueAsFormattedString(OutString) == FPropertyAccess::Success)
		{
			FPlatformApplicationMisc::ClipboardCopy(*OutString);
		}
	}
	return FReply::Handled();
}

bool SNiagaraSpriteCutoutEditor::CanPasteVertices() const
{
	FString PasteStr;
	FPlatformApplicationMisc::ClipboardPaste(PasteStr);
	return !PasteStr.IsEmpty();
}

FReply SNiagaraSpriteCutoutEditor::OnPasteVertices()
{
#if WITH_EDITORONLY_DATA
	if (!CutoutVerticesHandle.IsValid())
	{
		return FReply::Handled();
	}

	FArrayProperty* ArrayProp = CastField<FArrayProperty>(CutoutVerticesHandle->GetProperty());
	UNiagaraSpriteRendererProperties* Props = GetProperties();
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

	// Pre-parse into a scratch array so we can validate the count without mutating real data.
	// Refuse anything that isn't a clean array of exactly 4 or 8 FVector2f entries since
	// the renderer's bounding-geometry pipeline only accepts those counts.
	TArray<FVector2f> Parsed;
	const TCHAR* Result = ArrayProp->ImportText_Direct(*PasteStr, &Parsed, Props, PPF_None);
	if (Result == nullptr || (Parsed.Num() != 4 && Parsed.Num() != 8))
	{
		UE_LOG(LogTemp, Warning, TEXT("Cutout paste rejected: clipboard payload is not a 4 or 8-element FVector2f array."));
		return FReply::Handled();
	}

	const FScopedTransaction Transaction(LOCTEXT("PasteCutoutVerts", "Paste Cutout Vertices"));

	// Auto-switch BoundingMode if the pasted count differs from the current mode. Direct mutation
	// here intentionally bypasses the auto-resize logic in PostEditChangeProperty -- we have the
	// exact verts we want to apply next anyway, and the CutoutCustomVertices NotifyPostChange
	// below will trigger the standard cache rebuild + renderer refresh.
	const ESubUVBoundingVertexCount DesiredMode = (Parsed.Num() == 4) ? BVC_FourVertices : BVC_EightVertices;
	if (Props->BoundingMode != DesiredMode)
	{
		Props->Modify();
		Props->BoundingMode = DesiredMode;
	}

	NotifyPreChange();
	Props->CutoutCustomVertices = MoveTemp(Parsed);
	NotifyPostChange(EPropertyChangeType::ValueSet);
	NotifyFinished();
#endif
	return FReply::Handled();
}

void SNiagaraSpriteCutoutEditor::ApplyPresetVertices(const TArray<FVector2f>& NewVerts)
{
#if WITH_EDITORONLY_DATA
	UNiagaraSpriteRendererProperties* Props = GetProperties();
	if (!Props)
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("ApplyCutoutPreset", "Apply Cutout Preset"));
	NotifyPreChange();
	Props->CutoutCustomVertices = NewVerts;
	NotifyPostChange(EPropertyChangeType::ValueSet);
	NotifyFinished();
#endif
}

void SNiagaraSpriteCutoutEditor::NotifyPreChange()
{
	if (CutoutVerticesHandle.IsValid())
	{
		CutoutVerticesHandle->NotifyPreChange();
	}
	else if (UNiagaraSpriteRendererProperties* Props = GetProperties())
	{
		Props->Modify();
	}
}

void SNiagaraSpriteCutoutEditor::NotifyPostChange(EPropertyChangeType::Type ChangeType)
{
	if (CutoutVerticesHandle.IsValid())
	{
		CutoutVerticesHandle->NotifyPostChange(ChangeType);
	}
}

void SNiagaraSpriteCutoutEditor::NotifyFinished()
{
	if (CutoutVerticesHandle.IsValid())
	{
		CutoutVerticesHandle->NotifyFinishedChangingProperties();
	}
}

// ---------- SNiagaraSpriteCutoutCanvas ----------

UNiagaraSpriteRendererProperties* SNiagaraSpriteCutoutCanvas::GetProperties() const
{
	if (TSharedPtr<SNiagaraSpriteCutoutEditor> Owner = WeakOwner.Pin())
	{
		return Owner->GetProperties();
	}
	return nullptr;
}

FVector2D SNiagaraSpriteCutoutCanvas::GetPlotOrigin(const FGeometry& Geometry) const
{
	const float Pad = NiagaraSpriteCutoutEditorPrivate::Padding;
	return FVector2D(Pad, Pad);
}

float SNiagaraSpriteCutoutCanvas::GetPlotSize(const FGeometry& Geometry) const
{
	const FVector2D LocalSize = Geometry.GetLocalSize();
	const float Pad = NiagaraSpriteCutoutEditorPrivate::Padding;
	return FMath::Max(0.0f, FMath::Min(LocalSize.X, LocalSize.Y) - 2.0f * Pad);
}

FVector2D SNiagaraSpriteCutoutCanvas::UVToLocal(const FGeometry& Geometry, const FVector2f& UV) const
{
	const FVector2D Origin = GetPlotOrigin(Geometry);
	const float Size = GetPlotSize(Geometry);
	return Origin + FVector2D(UV.X * Size, UV.Y * Size);
}

FVector2f SNiagaraSpriteCutoutCanvas::LocalToUV(const FGeometry& Geometry, const FVector2D& LocalPos) const
{
	const FVector2D Origin = GetPlotOrigin(Geometry);
	const float Size = GetPlotSize(Geometry);
	if (Size <= UE_SMALL_NUMBER)
	{
		return FVector2f::ZeroVector;
	}
	const FVector2D UV = (LocalPos - Origin) / Size;
	return FVector2f(
		FMath::Clamp((float)UV.X, 0.0f, 1.0f),
		FMath::Clamp((float)UV.Y, 0.0f, 1.0f));
}

int32 SNiagaraSpriteCutoutCanvas::HitTestVertex(const FGeometry& Geometry, const FVector2D& LocalPos) const
{
#if WITH_EDITORONLY_DATA
	UNiagaraSpriteRendererProperties* Props = GetProperties();
	if (!Props)
	{
		return INDEX_NONE;
	}

	const float HitRadiusSq = FMath::Square(NiagaraSpriteCutoutEditorPrivate::HandleHitRadius);

	int32 BestIndex = INDEX_NONE;
	float BestDistSq = HitRadiusSq;
	for (int32 Index = 0; Index < Props->CutoutCustomVertices.Num(); ++Index)
	{
		const FVector2D HandlePos = UVToLocal(Geometry, Props->CutoutCustomVertices[Index]);
		const float DistSq = (LocalPos - HandlePos).SizeSquared();
		if (DistSq <= BestDistSq)
		{
			BestDistSq = DistSq;
			BestIndex = Index;
		}
	}
	return BestIndex;
#else
	return INDEX_NONE;
#endif
}

void SNiagaraSpriteCutoutCanvas::EndDragTransaction()
{
	// Idempotent: safe to call from the normal mouse-up path AND from OnMouseCaptureLost / abnormal
	// exit paths. The presence of ActiveTransaction marks "drag is mid-flight"; once it's gone we've
	// already finalized.
	if (!ActiveTransaction.IsValid())
	{
		DraggingVertex = INDEX_NONE;
		return;
	}

	// Finalize through the property-handle pipeline so listeners see a clean ValueSet terminal state
	// even when the drag ended via capture loss (alt-tab, modal popup, focus stolen) rather than a
	// regular mouse-up. Without this, the property system would be stuck in the last Interactive state.
	if (TSharedPtr<SNiagaraSpriteCutoutEditor> Owner = WeakOwner.Pin())
	{
		Owner->NotifyPostChange(EPropertyChangeType::ValueSet);
		Owner->NotifyFinished();
	}

	ActiveTransaction.Reset();
	DraggingVertex = INDEX_NONE;
}

int32 SNiagaraSpriteCutoutCanvas::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	using namespace NiagaraSpriteCutoutEditorPrivate;

	const FVector2D Origin = GetPlotOrigin(AllottedGeometry);
	const float Size = GetPlotSize(AllottedGeometry);
	const FSlateBrush* WhiteBrush = FAppStyle::GetBrush("WhiteBrush");
	const FLinearColor BackgroundColor(0.04f, 0.04f, 0.04f, 1.0f);
	const FLinearColor MinorGridColor(0.18f, 0.18f, 0.18f, 1.0f);
	const FLinearColor MajorGridColor(0.35f, 0.35f, 0.35f, 1.0f);
	const FLinearColor PolygonColor(0.95f, 0.85f, 0.20f, 1.0f);
	const FLinearColor HandleColor(1.0f, 1.0f, 1.0f, 1.0f);
	const FLinearColor HandleHoverColor(0.40f, 0.85f, 1.0f, 1.0f);

	// Background
	FSlateDrawElement::MakeBox(
		OutDrawElements,
		LayerId,
		AllottedGeometry.ToPaintGeometry(FVector2D(Size, Size), FSlateLayoutTransform(Origin)),
		WhiteBrush,
		ESlateDrawEffect::None,
		BackgroundColor);

	// Grid (4 minor divisions inside, plus the [0,1] frame)
	{
		const int32 Divisions = 4;
		TArray<FVector2D> LinePoints;
		LinePoints.SetNumUninitialized(2);
		for (int32 i = 1; i < Divisions; ++i)
		{
			const float T = (float)i / (float)Divisions;
			LinePoints[0] = Origin + FVector2D(T * Size, 0);
			LinePoints[1] = Origin + FVector2D(T * Size, Size);
			FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, AllottedGeometry.ToPaintGeometry(), LinePoints, ESlateDrawEffect::None, MinorGridColor, true, 1.0f);

			LinePoints[0] = Origin + FVector2D(0, T * Size);
			LinePoints[1] = Origin + FVector2D(Size, T * Size);
			FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, AllottedGeometry.ToPaintGeometry(), LinePoints, ESlateDrawEffect::None, MinorGridColor, true, 1.0f);
		}

		TArray<FVector2D> Frame;
		Frame.Add(Origin + FVector2D(0,    0));
		Frame.Add(Origin + FVector2D(Size, 0));
		Frame.Add(Origin + FVector2D(Size, Size));
		Frame.Add(Origin + FVector2D(0,    Size));
		Frame.Add(Origin + FVector2D(0,    0));
		FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 2, AllottedGeometry.ToPaintGeometry(), Frame, ESlateDrawEffect::None, MajorGridColor, true, 1.0f);
	}

	// Polygon outline + handles
#if WITH_EDITORONLY_DATA
	if (UNiagaraSpriteRendererProperties* Props = GetProperties())
	{
		const TArray<FVector2f>& Verts = Props->CutoutCustomVertices;
		if (Verts.Num() >= 2)
		{
			TArray<FVector2D> Polyline;
			Polyline.Reserve(Verts.Num() + 1);
			for (const FVector2f& V : Verts)
			{
				Polyline.Add(UVToLocal(AllottedGeometry, V));
			}
			Polyline.Add(UVToLocal(AllottedGeometry, Verts[0]));

			FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 3, AllottedGeometry.ToPaintGeometry(), Polyline, ESlateDrawEffect::None, PolygonColor, true, 2.0f);
		}

		const FVector2D HandleExtent(HandleRadius * 2.0f, HandleRadius * 2.0f);
		for (int32 Index = 0; Index < Verts.Num(); ++Index)
		{
			const FVector2D Center = UVToLocal(AllottedGeometry, Verts[Index]);
			const FLinearColor Color = (Index == DraggingVertex) ? HandleHoverColor : HandleColor;
			FSlateDrawElement::MakeBox(
				OutDrawElements,
				LayerId + 4,
				AllottedGeometry.ToPaintGeometry(HandleExtent, FSlateLayoutTransform(Center - FVector2D(HandleRadius, HandleRadius))),
				WhiteBrush,
				ESlateDrawEffect::None,
				Color);
		}
	}
#endif

	return LayerId + 5;
}

FReply SNiagaraSpriteCutoutCanvas::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}

	TSharedPtr<SNiagaraSpriteCutoutEditor> Owner = WeakOwner.Pin();
	UNiagaraSpriteRendererProperties* Props = GetProperties();
	if (!Owner.IsValid() || !Props)
	{
		return FReply::Unhandled();
	}

	const FVector2D LocalPos = MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition());
	const int32 HitIndex = HitTestVertex(MyGeometry, LocalPos);
	if (HitIndex == INDEX_NONE)
	{
		return FReply::Unhandled();
	}

	DraggingVertex = HitIndex;
	ActiveTransaction = MakeUnique<FScopedTransaction>(LOCTEXT("DragCutoutVertex", "Move Cutout Vertex"));
	Owner->NotifyPreChange();

	return FReply::Handled().CaptureMouse(SharedThis(this));
}

FReply SNiagaraSpriteCutoutCanvas::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton || DraggingVertex == INDEX_NONE)
	{
		return FReply::Unhandled();
	}

	// EndDragTransaction handles the notify/finish + transaction commit. The ReleaseMouseCapture below
	// will trigger OnMouseCaptureLost, which is idempotent and will no-op since we already finalized.
	EndDragTransaction();
	return FReply::Handled().ReleaseMouseCapture();
}

void SNiagaraSpriteCutoutCanvas::OnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	// Catches abnormal drag exits (focus loss, modal popup, application deactivation) that wouldn't
	// route through OnMouseButtonUp. EndDragTransaction is idempotent so this is a safe defensive call
	// even when capture loss was the consequence of our own ReleaseMouseCapture in the happy path.
	EndDragTransaction();
}

FReply SNiagaraSpriteCutoutCanvas::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
#if WITH_EDITORONLY_DATA
	if (DraggingVertex == INDEX_NONE)
	{
		return FReply::Unhandled();
	}

	UNiagaraSpriteRendererProperties* Props = GetProperties();
	TSharedPtr<SNiagaraSpriteCutoutEditor> Owner = WeakOwner.Pin();
	if (!Props || !Owner.IsValid())
	{
		return FReply::Unhandled();
	}

	if (!Props->CutoutCustomVertices.IsValidIndex(DraggingVertex))
	{
		EndDragTransaction();
		return FReply::Handled().ReleaseMouseCapture();
	}

	const FVector2D LocalPos = MyGeometry.AbsoluteToLocal(MouseEvent.GetScreenSpacePosition());
	Props->CutoutCustomVertices[DraggingVertex] = LocalToUV(MyGeometry, LocalPos);
	Owner->NotifyPostChange(EPropertyChangeType::Interactive);

	return FReply::Handled();
#else
	return FReply::Unhandled();
#endif
}

void SNiagaraSpriteCutoutCanvas::OnMouseLeave(const FPointerEvent& MouseEvent)
{
	// Drag continues across the boundary while the mouse is captured; nothing to do here.
}

#undef LOCTEXT_NAMESPACE
