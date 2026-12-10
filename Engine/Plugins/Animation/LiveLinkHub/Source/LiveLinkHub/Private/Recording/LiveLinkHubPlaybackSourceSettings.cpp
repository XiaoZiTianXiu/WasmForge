// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveLinkHubPlaybackSourceSettings.h"

#include "LiveLinkHubPlaybackSourceFactory.h"
#include "LiveLinkSourceFactory.h"
#include "LiveLinkSubjectSettings.h"


ULiveLinkHubPlaybackSourceSettings::ULiveLinkHubPlaybackSourceSettings()
{
	Factory = ULiveLinkHubPlaybackSourceFactory::StaticClass();
}

FText ULiveLinkHubPlaybackSourceSettings::GetSourceNameOverride(ULiveLinkSubjectSettings* SubjectSettings, FText SourceType)
{
	check(SubjectSettings);

	if (!SubjectSettings->OriginalSourceName.IsNone())
	{
		return FText::FromName(SubjectSettings->OriginalSourceName);
	}

	return SourceType;
}
