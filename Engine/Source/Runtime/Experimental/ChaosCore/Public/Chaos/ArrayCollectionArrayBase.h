// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreTypes.h"
#include "Containers/ArrayView.h"

namespace Chaos
{
class TArrayCollectionArrayBase
{
  public:
	virtual void ApplyShrinkPolicy(const float MaxSlackFraction, const int32 MinSlack) = 0;
	virtual void Resize(const int Num) = 0;
	virtual void RemoveAt(const int Idx, const int Count) = 0;
	virtual void RemoveAtSwap(const int Idx) = 0;
	virtual void RemoveAtSwap(const TArrayView<int32>& Indices) = 0;
	virtual uint64 SizeOfElem() const = 0;
	virtual void MoveToOtherArray(const int Idx, TArrayCollectionArrayBase& Other) = 0;
	virtual void MoveToOtherArray(const TArrayView<int32>& Indices, TArrayCollectionArrayBase& Other, const bool bRemoveElements) = 0;
	virtual void Shrink() = 0;
};
}
