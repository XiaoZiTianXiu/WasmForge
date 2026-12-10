// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigVMCore/RigVMNativized.h"
#include "Engine/UserDefinedEnum.h"
#include "RigVMModule.h"
#include "RigVMPropertyUtils.h"
#include "RigVMTypeUtils.h"
#include "StructUtils/UserDefinedStruct.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigVMNativized)

namespace UE::RigVM::Private
{
	// Resolving by asset path is what makes the layout checks work outside the editor. The canonical
	// type name only resolves through UserDefinedTypeFromCPPType, whose asset registry scan is entirely
	// editor only, so relying on it alone left every cooked rig that touches a user defined type
	// failing validation and running bytecode. It stays as a fallback because it is keyed on the
	// struct's GUID rather than its location, so it still answers after the asset is renamed or moved.
	// Neither route loads: validation can run off the game thread, and the rig asset already holds a
	// hard reference to the type, so anything worth validating against is loaded before we get here.
	static UObject* ResolveUserDefinedType(const TCHAR* InAssetPath, const TCHAR* InCanonicalTypeName)
	{
		if (UObject* Object = FSoftObjectPath(InAssetPath).ResolveObject())
		{
			return Object;
		}

		FString CanonicalTypeName(InCanonicalTypeName);
		return RigVMTypeUtils::ObjectFromCPPType(CanonicalTypeName);
	}

	static int32 GetEnumUnderlyingTypeSize(UEnum::EUnderlyingType InUnderlyingType)
	{
		switch (InUnderlyingType)
		{
		case UEnum::EUnderlyingType::int8:
		case UEnum::EUnderlyingType::uint8:
			return 1;
		case UEnum::EUnderlyingType::int16:
		case UEnum::EUnderlyingType::uint16:
			return 2;
		case UEnum::EUnderlyingType::int32:
		case UEnum::EUnderlyingType::uint32:
			return 4;
		case UEnum::EUnderlyingType::int64:
		case UEnum::EUnderlyingType::uint64:
			return 8;
		}

		// Unreachable, and matches the uint8 the generator assumes for the same unlisted case.
		return 1;
	}
}

FRigVMNativizedContext::FRigVMNativizedContext(FRigVMExtendedExecuteContext& InExecuteContext, FRigVMExecuteContext& InPublicContext)
: ExecuteContext(InExecuteContext)
, PublicContextBase(InPublicContext)
{
}

URigVMNativized::URigVMNativized()
	: URigVM()
{
}

URigVMNativized::~URigVMNativized()
{
}

UClass* URigVMNativized::FindClassForHash(uint32 InVMHash)
{
	if (UClass** ClassPtr = GetNativizedClassMap().Find(InVMHash))
	{
		return *ClassPtr;
	}

	return nullptr;
}

void URigVMNativized::RegisterClassForHash(uint32 InVMHash, UClass* InClass)
{
	GetNativizedClassMap().FindOrAdd(InVMHash, InClass);
}

void URigVMNativized::SetLocalizedRegistryFromStringDeferred(const FString& InData)
{
	PendingLocalizedRegistry = InData;
}

void URigVMNativized::ApplyPendingLocalizedRegistry()
{
	if (PendingLocalizedRegistry.IsEmpty())
	{
		return;
	}

	// Clear before reading so a registry that cannot be resolved is not retried on every instance.
	FString Data;
	Swap(Data, PendingLocalizedRegistry);
	SetLocalizedRegistryFromString(Data);
}

