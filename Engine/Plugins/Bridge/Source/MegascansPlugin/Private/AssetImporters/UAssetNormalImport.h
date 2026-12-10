// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "Templates/SharedPointer.h"

class FJsonObject;




class FImportUAssetNormal 
	
{

private :
	FImportUAssetNormal() = default;
	static TSharedPtr<FImportUAssetNormal> ImportUassetNormalInst;

public:
	static TSharedPtr<FImportUAssetNormal> Get();
	void ImportAsset(TSharedPtr<FJsonObject> AssetImportJson);
};
