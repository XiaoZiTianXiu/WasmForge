// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IShaderRuntimeGroupCompression.h"

class FShaderRuntimeGroupCompressionDXIL final : public IShaderRuntimeGroupCompression
{
public:
	/** IShaderRuntimeGroupCompression */
	virtual bool CompressInPlace(FShaderRuntimeGroup& Group, const FShaderRuntimeGroupCompressionInfo& Info) override;
};
