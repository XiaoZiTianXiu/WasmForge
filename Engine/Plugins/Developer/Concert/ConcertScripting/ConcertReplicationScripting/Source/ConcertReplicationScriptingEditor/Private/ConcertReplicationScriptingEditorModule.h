// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"
#include "Util/ClassRememberer.h"

namespace UE::ConcertReplicationScriptingEditor
{
	class FConcertReplicationScriptingEditorModule : public IModuleInterface
	{
	public:
	
		//~ Begin IModuleInterface Interface
		virtual void StartupModule() override;
		virtual void ShutdownModule() override;
		//~ End IModuleInterface Interface

	private:

		/** Customizations use this cache so users do not constantly have to re-select the class in the drop-down menus. */
		FClassRememberer SharedClassRememberer;
	};
}
