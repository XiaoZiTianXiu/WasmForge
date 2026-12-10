// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


#include "UIFEvents.generated.h"


class APlayerController;
class UUIFrameworkWidget;

/**
 *
 */
USTRUCT(BlueprintType)
struct FUIFrameworkSimpleEventArgument
{
	GENERATED_BODY()

	FUIFrameworkSimpleEventArgument() = default;

	UPROPERTY()
	TObjectPtr<APlayerController> PlayerController;

	UPROPERTY()
	TObjectPtr<UUIFrameworkWidget> Sender;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FUIFrameworkSimpleEvent, FUIFrameworkSimpleEventArgument);

/**
 *
 */
USTRUCT(BlueprintType)
struct FUIFrameworkClickEventArgument : public FUIFrameworkSimpleEventArgument
{
	GENERATED_BODY()

	FUIFrameworkClickEventArgument() = default;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FUIFrameworkClickEvent, FUIFrameworkClickEventArgument);

/**
 *
 */
USTRUCT(BlueprintType)
struct FUIFrameworkHighlightEventArgument : public FUIFrameworkSimpleEventArgument
{
	GENERATED_BODY()

	FUIFrameworkHighlightEventArgument() = default;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FUIFrameworkHighlightEvent, FUIFrameworkHighlightEventArgument);

/**
 *
 */
USTRUCT(BlueprintType)
struct FUIFrameworkUnhighlightEventArgument : public FUIFrameworkSimpleEventArgument
{
	GENERATED_BODY()

	FUIFrameworkUnhighlightEventArgument() = default;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FUIFrameworkUnhighlightEvent, FUIFrameworkUnhighlightEventArgument);