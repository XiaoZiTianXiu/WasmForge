// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataStorage/Handles.h"
#include "Modules/ModuleInterface.h"
#include "Templates/SharedPointer.h"

class SDockTab;
class SWidget;
class FSpawnTabArgs;
class ISceneOutliner;

namespace UE::Editor::DataStorage
{
	namespace Debug
	{
		class STedsDebugger;

		/**
		 * Implements the Teds Debugger module.
		 */
		class FTedsDebuggerModule
			: public IModuleInterface
		{
		public:

			FTedsDebuggerModule() = default;

			// IModuleInterface interface
			virtual void StartupModule() override;
			virtual void ShutdownModule() override;

			static void NavigateToRowHandle(RowHandle Row);

		private:
			void RegisterTabSpawners();
			void UnregisterTabSpawners() const;
	
			TSharedRef<SDockTab> OpenTedsDebuggerTab(const FSpawnTabArgs& SpawnTabArgs);

		private:
			TWeakPtr<STedsDebugger> TedsDebuggerInstance;
		};
	} // namespace Debug
} // namespace UE::Editor::DataStorage
