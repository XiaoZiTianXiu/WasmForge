// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_VERSE_VM || defined(__INTELLISENSE__)

#include "VerseVM/VVMFastFailureContext.h"
#include "VerseVM/Inline/VVMAbstractVisitorInline.h"
#include "VerseVM/Inline/VVMCellInline.h"
#include "VerseVM/Inline/VVMMarkStackVisitorInline.h"
#include "VerseVM/VVMAbstractVisitor.h"
#include "VerseVM/VVMCppClassInfo.h"
#include "VerseVM/VVMFailureContext.h"

namespace Verse
{

DEFINE_DERIVED_VCPPCLASSINFO(VFastFailureContext);
TGlobalTrivialEmergentTypePtr<&VFastFailureContext::StaticCppClassInfo> VFastFailureContext::GlobalTrivialEmergentType;

template <typename TVisitor>
void VFastFailureContext::VisitReferencesImpl(TVisitor& Visitor)
{
	Visitor.Visit(Parent, TEXT("Parent"));
	Visitor.Visit(Frame, TEXT("Frame"));
	Visitor.Visit(BatchedRefs, TEXT("BatchedRefs"));
	Visitor.Visit(EnclosingFailureContext, TEXT("EnclosingFailureContext"));
	Visitor.Visit(IncomingEffectToken, TEXT("IncomingEffectToken"));
	Visitor.Visit(DoneEffectToken, TEXT("DoneEffectToken"));
}

} // namespace Verse
#endif // WITH_VERSE_VM
