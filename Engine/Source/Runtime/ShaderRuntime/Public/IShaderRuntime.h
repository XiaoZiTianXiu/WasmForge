// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

class IShaderRuntimeLinker;
class IShaderRuntimeMaterializer;
class IShaderRuntimeGroupCompression;

class IShaderRuntime
{
public:
	virtual ~IShaderRuntime() = default;
	
	/** Get the materializer, may be nullptr if the platform does not supoport it */
	virtual IShaderRuntimeMaterializer* GetMaterializer() { return nullptr; }
	
	/** Get the runtime group compression, may be nullptr if the platform does not supoport it */
	virtual IShaderRuntimeGroupCompression* GetGroupCompression() { return nullptr; }
};
