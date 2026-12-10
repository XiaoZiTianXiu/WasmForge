// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


#include "ShotgridSettings.generated.h"

struct FPropertyChangedEvent;

UCLASS(config = Game)
class UShotgridSettings : public UObject
{
	GENERATED_BODY()

public:
	/** The metadata tags to be transferred to the Asset Registry. */
	UPROPERTY(config, EditAnywhere, AdvancedDisplay, Category = "Asset Registry", DisplayName = "Metadata Tags For Asset Registry")
	TSet<FName> MetaDataTagsForAssetRegistry;

#if WITH_EDITOR
	virtual void PostInitProperties() override;
	virtual void PreEditChange(FProperty* PropertyAboutToChange) override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;

private:
	void ApplyMetaDataTagsSettings();
	void ClearMetaDataTagsSettings();
#endif
};
