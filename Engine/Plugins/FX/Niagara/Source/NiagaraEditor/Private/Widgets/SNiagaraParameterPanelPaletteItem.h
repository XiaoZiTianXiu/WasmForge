// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NiagaraEditorCommon.h"
#include "SGraphPalette.h"

struct FCreateWidgetForActionData;

class SNiagaraParameterPanelPaletteItem : public SGraphPaletteItem
{
public:
	SLATE_BEGIN_ARGS(SNiagaraParameterPanelPaletteItem)
	{}
	SLATE_END_ARGS();

	void Construct(const FArguments& InArgs, TSharedRef<SWidget> ParameterNameViewWidget);
};