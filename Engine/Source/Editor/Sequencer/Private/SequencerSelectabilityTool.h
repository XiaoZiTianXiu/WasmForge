// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorModeTools.h"
#include "EditorViewportSelectability.h"

class FSequencerSelectabilityTool : public FModeTool, public FEditorViewportSelectability
{
public:
	FSequencerSelectabilityTool() = delete;
	FSequencerSelectabilityTool(const FOnGetWorld& InOnGetWorld, const FOnIsObjectSelectableInViewport& InOnIsObjectSelectableInViewport);

	//~ Begin FModeTool
	virtual FString GetName() const override
	{
		return TEXT("Sequencer Selectability");
	}
	virtual bool BoxSelect(FBox& InBox, const bool InSelect) override;
	virtual bool FrustumSelect(const FConvexVolume& InFrustum
		, FEditorViewportClient* const InEditorViewportClient
		, const bool InSelect) override;
	//~ End FModeTool
};
