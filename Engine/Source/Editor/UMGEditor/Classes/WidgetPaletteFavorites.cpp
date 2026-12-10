// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WidgetPaletteFavorites.h"

#include "HAL/PlatformCrt.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(WidgetPaletteFavorites)

UWidgetPaletteFavorites::UWidgetPaletteFavorites(FObjectInitializer const& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UWidgetPaletteFavorites::Add(const FString& InWidgetTemplateName)
{
	Favorites.AddUnique(InWidgetTemplateName);

	SaveConfig();

	OnFavoritesUpdated.Broadcast();
}

void UWidgetPaletteFavorites::Remove(const FString& InWidgetTemplateName)
{
	Favorites.RemoveSingle(InWidgetTemplateName);

	SaveConfig();

	OnFavoritesUpdated.Broadcast();
}
