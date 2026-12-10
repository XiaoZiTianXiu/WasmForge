// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <atomic>

namespace TraceServices
{

class FCancellationToken
{
public:
	FCancellationToken()
		: bCancel(false)
	{}

	bool ShouldCancel() { return bCancel.load(); }
	void Cancel() { bCancel.store(true); }
	void Reset() { bCancel.store(false); }

private:
	std::atomic<bool> bCancel;
};

} //namespace TraceServices
