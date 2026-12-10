// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GenericPlatform/IScreenReaderBuilder.h"

class FSlateScreenReaderBuilder : public IScreenReaderBuilder
{
public:
	FSlateScreenReaderBuilder() {}
	virtual ~FSlateScreenReaderBuilder() {}

	virtual TSharedRef<FScreenReaderBase> Create(const IScreenReaderBuilder::FArgs& InArgs) override;

};
