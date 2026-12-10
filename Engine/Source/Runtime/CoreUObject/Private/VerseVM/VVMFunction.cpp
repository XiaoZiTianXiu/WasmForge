// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_VERSE_VM || defined(__INTELLISENSE__)
#include "VerseVM/VVMFunction.h"
#include "VerseVM/Inline/VVMCellInline.h"
#include "VerseVM/Inline/VVMValueObjectInline.h"
#include "VerseVM/VVMCppClassInfo.h"
#include "VerseVM/VVMProcedure.h"
#include "VerseVM/VVMTextPrinting.h"
#include "VerseVM/VVMValuePrinting.h"

namespace Verse
{

DEFINE_DERIVED_VCPPCLASSINFO(VFunction);
TGlobalTrivialEmergentTypePtr<&VFunction::StaticCppClassInfo> VFunction::GlobalTrivialEmergentType;

template <typename TVisitor>
void VFunction::VisitReferencesImpl(TVisitor& Visitor)
{
	Visitor.Visit(Procedure, TEXT("Procedure"));
	Visitor.Visit(Self, TEXT("Self"));
	Visitor.Visit(ParentScope, TEXT("ParentScope"));
}

void VFunction::AppendToStringImpl(FAllocationContext Context, FUtf8StringBuilderBase& Builder, EValueStringFormat Format, TSet<const void*>& VisitedObjects, uint32 RecursionDepth)
{
	VUniqueString* Name = nullptr;
	if (VProcedure* Bytecode = Procedure.Get().DynamicCast<VProcedure>())
	{
		Name = Bytecode->Name.Get();
	}
	else if (VNativeProcedure* Thunk = Procedure.Get().DynamicCast<VNativeProcedure>())
	{
		Name = Thunk->Name.Get();
	}

	if (IsCellFormat(Format))
	{
		Builder.Append(TEXT("Name="));
		Name->AppendToString(Context, Builder, Format, VisitedObjects, RecursionDepth + 1);
		if (Self)
		{
			Builder.Append(TEXT(", Self="));
			// NOTE: (yiliang.siew) `Self` should always be a class object instance, which should be a `VValueObject` or a `UObject`.
			// If no `Self` is present, it should be a `VFalse`.
			VValue SelfValue = Self.Get();
			SelfValue.AppendToString(Context, Builder, Format, VisitedObjects, RecursionDepth + 1);
		}
		if (ParentScope)
		{
			Builder.Append(TEXT(", ParentScope="));
			ParentScope->AppendToString(Context, Builder, Format, VisitedObjects, RecursionDepth + 1);
		}
	}
	else
	{
		Builder << Name->AsStringView();
	}
}

void VFunction::SerializeLayout(FAllocationContext Context, VFunction*& This, FStructuredArchiveVisitor& Visitor)
{
	if (Visitor.IsLoading())
	{
		This = new (Context.AllocateFastCell(sizeof(VFunction))) VFunction(Context, VValue(), VValue(), nullptr);
	}
}

void VFunction::SerializeImpl(FAllocationContext Context, FStructuredArchiveVisitor& Visitor)
{
	Visitor.Visit(Procedure, TEXT("Procedure"));
	Visitor.Visit(Self, TEXT("Self"));
	Visitor.Visit(ParentScope, TEXT("ParentScope"));
}

bool VFunction::HasSelf() const
{
	return !Self.Get().IsUninitialized();
}

} // namespace Verse
#endif // WITH_VERSE_VM || defined(__INTELLISENSE__)
