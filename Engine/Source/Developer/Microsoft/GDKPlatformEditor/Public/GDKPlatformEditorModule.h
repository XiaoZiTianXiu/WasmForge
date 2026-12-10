// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Containers/Map.h"

class IGDKPlatformEditorModule : public IModuleInterface
{
public:	
	static inline IGDKPlatformEditorModule& Get()
	{
		return FModuleManager::LoadModuleChecked<IGDKPlatformEditorModule>("GDKPlatformEditor");
	}

	typedef TMap<FString,FString> FPartnerCenterProduct;

	virtual void PartnerCenterQueryProductsAsync( TFunction<void(bool)> OnComplete ) = 0;
	virtual const TArray<TSharedPtr<FPartnerCenterProduct>>* GetPartnerCenterProducts() = 0;

	virtual bool IsQueryingPartnerCenter() const = 0;
	virtual void CancelQueryPartnerCenter() = 0;
};
