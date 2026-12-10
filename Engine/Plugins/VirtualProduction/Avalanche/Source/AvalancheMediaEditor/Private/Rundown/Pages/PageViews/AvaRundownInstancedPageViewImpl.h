// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaRundownPageViewImpl.h"
#include "Rundown/Pages/PageViews/IAvaRundownInstancedPageView.h"

class FAvaRundownInstancedPageViewImpl : public FAvaRundownPageViewImpl, public IAvaRundownInstancedPageView
{
public:
	UE_AVA_INHERITS(FAvaRundownInstancedPageViewImpl, FAvaRundownPageViewImpl, IAvaRundownInstancedPageView);

	FAvaRundownInstancedPageViewImpl(int32 InPageId, UAvaRundown* InRundown, const TSharedPtr<SAvaRundownPageList>& InPageList);

	virtual bool IsTemplate() const override;
	virtual bool IsComboTemplate() const override;

	virtual FReply OnPlayButtonClicked() override;
	virtual bool CanPlay() const override;

	virtual ECheckBoxState IsEnabled() const override;
	virtual void SetEnabled(ECheckBoxState InState) override;

	virtual FName GetChannelName() const override;
	virtual bool SetChannel(FName InChannel) override;

	virtual const FAvaRundownPage& GetTemplate() const override;
	virtual FText GetTemplateDescription() const override;
};
