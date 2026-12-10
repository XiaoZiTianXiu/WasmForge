// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaType.h"
#include "Templates/SharedPointer.h"

namespace UE::AvaCore
{
	template<typename InCastToType>
	TSharedPtr<InCastToType> CastSharedPtr(const TSharedPtr<IAvaTypeCastable>& InSharedPtr)
	{
		if (InSharedPtr.IsValid())
		{
			if (InCastToType* CastToPtr = InSharedPtr->CastTo<InCastToType>())
			{
				return TSharedPtr<InCastToType>(InSharedPtr, CastToPtr);
			}
		}
		return nullptr;
	}
}
