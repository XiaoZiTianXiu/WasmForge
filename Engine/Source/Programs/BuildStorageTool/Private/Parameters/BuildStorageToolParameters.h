// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "UObject/Class.h"
#include "BuildStorageToolParameters.generated.h"

USTRUCT()
struct FDocumentationLink
{
	GENERATED_BODY()

	UPROPERTY()
	FString Text;
	
	UPROPERTY()
	FString Tooltip;

	UPROPERTY()
	FString Link;
};

USTRUCT()
struct FGeneralParameters
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FDocumentationLink> HelpLinks;

	// Optional Slate rich-text markup shown beneath the build list when a build-service
	// operation fails (namespace/bucket refresh or build-list retrieval). May contain an
	// <a id="browser" href="...">...</> hyperlink to a support channel.
	UPROPERTY()
	FString FailureSupportMessage;
};

struct FBuildStorageToolParameters
{
	FGeneralParameters GeneralParameters;
};
