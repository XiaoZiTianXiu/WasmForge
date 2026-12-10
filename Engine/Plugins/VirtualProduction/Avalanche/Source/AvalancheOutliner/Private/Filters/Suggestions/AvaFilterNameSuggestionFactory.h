// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Filters/IAvaFilterSuggestionFactory.h"

class FAvaFilterNameSuggestionFactory final : public IAvaFilterSuggestionFactory
{
public:
	static const FName KeyName;

	//~ Begin IAvaFilterSuggestionFactory interface
	virtual EAvaFilterSuggestionType GetSuggestionType() const override { return EAvaFilterSuggestionType::ItemBased; }
	virtual FName GetSuggestionIdentifier() const override { return KeyName; }
	virtual void AddSuggestion(const TSharedRef<FAvaFilterSuggestionPayload> InPayload) override;
	//~ End IAvaFilterSuggestionFactory interface
};
