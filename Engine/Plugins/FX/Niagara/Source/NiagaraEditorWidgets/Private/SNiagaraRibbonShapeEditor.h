// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class IPropertyHandle;
class SVerticalBox;
class UNiagaraRibbonRendererProperties;
class UTexture2D;
struct FNiagaraRibbonShapeCustomVertex;

/**
 * Inline editor for the CustomVertices cross-section on a Niagara ribbon renderer when
 * Shape == Custom. Hosted by FNiagaraRibbonRendererDetails inside the Ribbon Shape category.
 * Modelled on SNiagaraSpriteCutoutEditor so the two shape editors look and feel the same.
 */
class SNiagaraRibbonShapeEditor : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SNiagaraRibbonShapeEditor) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UNiagaraRibbonRendererProperties>, Properties)
		SLATE_ARGUMENT(TSharedPtr<IPropertyHandle>, CustomVerticesHandle)
		SLATE_ARGUMENT(TSharedPtr<IPropertyHandle>, ShapeClosedHandle)
		SLATE_ARGUMENT(TSharedPtr<IPropertyHandle>, AutoGenerateVHandle)
		SLATE_ARGUMENT(TSharedPtr<IPropertyHandle>, AutoGenerateNormalsHandle)
		SLATE_ARGUMENT(TSharedPtr<IPropertyHandle>, ReferenceTextureHandle)
		SLATE_ARGUMENT(TSharedPtr<IPropertyHandle>, ReferenceOpacityHandle)
		SLATE_ARGUMENT(TSharedPtr<IPropertyHandle>, ReferenceExtentHandle)
		SLATE_ARGUMENT(TSharedPtr<IPropertyHandle>, ShowGridHandle)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	// Catches Delete when focus is on a child (e.g. a toolbar button) rather than the canvas.
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;

private:
	friend class SNiagaraRibbonShapeCanvas;

	UNiagaraRibbonRendererProperties* GetProperties() const;

	FReply OnApplyTriangle();
	FReply OnApplySquare();
	FReply OnApplyCircle();
	void ApplyRegularPolygon(int32 NumSides, float StartAngleRadians);

	// Segment-count picker shown next to the Circle preset.
	TSharedRef<SWidget> BuildCircleSegmentsMenu();
	void SetCircleSegments(int32 NumSegments);
	FReply OnGenerateNormals();
	FReply OnGenerateTextureV();

	FReply OnCopyVertices();
	FReply OnPasteVertices();
	bool CanPasteVertices() const;

	// Selection.
	int32 GetSelectedVertex() const { return SelectedVertex; }
	void SetSelectedVertex(int32 Index);
	bool HasSelection() const;

	// Reference-image backdrop (read by the canvas while painting/tracing).
	UTexture2D* GetReferenceTexture() const;
	bool HasReferenceImage() const;
	float GetReferenceOpacity() const;
	float GetReferenceExtent() const;
	bool IsGridVisible() const;

	// Float read/write through a property handle (keeps undo/transactions handled by the handle).
	static TOptional<float> ReadHandleFloat(const TSharedPtr<IPropertyHandle>& Handle);
	static void WriteHandleFloat(const TSharedPtr<IPropertyHandle>& Handle, float NewValue);

	// Structural edits (called from buttons, keyboard, and the canvas context menu).
	void AddVertexAt(const FVector2f& Position);
	void InsertVertexAt(int32 Index, const FVector2f& Position);
	void AddBeforeSelected();
	void AddAfterSelected();
	void RemoveVertex(int32 Index);
	void DeleteSelected();
	void ApplyVertices(const TArray<FNiagaraRibbonShapeCustomVertex>& NewVerts);

	ECheckBoxState IsClosedChecked() const;
	void OnClosedChanged(ECheckBoxState NewState);
	bool IsClosed() const;

	ECheckBoxState IsAutoVChecked() const;
	void OnAutoVChanged(ECheckBoxState NewState);
	bool IsAutoV() const;

	ECheckBoxState IsAutoNormalsChecked() const;
	void OnAutoNormalsChanged(ECheckBoxState NewState);
	bool IsAutoNormals() const;

	void NotifyPreChange();
	void NotifyPostChange(EPropertyChangeType::Type ChangeType);
	void NotifyFinished();

	// Reconciles the row list/selection after the array changes outside our own edits (reset to default, undo).
	void OnExternalVerticesChanged();

	void RebuildVertexRows();
	TSharedRef<SWidget> BuildHeaderRow();
	TSharedRef<SWidget> BuildVertexRow(int32 Index);
	void SetVertexPosComponent(int32 Index, int32 Axis, float NewValue);
	void SetVertexTextureV(int32 Index, float NewValue);
	void SetVertexNormalComponent(int32 Index, int32 Axis, float NewValue);

	TWeakObjectPtr<UNiagaraRibbonRendererProperties> WeakProperties;
	TSharedPtr<IPropertyHandle> CustomVerticesHandle;
	TSharedPtr<IPropertyHandle> ShapeClosedHandle;
	TSharedPtr<IPropertyHandle> AutoGenerateVHandle;
	TSharedPtr<IPropertyHandle> AutoGenerateNormalsHandle;
	TSharedPtr<IPropertyHandle> ReferenceTextureHandle;
	TSharedPtr<IPropertyHandle> ReferenceOpacityHandle;
	TSharedPtr<IPropertyHandle> ReferenceExtentHandle;
	TSharedPtr<IPropertyHandle> ShowGridHandle;
	TSharedPtr<SVerticalBox> VertexRows;

	int32 SelectedVertex = INDEX_NONE;
	int32 CircleSegments = 16;
};
