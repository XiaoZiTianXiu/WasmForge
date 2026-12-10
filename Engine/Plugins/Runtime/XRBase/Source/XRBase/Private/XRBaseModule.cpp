// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

/**
 * Module for the XRBase module.
 */
class FXRBaseModule
	: public IModuleInterface
{
public:

	/** Default constructor. */
	FXRBaseModule( )
	{ }

	/** Destructor. */
	~FXRBaseModule( )
	{
	}

public:

	// IModuleInterface interface
};

IMPLEMENT_MODULE(FXRBaseModule, XRBase);

