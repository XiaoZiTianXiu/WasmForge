// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BaseCharacterFXEditorModule.h"

namespace UE::Chaos::ClothAsset
{
	struct FClothAssetComponentBroker;
	class FLegacyClothingConverterProvider;

	class FChaosClothAssetEditorModule final : public FBaseCharacterFXEditorModule
	{
	public:
		/** IModuleInterface implementation */
		virtual void StartupModule() override;
		virtual void ShutdownModule() override;

	private:

		FDelegateHandle StartupCallbackDelegateHandle;
		FDelegateHandle OnCVarChangedDelegateHandle;
		FDelegateHandle DataflowMenusHandle;

		void RegisterMenus();

		TSharedPtr<FClothAssetComponentBroker> ClothAssetComponentBroker;
		TUniquePtr<FLegacyClothingConverterProvider> LegacyClothingConverterProvider;
	};
} // namespace UE::Chaos::ClothAsset
