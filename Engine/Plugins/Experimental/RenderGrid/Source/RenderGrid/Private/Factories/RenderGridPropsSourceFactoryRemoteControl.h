// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Factories/IRenderGridPropsSourceFactory.h"


namespace UE::RenderGrid::Private
{
	/**
	 * The factory class for URenderGridPropsSourceRemoteControl.
	 */
	class RENDERGRID_API FRenderGridPropsSourceFactoryRemoteControl final : public IRenderGridPropsSourceFactory
	{
	public:
		virtual URenderGridPropsSourceBase* CreateInstance(UObject* PropsSourceOrigin) override;
	};
}
