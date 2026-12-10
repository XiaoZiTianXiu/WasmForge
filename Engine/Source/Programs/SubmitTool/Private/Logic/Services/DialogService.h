// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Logic/Services/Interfaces/IDialogService.h"

class FDialogService : public IDialogService
{
public:
	virtual EDialogFactoryResult ShowDialog(
		const FText& Title,
		const FText& Message,
		const TArray<FString>& Buttons,
		const TSharedPtr<SWidget> AdditionalContent = nullptr,
		TFunction<bool(size_t)> InIsBtnEnabled = nullptr) override;
};

class FNullDialogService : public IDialogService
{
public:
	virtual EDialogFactoryResult ShowDialog(
		const FText& Title,
		const FText& Message,
		const TArray<FString>& Buttons,
		const TSharedPtr<SWidget> AdditionalContent = nullptr,
		TFunction<bool(size_t)> InIsBtnEnabled = nullptr) override;
};
