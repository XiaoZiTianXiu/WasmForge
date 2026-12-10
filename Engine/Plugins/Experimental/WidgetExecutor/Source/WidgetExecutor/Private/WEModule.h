// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Optional.h"
#include "Modules/ModuleInterface.h"
#include "ToolsetCore/ToolsetRegistration.h"

namespace UE::WidgetExecutor::Private
{
	/** Registers UWidgetExecutorSubsystem, which declares and implements the tools, as a toolset. */
	class FWidgetExecutorModule : public IModuleInterface
	{
	public:
		//~ Begin IModuleInterface
		virtual void StartupModule() override;
		virtual void ShutdownModule() override;
		//~ End IModuleInterface

	private:
		/** Registers as soon as the toolset registrar exists, which may be after this module starts. */
		TOptional<UE::Toolset::FToolsetRegistration> ToolsetRegistration;
	};
}
