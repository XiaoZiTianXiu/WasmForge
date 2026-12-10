// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IDetailCustomization.h"
#include "NiagaraDataChannelPublic.h"

class FNiagaraDataChannelAssetDetails : public IDetailCustomization
{
public:
	virtual ~FNiagaraDataChannelAssetDetails() override;

	static TSharedRef<IDetailCustomization> MakeInstance();
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;

protected:
	TWeakObjectPtr<UNiagaraDataChannelAsset> DataChannelAsset;
};

