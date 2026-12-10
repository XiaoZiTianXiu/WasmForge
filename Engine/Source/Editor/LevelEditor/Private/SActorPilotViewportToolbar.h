// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SLevelViewport.h"
#include "SViewportToolBar.h"

class SActorPilotViewportToolbar : public SViewportToolBar
{
public:
	SLATE_BEGIN_ARGS(SActorPilotViewportToolbar){}
		SLATE_ARGUMENT(TSharedPtr<SLevelViewport>, Viewport)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	FText GetActiveText() const;

	EVisibility GetLockedTextVisibility() const;

private:

	/** The viewport that we are in */
	TWeakPtr<SLevelViewport> Viewport;
};
