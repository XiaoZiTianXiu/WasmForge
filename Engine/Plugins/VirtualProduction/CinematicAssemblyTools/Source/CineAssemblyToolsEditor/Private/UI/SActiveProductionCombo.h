// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

#include "Widgets/DeclarativeSyntaxSupport.h"

/**
 * Combo button widget for choosing an available production to be the Active production
 */
class SActiveProductionCombo : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SActiveProductionCombo) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
};
