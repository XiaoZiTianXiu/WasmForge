// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Commands/UIAction.h"
#include "Layout/Visibility.h"
#include "Styling/SlateTypes.h"
#include "Framework/SlateDelegates.h"

/**
 * Context for generating content from a FUICommandInfo
 */
struct FUIContentContext : public IUIActionContextBase
{
	virtual ~FUIContentContext() = default;

	/** Holds a delegate that is executed to generate menu actions from the stack. */
	FOnGetContent OnGetContent;

	//~ Begin IUIActionContextBase Interface
	virtual FName GetContextName() const override
	{
		return ContextName;
	}
	//~ End IUIActionContextBase Interface

	inline static const FName ContextName = FName("ContentContext");
};
