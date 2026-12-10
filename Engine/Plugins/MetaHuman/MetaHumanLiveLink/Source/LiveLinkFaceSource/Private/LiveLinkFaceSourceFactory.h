// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ILiveLinkSource.h"

#include "LiveLinkFaceSourceFactory.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogLiveLinkFaceSourceFactory, Log, All);

UCLASS()
class ULiveLinkFaceSourceFactory : public ULiveLinkSourceFactory
{
public:
	GENERATED_BODY()
	
	// ~ULiveLinkSourceFactory

	virtual FText GetSourceDisplayName() const override;
	virtual FText GetSourceTooltip() const override;
	virtual EMenuType GetMenuType() const override { return EMenuType::MenuEntry; }
	virtual TSharedPtr<ILiveLinkSource> CreateSource(const FString& InConnectionString) const override;

	// ~ULiveLinkSourceFactory
};
