// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "LiveLinkSourceFactory.h"
#include "LiveLinkInputDeviceSource.h"
#include "LiveLinkInputDeviceSourceFactory.generated.h"

UCLASS()
class LIVELINKINPUTDEVICE_API ULiveLinkInputDeviceSourceFactory : public ULiveLinkSourceFactory
{
public:
	GENERATED_BODY()

	virtual FText GetSourceDisplayName() const override;
	virtual FText GetSourceTooltip() const override;

	virtual EMenuType GetMenuType() const override { return EMenuType::MenuEntry; }
	virtual TSharedPtr<SWidget> BuildCreationPanel(FOnLiveLinkSourceCreated OnLiveLinkSourceCreated) const override;
	virtual TSharedPtr<ILiveLinkSource> CreateSource(const FString& ConnectionString) const override;

private:
	void CreateSourceFromSettings(FLiveLinkInputDeviceConnectionSettings ConnectionSettings, FOnLiveLinkSourceCreated OnSourceCreated) const;
};