// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SVisualAttachmentBox.h"

void SVisualAttachmentBox::Construct(const FArguments& InArgs)
{
	SBox::Construct(InArgs);
}

void SVisualAttachmentBox::SetContentAnchor(FVector2D InContentAnchor)
{
	if (InContentAnchor != ContentAnchor)
	{
		ContentAnchor = InContentAnchor;
		Invalidate(EInvalidateWidget::Layout);
	}
}

void SVisualAttachmentBox::OnArrangeChildren(const FGeometry& AllottedGeometry, FArrangedChildren& ArrangedChildren) const
{
	const FGeometry NewGeometry = AllottedGeometry.MakeChild(InnerDesiredSize, FSlateLayoutTransform(-(ContentAnchor * InnerDesiredSize)));
	SBox::OnArrangeChildren(NewGeometry, ArrangedChildren);
}

FVector2D SVisualAttachmentBox::ComputeDesiredSize(float InScale) const
{
	// We don't take up any space.
	InnerDesiredSize = SBox::ComputeDesiredSize(InScale);
	return FVector2D(0, 0);
}

int32 SVisualAttachmentBox::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	LayerId = SBox::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);

	return LayerId;
}
