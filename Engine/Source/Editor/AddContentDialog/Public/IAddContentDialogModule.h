// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Widgets/SWindow.h"

class FContentSourceProviderManager;

/** Defines methods for interacting with the Add Content Dialog.  */
class IAddContentDialogModule : public IModuleInterface
{

public:
	/** Gets the object responsible for managing content source providers. */
	virtual TSharedRef<FContentSourceProviderManager> GetContentSourceProviderManager() = 0;

	/** Creates a dialog for adding existing content to a project. */
	virtual void ShowDialog(TSharedRef<SWindow> ParentWindow) = 0;
};
