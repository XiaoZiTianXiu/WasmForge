// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_VERSE_VM || defined(__INTELLISENSE__)

#include "VerseVM/VVMAbstractVisitor.h"
#include "VerseVM/Inline/VVMValueInline.h"
#include "VerseVM/VVMPlaceholder.h"
#include "VerseVM/VVMRestValue.h"

namespace Verse
{
void FAbstractVisitor::Visit(VCell* InCell, const TCHAR* ElementName)
{
	if (InCell != nullptr)
	{
		VisitNonNull(InCell, ElementName);
	}
}

void FAbstractVisitor::Visit(UObject* InObject, const TCHAR* ElementName)
{
	if (InObject != nullptr)
	{
		VisitNonNull(InObject, ElementName);
	}
}

void FAbstractVisitor::VisitAux(void* InAux, const TCHAR* ElementName)
{
	if (InAux != nullptr)
	{
		VisitAuxNonNull(InAux, ElementName);
	}
}

void FAbstractVisitor::Visit(VValue Value, const TCHAR* ElementName)
{
	if (VCell* Cell = Value.ExtractCell())
	{
		Visit(Cell, ElementName);
	}
	else if (UObject* Object = Value.ExtractUObject())
	{
		Visit(Object, ElementName);
	}
}
} // namespace Verse
#endif // WITH_VERSE_VM || defined(__INTELLISENSE__)
