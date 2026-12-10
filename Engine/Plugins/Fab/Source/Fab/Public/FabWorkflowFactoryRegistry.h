// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Workflows/FabWorkflowFactory.h"

#define UE_API FAB_API

class IFabWorkflowFactory;

class FFabWorkflowFactoryRegistry
{
public:
	static UE_API bool RegisterFactory(const TSharedPtr<IFabWorkflowFactory>& InFactory);
	static UE_API void UnregisterFactory(const TSharedPtr<IFabWorkflowFactory>& InFactory);

	static UE_API const TSharedPtr<IFabWorkflowFactory>& GetFactory(const FString& ImportType);
	static UE_API bool IsAssetTypeRegistered(const FString& AssetType);

private:
	static UE_API TMap<FString, TSharedPtr<IFabWorkflowFactory>> Factories;
};

#undef UE_API
