// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IRenderGridDeveloperModule.h"


namespace UE::RenderGrid::Private
{
	/**
	 * The implementation of the IRenderGridDeveloperModule interface.
	 */
	class FRenderGridDeveloperModule : public IRenderGridDeveloperModule
	{
	public:
		//~ Begin IModuleInterface
		virtual void StartupModule() override;
		virtual void ShutdownModule() override;
		//~ End IModuleInterface
	};
}
