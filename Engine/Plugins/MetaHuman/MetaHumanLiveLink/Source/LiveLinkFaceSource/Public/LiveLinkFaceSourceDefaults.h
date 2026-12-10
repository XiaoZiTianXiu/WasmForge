// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"

#include "LiveLinkFaceSourceDefaults.generated.h"



UCLASS(config = Editor, defaultconfig)
class LIVELINKFACESOURCE_API ULiveLinkFaceSourceDefaults : public UObject
{
public:

	GENERATED_BODY()

	UPROPERTY(config, EditAnywhere, Category = "Subject")
	bool bHeadOrientation = true;

	UPROPERTY(config, EditAnywhere, Category = "Subject")
	bool bHeadTranslation = true;
};