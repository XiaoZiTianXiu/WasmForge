// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Optional.h"
#include "Modules/ModuleInterface.h"
#include "ToolsetCore/ToolsetRegistration.h"

namespace UE::WidgetFinder::Private
{
	/**
	 * Registers UWidgetFinderSubsystem as a toolset for the module's lifetime.
	 * The service, the panel and the console commands belong to the subsystem, the plugin's public entry point.
	 */
	class FWidgetFinderModule : public IModuleInterface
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
