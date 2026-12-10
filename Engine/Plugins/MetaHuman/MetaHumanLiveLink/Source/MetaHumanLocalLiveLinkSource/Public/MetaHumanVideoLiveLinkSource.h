// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetaHumanLocalLiveLinkSource.h"


class METAHUMANLOCALLIVELINKSOURCE_API FMetaHumanVideoLiveLinkSource : public FMetaHumanLocalLiveLinkSource
{
public:

	static FText SourceType;

	virtual FText GetSourceType() const override;
	virtual TSubclassOf<ULiveLinkSourceSettings> GetSettingsClass() const override;

protected:

	virtual TSharedPtr<FMetaHumanLocalLiveLinkSubject> CreateSubject(const FName& InSubjectName, UMetaHumanLocalLiveLinkSubjectSettings* InSettings) override;
};
