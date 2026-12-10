// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ZeroStateBuilder.h"

/**
 * FZeroStateBuilderTemplates provides some templates for Zero State Builders.
 */
class FZeroStateBuilderTemplates
{
public:
	static const FZeroStateBuilderTemplates& Get();

	/**
	 * A default Zero state builder which gives a general default icon and text for unavailable items
	 *
	 * @param DefaultText the text shown below the icon in the zero state view
	 */
	TSharedRef<FZeroStateBuilder> GetDefault( FText DefaultText = FText::GetEmpty() ) const;

	/**
	 * A Zero state builder which gives an icon and text for no favorites items available
	 
	 * @param NoFavoritesAvailableText the text shown below the icon in the zero state view
	 */
	TSharedRef<FZeroStateBuilder> GetFavorites( FText NoFavoritesAvailableText = FText::GetEmpty() ) const;
};

