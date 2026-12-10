// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanAudioLiveLinkSourceFactory.h"
#include "MetaHumanAudioLiveLinkSource.h"

#define LOCTEXT_NAMESPACE "MetaHumanAudioLiveLinkSourceFactory"



FText UMetaHumanAudioLiveLinkSourceFactory::GetSourceDisplayName() const
{
	return LOCTEXT("SourceDisplayName", "MetaHuman (Audio)");
}

FText UMetaHumanAudioLiveLinkSourceFactory::GetSourceTooltip() const
{
	return LOCTEXT("SourceTooltip", "MetaHuman facial animation from a local microphone.");
}

TSharedPtr<ILiveLinkSource> UMetaHumanAudioLiveLinkSourceFactory::CreateSource(const FString& InConnectionString) const
{
	return MakeShared<FMetaHumanAudioLiveLinkSource>();
}

#undef LOCTEXT_NAMESPACE
