// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#include "IDataLinkEditorMenuContext.generated.h"

struct FConstStructView;

UINTERFACE(MinimalAPI, meta=(CannotImplementInterfaceInBlueprint))
class UDataLinkEditorMenuContext : public UInterface
{
	GENERATED_BODY()
};

class IDataLinkEditorMenuContext
{
	GENERATED_BODY()

public:
	/** 
	 * Finds the latest preview output data. Could return invalid struct.
	 * @note Existing views can be invalidated at any time by the user so handle these views as short-lived!
	 */
	virtual FConstStructView FindPreviewOutputData() const = 0;

	/** Retrieves the asset path of the currently edited asset */
	virtual FString GetAssetPath() const = 0;
};
