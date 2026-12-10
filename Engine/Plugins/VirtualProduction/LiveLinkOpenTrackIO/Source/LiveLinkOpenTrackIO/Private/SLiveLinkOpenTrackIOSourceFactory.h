// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "LiveLinkOpenTrackIOConnectionSettings.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

#if WITH_EDITOR
#include "IStructureDetailsView.h"
#endif //WITH_EDITOR

#include "Input/Reply.h"

struct FLiveLinkOpenTrackIOConnectionSettings;

DECLARE_DELEGATE_OneParam(FOnLiveLinkOpenTrackIOConnectionSettingsAccepted, FLiveLinkOpenTrackIOConnectionSettings);

class SLiveLinkOpenTrackIOSourceFactory : public SCompoundWidget
{
	SLATE_BEGIN_ARGS(SLiveLinkOpenTrackIOSourceFactory)
	{}
		SLATE_EVENT(FOnLiveLinkOpenTrackIOConnectionSettingsAccepted, OnConnectionSettingsAccepted)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args);


private:
	FLiveLinkOpenTrackIOConnectionSettings ConnectionSettings;

#if WITH_EDITOR
	TSharedPtr<FStructOnScope> StructOnScope;
	TSharedPtr<IStructureDetailsView> StructureDetailsView;
#endif //WITH_EDITOR

	FReply OnSettingsAccepted();
	FOnLiveLinkOpenTrackIOConnectionSettingsAccepted OnConnectionSettingsAccepted;
};