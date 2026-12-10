// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Containers/StringFwd.h"

namespace TraceServices
{
	
class ILinearAllocator
{
public:
	virtual ~ILinearAllocator() = default;
	virtual void* Allocate(uint64 Size) = 0;
};

class IStringStore
{
public:
	virtual ~IStringStore() = default;
	virtual const TCHAR* Find(const TCHAR* String) const = 0;
	virtual const TCHAR* Find(const FStringView& String) const = 0;
	virtual const TCHAR* Store(const TCHAR* String) = 0;
	virtual const TCHAR* Store(const FStringView& String) = 0;
};

} // namespace TraceServices
