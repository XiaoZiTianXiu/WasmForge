// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_VERSE_VM || defined(__INTELLISENSE__)

#include "Containers/StringFwd.h"
#include "Templates/FunctionFwd.h"

namespace Verse
{
struct FOpResult;
struct VValue;

struct FDebuggerVisitor
{
	UE_NONCOPYABLE(FDebuggerVisitor);

	virtual ~FDebuggerVisitor() = default;

	virtual void VisitArray(TFunctionRef<void()> VisitElements) = 0;

	virtual void VisitMap(TFunctionRef<void()> VisitElements) = 0;

	virtual void VisitOption(TFunctionRef<void()> VisitElement) = 0;

	virtual void VisitObject(TFunctionRef<void()> VisitFields) = 0;

	virtual void Visit(VValue Value, FUtf8StringView ElementName) = 0;

	virtual void Visit(const FOpResult& Value, FUtf8StringView ElementName) = 0;

protected:
	FDebuggerVisitor() = default;
};

} // namespace Verse
#endif // WITH_VERSE_VM
