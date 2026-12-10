// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Serialization/BitWriter.h"


class FBitWriterResourceKey : public FBitWriter
{
public:
	FBitWriterResourceKey(int64 InMaxBits, bool AllowResize = false);

	virtual FArchive& operator<<(FObjectPtr& Value) override;
};
