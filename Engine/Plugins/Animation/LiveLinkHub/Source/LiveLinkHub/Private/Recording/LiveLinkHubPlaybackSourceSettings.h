// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "LiveLinkSourceSettings.h"

#include "LiveLinkHubPlaybackSourceSettings.generated.h"

/** Settings class for playback sources, which provides the factory class for them. */
UCLASS()
class ULiveLinkHubPlaybackSourceSettings : public ULiveLinkSourceSettings
{
public:
	GENERATED_BODY()

	ULiveLinkHubPlaybackSourceSettings();

	virtual FText GetSourceNameOverride(class ULiveLinkSubjectSettings* SubjectSettings, FText SourceType) override;
};
