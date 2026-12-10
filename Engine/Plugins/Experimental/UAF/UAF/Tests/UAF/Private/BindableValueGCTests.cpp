// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestHarness.h"

#include "AnimNextFunctionReference.h"
#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "Misc/ScopeExit.h"
#include "Module/AnimNextModule.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"
#include "UObject/GCObject.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Variables/AnimNextVariableReference.h"

#include <catch2/catch_test_macros.hpp>

namespace
{

// Reports a bindable to the garbage collector through reflection alone, the same way a UPROPERTY member is reported.
class FBindableReferencer : public FGCObject
{
public:
	FBindableFloat Bindable;

	virtual void AddReferencedObjects(FReferenceCollector& Collector) override
	{
		Collector.AddPropertyReferencesWithStructARO(FBindableFloat::StaticStruct(), &Bindable);
	}

	virtual FString GetReferencerName() const override
	{
		return TEXT("FBindableReferencer");
	}
};

FUAFPropertyBinding MakeBindingToSource(EUAFBindingSourceType InSourceType, const UObject* InSource)
{
	FUAFPropertyBinding Binding;
	Binding.SourceType = InSourceType;
	if (InSourceType == EUAFBindingSourceType::Function)
	{
		FRigVMGraphFunctionHeader Header;
		Header.Name = TEXT("TestFunction");
		Header.LibraryPointer = FRigVMGraphFunctionIdentifier(FSoftObjectPath(), FString(), FGuid(1, 2, 3, 4));
		Binding.FunctionCall = FUAFFunctionCall(FAnimNextFunctionReference::FromHeader(Header, InSource));
	}
	else
	{
		Binding.SourceVariable = FAnimNextVariableReference::FromNameUnqualified(TEXT("TestVariable"), InSource);
	}
	return Binding;
}

// Checks that a binding keeps its source object alive, and releases it once the binding is cleared.
void CheckBindingKeepsSourceAlive(EUAFBindingSourceType InSourceType)
{
	ON_SCOPE_EXIT{ CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS); };

	FBindableReferencer Referencer;
	TWeakObjectPtr<UObject> WeakSource;
	{
		UUAFSystem* Source = NewObject<UUAFSystem>(GetTransientPackage(), NAME_None, RF_Transient);
		WeakSource = Source;
		Referencer.Bindable.SetBinding(MakeBindingToSource(InSourceType, Source));
	}

	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	CHECK_MESSAGE(TEXT("The binding source was collected while the binding referenced it"), WeakSource.IsValid());

	Referencer.Bindable.ClearBinding();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	CHECK_MESSAGE(TEXT("The binding source survived after the binding was cleared"), !WeakSource.IsValid());
}

} // anonymous namespace

TEST_CASE("FBindableFloat.GarbageCollection.VariableBindingKeepsSourceAlive", "[UAF][unit][MustPass]")
{
	CheckBindingKeepsSourceAlive(EUAFBindingSourceType::Variable);
}

TEST_CASE("FBindableFloat.GarbageCollection.FunctionBindingKeepsSourceAlive", "[UAF][unit][MustPass]")
{
	CheckBindingKeepsSourceAlive(EUAFBindingSourceType::Function);
}
