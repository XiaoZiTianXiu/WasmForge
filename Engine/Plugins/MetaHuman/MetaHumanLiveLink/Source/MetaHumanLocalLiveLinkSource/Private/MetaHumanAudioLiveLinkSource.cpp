// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanAudioLiveLinkSource.h"
#include "MetaHumanAudioLiveLinkSourceSettings.h"
#include "MetaHumanAudioLiveLinkSubject.h"
#include "MetaHumanAudioLiveLinkSubjectSettings.h"

#define LOCTEXT_NAMESPACE "MetaHumanAudioLiveLinkSource"



FText FMetaHumanAudioLiveLinkSource::SourceType = LOCTEXT("MetaHumanAudio", "MetaHuman (Audio)");

FText FMetaHumanAudioLiveLinkSource::GetSourceType() const
{
	return FMetaHumanAudioLiveLinkSource::SourceType;
}

TSubclassOf<ULiveLinkSourceSettings> FMetaHumanAudioLiveLinkSource::GetSettingsClass() const
{
	return UMetaHumanAudioLiveLinkSourceSettings::StaticClass();
}

TSharedPtr<FMetaHumanLocalLiveLinkSubject> FMetaHumanAudioLiveLinkSource::CreateSubject(const FName& InSubjectName, UMetaHumanLocalLiveLinkSubjectSettings* InSettings)
{
	return MakeShared<FMetaHumanAudioLiveLinkSubject>(LiveLinkClient, SourceGuid, InSubjectName, Cast<UMetaHumanAudioLiveLinkSubjectSettings>(InSettings));
}

#undef LOCTEXT_NAMESPACE
