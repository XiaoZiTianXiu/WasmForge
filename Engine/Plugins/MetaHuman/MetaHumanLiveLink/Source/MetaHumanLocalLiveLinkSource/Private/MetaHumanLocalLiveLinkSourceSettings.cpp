// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanLocalLiveLinkSourceSettings.h"
#include "MetaHumanLocalLiveLinkSource.h"



void UMetaHumanLocalLiveLinkSourceSettings::SetSource(FMetaHumanLocalLiveLinkSource* InSource)
{
	Source = InSource;
}

FLiveLinkSubjectKey UMetaHumanLocalLiveLinkSourceSettings::RequestSubjectCreation(const FString& InSubjectName, UMetaHumanLocalLiveLinkSubjectSettings* InMetaHumanLocalLiveLinkSubjectSettings)
{
	return Source->RequestSubjectCreation(InSubjectName, InMetaHumanLocalLiveLinkSubjectSettings);
}
