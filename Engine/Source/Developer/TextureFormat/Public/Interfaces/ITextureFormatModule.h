// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

class ITextureFormat;

/**
 * Interface for texture format modules.
 */
class ITextureFormatModule
	: public IModuleInterface
{
public:

	/**
	 * Gets the texture format.
	 *
	 * @return The texture format interface.
	 */
	virtual ITextureFormat* GetTextureFormat() = 0;

	/**
	* Will this TextureFormat call back to Managermodule GetTextureFormats ?
	* 
	*/
	virtual bool CanCallGetTextureFormats() = 0;

public:

	/** Virtual destructor. */
	~ITextureFormatModule() = default;
};
