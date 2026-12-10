// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveLinkFaceSourceFactory.h"

#include "LiveLinkFaceSource.h"

#define LOCTEXT_NAMESPACE "LiveLinkFaceSourceFactory"

DEFINE_LOG_CATEGORY(LogLiveLinkFaceSourceFactory);

FText ULiveLinkFaceSourceFactory::GetSourceDisplayName() const
{
	return LOCTEXT("SourceDisplayName", "Live Link Face Source");
}

FText ULiveLinkFaceSourceFactory::GetSourceTooltip() const
{
	return LOCTEXT("SourceTooltip", "MetaHuman animation from Live Link Face.");
}

TSharedPtr<ILiveLinkSource> ULiveLinkFaceSourceFactory::CreateSource(const FString& InConnectionString) const
{
	UE_LOGF(LogLiveLinkFaceSourceFactory, Verbose, "Creating source using connection string '%ls'", *InConnectionString);
	return MakeShared<FLiveLinkFaceSource>(InConnectionString);
}

#undef LOCTEXT_NAMESPACE
