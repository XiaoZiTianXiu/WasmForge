// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Chaos/Array.h"

namespace Chaos
{
template<class T>
class VectorND : public TArray<T>
{
  public:
	using TArray<T>::SetNum;

	VectorND(const int32 Size)
	{
		SetNum(Size);
	}
};
}
