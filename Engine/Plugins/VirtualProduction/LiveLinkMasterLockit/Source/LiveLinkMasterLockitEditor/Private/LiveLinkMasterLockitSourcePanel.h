// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "LiveLinkMasterLockitConnectionSettings.h"

#include "LiveLinkSourceFactory.h"
#include "Widgets/SCompoundWidget.h"

class ULiveLinkMasterLockitSourceFactory;

class SLiveLinkMasterLockitSourcePanel : public SCompoundWidget
{
	SLATE_BEGIN_ARGS(SLiveLinkMasterLockitSourcePanel) {}
		SLATE_ARGUMENT(const ULiveLinkMasterLockitSourceFactory*, Factory)
		SLATE_EVENT(ULiveLinkSourceFactory::FOnLiveLinkSourceCreated, OnSourceCreated)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args);

public:
	FReply CreateNewSource(bool bShouldCreateSource);

private:
	FLiveLinkMasterLockitConnectionSettings ConnectionSettings;
	TWeakObjectPtr<const ULiveLinkMasterLockitSourceFactory> SourceFactory;
	ULiveLinkSourceFactory::FOnLiveLinkSourceCreated OnSourceCreated;
};
