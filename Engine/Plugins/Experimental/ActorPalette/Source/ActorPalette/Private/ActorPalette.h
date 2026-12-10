// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

class SActorPaletteViewport;
class FActorPaletteViewportClient;

//////////////////////////////////////////////////////////////////////

class SActorPalette : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SActorPalette) {}
	SLATE_END_ARGS()

public:
	void Construct(const FArguments& InArgs, int32 InTabIndex);

private:
	TSharedPtr<SActorPaletteViewport> ActorPaletteViewport;
	TSharedPtr<FActorPaletteViewportClient> ActorPaletteViewportClient;
	int32 TabIndex;
};
