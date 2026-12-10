// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VerseVM/VVMVerseSubobjectBase.h"

namespace UE::AccessSpecifier
{
FVerseAccessSpecifier GetOwningFieldAccessSpecifier(TNotNull<const UBaseVerseSubobject*> Subobject)
{
	return Subobject->VerseAccessibility;
}

void SetOwningFieldAccessSpecifier(TNotNull<UBaseVerseSubobject*> Subobject, const FVerseAccessSpecifier& InSpec)
{
	Subobject->VerseAccessibility = InSpec;
}
} // namespace UE::AccessSpecifier
