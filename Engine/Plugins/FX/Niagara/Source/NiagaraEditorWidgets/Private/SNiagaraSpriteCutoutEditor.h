// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class IPropertyHandle;
class UNiagaraSpriteRendererProperties;

/**
 * Inline editor for the CutoutCustomVertices array on a Niagara sprite renderer when
 * CutoutMode == Custom. Hosted by FNiagaraSpriteRendererDetails inside the Cutout category.
 * Single-frame for now: edits the same vertex set the renderer replicates across SubUV frames.
 */
class SNiagaraSpriteCutoutEditor : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SNiagaraSpriteCutoutEditor) {}
		SLATE_ARGUMENT(TWeakObjectPtr<UNiagaraSpriteRendererProperties>, Properties)
		SLATE_ARGUMENT(TSharedPtr<IPropertyHandle>, CutoutVerticesHandle)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	friend class SNiagaraSpriteCutoutCanvas;

	UNiagaraSpriteRendererProperties* GetProperties() const;
	int32 GetExpectedVertexCount() const;

	FReply OnApplyQuad();
	FReply OnApplyOctagon();
	bool IsOctagonEnabled() const;

	FReply OnCopyVertices();
	FReply OnPasteVertices();
	bool CanPasteVertices() const;

	void ApplyPresetVertices(const TArray<FVector2f>& NewVerts);
	void NotifyPreChange();
	void NotifyPostChange(EPropertyChangeType::Type ChangeType);
	void NotifyFinished();

	TSharedRef<SWidget> BuildVertexRow(int32 Index);
	void SetVertexComponent(int32 Index, int32 Axis, float NewValue);

	TWeakObjectPtr<UNiagaraSpriteRendererProperties> WeakProperties;
	TSharedPtr<IPropertyHandle> CutoutVerticesHandle;
};