bool URigVMNativized::ValidateUserDefinedStructLayout(const TCHAR* InAssetPath, const TCHAR* InCanonicalTypeName, int32 InSize, int32 InAlignment, TConstArrayView<FRigVMNativizedStructField> InFields)
{
	const UScriptStruct* Struct = Cast<UScriptStruct>(UE::RigVM::Private::ResolveUserDefinedType(InAssetPath, InCanonicalTypeName));
	if (Struct == nullptr)
	{
		UE_LOGF(LogRigVM, Warning, "Nativized code stands in for user defined struct '%ls', which cannot be resolved. Running the bytecode VM instead.", InAssetPath);
		return false;
	}

	// Only reachable through the canonical name fallback, which can name a native struct: the asset is
	// a UUserDefinedStruct, so a native result means every comparison below would be against ourselves.
	if (!ensureMsgf(Struct->IsA<UUserDefinedStruct>(),
		TEXT("'%s' resolved to '%s', which is not a user defined struct. The generated type name collides with the canonical name, so the layout check would pass trivially."),
		InCanonicalTypeName, *Struct->GetPathName()))
	{
		return false;
	}

	if (Struct->GetStructureSize() != InSize || Struct->GetMinAlignment() != InAlignment)
	{
		UE_LOGF(LogRigVM, Warning, "User defined struct '%ls' is now %d bytes aligned to %d, but the nativized struct is %d aligned to %d. Regenerate the nativized code.",
			*Struct->GetPathName(), Struct->GetStructureSize(), Struct->GetMinAlignment(), InSize, InAlignment);
		return false;
	}

	int32 NumProperties = 0;
	for (TFieldIterator<const FProperty> FieldIt(Struct); FieldIt; ++FieldIt)
	{
		NumProperties++;
	}
	if (NumProperties != InFields.Num())
	{
		UE_LOGF(LogRigVM, Warning, "User defined struct '%ls' now has %d fields, but the nativized struct has %d. Regenerate the nativized code.",
			*Struct->GetPathName(), NumProperties, InFields.Num());
		return false;
	}

	for (const FRigVMNativizedStructField& Field : InFields)
	{
		const FProperty* Property = Struct->FindPropertyByName(FName(Field.Name));
		if (Property == nullptr)
		{
			UE_LOGF(LogRigVM, Warning, "User defined struct '%ls' no longer has a field named '%ls'. Regenerate the nativized code.",
				*Struct->GetPathName(), Field.Name);
			return false;
		}

		if (Property->GetOffset_ForInternal() != Field.Offset)
		{
			UE_LOGF(LogRigVM, Warning, "Field '%ls' of user defined struct '%ls' moved from offset %d to %d. Regenerate the nativized code.",
				Field.Name, *Struct->GetPathName(), Field.Offset, Property->GetOffset_ForInternal());
			return false;
		}

		// Swapping a field for another type of the same width keeps every check above happy, and the
		// VM hash does not move either: it covers the memory property's own type, never a user defined
		// struct's fields. Nativized code would then read the bytes as the type it was generated for.
		FName PropertyType = NAME_None;
		UObject* PropertyTypeObject = nullptr;
		RigVMPropertyUtils::GetTypeFromProperty(Property, PropertyType, PropertyTypeObject);
		if (PropertyType != FName(Field.Type))
		{
			UE_LOGF(LogRigVM, Warning, "Field '%ls' of user defined struct '%ls' changed type from '%ls' to '%ls'. Regenerate the nativized code.",
				Field.Name, *Struct->GetPathName(), Field.Type, *PropertyType.ToString());
			return false;
		}
	}

	return true;
}

bool URigVMNativized::ValidateUserDefinedEnumLayout(const TCHAR* InAssetPath, const TCHAR* InCanonicalTypeName, int32 InSize, TConstArrayView<FRigVMNativizedEnumEnumerator> InEnumerators)
{
	const UEnum* Enum = Cast<UEnum>(UE::RigVM::Private::ResolveUserDefinedType(InAssetPath, InCanonicalTypeName));
	if (Enum == nullptr)
	{
		UE_LOGF(LogRigVM, Warning, "Nativized code stands in for user defined enum '%ls', which cannot be resolved. Running the bytecode VM instead.", InAssetPath);
		return false;
	}

	// Only reachable through the canonical name fallback, which can name a native enum: the asset is
	// a UUserDefinedEnum, so a native result means every comparison below would be against ourselves.
	if (!ensureMsgf(Enum->IsA<UUserDefinedEnum>(),
		TEXT("'%s' resolved to '%s', which is not a user defined enum. The generated type name collides with the canonical name, so the layout check would pass trivially."),
		InCanonicalTypeName, *Enum->GetPathName()))
	{
		return false;
	}

	const int32 UnderlyingSize = UE::RigVM::Private::GetEnumUnderlyingTypeSize(Enum->GetUnderlyingType());
	if (UnderlyingSize != InSize)
	{
		UE_LOGF(LogRigVM, Warning, "User defined enum '%ls' is now %d bytes, but the nativized enum is %d. Regenerate the nativized code.",
			*Enum->GetPathName(), UnderlyingSize, InSize);
		return false;
	}

	// The generator omits the trailing _MAX the asset always carries, so the asset's enumerators have
	// to be filtered the same way before the two line up by index.
	TArray<int32, TInlineAllocator<16>> AuthoredIndices;
	for (int32 Index = 0; Index < Enum->NumEnums(); Index++)
	{
		if (!Enum->GetNameStringByIndex(Index).EndsWith(TEXT("_MAX"), ESearchCase::CaseSensitive))
		{
			AuthoredIndices.Add(Index);
		}
	}

	if (AuthoredIndices.Num() != InEnumerators.Num())
	{
		UE_LOGF(LogRigVM, Warning, "User defined enum '%ls' now has %d enumerators, but the nativized enum has %d. Regenerate the nativized code.",
			*Enum->GetPathName(), AuthoredIndices.Num(), InEnumerators.Num());
		return false;
	}

	for (int32 Index = 0; Index < InEnumerators.Num(); Index++)
	{
		const FRigVMNativizedEnumEnumerator& Enumerator = InEnumerators[Index];
		const int32 AuthoredIndex = AuthoredIndices[Index];

		const FString Name = Enum->GetNameStringByIndex(AuthoredIndex);
		if (Name != Enumerator.Name)
		{
			UE_LOGF(LogRigVM, Warning, "Enumerator %d of user defined enum '%ls' is now '%ls', but the nativized enum calls it '%ls'. Regenerate the nativized code.",
				Index, *Enum->GetPathName(), *Name, Enumerator.Name);
			return false;
		}

		const int64 Value = Enum->GetValueByIndex(AuthoredIndex);
		if (Value != Enumerator.Value)
		{
			UE_LOGF(LogRigVM, Warning, "Enumerator '%ls' of user defined enum '%ls' moved from value %lld to %lld. Regenerate the nativized code.",
				Enumerator.Name, *Enum->GetPathName(), Enumerator.Value, Value);
			return false;
		}
	}

	return true;
}

