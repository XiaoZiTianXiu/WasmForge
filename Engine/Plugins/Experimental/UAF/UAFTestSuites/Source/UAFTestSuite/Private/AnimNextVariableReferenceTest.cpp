// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNextVariableReferenceTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CoreMinimal.h"
#include "Entries/AnimNextVariableEntry.h"
#include "Misc/TransactionCommon.h"
#include "UncookedOnlyUtils.h"
#include "Misc/AutomationTest.h"
#include "Serialization/ArchiveReplaceObjectRef.h"
#include "Serialization/BufferArchive.h"
#include "Serialization/BufferWriter.h"
#include "Serialization/MemoryReader.h"
#include "StructUtils/PropertyBag.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextSharedVariablesFactory.h"
#include "Variables/AnimNextSharedVariables_EditorData.h"
#include "Variables/AnimNextVariableReference.h"
#include "UObject/Class.h"
#include "UObject/FortniteMainBranchObjectVersion.h"
#include "UObject/Package.h"
#include "UObject/UObjectThreadContext.h"

namespace UE::UAF::Tests
{

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVariableReferenceTest, "Animation.UAF.VariableReferences", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVariableReferenceTest::RunTest(const FString& InParameters)
{
	FInstancedPropertyBag PropertyBag;

	const FName BoolName("BoolVariable");
	const FName RenamedBoolName(GET_MEMBER_NAME_CHECKED(FUAFVariableReferenceTestStruct, Renamed_BoolVariable));
	const FName FloatName("FloatVariable");

	UUAFSharedVariablesFactory* Factory = NewObject<UUAFSharedVariablesFactory>(GetTransientPackage());
	UUAFSharedVariables* NewSharedVariables = CastChecked<UUAFSharedVariables>(Factory->FactoryCreateNew(UUAFSharedVariables::StaticClass(), GetTransientPackage(), TEXT("TestSharedVariables"), RF_Public | RF_Standalone | RF_Transactional, nullptr, nullptr, NAME_None));
	check(NewSharedVariables);

	UUAFSharedVariables_EditorData* EditorData = UncookedOnly::FUtils::GetEditorData<UUAFSharedVariables_EditorData>(NewSharedVariables);
	UAnimNextVariableEntry* BoolEntry = EditorData->AddVariable(BoolName, FAnimNextParamType(FAnimNextParamType::EValueType::Bool));
	check(BoolEntry);
	UAnimNextVariableEntry* FloatEntry = EditorData->AddVariable(FloatName, FAnimNextParamType(FAnimNextParamType::EValueType::Float));
	check(FloatEntry);
	
	const FString OwnerName(TEXT("MockOwner"));
	{
		const FAnimNextVariableReference VariableReference = FAnimNextVariableReference::FromName(BoolName, NewSharedVariables);
		check(VariableReference.IsValid());
	
		// Unchanged PostSerialize
		{
			FAnimNextVariableReference CopiedVariableReference = VariableReference;
			FAnimNextVariableReference::ValidateVariableNameAndGuid(CopiedVariableReference.Name, CopiedVariableReference.CachedGuid, CopiedVariableReference.GetObject(), OwnerName);
		}
		
		// Invalid Reference
		{
			FAnimNextVariableReference InvalidReference = VariableReference;
			InvalidReference.Object = nullptr;
			AddExpectedMessage(TEXT("Could not find variable BoolVariable"), ELogVerbosity::Warning);
			FAnimNextVariableReference::ValidateVariableNameAndGuid(InvalidReference.Name, InvalidReference.CachedGuid, InvalidReference.GetObject(), OwnerName);
		}
	
		UncookedOnly::FUtils::RenameVariable(BoolEntry, RenamedBoolName);
	
		// Renamed variable PostSerialize
		{
			FAnimNextVariableReference CopiedVariableReference = VariableReference;

			AddExpectedMessage(TEXT("Out-of-date variable reference"), ELogVerbosity::Warning);
			FAnimNextVariableReference::ValidateVariableNameAndGuid(CopiedVariableReference.Name, CopiedVariableReference.CachedGuid, CopiedVariableReference.GetObject(), OwnerName);
			AddErrorIfFalse(CopiedVariableReference.GetName() == RenamedBoolName, TEXT("Expected Name to match renamed Variable its name"));
			AddErrorIfFalse(CopiedVariableReference.CachedGuid == VariableReference.CachedGuid, TEXT("Expected CachedGuid to be consistent after variable rename"));
		}
	
		UncookedOnly::FUtils::DeleteVariable(BoolEntry);
	
		// Remove variable PostSerialize
		{
			FAnimNextVariableReference CopiedVariableReference = VariableReference;

			AddExpectedMessage(TEXT("Could not find variable"), ELogVerbosity::Warning);			
			FAnimNextVariableReference::ValidateVariableNameAndGuid(CopiedVariableReference.Name, CopiedVariableReference.CachedGuid, CopiedVariableReference.GetObject(), OwnerName);
			AddErrorIfFalse(CopiedVariableReference.GetName() == NAME_None, TEXT("Expected Name to be invalidated (None) for removed Variable"));
			AddErrorIfFalse(!CopiedVariableReference.CachedGuid.IsValid(), TEXT("Expected Guid to have been invalidated for removed Variable"));
		}
	}
	
	{
		const FAnimNextVariableReference VariableReference = FAnimNextVariableReference::FromName(FloatName, NewSharedVariables);
		check(VariableReference.IsValid());

		UncookedOnly::FUtils::DeleteVariable(FloatEntry);
		UAnimNextVariableEntry* NewFloatEntry = EditorData->AddVariable(FloatName, FAnimNextParamType(FAnimNextParamType::EValueType::Float));
	
		// Removed and re-added variable (different Guid) PostSerialize
		{
			FAnimNextVariableReference CopiedVariableReference = VariableReference;
			
			AddExpectedMessage(TEXT("Out-of-date variable reference"), ELogVerbosity::Warning);
			FAnimNextVariableReference::ValidateVariableNameAndGuid(CopiedVariableReference.Name, CopiedVariableReference.CachedGuid, CopiedVariableReference.GetObject(), OwnerName);

			AddErrorIfFalse(CopiedVariableReference.GetName() == FloatName, TEXT("Expected Name to match original Variable name for removed Variable"));
			AddErrorIfFalse(CopiedVariableReference.CachedGuid == NewFloatEntry->Guid, TEXT("Expected Guid to match (re-added) Variable"));
		}
	}
	
	{
		const FAnimNextVariableReference FloatVariableReference = FAnimNextVariableReference::FromName(FloatName, CastChecked<UObject>(FUAFVariableReferenceTestStruct::StaticStruct()));
		
		// Unchanged PostSerialize
		{
			FAnimNextVariableReference CopiedVariableReference = FloatVariableReference;
			FAnimNextVariableReference::ValidateVariableNameAndGuid(CopiedVariableReference.Name, CopiedVariableReference.CachedGuid, CopiedVariableReference.GetObject(), OwnerName);
		}
		
		
		FAnimNextVariableReference BoolVariableReference = FAnimNextVariableReference::FromName(BoolName, CastChecked<UObject>(FUAFVariableReferenceTestStruct::StaticStruct()));
		// Force CachedGuid to non-existing one
		BoolVariableReference.CachedGuid = FGuid(1,1,1,1); 
		
		// Take reference to renamed, and previously redirect, struct property for validation
		const FAnimNextVariableReference RenamedBoolVariableReference = FAnimNextVariableReference::FromName(RenamedBoolName, CastChecked<UObject>(FUAFVariableReferenceTestStruct::StaticStruct()));

		// Redirected UStruct property PostSerialize
		{
			FAnimNextVariableReference CopiedVariableReference = BoolVariableReference;
			
			AddExpectedMessage(TEXT("Out-of-date variable reference"), ELogVerbosity::Warning);
			FAnimNextVariableReference::ValidateVariableNameAndGuid(CopiedVariableReference.Name, CopiedVariableReference.CachedGuid, CopiedVariableReference.GetObject(), OwnerName);
			AddErrorIfFalse(CopiedVariableReference == RenamedBoolVariableReference, TEXT("Expected Variable Reference for redirect Struct Property to match direct (struct property) Variable Reference"));
		}
	}

	// Ref-replacement archive (FArchiveReplaceObjectRef) drives PostSerialize after Object is remapped to a duplicate
	{
		const FName ConsolidateVarName("ConsolidatedFloat");
		UUAFSharedVariables* SourceVars = CastChecked<UUAFSharedVariables>(Factory->FactoryCreateNew(UUAFSharedVariables::StaticClass(), GetTransientPackage(), TEXT("ConsolidateSourceVars"), RF_Public | RF_Standalone | RF_Transactional, nullptr, nullptr, NAME_None));
		UUAFSharedVariables_EditorData* SourceEditorData = UncookedOnly::FUtils::GetEditorData<UUAFSharedVariables_EditorData>(SourceVars);
		UAnimNextVariableEntry* SourceEntry = SourceEditorData->AddVariable(ConsolidateVarName, FAnimNextParamType(FAnimNextParamType::EValueType::Float));
		check(SourceEntry);
		const FGuid SourceGuid = SourceEntry->Guid;

		UUAFSharedVariables* DuplicateVars = DuplicateObject<UUAFSharedVariables>(SourceVars, GetTransientPackage(), TEXT("ConsolidateDuplicateVars"));
		check(DuplicateVars);
		
		UUAFSharedVariables_EditorData* DuplicatedEditorData = UncookedOnly::FUtils::GetEditorData<UUAFSharedVariables_EditorData>(DuplicateVars);

		UAnimNextVariableEntry* DuplicateEntry = Cast<UAnimNextVariableEntry>(DuplicatedEditorData->FindEntry(ConsolidateVarName));
		AddErrorIfFalse(DuplicateEntry != nullptr, TEXT("Duplicate UUAFSharedVariables should contain the variable entry"));
		if (DuplicateEntry == nullptr)
		{
			return false;
		}
		AddErrorIfFalse(DuplicateEntry->Guid != SourceGuid, TEXT("Duplicate variable entry should regenerate Guid via PostDuplicate"));

		UUAFVariableReferenceHolderTestObject* Holder = NewObject<UUAFVariableReferenceHolderTestObject>(GetTransientPackage(), UUAFVariableReferenceHolderTestObject::StaticClass(), TEXT("ConsolidateHolder"), RF_Transient);
		Holder->Ref = FAnimNextVariableReference::FromName(ConsolidateVarName, SourceVars);
		AddErrorIfFalse(Holder->Ref.CachedGuid == SourceGuid, TEXT("Reference should initially carry the source variable Guid"));

		// Run the same ref-replacement archive that ObjectTools::ConsolidateObjects uses
		AddExpectedMessage(TEXT("Out-of-date variable reference"), ELogVerbosity::Warning);
		TMap<UObject*, UObject*> ReplacementMap;
		ReplacementMap.Add(SourceVars, DuplicateVars);
		FArchiveReplaceObjectRef<UObject> ReplaceArchive(Holder, ReplacementMap);

		AddErrorIfFalse(Holder->Ref.GetObject() == DuplicateVars, TEXT("Engine remap should have updated Object to the duplicate asset"));
		AddErrorIfFalse(Holder->Ref.GetName() == ConsolidateVarName, TEXT("Name should be preserved through the ref-replacement archive"));
		AddErrorIfFalse(Holder->Ref.CachedGuid == DuplicateEntry->Guid, TEXT("PostSerialize ref-collector branch should rebind CachedGuid to the duplicate variable Guid"));
	}

	// Self-references (an asset's own data referencing one of its own variables) cannot be validated on load - the fixup reads variable data off an asset that is itself still being serialized. 
	// PostSerialize skips validation for those, and only for those. 
	// Every reference below is deliberately stale - valid guid, out-of-date name - so that "did validation run?" is observable.
	{
		const FName SelfVarName("SelfRefVariable");
		const FName RenamedSelfVarName("SelfRefVariable_Renamed");

		UUAFSharedVariables* SelfVars = CastChecked<UUAFSharedVariables>(Factory->FactoryCreateNew(UUAFSharedVariables::StaticClass(), GetTransientPackage(), TEXT("SelfRefVars"), RF_Public | RF_Standalone | RF_Transactional, nullptr, nullptr, NAME_None));
		UUAFSharedVariables_EditorData* SelfEditorData = UncookedOnly::FUtils::GetEditorData<UUAFSharedVariables_EditorData>(SelfVars);
		UAnimNextVariableEntry* SelfEntry = SelfEditorData->AddVariable(SelfVarName, FAnimNextParamType(FAnimNextParamType::EValueType::Bool));
		check(SelfEntry);

		const FAnimNextVariableReference StaleReference = FAnimNextVariableReference::FromName(SelfVarName, SelfVars);
		const FGuid SelfGuid = StaleReference.CachedGuid;
		AddErrorIfFalse(SelfGuid == SelfEntry->Guid, TEXT("Reference should initially carry the variable Guid"));

		// The rename only rewrites referencers reachable from the asset, so this local copy is left stale.
		UncookedOnly::FUtils::RenameVariable(SelfEntry, RenamedSelfVarName);

		// Stands in for the data that holds self-references in practice (e.g. layers), owned by the asset rather than being the asset.
		UUAFVariableReferenceHolderTestObject* InnerHolder = NewObject<UUAFVariableReferenceHolderTestObject>(SelfVars, UUAFVariableReferenceHolderTestObject::StaticClass(), TEXT("SelfRefInnerHolder"), RF_Transient);
		UUAFVariableReferenceHolderTestObject* UnrelatedHolder = NewObject<UUAFVariableReferenceHolderTestObject>(GetTransientPackage(), UUAFVariableReferenceHolderTestObject::StaticClass(), TEXT("SelfRefUnrelatedHolder"), RF_Transient);

		// Runs PostSerialize's load path with InSerializedObject standing in for the export the linker reports as currently being serialized.
		auto PostSerializeWhileLoading = [](FAnimNextVariableReference& InOutReference, UObject* InSerializedObject)
		{
			TArray<uint8> EmptyBuffer;
			FMemoryReader LoadArchive(EmptyBuffer);
				
			// A loading archive reports -1 for a version it was not given, which would take the legacy upgrade path instead of the validation path under test.
			LoadArchive.SetCustomVersion(FFortniteMainBranchObjectVersion::GUID, FFortniteMainBranchObjectVersion::UAFVariableReferenceGUID, TEXT("FortniteMain"));

			FUObjectSerializeContext* SerializeContext = FUObjectThreadContext::Get().GetSerializeContext();
			TGuardValue<UObject*> GuardSerializedObject(SerializeContext->SerializedObject, InSerializedObject);
			InOutReference.PostSerialize(LoadArchive);
		};

		// Referenced asset is the object being serialized
		{
			FAnimNextVariableReference CopiedVariableReference = StaleReference;
			PostSerializeWhileLoading(CopiedVariableReference, SelfVars);

			AddErrorIfFalse(CopiedVariableReference.GetName() == SelfVarName, TEXT("Expected Name to be left as authored while the referenced asset is mid-serialization"));
			AddErrorIfFalse(CopiedVariableReference.CachedGuid == SelfGuid, TEXT("Expected Guid to be left as authored while the referenced asset is mid-serialization"));
		}

		// Object owned by the referenced asset is the object being serialized
		{
			FAnimNextVariableReference CopiedVariableReference = StaleReference;
			PostSerializeWhileLoading(CopiedVariableReference, InnerHolder);

			AddErrorIfFalse(CopiedVariableReference.GetName() == SelfVarName, TEXT("Expected Name to be left as authored while data owned by the referenced asset is mid-serialization"));
			AddErrorIfFalse(CopiedVariableReference.CachedGuid == SelfGuid, TEXT("Expected Guid to be left as authored while data owned by the referenced asset is mid-serialization"));
		}

		// Nothing is mid-serialization: the reference still gets repaired
		{
			FAnimNextVariableReference CopiedVariableReference = StaleReference;

			AddExpectedMessage(TEXT("Out-of-date variable reference"), ELogVerbosity::Warning);
			PostSerializeWhileLoading(CopiedVariableReference, nullptr);

			AddErrorIfFalse(CopiedVariableReference.GetName() == RenamedSelfVarName, TEXT("Expected Name to be repaired when no object is mid-serialization"));
			AddErrorIfFalse(CopiedVariableReference.CachedGuid == SelfGuid, TEXT("Expected Guid to be consistent after repair"));
		}

		// A referencer outside the referenced asset is mid-serialization: that is the cross-asset load the fixup exists for, so the guard must not cover it
		{
			FAnimNextVariableReference CopiedVariableReference = StaleReference;

			AddExpectedMessage(TEXT("Out-of-date variable reference"), ELogVerbosity::Warning);
			PostSerializeWhileLoading(CopiedVariableReference, UnrelatedHolder);

			AddErrorIfFalse(CopiedVariableReference.GetName() == RenamedSelfVarName, TEXT("Expected Name to be repaired while an unrelated object is mid-serialization"));
		}

		// Struct-sourced references have no asset to be mid-load, so they are validated regardless
		{
			UScriptStruct* TestStruct = FUAFVariableReferenceTestStruct::StaticStruct();
			FAnimNextVariableReference StructReference = FAnimNextVariableReference::FromName(BoolName, CastChecked<UObject>(TestStruct));
			// Force CachedGuid to non-existing one
			StructReference.CachedGuid = FGuid(1, 1, 1, 1);

			AddExpectedMessage(TEXT("Out-of-date variable reference"), ELogVerbosity::Warning);
			PostSerializeWhileLoading(StructReference, TestStruct);

			AddErrorIfFalse(StructReference.GetName() == RenamedBoolName, TEXT("Expected a struct-sourced reference to be validated while its struct is mid-serialization"));
		}
	}

	return true;
}

}

#endif // WITH_DEV_AUTOMATION_TESTS

