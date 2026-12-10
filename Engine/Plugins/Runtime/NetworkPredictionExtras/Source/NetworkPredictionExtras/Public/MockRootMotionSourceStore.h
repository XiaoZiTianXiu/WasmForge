// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"

class UMockRootMotionSource;

// Interface for managing instantiated root motion source objects
class IRootMotionSourceStore
{
public:
	virtual UMockRootMotionSource* ResolveRootMotionSource(int32 ID, const TArrayView<const uint8>& Data) = 0;
	virtual void StoreRootMotionSource(int32 ID, UMockRootMotionSource* Source) = 0;
};