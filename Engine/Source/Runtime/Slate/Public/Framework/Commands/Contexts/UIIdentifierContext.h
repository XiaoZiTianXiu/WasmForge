// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Commands/UIAction.h"
#include "Layout/Visibility.h"
#include "Styling/SlateTypes.h"
#include "Framework/SlateDelegates.h"
#include "Textures/SlateIcon.h"

/** Delegate for dynamic generation of icons */
DECLARE_DELEGATE_RetVal(const FSlateIcon, FOnGetContextIcon)

/** Delegate for dynamic generation of text */
DECLARE_DELEGATE_RetVal(const FText, FOnGetContextText)

/**
 * Context for generating identifiers such as icons, labels, and descriptions from a FUICommandInfo
 */
struct FUIIdentifierContext : public IUIActionContextBase
{
	virtual ~FUIIdentifierContext() = default;

	/** Holds a delegate that is executed to generate context icon. */
	FOnGetContextIcon OnGetContextIcon;

	/** Holds a delegate that is executed to generate context label. */
	FOnGetContextText OnGetContextabel;

	/** Holds a delegate that is executed to generate context description. */
	FOnGetContextText OnGetContextDescription;

	//~ Begin IUIActionContextBase Interface
	virtual FName GetContextName() const override
	{
		return ContextName;
	}
	//~ End IUIActionContextBase Interface

	inline static const FName ContextName = FName("IdentifierContext");
};
