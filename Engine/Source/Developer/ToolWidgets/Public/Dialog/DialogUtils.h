// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Internationalization/Text.h"

#define UE_API TOOLWIDGETS_API

enum class EAppMsgCategory : uint8;
struct FSlateBrush;

struct FDialogButtonTexts
{
	static TOOLWIDGETS_API const FDialogButtonTexts& Get();

	/** Common dialog button texts */
	const FText No;
	const FText Yes;
	const FText YesAll;
	const FText NoAll;
	const FText Cancel;
	const FText Ok;
	const FText Retry;
	const FText Continue;

private:
	FDialogButtonTexts(const FDialogButtonTexts&) = delete;
	FDialogButtonTexts& operator=(const FDialogButtonTexts&) = delete;

	FDialogButtonTexts();
};

class FDialogUtils
{
public:
	/** Returns the Slate brush corresponding to the provided message category */
	static UE_API const FSlateBrush* GetMessageCategoryIcon(const EAppMsgCategory MessageCategory);
};

#undef UE_API
