// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"

class UStruct;

namespace UE::Editor::DataStorage::TypeInfo
{
	class FTedsTypeInfoModule : public IModuleInterface
	{
	public:
		virtual void StartupModule() override;
		virtual void ShutdownModule() override;

		TEDSTYPEINFO_API static FTedsTypeInfoModule* Get();
		TEDSTYPEINFO_API static FTedsTypeInfoModule& GetChecked();

		TEDSTYPEINFO_API void EnableTedsTypeInfoIntegration();
		TEDSTYPEINFO_API void DisableTedsTypeInfoIntegration();
		TEDSTYPEINFO_API bool IsTedsTypeInfoIntegrationEnabled();

		TEDSTYPEINFO_API void RefreshTypeInfo();
		TEDSTYPEINFO_API void FlushTypeInfo();

		TEDSTYPEINFO_API void AddTypeInfo(const UStruct* Type);

		void SetTypeInfoFactoryEnabled() { bTypeInfoFactoryEnabled = true; }

	private:

		bool bTypeInfoFactoryEnabled = false;
		bool bDataStorageFeaturesEnabled = false;
	};
}