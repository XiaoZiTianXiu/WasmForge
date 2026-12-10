// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "NetworkPredictionCheck.h"

template<typename TestType, typename UnderlyingType=TestType>
struct TConditionalState
{
	enum { Valid = true };

	operator UnderlyingType*() { return &State; }

	const UnderlyingType* operator->() const { return &State; }
	UnderlyingType* operator->() { return &State; }

	UnderlyingType* Get() { return &State; }
	const UnderlyingType* Get() const { return &State; }

	void CopyTo(UnderlyingType* Dest) const
	{
		npCheckSlow(Dest);
		*Dest = State;
	}

private:
	UnderlyingType State;
};

template<typename UnderlyingType>
struct TConditionalState<void, UnderlyingType>
{
	enum { Valid = false };

	operator void*() const { return nullptr; }

	const void* operator->() const { return nullptr; }
	void* operator->() { return nullptr; }

	void* Get() { return nullptr; }
	const void* Get() const { return nullptr; }

	void CopyTo(void* Dest) const { }
};