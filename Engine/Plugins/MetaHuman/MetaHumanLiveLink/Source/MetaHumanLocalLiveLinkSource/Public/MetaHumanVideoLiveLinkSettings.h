// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"

#include "Nodes/HyprsenseRealtimeNode.h"

#include "MetaHumanVideoLiveLinkSettings.generated.h"



UCLASS(config = Editor, defaultconfig)
class METAHUMANLOCALLIVELINKSOURCE_API UMetaHumanVideoLiveLinkSettings : public UObject
{
public:

	GENERATED_BODY()

	UPROPERTY(config, EditAnywhere, Category = "Subject")
	bool bHeadOrientation = true;

	UPROPERTY(config, EditAnywhere, Category = "Subject")
	bool bHeadTranslation = true;

	UPROPERTY(config, EditAnywhere, Category = "Subject")
	EHyprsenseRealtimeNodeDebugImage MonitorImage = EHyprsenseRealtimeNodeDebugImage::None;

	UPROPERTY(config, EditAnywhere, Category = "Subject")
	int32 MonitorImageHeight = 200;
};