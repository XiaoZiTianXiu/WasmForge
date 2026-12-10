// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasPreviewWidgetRegistry.h"

/**
 * Shows any result file this engine can decode as an image.
 *
 * Accepts on decodability, not on output type and never on node kind: a node that emits a PNG is
 * previewable whatever it calls itself, and a node that emits a webp is not, whatever Unreal Canvas's
 * schema says its output type is. That asymmetry is the reason the check is "can I decode this
 * path" rather than "is this an image".
 */
class FUnrealCanvasImagePreviewFactory : public IUnrealCanvasPreviewWidgetFactory
{
public:
	static FName StaticFactoryName();

	virtual bool CanPreview(const FUnrealCanvasPreviewContext& Context) const override;
	virtual TSharedRef<SWidget> MakePreview(const FUnrealCanvasPreviewContext& Context) override;
	virtual TSharedPtr<IUnrealCanvasNavigablePreview> GetNavigation(const TSharedRef<SWidget>& Widget) const override;
	virtual FName GetFactoryName() const override { return StaticFactoryName(); }
};