TMap<uint32, UClass*>& URigVMNativized::GetNativizedClassMap()
{
	static TMap<uint32, UClass*> Lookup;
	return Lookup;
}

void URigVMNativized::Serialize(FArchive& Ar)
{
	UObject::Serialize(Ar);
}

void URigVMNativized::Reset(FRigVMExtendedExecuteContext& Context)
{
	// don't call super on purpose
	ByteCodeStorage.Reset();
}

bool URigVMNativized::Initialize(FRigVMExtendedExecuteContext& Context)
{
	// nothing to do here 
	return true;
}

ERigVMExecuteResult URigVMNativized::ExecuteVM(FRigVMExtendedExecuteContext& Context, const FName& InEntryName)
{
	// to be implemented by the generated code
	return ERigVMExecuteResult::Failed;
}

const FRigVMInstructionArray& URigVMNativized::GetInstructions()
{
	if(URigVM* SourceVM = GetSourceVM())
	{
		return SourceVM->GetInstructions();
	}
	static const FRigVMInstructionArray EmptyInstructions;
	return EmptyInstructions;
}

const FRigVMByteCode& URigVMNativized::GetByteCode() const
{
	if(const URigVM* SourceVM = GetSourceVM())
	{
		return SourceVM->GetByteCode();
	}
	return Super::GetByteCode();
}

const TArray<const FRigVMFunction*>& URigVMNativized::GetFunctions() const
{
	if(const URigVM* SourceVM = GetSourceVM())
	{
		return SourceVM->GetFunctions();
	}
	return Super::GetFunctions();
}

const TArray<FName>& URigVMNativized::GetFunctionNames() const
{
	if(const URigVM* SourceVM = GetSourceVM())
	{
		return SourceVM->GetFunctionNames();
	}
	return Super::GetFunctionNames();
}

const TArray<const FRigVMDispatchFactory*>& URigVMNativized::GetFactories() const
{
	if(const URigVM* SourceVM = GetSourceVM())
	{
		return SourceVM->GetFactories();
	}
	return Super::GetFactories();
}

URigVM* URigVMNativized::GetSourceVM() const
{
#if WITH_EDITOR
	if (WeakSourceVM.IsValid())
	{
		return WeakSourceVM.Get();
	}
#endif
	return nullptr;
}

#if WITH_EDITOR

void URigVMNativized::SetSourceVM(URigVM* InSourceVM)
{
	WeakSourceVM = InSourceVM;
}

void URigVMNativized::FDefaultValueImportErrorPipe::Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const class FName& Category)
{
	if (Verbosity == ELogVerbosity::Error || Verbosity == ELogVerbosity::Warning)
	{
		UE_LOGF(LogRigVM, Error, "%ls: Error Importing Default Value: %ls", *Owner, V);
		NumErrors++;
	}
}

#endif
