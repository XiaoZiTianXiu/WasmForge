// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_VERSE_VM || defined(__INTELLISENSE__)
#include "VerseVM/VVMIntrinsics.h"

#include "Serialization/AsyncLoadingEvents.h"
#include "VerseVM/Inline/VVMIntInline.h"
#include "VerseVM/Inline/VVMMapInline.h"
#include "VerseVM/Inline/VVMValueInline.h"
#include "VerseVM/VVMCppClassInfo.h"
#include "VerseVM/VVMEngineEnvironment.h"
#include "VerseVM/VVMFloat.h"
#include "VerseVM/VVMGlobalProgram.h"
#include "VerseVM/VVMInstantiationContext.h"
#include "VerseVM/VVMInt.h"
#include "VerseVM/VVMMap.h"
#include "VerseVM/VVMOpResult.h"
#include "VerseVM/VVMPackage.h"
#include "VerseVM/VVMRational.h"
#include "VerseVM/VVMRef.h"
#include "VerseVM/VVMSession.h"
#include "VerseVM/VVMUniqueString.h"
#include "VerseVM/VVMValue.h"

namespace Verse
{

DEFINE_DERIVED_VCPPCLASSINFO(VIntrinsics);
TGlobalTrivialEmergentTypePtr<&VIntrinsics::StaticCppClassInfo> VIntrinsics::GlobalTrivialEmergentType;

void VIntrinsics::Initialize(FAllocationContext Context)
{
	// This VPackage enables cooked data to import intrinsics by Verse path.
	FUtf8StringView VersePackageName = "$BuiltIn";
	FUtf8StringView RootPath = "/Verse.org/Verse";
	VPackage& BuiltInPackage = VPackage::New(Context, VUniqueString::New(Context, VersePackageName), VUniqueString::New(Context, RootPath), 4);
	GlobalProgram->AddPackage(Context, BuiltInPackage.GetName(), BuiltInPackage);

	// This only affects the cooker.
	// Disabling it elsewhere enables VM tests to assume there are no UObject references.
	if (IsRunningCookCommandlet())
	{
		BuiltInPackage.AssociatedUPackage.Set(Context, VValue(FindPackage(nullptr, TEXT("/Script/CoreUObject"))));
	}

	FPackageScope PackageScope = Context.SetCurrentPackage(&BuiltInPackage);
	BuiltInPackage.RecordCells(Context);

	GlobalProgram->AddIntrinsics(Context, VIntrinsics::New(Context, BuiltInPackage));

	NotifyScriptVersePackage(&BuiltInPackage);
}

VIntrinsics::VIntrinsics(FAllocationContext Context, VPackage& BuiltInPackage)
	: VCell(Context, &GlobalTrivialEmergentType.Get(Context))
{
	auto MakeFunction = [](FAllocationContext Context, uint32 NumPositionalParameters, VNativeProcedure::FThunkFn Thunk, FUtf8StringView QualifiedName) -> VFunction& {
		VNativeProcedure& NativeProcedure = VNativeProcedure::New(Context, NumPositionalParameters, Thunk, VUniqueString::New(Context, QualifiedName));
		return VFunction::New(Context, NativeProcedure, GlobalFalse());
	};

	Abs.Set(Context, MakeFunction(Context, 1, &AbsImpl, "(/Verse.org/Verse:)Abs"));
	BuiltInPackage.AddDefinition(Context, VUniqueString::New(Context, "(/Verse.org/Verse/(/Verse.org/Verse:)Abs:)Native"), *Abs);

	Ceil.Set(Context, MakeFunction(Context, 1, &CeilImpl, "(/Verse.org/Verse:)Ceil"));
	BuiltInPackage.AddDefinition(Context, VUniqueString::New(Context, "(/Verse.org/Verse/(/Verse.org/Verse:)Ceil:)Native"), *Ceil);

	Floor.Set(Context, MakeFunction(Context, 1, &FloorImpl, "(/Verse.org/Verse:)Floor"));
	BuiltInPackage.AddDefinition(Context, VUniqueString::New(Context, "(/Verse.org/Verse/(/Verse.org/Verse:)Floor:)Native"), *Floor);

	ConcatenateMaps.Set(Context, MakeFunction(Context, 2, &ConcatenateMapsImpl, "(/Verse.org/Verse:)ConcatenateMaps"));
	BuiltInPackage.AddDefinition(Context, VUniqueString::New(Context, "(/Verse.org/Verse/(/Verse.org/Verse:)ConcatenateMaps:)Native"), *ConcatenateMaps);

	WeakMapType.Set(Context, MakeFunction(Context, 1, &WeakMapTypeImpl, "(/Verse.org/Verse:)weak_map"));
	BuiltInPackage.AddDefinition(Context, VUniqueString::New(Context, "(/Verse.org/Verse/(/Verse.org/Verse:)weak_map:)Native"), *WeakMapType);

	FitsInPlayerMap.Set(Context, MakeFunction(Context, 1, &FitsInPlayerMapImpl, "(/Verse.org/Verse:)FitsInPlayerMap"));
	BuiltInPackage.AddDefinition(Context, VUniqueString::New(Context, "(/Verse.org/Verse/(/Verse.org/Verse:)FitsInPlayerMap:)Native"), *FitsInPlayerMap);

	MakePersistentMap.Set(Context, MakeFunction(Context, 5, &MakePersistentMapImpl, "(/Verse.org/Verse:)MakePersistentMap"));
	BuiltInPackage.AddDefinition(Context, VUniqueString::New(Context, "(/Verse.org/Verse/(/Verse.org/Verse:)MakePersistentMap:)Native"), *MakePersistentMap);

	MakeSessionVar.Set(Context, MakeFunction(Context, 1, &MakeSessionVarImpl, "(/Verse.org/Verse:)MakeSessionVar"));
	BuiltInPackage.AddDefinition(Context, VUniqueString::New(Context, "(/Verse.org/Verse/(/Verse.org/Verse:)MakeSessionVar:)Native"), *MakeSessionVar);

	NotifyPersistentMapMutation.Set(Context, MakeFunction(Context, 3, &NotifyPersistentMapMutationImpl, "(/Verse.org/Verse:)NotifyPersistentMapMutation"));
	BuiltInPackage.AddDefinition(Context, VUniqueString::New(Context, "(/Verse.org/Verse/(/Verse.org/Verse:)NotifyPersistentMapMutation:)Native"), *NotifyPersistentMapMutation);
}

FNativeCallResult VIntrinsics::AbsImpl(FRunningContext Context, VValue Self, VNativeProcedure::Args Arguments)
{
	checkSlow(Arguments.Num() == 1); // The interpreter already checks this
	V_REQUIRE_CONCRETE(Arguments[0]);
	V_RETURN(Arguments[0].IsFloat()
				 ? VValue(VFloat(FMath::Abs(Arguments[0].AsFloat().AsDouble())))
				 : VValue(VInt::Abs(Context, VInt(Arguments[0]))));
}

FNativeCallResult VIntrinsics::CeilImpl(FRunningContext Context, VValue Self, VNativeProcedure::Args Arguments)
{
	checkSlow(Arguments.Num() == 1); // The interpreter already checks this
	V_REQUIRE_CONCRETE(Arguments[0]);
	if (Arguments[0].IsInt())
	{
		V_RETURN(Arguments[0]);
	}
	VRational& Argument = Arguments[0].StaticCast<VRational>();
	V_RETURN(Argument.Ceil(Context));
}

FNativeCallResult VIntrinsics::FloorImpl(FRunningContext Context, VValue Self, VNativeProcedure::Args Arguments)
{
	checkSlow(Arguments.Num() == 1); // The interpreter already checks this
	V_REQUIRE_CONCRETE(Arguments[0]);
	if (Arguments[0].IsInt())
	{
		V_RETURN(Arguments[0]);
	}
	VRational& Argument = Arguments[0].StaticCast<VRational>();
	V_RETURN(Argument.Floor(Context));
}

FNativeCallResult VIntrinsics::ConcatenateMapsImpl(FRunningContext Context, VValue Self, VNativeProcedure::Args Arguments)
{
	checkSlow(Arguments.Num() == 2); // The interpreter already checks this
	V_REQUIRE_CONCRETE(Arguments[0]);
	V_REQUIRE_CONCRETE(Arguments[1]);
	VMap& Lhs = Arguments[0].StaticCast<VMap>();
	VMap& Rhs = Arguments[1].StaticCast<VMap>();
	V_RETURN(VMapBase::New<VMap>(Context, Lhs.Num() + Rhs.Num(), [&](int32 I) {
		if (I < Lhs.Num())
		{
			return TPair<VValue, VValue>{Lhs.GetKey(I), Lhs.GetValue(I)};
		}
		checkSlow(I >= Lhs.Num());
		return TPair<VValue, VValue>{Rhs.GetKey(I - Lhs.Num()), Rhs.GetValue(I - Lhs.Num())};
	}));
}

FNativeCallResult VIntrinsics::WeakMapTypeImpl(FRunningContext Context, VValue Self, VNativeProcedure::Args Arguments)
{
	checkSlow(Arguments.Num() == 1); // The interpreter already checks this
	V_REQUIRE_CONCRETE(Arguments[0]);
	VArray& MapType = Arguments[0].StaticCast<VArray>();
	V_RETURN(VWeakMapType::New(Context, MapType.GetValue(0), MapType.GetValue(1)));
}

FNativeCallResult VIntrinsics::FitsInPlayerMapImpl(FRunningContext Context, VValue Self, VNativeProcedure::Args Arguments)
{
	checkSlow(Arguments.Num() == 1); // The interpreter already checks this
	V_REQUIRE_CONCRETE(Arguments[0]);
	V_FAIL_UNLESS(VerseVM::GetEngineEnvironment()->FitsInPlayerMap(Arguments[0]));
	V_RETURN(VValue());
}

FNativeCallResult VIntrinsics::MakePersistentMapImpl(FRunningContext Context, VValue Self, VNativeProcedure::Args Arguments)
{
	checkSlow(Arguments.Num() == 5); // The interpreter already checks this
	V_REQUIRE_CONCRETE(Arguments[0]);
	V_REQUIRE_CONCRETE(Arguments[1]);
	V_REQUIRE_CONCRETE(Arguments[2]);
	V_REQUIRE_CONCRETE(Arguments[3]);
	V_REQUIRE_CONCRETE(Arguments[4]);

	VRef& Out = Arguments[0].StaticCast<VRef>();
	FString Path = FString(Arguments[1].StaticCast<VUniqueString>().AsStringView());
	FString RelativePath = FString(Arguments[2].StaticCast<VUniqueString>().AsStringView());
	EPersistenceExternalAccess ExternalAccess = static_cast<EPersistenceExternalAccess>(Arguments[3].AsInt32());
	UObject* Outer = FInstantiationScope::Context.Outer;
	VValue ValueType = Arguments[4];
	Out.SetNonTransactionally(Context, VPersistentMap::Register(Context, ::MoveTemp(Path), ::MoveTemp(RelativePath), ExternalAccess, Outer, ValueType));

	V_RETURN(VValue());
}

FNativeCallResult VIntrinsics::MakeSessionVarImpl(FRunningContext Context, VValue Self, VNativeProcedure::Args Arguments)
{
	checkSlow(Arguments.Num() == 1); // The interpreter already checks this
	V_REQUIRE_CONCRETE(Arguments[0]);

	VRef& SessionVar = Arguments[0].StaticCast<VRef>();
	FSession::GetSession().AddSessionMap(Context, SessionVar);

	V_RETURN(VValue());
}

FNativeCallResult VIntrinsics::NotifyPersistentMapMutationImpl(FRunningContext Context, VValue Self, VNativeProcedure::Args Arguments)
{
	checkSlow(Arguments.Num() == 3); // The interpreter already checks this
	V_REQUIRE_CONCRETE(Arguments[0]);
	V_REQUIRE_CONCRETE(Arguments[1]);
	V_REQUIRE_CONCRETE(Arguments[2]);

	if (VPersistentMap* Map = Arguments[0].DynamicCast<VPersistentMap>())
	{
		Map->NotifyKeyUpdate(Context, Arguments[1], Arguments[2]);
	}
	V_RETURN(VValue());
}

template <typename TVisitor>
void VIntrinsics::VisitReferencesImpl(TVisitor& Visitor)
{
	Visitor.Visit(Abs, TEXT("Abs"));
	Visitor.Visit(Ceil, TEXT("Ceil"));
	Visitor.Visit(Floor, TEXT("Floor"));
	Visitor.Visit(ConcatenateMaps, TEXT("ConcatenateMaps"));
	Visitor.Visit(WeakMapType, TEXT("WeakMapType"));
	Visitor.Visit(FitsInPlayerMap, TEXT("FitsInPlayerMap"));
	Visitor.Visit(MakePersistentMap, TEXT("MakePersistentMap"));
	Visitor.Visit(MakeSessionVar, TEXT("MakeSessionVar"));
	Visitor.Visit(NotifyPersistentMapMutation, TEXT("NotifyPersistentMapMutation"));
}

} // namespace Verse
#endif
