// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_VERSE_VM || defined(__INTELLISENSE__)

#include "VerseVM/VVMRestValue.h"

#include "VerseVM/Inline/VVMWriteBarrierInline.h"
#include "VerseVM/VVMPlaceholder.h"

namespace Verse
{
VValue VRestValue::GetSlow(FAllocationContext Context)
{
	checkSlow(Value.Get().IsRoot());
	Value.Set(Context, VValue::Placeholder(VPlaceholder::New(Context, Value.Get().GetSplitDepth())));
	return Value.Get();
}

VValue VRestValue::GetSlowTransactionally(FAllocationContext Context)
{
	checkSlow(Value.Get().IsRoot());
	Value.SetTransactionally(Context, VValue::Placeholder(VPlaceholder::New(Context, Value.Get().GetSplitDepth())));
	return Value.Get();
}
} // namespace Verse

#endif // WITH_VERSE_VM || defined(__INTELLISENSE__)
