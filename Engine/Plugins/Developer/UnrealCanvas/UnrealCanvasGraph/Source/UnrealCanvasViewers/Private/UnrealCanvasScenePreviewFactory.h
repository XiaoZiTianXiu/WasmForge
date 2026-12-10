// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasPreviewWidgetRegistry.h"

/**
 * Shows 3D results -- static mesh, skeletal mesh, Gaussian splat -- in a preview viewport.
 *
 * Acceptance is the conversion cache's own registry, not a list of extensions kept here: a build
 * without the GaussianSplat plugin registers no splat kind, so `.ply` correctly gets no viewer there
 * and the node says which extension it could not show. The corollary is the part worth having --
 * registering a new conversion kind (`.usdz`, `.fbx`) makes it previewable with no edit to this file,
 * which is the "a third node type should need no new code path" rule holding at the viewer layer.
 *
 * Note what this factory deliberately does NOT decide: whether the result is a mesh or a skeleton.
 * Both arrive as `.glb` from the same node kinds, and only the import result tells them apart, so
 * that choice belongs after the import -- in the scene-content handlers.
 */
class FUnrealCanvasScenePreviewFactory : public IUnrealCanvasPreviewWidgetFactory
{
public:
	static FName StaticFactoryName();

	//~ IUnrealCanvasPreviewWidgetFactory
	virtual bool CanPreview(const FUnrealCanvasPreviewContext& Context) const override;
	virtual TSharedRef<SWidget> MakePreview(const FUnrealCanvasPreviewContext& Context) override;
	virtual TSharedPtr<IUnrealCanvasNavigablePreview> GetNavigation(const TSharedRef<SWidget>& Widget) const override;
	virtual TSharedPtr<IUnrealCanvasPreviewControls> GetControls(const TSharedRef<SWidget>& Widget) const override;
	virtual FName GetFactoryName() const override { return StaticFactoryName(); }
};
