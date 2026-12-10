// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	ShaderCodeLibraryInternal.h: Extended functions to FShaderCodeLibrary for internal use only
=============================================================================*/

#pragma once

#include "CoreTypes.h"

class FShaderCodeLibraryInternal
{
public:
	/** Tries to find a new shader library instance for the specified resource.
		This must only be called when a shader library instance is being closed, when all the mutexes are already locked.
		See destructor of FShaderLibraryInstance. */
	static RENDERCORE_API bool MoveShaderMapResourceOwnership(class FShaderMapResource_SharedCode* Resource);
};
