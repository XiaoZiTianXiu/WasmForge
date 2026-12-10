// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "GenePoolAssetFactory.h"
#include "GenePoolAsset.h"

UGenePoolAssetFactory::UGenePoolAssetFactory()
{
	SupportedClass = UGenePoolAsset::StaticClass();
	bCreateNew = true;

}

UObject* UGenePoolAssetFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UGenePoolAsset>(InParent, Class, Name, Flags, Context);
}
