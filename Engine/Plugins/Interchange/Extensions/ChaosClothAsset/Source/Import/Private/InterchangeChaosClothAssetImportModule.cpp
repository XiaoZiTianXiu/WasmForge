// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InterchangeChaosClothAssetImportModule.h"

#include "InterchangeChaosClothAssetFactory.h"
#include "InterchangeChaosClothAssetImportLog.h"

#include "InterchangeAnalyticsAssetTypeTracker.h"
#include "InterchangeAnalyticsHandlerDefault.h"
#include "InterchangeManager.h"

#include "ChaosClothAsset/ClothAsset.h"

#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogInterchangeChaosClothAssetImport);

void FInterchangeChaosClothAssetImportModule::StartupModule()
{
	using namespace UE::Interchange;

	UInterchangeManager& InterchangeManager = UInterchangeManager::GetInterchangeManager();
	InterchangeManager.RegisterFactory(UInterchangeChaosClothAssetFactory::StaticClass());
	InterchangeManager.SetAnalyticsHandlerClass(UInterchangeAnalyticsHandlerDefault::StaticClass());

	FInterchangeAnalyticsAssetTypeTracker::RegisterAssetType(UChaosClothAsset::StaticClass(), TEXT("Physics"));
}

void FInterchangeChaosClothAssetImportModule::ShutdownModule()
{
}

IMPLEMENT_MODULE(FInterchangeChaosClothAssetImportModule, InterchangeChaosClothAssetImport)
