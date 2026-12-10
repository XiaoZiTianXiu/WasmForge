// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasPreviewWidgetRegistry.h"

/**
 * Shows a result whose content is text -- a prompt, a constant, an LLM answer.
 *
 * Text nodes are the most numerous thing on a real canvas, so this is not a nicety: without it a
 * demo graph draws its prompts as empty rectangles and the canvas reads as broken rather than
 * unfinished.
 *
 * Registered at a lower priority than the file viewers on purpose. A result that has both bytes and
 * text -- an image generation that kept its prompt, say -- is showing the picture; the text is what
 * is left when there is nothing to look at.
 */
class FUnrealCanvasTextPreviewFactory : public IUnrealCanvasPreviewWidgetFactory
{
public:
	static FName StaticFactoryName();

	virtual bool CanPreview(const FUnrealCanvasPreviewContext& Context) const override;
	virtual TSharedRef<SWidget> MakePreview(const FUnrealCanvasPreviewContext& Context) override;
	virtual int32 GetPriority() const override { return -100; }
	virtual FName GetFactoryName() const override { return StaticFactoryName(); }
};
