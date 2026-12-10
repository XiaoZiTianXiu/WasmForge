// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Subtitles/SubtitlesAndClosedCaptionsTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SubtitlesAndClosedCaptionsTypes)

const FName& USubtitleReferenceAssetUserData::GetSubtitleAssetReferenceTagName()
{
	static const FName TagName(TEXT("SubtitleAssetReference"));
	return TagName;
}

#if WITH_EDITOR
void USubtitleAsset::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	for (FSubtitleAssetData& Subtitle : Subtitles)
	{
		Subtitle.bCanEditDuration = (Subtitle.SubtitleDurationType == ESubtitleDurationType::UseDurationProperty);
	}

	// Calling Super:: afterwards here so that bCanEditDuration is part of the change that gets put in the Transaction snapshot.
	Super::PostEditChangeProperty(PropertyChangedEvent);
}

void USubtitleAsset::PostInitProperties()
{
	// Calling Super:: first: ensures that everything is fully initialized and settled before fiddling with Transient values.
	Super::PostInitProperties();

	for (FSubtitleAssetData& Subtitle : Subtitles)
	{
		Subtitle.bCanEditDuration = (Subtitle.SubtitleDurationType == ESubtitleDurationType::UseDurationProperty);
	}
}

void USubtitleAsset::PostLoad()
{
	// Calling Super:: first: ensures that everything is fully initialized and settled before fiddling with Transient values.
	Super::PostLoad();

	for (FSubtitleAssetData& Subtitle : Subtitles)
	{
		Subtitle.bCanEditDuration = (Subtitle.SubtitleDurationType == ESubtitleDurationType::UseDurationProperty);
	}
}

void USubtitleAssetUserData::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	for (FSubtitleAssetData& Subtitle : Subtitles)
	{
		Subtitle.bCanEditDuration = (Subtitle.SubtitleDurationType == ESubtitleDurationType::UseDurationProperty);
	}

	// Calling Super:: afterwards here so that bCanEditDuration is part of the change that gets put in the Transaction snapshot.
	Super::PostEditChangeProperty(PropertyChangedEvent);
}

void USubtitleAssetUserData::PostInitProperties()
{
	// Calling Super:: first: ensures that everything is fully initialized and settled before fiddling with Transient values.
	Super::PostInitProperties();

	for (FSubtitleAssetData& Subtitle : Subtitles)
	{
		Subtitle.bCanEditDuration = (Subtitle.SubtitleDurationType == ESubtitleDurationType::UseDurationProperty);
	}
}

void USubtitleAssetUserData::PostLoad()
{
	// Calling Super:: first: ensures that everything is fully initialized and settled before fiddling with Transient values.
	Super::PostLoad();

	for (FSubtitleAssetData& Subtitle : Subtitles)
	{
		Subtitle.bCanEditDuration = (Subtitle.SubtitleDurationType == ESubtitleDurationType::UseDurationProperty);
	}
}
#endif // WITH_EDITOR