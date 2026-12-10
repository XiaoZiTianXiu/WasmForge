// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Factories/IRenderGridPropsSourceWidgetFactory.h"


namespace UE::RenderGrid::Private
{
	/**
	 * The factory that creates props source instances for the props type "remote control".
	 */
	class RENDERGRIDEDITOR_API FRenderGridPropsSourceWidgetFactoryRemoteControl final : public IRenderGridPropsSourceWidgetFactory
	{
	public:
		virtual TSharedPtr<SRenderGridPropsBase> CreateInstance(URenderGridPropsSourceBase* PropsSource, TSharedPtr<IRenderGridEditor> BlueprintEditor) override;
	};
}
