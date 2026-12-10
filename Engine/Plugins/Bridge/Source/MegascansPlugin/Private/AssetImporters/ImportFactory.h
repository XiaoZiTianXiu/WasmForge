// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "MSAssetImportData.h"

class FJsonObject;



class IAssetImportFactory
{
public :
	static TSharedPtr<IAssetImportFactory> CreateImporter(EAssetImportType ImporterType) ;
	virtual void ImportAsset(TSharedPtr<FJsonObject> AssetImportJson) = 0;

};

















