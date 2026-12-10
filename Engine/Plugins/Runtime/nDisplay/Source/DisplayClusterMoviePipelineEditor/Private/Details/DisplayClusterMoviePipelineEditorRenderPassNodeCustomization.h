// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IDetailCustomization.h"

/**
 * Details customization for the nDisplay Movie Render Graph render pass nodes (Deferred and Path Tracer).
 * Groups the warp-blend and ICVFX properties into the 'Warp Blend and ICVFX Content' section.
 */
class FDisplayClusterMoviePipelineEditorRenderPassNodeCustomization final
	: public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance()
	{
		return MakeShared<FDisplayClusterMoviePipelineEditorRenderPassNodeCustomization>();
	}

protected:
	//~ Begin IDetailCustomization interface
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
	//~ End IDetailCustomization interface
};
