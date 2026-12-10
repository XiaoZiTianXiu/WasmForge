// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

struct FMovieSceneCompiledDataID
{
	FMovieSceneCompiledDataID()
		: Value(INDEX_NONE)
	{}

	explicit FMovieSceneCompiledDataID(int32 SuppliedIndex)
		: Value(SuppliedIndex)
	{}

	bool IsValid() const
	{
		return Value != INDEX_NONE;
	}

	int32 Value;
};