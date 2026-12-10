// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

class SGammaUIPanel : public SCompoundWidget
{

public:

	SLATE_BEGIN_ARGS( SGammaUIPanel ){}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	float OnGetGamma() const;
	void OnGammaChanged( float NewValue );
};
