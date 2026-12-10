// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Logic/Services/Interfaces/ISubmitToolService.h"

class SWidget;

enum class EDialogFactoryResult : size_t
{
	FirstButton  = 0,
	SecondButton,
	ThirdButton,
	FourthButton,
	ClosedWithX  = std::numeric_limits<size_t>::max(),
	Confirm = FirstButton,
	Cancel  = SecondButton,
	Yes     = FirstButton,
	No      = SecondButton
};

class IDialogService : public ISubmitToolService
{
public:
	virtual EDialogFactoryResult ShowDialog(
		const FText& Title,
		const FText& Message,
		const TArray<FString>& Buttons,
		const TSharedPtr<SWidget> AdditionalContent = nullptr,
		TFunction<bool(size_t)> InIsBtnEnabled = nullptr) = 0;

	EDialogFactoryResult ShowConfirmDialog(const FText& Title, const FText& Description, const TSharedPtr<SWidget> AdditionalContent = nullptr)
	{
		return ShowDialog(Title, Description, TArray<FString>{ TEXT("Confirm"), TEXT("Cancel") }, AdditionalContent);
	}

	EDialogFactoryResult ShowInformationDialog(const FText& Title, const FText& Description, const TSharedPtr<SWidget> AdditionalContent = nullptr)
	{
		return ShowDialog(Title, Description, TArray<FString>{ TEXT("Ok") }, AdditionalContent);
	}

	EDialogFactoryResult ShowYesNoDialog(const FText& Title, const FText& Description, const TSharedPtr<SWidget> AdditionalContent = nullptr)
	{
		return ShowDialog(Title, Description, TArray<FString>{ TEXT("Yes"), TEXT("No") }, AdditionalContent);
	}
};

Expose_TNameOf(IDialogService);
