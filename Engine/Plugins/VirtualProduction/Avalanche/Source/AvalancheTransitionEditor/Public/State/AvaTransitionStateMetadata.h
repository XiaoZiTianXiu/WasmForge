// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "AvaTransitionStateMetadata.generated.h"

USTRUCT()
struct FAvaTransitionStateMetadata
{
	GENERATED_BODY()

	UPROPERTY()
	FString Comment;
};
