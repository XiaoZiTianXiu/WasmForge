// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SDMTextureSetBuilderCellBase.h"

#include "Brushes/SlateImageBrush.h"
#include "Templates/SharedPointer.h"

class SDMTextureSetBuilder;

class SDMTextureSetBuilderUnassignedTextureCell : public SDMTextureSetBuilderCellBase
{
	SLATE_BEGIN_ARGS(SDMTextureSetBuilderUnassignedTextureCell) {}
	SLATE_END_ARGS()

public:
	SDMTextureSetBuilderUnassignedTextureCell();

	virtual ~SDMTextureSetBuilderUnassignedTextureCell() override = default;

	void Construct(const FArguments& InArgs, const TSharedRef<SDMTextureSetBuilder>& InTextureSetBuilder,
		UTexture* InTexture, int32 InIndex);

	//~ Begin SDMTextureSetBuilderCellBase
	virtual void SetTexture(UTexture* InTexture) override;
	//~ End SDMTextureSetBuilderCellBase

protected:
	FSlateImageBrush TextureBrush;
};
