// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaRundownPageViewImpl.h"
#include "Rundown/Pages/PageViews/IAvaRundownTemplatePageView.h"

class FReply;
struct FAssetData;

class FAvaRundownTemplatePageViewImpl : public FAvaRundownPageViewImpl, public IAvaRundownTemplatePageView
{
public:
	UE_AVA_INHERITS(FAvaRundownTemplatePageViewImpl, FAvaRundownPageViewImpl, IAvaRundownTemplatePageView);

	FAvaRundownTemplatePageViewImpl(int32 InPageId, UAvaRundown* InRundown, const TSharedPtr<SAvaRundownPageList>& InPageList);

	virtual UAvaRundown* GetRundown() const override;

	virtual bool IsTemplate() const override;
	virtual bool IsComboTemplate() const override;
	virtual FReply OnPlayButtonClicked() override;
	virtual bool CanPlay() const override;

	FReply OnSyncStatusButtonClicked();
	bool CanChangeSyncStatus() const;
};
