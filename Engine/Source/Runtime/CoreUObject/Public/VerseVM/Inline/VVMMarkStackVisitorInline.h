// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_VERSE_VM || defined(__INTELLISENSE__)

#include "VerseVM/VVMCppClassInfo.h"
#include "VerseVM/VVMMarkStackVisitor.h"
#include "VerseVM/VVMValue.h"

namespace Verse
{
template <typename T>
inline void FMarkStackVisitor::Visit(T& Value, const TCHAR*)
{
	using Verse::Visit;
	Visit(*this, Value);
}

template <typename T>
inline void FMarkStackVisitor::Visit(T Begin, T End, const TCHAR*)
{
	for (; Begin != End; ++Begin)
	{
		auto&& Element = *Begin;
		Visit(Element, TEXT(""));
	}
}

inline void FMarkStackVisitor::Visit(VValue Value, const TCHAR*)
{
	if (VCell* Cell = Value.ExtractCell())
	{
		Visit(Cell, TEXT(""));
	}
	else if (UObject* Object = Value.ExtractUObject())
	{
		Visit(Object, TEXT(""));
	}
}

// Arrays
template <typename ElementType, typename AllocatorType>
inline void FMarkStackVisitor::Visit(TArray<ElementType, AllocatorType>& Values, const TCHAR*)
{
	Visit(Values.begin(), Values.end(), TEXT(""));
}

// Sets
template <typename ElementType, typename KeyFuncs, typename Allocator>
inline void FMarkStackVisitor::Visit(TSet<ElementType, KeyFuncs, Allocator>& Values, const TCHAR*)
{
	for (ElementType& Value : Values)
	{
		Visit(Value, TEXT(""));
	}
}

// Maps
template <typename KeyType, typename ValueType, typename SetAllocator, typename KeyFuncs>
inline void FMarkStackVisitor::Visit(TMap<KeyType, ValueType, SetAllocator, KeyFuncs>& Values, const TCHAR*)
{
	for (TPair<KeyType, ValueType>& Pair : Values)
	{
		Visit(Pair.Key, TEXT(""));
		Visit(Pair.Value, TEXT(""));
	}
}

} // namespace Verse
#endif // WITH_VERSE_VM
