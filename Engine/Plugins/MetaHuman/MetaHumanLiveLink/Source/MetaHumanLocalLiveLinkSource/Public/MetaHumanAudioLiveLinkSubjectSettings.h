// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetaHumanAudioBaseLiveLinkSubjectSettings.h"

#include "MetaHumanAudioLiveLinkSubjectSettings.generated.h"



UCLASS(BlueprintType)
class METAHUMANLOCALLIVELINKSOURCE_API UMetaHumanAudioLiveLinkSubjectSettings : public UMetaHumanAudioBaseLiveLinkSubjectSettings
{
public:

	GENERATED_BODY()

	UPROPERTY()
	FMetaHumanMediaSourceCreateParams MediaSourceCreateParams;
};
