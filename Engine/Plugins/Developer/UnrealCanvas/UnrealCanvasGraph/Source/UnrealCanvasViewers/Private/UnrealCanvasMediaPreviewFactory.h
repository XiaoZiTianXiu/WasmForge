// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasPreviewWidgetRegistry.h"

/**
 * Shows timed media results -- video and audio -- for whatever those mean to the media plugins this
 * build actually has.
 *
 * The acceptance test is a live probe of the media framework rather than a list of extensions
 * (`UnrealCanvasFileTypes` has one, and it is deliberately not used here). Same reasoning as
 * `IsDecodableImageExtension`: what matters is not what Unreal Canvas calls a video, it is what this editor
 * can play. `.webm` is the case that forces the distinction -- the engine ships a decoder for it, but
 * the plugin is `EnabledByDefault: false`, so the honest answer changes per project. A hardcoded list
 * would claim `.webm` support in a build that has none and draw a black tile; the probe declines, and
 * the node says "no viewer for .webm", which is true and points at the fix.
 *
 * One factory for both families, because the probe cannot tell them apart and should not have to: a
 * `UMediaPlayer` opens a `.wav` and an `.mp4` through the same door, and the widget it hands back
 * decides what to draw from the tracks it finds. Two factories would need a rule for who wins an
 * audio-only `.mp4`, and any such rule is an extension list wearing a different hat.
 */
class FUnrealCanvasMediaPreviewFactory : public IUnrealCanvasPreviewWidgetFactory
{
public:
	static FName StaticFactoryName();

	/** The ResumeKey a viewer for this context gets. See FUnrealCanvasPreviewContext::PlaybackKey. */
	static FString ResumeKeyFor(const FUnrealCanvasPreviewContext& Context);

	//~ IUnrealCanvasPreviewWidgetFactory
	virtual bool CanPreview(const FUnrealCanvasPreviewContext& Context) const override;
	virtual TSharedRef<SWidget> MakePreview(const FUnrealCanvasPreviewContext& Context) override;
	virtual TSharedPtr<IUnrealCanvasPlayablePreview> GetPlayback(const TSharedRef<SWidget>& Widget) const override;
	virtual FName GetFactoryName() const override { return StaticFactoryName(); }
};
