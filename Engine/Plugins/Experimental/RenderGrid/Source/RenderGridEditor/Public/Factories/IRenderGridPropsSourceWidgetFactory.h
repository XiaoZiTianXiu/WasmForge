// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IRenderGridEditor.h"


class URenderGridPropsSourceBase;

namespace UE::RenderGrid::Private
{
	class SRenderGridPropsBase;
}


namespace UE::RenderGrid
{
	/**
	 * The props source widget factory interface.
	 * Implementations should create a widget for the given props source.
	 */
	class RENDERGRIDEDITOR_API IRenderGridPropsSourceWidgetFactory
	{
	public:
		virtual ~IRenderGridPropsSourceWidgetFactory() = default;
		virtual TSharedPtr<Private::SRenderGridPropsBase> CreateInstance(URenderGridPropsSourceBase* PropsSource, TSharedPtr<IRenderGridEditor> BlueprintEditor) { return nullptr; }
	};
}
