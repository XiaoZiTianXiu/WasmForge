// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UObject/DynamicDelegatePayload.h"

#if UE_USE_DYNAMIC_DELEGATE_PAYLOADS

#include "Misc/ScopeExit.h"
#include "Serialization/ArchiveUObjectFromStructuredArchive.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/StructuredArchiveAdapters.h"
#include "UObject/AnsiStrProperty.h"
#include "UObject/Class.h"
#include "UObject/EnumProperty.h"
#include "UObject/FieldPathProperty.h"
#include "UObject/Package.h"
#include "UObject/PropertyOptional.h"
#include "UObject/PropertyTag.h"
#include "UObject/PropertyTypeToFName.h"
#include "UObject/ScriptDelegates.h"
#include "UObject/StrProperty.h"
#include "UObject/TextProperty.h"
#include "UObject/UnrealType.h"
#include "UObject/Utf8StrProperty.h"

namespace UE::Core::Private
{
	FArchive& operator<<(FArchive& Ar, FDelegatePayloadFieldDesc& Desc)
	{
		return Ar << Desc.FieldName << Desc.PropertyTypeName << Desc.ExtendedTypeName << Desc.InnerFields;
	}
}

namespace UE::CoreUObject::Private
{
	FDynamicDelegatePropertyPayload::FDynamicDelegatePropertyPayload(UE::Core::Private::FDelegatePayloadSchema&& InSchema, UScriptStruct* InStruct, void* InData)
		: Schema(MoveTemp(InSchema))
		, Struct(InStruct)
		, Data((uint8*)InData)
	{
	}

	FDynamicDelegatePropertyPayload::~FDynamicDelegatePropertyPayload()
	{
		if (Data)
		{
			checkSlow(Struct);
			Struct->DestroyStruct(Data);
			FMemory::Free(Data);
		}
	}

	void FDynamicDelegatePropertyPayload::AddReferencedObjects(FReferenceCollector& Collector)
	{
		Collector.AddReferencedObject(Struct);
		if (Struct && Data)
		{
			// Report hard object references stored in the payload data buffer so the GC
			// does not collect objects that are referenced by payload FObjectProperty values.
			// TPropertyValueIterator recurses into nested structs and container elements.
			for (TPropertyValueIterator<FObjectProperty> It(Struct, Data); It; ++It)
			{
				TObjectPtr<UObject>& ObjRef = *reinterpret_cast<TObjectPtr<UObject>*>(const_cast<void*>(It->Value));
				Collector.AddReferencedObject(ObjRef);
			}
			// FInterfaceProperty stores a FScriptInterface whose ObjectPointer is a hard reference.
			for (TPropertyValueIterator<FInterfaceProperty> It(Struct, Data); It; ++It)
			{
				FScriptInterface& Interface = *reinterpret_cast<FScriptInterface*>(const_cast<void*>(It->Value));
				Collector.AddReferencedObject(Interface.GetObjectRef());
			}
		}
	}

	FString FDynamicDelegatePropertyPayload::GetReferencerName() const
	{
		return TEXT("FDynamicDelegatePropertyPayload");
	}

	// Copies a value from a source property to a destination property, converting if the types differ.
	static void CopyOrConvertPropertyValue(FProperty* DstProp, uint8* DstData, FProperty* SrcProp, const uint8* SrcData)
	{
		if (DstProp->GetClass() == SrcProp->GetClass())
		{
			// Same property class (e.g. both FWeakObjectProperty) — layout is identical, direct copy.
			// We check the FFieldClass rather than SameType() because SameType() also compares
			// inner metadata like PropertyClass, which may differ between the captured type and
			// the function parameter type (e.g. TWeakObjectPtr<UObject> vs TWeakObjectPtr<UDerivedClass>).
			DstProp->CopySingleValue(DstData + DstProp->GetOffset_ForInternal(), SrcData + SrcProp->GetOffset_ForInternal());
		}
		else if (CastField<FWeakObjectProperty>(SrcProp) != nullptr)
		{
			// FWeakObjectPtr -> FObjectPtr/UObject*: resolve the weak reference.
			// The capture may have been GC'd; nullptr is passed through and the bound function is
			// responsible for handling a null object argument.
			FWeakObjectPtr WeakPtr;
			SrcProp->CopySingleValue(&WeakPtr, SrcData + SrcProp->GetOffset_ForInternal());
			UObject* Resolved = WeakPtr.Get();
			FObjectProperty* DstObjProp = CastFieldChecked<FObjectProperty>(DstProp);
			DstObjProp->SetObjectPropertyValue(DstData + DstObjProp->GetOffset_ForInternal(), Resolved);
		}
		else
		{
			checkf(false, TEXT("Unsupported property conversion from %s to %s"), *SrcProp->GetClass()->GetName(), *DstProp->GetClass()->GetName());
		}
	}

	// Last-chance bridge for same-name / different-FFieldClass payload fields during migration.
	// Serializes the saved value through the source property's SerializeItem into a temp buffer,
	// then hands those bytes to the destination property's ConvertFromType — the same path that
	// CoreUObject's tagged-property loader uses for runtime type promotion (FString->FName,
	// integer widening, struct upgrades registered by CoreRedirects, etc.).  Returns true when
	// the destination accepted the value (Converted or Serialized); on any other result the
	// destination's container is left untouched so the migration loop keeps its default-init.
	static bool TryConvertPropertyValueViaTag(FProperty* DstProp, uint8* DstContainer, FProperty* SrcProp, const uint8* SrcContainer)
	{
		uint8* SrcValue = const_cast<uint8*>(SrcContainer) + SrcProp->GetOffset_ForInternal();

		TArray<uint8, TInlineAllocator<64>> Buffer;
		{
			TMemoryWriterBase<TInlineAllocator<64>> Writer(Buffer);
			FStructuredArchiveFromArchive StructuredWriter(Writer);
			SrcProp->SerializeItem(StructuredWriter.GetSlot(), SrcValue);
		}

		FMemoryReaderView Reader(MakeMemoryView(Buffer));
		FStructuredArchiveFromArchive StructuredReader(Reader);

		FPropertyTag SourceTag(SrcProp, 0, SrcValue);

		const EConvertFromTypeResult Result = DstProp->ConvertFromType(SourceTag, StructuredReader.GetSlot(), DstContainer, nullptr, nullptr);
		return Result == EConvertFromTypeResult::Converted || Result == EConvertFromTypeResult::Serialized;
	}

	void FDynamicDelegatePropertyPayload::ProcessEvent(FWeakObjectPtr ObjectPtr, UFunction* Function, void* Parameters) const
	{
		checkSlow(Struct);
		checkSlow(Data);

		int32 NumPayloadFields = Schema.Fields.Num();

		// Count non-payload parameters (the ones passed by the caller in Parameters)
		int32 TotalParams = 0;
		for (TFieldIterator<FProperty> It(Function); It; ++It)
		{
			if (!It->HasAnyPropertyFlags(CPF_ReturnParm))
			{
				++TotalParams;
			}
		}
		int32 NumCallerParams = TotalParams - NumPayloadFields;

		// Allocate a new parameters block for the full function signature on the heap;
		// ParmsSize is not bounded so stack allocation risks overflow for large structs.
		uint8* NewParameters = (uint8*)FMemory::Malloc(Function->ParmsSize, Function->GetMinAlignment());
		Function->InitializeStruct(NewParameters);

		// Walk the function's properties once, copying caller params from Parameters
		// and payload params from the payload struct data.
		int32 ParamIndex = 0;
		FProperty* PayloadProp = Struct->PropertyLink;
		for (TFieldIterator<FProperty> It(Function); It; ++It)
		{
			if (It->HasAnyPropertyFlags(CPF_ReturnParm))
			{
				continue;
			}
			if (ParamIndex < NumCallerParams)
			{
				// Caller-provided parameter — same type, direct copy.
				// Using It->GetOffset_ForInternal() as the source offset into the caller's Parameters
				// buffer is valid because UHT generates Execute stubs whose parameter struct layout
				// is computed by the same StaticLink rules as the UFunction, so the caller's prefix
				// offsets are identical to the UFunction's.
				It->CopySingleValue(NewParameters + It->GetOffset_ForInternal(), (uint8*)Parameters + It->GetOffset_ForInternal());
			}
			else
			{
				// Payload parameter — may need conversion if captured type differs from function type
				check(PayloadProp);
				CopyOrConvertPropertyValue(*It, NewParameters, PayloadProp, Data);
				PayloadProp = PayloadProp->PropertyLinkNext;
			}
			++ParamIndex;
		}

		// ObjectPtr is guaranteed non-null here: TScriptDelegate::ProcessDelegate validates the bound
		// object via Object.IsValid() + checkf before calling Payload->ProcessEvent.
		ObjectPtr.Get()->ProcessEvent(Function, NewParameters);

		// Copy out-parameters back to propagate mutations to the caller's Parameters block.
		ParamIndex = 0;
		for (TFieldIterator<FProperty> It(Function); It; ++It)
		{
			if (It->HasAnyPropertyFlags(CPF_ReturnParm))
			{
				continue;
			}
			if (ParamIndex >= NumCallerParams)
			{
				break;
			}
			if (It->HasAnyPropertyFlags(CPF_OutParm))
			{
				It->CopySingleValue((uint8*)Parameters + It->GetOffset_ForInternal(), NewParameters + It->GetOffset_ForInternal());
			}
			++ParamIndex;
		}

		Function->DestroyStruct(NewParameters);
		FMemory::Free(NewParameters);
	}

	const UE::Core::Private::FDelegatePayloadSchema& FDynamicDelegatePropertyPayload::GetSchema() const
	{
		return Schema;
	}

	// ---- Helper functions ----

	static UE::Core::Private::FDelegatePayloadFieldDesc MakeFieldDescFromProperty(const FProperty* Prop)
	{
		UE::Core::Private::FDelegatePayloadFieldDesc Result;
		Result.FieldName = Prop->GetFName();
		Result.PropertyTypeName = Prop->GetClass()->GetFName();

		if (const FByteProperty* ByteProp = CastField<FByteProperty>(Prop))
		{
			if (ByteProp->Enum)
			{
				Result.ExtendedTypeName = *ByteProp->Enum->GetPathName();
			}
		}
		else if (const FStructProperty* StructProp = CastField<FStructProperty>(Prop))
		{
			Result.ExtendedTypeName = *StructProp->Struct->GetPathName();
		}
		else if (const FClassProperty* ClassProp = CastField<FClassProperty>(Prop))
		{
			// FClassProperty (TSubclassOf<UFoo>) has PropertyClass invariably UClass and a separate
			// MetaClass identifying the bound subclass restriction.  We capture only MetaClass here
			// because PropertyClass is implicit; the rebuild side reinstates PropertyClass = UClass.
			if (ClassProp->MetaClass)
			{
				Result.ExtendedTypeName = *ClassProp->MetaClass->GetPathName();
			}
		}
		else if (const FSoftClassProperty* SoftClassProp = CastField<FSoftClassProperty>(Prop))
		{
			// FSoftClassProperty (TSoftClassPtr<UFoo>) has the same shape as FClassProperty:
			// PropertyClass invariably UClass, MetaClass identifies the bound subclass restriction.
			if (SoftClassProp->MetaClass)
			{
				Result.ExtendedTypeName = *SoftClassProp->MetaClass->GetPathName();
			}
		}
		else if (const FObjectPropertyBase* ObjProp = CastField<FObjectPropertyBase>(Prop))
		{
			// Covers FObjectProperty, FSoftObjectProperty, FWeakObjectProperty, FLazyObjectProperty
			// — all use PropertyClass for the referent class with no MetaClass.
			Result.ExtendedTypeName = *ObjProp->PropertyClass->GetPathName();
		}
		else if (const FInterfaceProperty* InterfaceProp = CastField<FInterfaceProperty>(Prop))
		{
			Result.ExtendedTypeName = *InterfaceProp->InterfaceClass->GetPathName();
		}
		else if (const FEnumProperty* EnumProp = CastField<FEnumProperty>(Prop))
		{
			Result.ExtendedTypeName = *EnumProp->GetEnum()->GetPathName();
		}
		else if (const FArrayProperty* ArrayProp = CastField<FArrayProperty>(Prop))
		{
			Result.InnerFields.Add(MakeFieldDescFromProperty(ArrayProp->Inner));
		}
		else if (const FSetProperty* SetProp = CastField<FSetProperty>(Prop))
		{
			Result.InnerFields.Add(MakeFieldDescFromProperty(SetProp->ElementProp));
		}
		else if (const FMapProperty* MapProp = CastField<FMapProperty>(Prop))
		{
			Result.InnerFields.Add(MakeFieldDescFromProperty(MapProp->KeyProp));
			Result.InnerFields.Add(MakeFieldDescFromProperty(MapProp->ValueProp));
		}
		else if (const FOptionalProperty* OptProp = CastField<FOptionalProperty>(Prop))
		{
			Result.InnerFields.Add(MakeFieldDescFromProperty(OptProp->GetValueProperty()));
		}

		return Result;
	}

	// Recursive equality on FDelegatePayloadFieldDesc — top-level type identity plus inner-field
	// match for containers (TArray/TSet/TMap/TOptional).  Used by the migration compatibility check
	// to compare the loaded function's prefix against the delegate signature.
	static bool FieldDescsEqual(const UE::Core::Private::FDelegatePayloadFieldDesc& Lhs, const UE::Core::Private::FDelegatePayloadFieldDesc& Rhs)
	{
		if (Lhs.FieldName != Rhs.FieldName)
		{
			return false;
		}
		if (Lhs.PropertyTypeName != Rhs.PropertyTypeName)
		{
			return false;
		}
		if (Lhs.ExtendedTypeName != Rhs.ExtendedTypeName)
		{
			return false;
		}
		if (Lhs.InnerFields.Num() != Rhs.InnerFields.Num())
		{
			return false;
		}
		for (int32 Index = 0; Index < Lhs.InnerFields.Num(); ++Index)
		{
			if (!FieldDescsEqual(Lhs.InnerFields[Index], Rhs.InnerFields[Index]))
			{
				return false;
			}
		}
		return true;
	}

	UE::Core::Private::FDelegatePayloadSchema BuildSchemaFromUFunction(const UFunction* Function)
	{
		UE::Core::Private::FDelegatePayloadSchema Result;
		for (TFieldIterator<FProperty> It(Function); It; ++It)
		{
			if (!It->HasAnyPropertyFlags(CPF_ReturnParm))
			{
				Result.Fields.Add(MakeFieldDescFromProperty(*It));
			}
		}
		return Result;
	}

	FProperty* CreatePropertyFromFieldDesc(FFieldVariant InOuter, const UE::Core::Private::FDelegatePayloadFieldDesc& Desc)
	{
		const FName PropName = Desc.FieldName;
		const FName TypeName = Desc.PropertyTypeName;

		if (TypeName == NAME_BoolProperty)
		{
			return new FBoolProperty(InOuter, PropName);
		}
		else if (TypeName == NAME_ByteProperty)
		{
			UEnum* Enum = nullptr;
			if (Desc.ExtendedTypeName != NAME_None)
			{
				Enum = FindObject<UEnum>(nullptr, *Desc.ExtendedTypeName.ToString());
				checkf(Enum, TEXT("Failed to find UEnum '%s' for ByteProperty payload field '%s'"), *Desc.ExtendedTypeName.ToString(), *PropName.ToString());
			}
			FByteProperty* Result = new FByteProperty(InOuter, PropName);
			Result->Enum = Enum;
			return Result;
		}
		else if (TypeName == NAME_Int8Property)
		{
			return new FInt8Property(InOuter, PropName);
		}
		else if (TypeName == NAME_Int16Property)
		{
			return new FInt16Property(InOuter, PropName);
		}
		else if (TypeName == NAME_IntProperty)
		{
			return new FIntProperty(InOuter, PropName);
		}
		else if (TypeName == NAME_Int64Property)
		{
			return new FInt64Property(InOuter, PropName);
		}
		else if (TypeName == NAME_UInt16Property)
		{
			return new FUInt16Property(InOuter, PropName);
		}
		else if (TypeName == NAME_UInt32Property)
		{
			return new FUInt32Property(InOuter, PropName);
		}
		else if (TypeName == NAME_UInt64Property)
		{
			return new FUInt64Property(InOuter, PropName);
		}
		else if (TypeName == NAME_FloatProperty)
		{
			return new FFloatProperty(InOuter, PropName);
		}
		else if (TypeName == NAME_DoubleProperty)
		{
			return new FDoubleProperty(InOuter, PropName);
		}
		else if (TypeName == NAME_NameProperty)
		{
			return new FNameProperty(InOuter, PropName);
		}
		else if (TypeName == NAME_StrProperty)
		{
			return new FStrProperty(InOuter, PropName);
		}
		else if (TypeName == NAME_TextProperty)
		{
			return new FTextProperty(InOuter, PropName);
		}
		else if (TypeName == NAME_Utf8StrProperty)
		{
			return new FUtf8StrProperty(InOuter, PropName);
		}
		else if (TypeName == NAME_AnsiStrProperty)
		{
			return new FAnsiStrProperty(InOuter, PropName);
		}
		else if (TypeName == NAME_StructProperty)
		{
			checkf(Desc.ExtendedTypeName != NAME_None, TEXT("FStructProperty requires an ExtendedTypeName identifying the struct type"));
			UScriptStruct* Struct = FindObject<UScriptStruct>(nullptr, *Desc.ExtendedTypeName.ToString());
			checkf(Struct, TEXT("Failed to find UScriptStruct '%s' for StructProperty payload field '%s'"), *Desc.ExtendedTypeName.ToString(), *PropName.ToString());
			FStructProperty* Result = new FStructProperty(InOuter, PropName);
			Result->Struct = Struct;
			return Result;
		}
		else if (TypeName == NAME_ObjectProperty)
		{
			checkf(Desc.ExtendedTypeName != NAME_None, TEXT("FObjectProperty requires an ExtendedTypeName identifying the property class"));
			UClass* Class = FindObject<UClass>(nullptr, *Desc.ExtendedTypeName.ToString());
			checkf(Class, TEXT("Failed to find '%s' for %s payload field '%s'"), *Desc.ExtendedTypeName.ToString(), *TypeName.ToString(), *PropName.ToString());
			FObjectProperty* Result = new FObjectProperty(InOuter, PropName);
			Result->PropertyClass = Class;
			return Result;
		}
		else if (TypeName == NAME_ClassProperty)
		{
			// FClassProperty's PropertyClass is invariably UClass; ExtendedTypeName carries MetaClass
			// (the bound subclass restriction).  MetaClass may be absent for unbounded TSubclassOf.
			FClassProperty* Result = new FClassProperty(InOuter, PropName);
			Result->PropertyClass = UClass::StaticClass();
			if (Desc.ExtendedTypeName != NAME_None)
			{
				UClass* MetaClass = FindObject<UClass>(nullptr, *Desc.ExtendedTypeName.ToString());
				checkf(MetaClass, TEXT("Failed to find MetaClass '%s' for ClassProperty payload field '%s'"), *Desc.ExtendedTypeName.ToString(), *PropName.ToString());
				Result->MetaClass = MetaClass;
			}
			return Result;
		}
		else if (TypeName == NAME_SoftObjectProperty)
		{
			checkf(Desc.ExtendedTypeName != NAME_None, TEXT("FSoftObjectProperty requires an ExtendedTypeName identifying the property class"));
			UClass* Class = FindObject<UClass>(nullptr, *Desc.ExtendedTypeName.ToString());
			checkf(Class, TEXT("Failed to find '%s' for %s payload field '%s'"), *Desc.ExtendedTypeName.ToString(), *TypeName.ToString(), *PropName.ToString());
			FSoftObjectProperty* Result = new FSoftObjectProperty(InOuter, PropName);
			Result->PropertyClass = Class;
			return Result;
		}
		else if (TypeName == NAME_SoftClassProperty)
		{
			// FSoftClassProperty's PropertyClass is invariably UClass; ExtendedTypeName carries MetaClass
			// (the bound subclass restriction).  MetaClass may be absent for unbounded TSoftClassPtr.
			FSoftClassProperty* Result = new FSoftClassProperty(InOuter, PropName);
			Result->PropertyClass = UClass::StaticClass();
			if (Desc.ExtendedTypeName != NAME_None)
			{
				UClass* MetaClass = FindObject<UClass>(nullptr, *Desc.ExtendedTypeName.ToString());
				checkf(MetaClass, TEXT("Failed to find MetaClass '%s' for SoftClassProperty payload field '%s'"), *Desc.ExtendedTypeName.ToString(), *PropName.ToString());
				Result->MetaClass = MetaClass;
			}
			return Result;
		}
		else if (TypeName == NAME_WeakObjectProperty)
		{
			checkf(Desc.ExtendedTypeName != NAME_None, TEXT("FWeakObjectProperty requires an ExtendedTypeName identifying the property class"));
			UClass* Class = FindObject<UClass>(nullptr, *Desc.ExtendedTypeName.ToString());
			checkf(Class, TEXT("Failed to find '%s' for %s payload field '%s'"), *Desc.ExtendedTypeName.ToString(), *TypeName.ToString(), *PropName.ToString());
			FWeakObjectProperty* Result = new FWeakObjectProperty(InOuter, PropName);
			Result->PropertyClass = Class;
			return Result;
		}
		else if (TypeName == NAME_LazyObjectProperty)
		{
			checkf(Desc.ExtendedTypeName != NAME_None, TEXT("FLazyObjectProperty requires an ExtendedTypeName identifying the property class"));
			UClass* Class = FindObject<UClass>(nullptr, *Desc.ExtendedTypeName.ToString());
			checkf(Class, TEXT("Failed to find '%s' for %s payload field '%s'"), *Desc.ExtendedTypeName.ToString(), *TypeName.ToString(), *PropName.ToString());
			FLazyObjectProperty* Result = new FLazyObjectProperty(InOuter, PropName);
			Result->PropertyClass = Class;
			return Result;
		}
		else if (TypeName == NAME_InterfaceProperty)
		{
			checkf(Desc.ExtendedTypeName != NAME_None, TEXT("FInterfaceProperty requires an ExtendedTypeName identifying the interface class"));
			UClass* Class = FindObject<UClass>(nullptr, *Desc.ExtendedTypeName.ToString());
			checkf(Class, TEXT("Failed to find '%s' for %s payload field '%s'"), *Desc.ExtendedTypeName.ToString(), *TypeName.ToString(), *PropName.ToString());
			FInterfaceProperty* Result = new FInterfaceProperty(InOuter, PropName);
			Result->InterfaceClass = Class;
			return Result;
		}
		else if (TypeName == NAME_DelegateProperty)
		{
			return new FDelegateProperty(InOuter, PropName);
		}
		else if (TypeName == NAME_MulticastInlineDelegateProperty)
		{
			return new FMulticastInlineDelegateProperty(InOuter, PropName);
		}
		else if (TypeName == NAME_MulticastSparseDelegateProperty)
		{
			return new FMulticastSparseDelegateProperty(InOuter, PropName);
		}
		else if (TypeName == NAME_EnumProperty)
		{
			checkf(Desc.ExtendedTypeName != NAME_None, TEXT("FEnumProperty requires an ExtendedTypeName identifying the enum type"));
			UEnum* Enum = FindObject<UEnum>(nullptr, *Desc.ExtendedTypeName.ToString());
			checkf(Enum, TEXT("Failed to find UEnum '%s' for EnumProperty payload field '%s'"), *Desc.ExtendedTypeName.ToString(), *PropName.ToString());
			FEnumProperty* Result = new FEnumProperty(InOuter, PropName);
			Result->SetEnum(Enum);

			// Create the underlying numeric property based on the enum's underlying type
			static FName NAME_UnderlyingType = "UnderlyingType";
			FNumericProperty* UnderlyingProp = nullptr;
			switch (Enum->GetUnderlyingType())
			{
				case UEnum::EUnderlyingType::uint8:  UnderlyingProp = new FByteProperty  (Result, NAME_UnderlyingType); break;
				case UEnum::EUnderlyingType::uint16: UnderlyingProp = new FUInt16Property(Result, NAME_UnderlyingType); break;
				case UEnum::EUnderlyingType::uint32: UnderlyingProp = new FUInt32Property(Result, NAME_UnderlyingType); break;
				case UEnum::EUnderlyingType::uint64: UnderlyingProp = new FUInt64Property(Result, NAME_UnderlyingType); break;
				case UEnum::EUnderlyingType::int8:   UnderlyingProp = new FInt8Property  (Result, NAME_UnderlyingType); break;
				case UEnum::EUnderlyingType::int16:  UnderlyingProp = new FInt16Property (Result, NAME_UnderlyingType); break;
				case UEnum::EUnderlyingType::int32:  UnderlyingProp = new FIntProperty   (Result, NAME_UnderlyingType); break;
				case UEnum::EUnderlyingType::int64:  UnderlyingProp = new FInt64Property (Result, NAME_UnderlyingType); break;
			}
			check(UnderlyingProp);
			Result->AddCppProperty(UnderlyingProp);
			return Result;
		}
		else if (TypeName == NAME_ArrayProperty)
		{
			TUniquePtr<FArrayProperty> Result(new FArrayProperty(InOuter, PropName));
			if (Desc.InnerFields.Num() > 0)
			{
				Result->Inner = CreatePropertyFromFieldDesc(Result.Get(), Desc.InnerFields[0]);
			}
			return Result.Release();
		}
		else if (TypeName == NAME_MapProperty)
		{
			TUniquePtr<FMapProperty> Result(new FMapProperty(InOuter, PropName));
			if (Desc.InnerFields.Num() >= 2)
			{
				Result->KeyProp = CreatePropertyFromFieldDesc(Result.Get(), Desc.InnerFields[0]);
				Result->ValueProp = CreatePropertyFromFieldDesc(Result.Get(), Desc.InnerFields[1]);
			}
			return Result.Release();
		}
		else if (TypeName == NAME_SetProperty)
		{
			TUniquePtr<FSetProperty> Result(new FSetProperty(InOuter, PropName));
			if (Desc.InnerFields.Num() > 0)
			{
				Result->ElementProp = CreatePropertyFromFieldDesc(Result.Get(), Desc.InnerFields[0]);
			}
			return Result.Release();
		}
		else if (TypeName == NAME_OptionalProperty)
		{
			TUniquePtr<FOptionalProperty> Result(new FOptionalProperty(InOuter, PropName));
			if (Desc.InnerFields.Num() > 0)
			{
				Result->SetValueProperty(CreatePropertyFromFieldDesc(Result.Get(), Desc.InnerFields[0]));
			}
			return Result.Release();
		}
		else if (TypeName == NAME_FieldPathProperty)
		{
			return new FFieldPathProperty(InOuter, PropName);
		}

		checkf(false, TEXT("Unsupported property type in delegate payload schema: %s"), *TypeName.ToString());
		return nullptr;
	}

	UScriptStruct* BuildStructFromSchema(const UE::Core::Private::FDelegatePayloadSchema& Schema)
	{
		UScriptStruct* Result = NewObject<UScriptStruct>(GetTransientPackage(), NAME_None, RF_Transient);

		// Create properties from the schema.
		// AddCppProperty prepends to the linked list, so add in reverse order
		// to get the correct property ordering and offsets after StaticLink.
		for (const UE::Core::Private::FDelegatePayloadFieldDesc& FieldDesc : ReverseIterate(Schema.Fields))
		{
			FProperty* Prop = CreatePropertyFromFieldDesc(Result, FieldDesc);
			checkf(Prop, TEXT("Failed to create FProperty for payload field '%s' (type '%s')"), *FieldDesc.FieldName.ToString(), *FieldDesc.PropertyTypeName.ToString());
			Result->AddCppProperty(Prop);
		}

		// Finalize the struct layout
		Result->SetSuperStruct(nullptr);
		Result->Bind();
		Result->StaticLink(true);

		return Result;
	}

	// ---- Interface implementations ----

	struct FDelegatePayloadCoreUObjectOps : public UE::Core::Private::IDelegatePayloadCoreUObjectOps
	{
		FDelegatePayloadCoreUObjectOps()
		{
			UE::Core::Private::GetDelegatePayloadCoreUObjectOps().store(this, std::memory_order_release);
		}

		TSharedPtr<UE::Core::Private::IDynamicDelegatePayload<FWeakObjectPtr>> Create(FWeakObjectPtr Object, FName FunctionName, UE::Core::Private::FDelegatePayloadSchema&& Schema, const void* ElementPtrs, int32 NumElements) const
		{
			// Resolve the UFunction to get parameter names for the payload fields
			UObject* ObjectPtr = Object.Get();
			check(ObjectPtr);
			UFunction* Function = ObjectPtr->FindFunctionChecked(FunctionName);

			int32 NumPayloadFields = Schema.Fields.Num();

			// Count non-return parameters and find the tail ones (payload parameters)
			TArray<FName> AllParamNames;
			for (TFieldIterator<FProperty> It(Function); It; ++It)
			{
				if (!It->HasAnyPropertyFlags(CPF_ReturnParm))
				{
					AllParamNames.Add(It->GetFName());
				}
			}
			check(AllParamNames.Num() >= NumPayloadFields);

			// Fill in the field names from the UFunction's tail parameters
			int32 PayloadStartIndex = AllParamNames.Num() - NumPayloadFields;
			for (int32 i = 0; i < NumPayloadFields; ++i)
			{
				Schema.Fields[i].FieldName = AllParamNames[PayloadStartIndex + i];
			}

			UScriptStruct* PayloadStruct = UE::CoreUObject::Private::BuildStructFromSchema(Schema);

			check(NumElements == NumPayloadFields);
			const void* const* ElemPtrs = static_cast<const void* const*>(ElementPtrs);
			int32 StructSize = PayloadStruct->GetStructureSize();
			uint8* PayloadData = (uint8*)FMemory::Malloc(StructSize, PayloadStruct->GetMinAlignment());
			PayloadStruct->InitializeStruct(PayloadData);
			int32 PropIndex = 0;
			for (FProperty* Prop = PayloadStruct->PropertyLink; Prop; Prop = Prop->PropertyLinkNext)
			{
				Prop->CopySingleValue(PayloadData + Prop->GetOffset_ForInternal(), ElemPtrs[PropIndex]);
				++PropIndex;
			}

			return MakeShared<FDynamicDelegatePropertyPayload>(MoveTemp(Schema), PayloadStruct, PayloadData);
		}

		virtual void Serialize(FArchive& Ar, const UE::Core::Private::IDynamicDelegatePayload<FWeakObjectPtr>& Payload) const override
		{
			const FDynamicDelegatePropertyPayload& ConcretePayload = static_cast<const FDynamicDelegatePropertyPayload&>(Payload);
			checkSlow(!Ar.IsLoading());
			checkSlow(ConcretePayload.Struct);
			checkSlow(ConcretePayload.Data);
			// const_cast is safe: Ar is a saving archive (checkSlow above).
			Ar << const_cast<TArray<UE::Core::Private::FDelegatePayloadFieldDesc>&>(ConcretePayload.Schema.Fields);
			ConcretePayload.Struct->SerializeBin(Ar, ConcretePayload.Data);
		}

		virtual TSharedPtr<UE::Core::Private::IDynamicDelegatePayload<FWeakObjectPtr>> CreateForMigration(const UE::Core::Private::FDelegatePayloadSchema* TargetSchema, const FWeakObjectPtr& Object, FName FunctionName, bool& bOutDiscard) const override
		{
			checkSlow(TargetSchema);
			bOutDiscard = false;

			UObject* ObjectPtr = Object.Get();
			if (!ObjectPtr)
			{
				bOutDiscard = true;
				return nullptr;
			}

			UFunction* Function = ObjectPtr->FindFunction(FunctionName);
			if (!Function)
			{
				bOutDiscard = true;
				return nullptr;
			}

			UE::Core::Private::FDelegatePayloadSchema LoadedSchema = UE::CoreUObject::Private::BuildSchemaFromUFunction(Function);

			// The loaded function must have at least as many params as the delegate signature.  A function
			// with fewer params can't be bound in C++, so observing it on load means an incompatible
			// signature change we cannot migrate through.
			if (LoadedSchema.Fields.Num() < TargetSchema->Fields.Num())
			{
				bOutDiscard = true;
				return nullptr;
			}

			// The prefix of the loaded function (positions covered by the delegate signature) must match
			// the target signature exactly.  Those positions are filled by Broadcast() at call time, not
			// from saved bytes, so any divergence is fatal to the binding.
			for (int32 Index = 0; Index < TargetSchema->Fields.Num(); ++Index)
			{
				if (!FieldDescsEqual(LoadedSchema.Fields[Index], TargetSchema->Fields[Index]))
				{
					bOutDiscard = true;
					return nullptr;
				}
			}

			// Tail slice: loaded function's params past the target signature become the payload.
			const int32 TailStart = TargetSchema->Fields.Num();
			const int32 TailLen = LoadedSchema.Fields.Num() - TailStart;
			if (TailLen == 0)
			{
				// Compatible function with no payload params; binding is kept without a payload.
				return nullptr;
			}

			UE::Core::Private::FDelegatePayloadSchema TailSchema;
			TailSchema.Fields.Reserve(TailLen);
			for (int32 Index = TailStart; Index < LoadedSchema.Fields.Num(); ++Index)
			{
				TailSchema.Fields.Add(LoadedSchema.Fields[Index]);
			}

			UScriptStruct* PayloadStruct = UE::CoreUObject::Private::BuildStructFromSchema(TailSchema);
			uint8* PayloadData = (uint8*)FMemory::Malloc(PayloadStruct->GetStructureSize(), PayloadStruct->GetMinAlignment());
			PayloadStruct->InitializeStruct(PayloadData);
			return MakeShared<FDynamicDelegatePropertyPayload>(MoveTemp(TailSchema), PayloadStruct, PayloadData);
		}

		virtual TSharedPtr<UE::Core::Private::IDynamicDelegatePayload<FWeakObjectPtr>> Deserialize(FArchive& Ar, UE::Core::Private::IDynamicDelegatePayload<FWeakObjectPtr>* TargetPayload) const override
		{
			UE::Core::Private::FDelegatePayloadSchema SerializedSchema;
			Ar << SerializedSchema.Fields;
			if (Ar.IsError())
			{
				return nullptr;
			}

			// TODO: Schema validation and graceful handling of removed/renamed types (renamed structs,
			// removed enums, unknown TypeNames) is deferred to the full migration implementation (Step 3).
			// Until then, stale serialized schemas referencing types that no longer exist will crash via
			// checkf inside BuildStructFromSchema/CreatePropertyFromFieldDesc.
			UScriptStruct* PayloadStruct = UE::CoreUObject::Private::BuildStructFromSchema(SerializedSchema);

			// Allocate and deserialize the data
			uint8* PayloadData = (uint8*)FMemory::Malloc(PayloadStruct->GetStructureSize(), PayloadStruct->GetMinAlignment());
			PayloadStruct->InitializeStruct(PayloadData);
			ON_SCOPE_EXIT
			{
				if (PayloadData)
				{
					PayloadStruct->DestroyStruct(PayloadData);
					FMemory::Free(PayloadData);
				}
			};

			PayloadStruct->SerializeBin(Ar, PayloadData);
			if (Ar.IsError())
			{
				return nullptr;
			}

			if (TargetPayload)
			{
				// Migration path: TargetPayload was built by CreateForMigration with the loaded
				// function's tail-slice schema and default-init data.  Populate its data buffer from
				// the saved values, matched by FName.  Non-matching saved fields are dropped; target
				// fields with no name match stay default-init.
				FDynamicDelegatePropertyPayload& Target = static_cast<FDynamicDelegatePropertyPayload&>(*TargetPayload);
				checkSlow(Target.Struct);
				checkSlow(Target.Data);
				for (FProperty* DstProp = Target.Struct->PropertyLink; DstProp; DstProp = DstProp->PropertyLinkNext)
				{
					FProperty* SrcProp = PayloadStruct->FindPropertyByName(DstProp->GetFName());
					if (!SrcProp)
					{
						continue;
					}
					// Accept same-class pairs, plus the weak→strong object conversion that
					// CopyOrConvertPropertyValue handles natively.  This matches the bind-time payload
					// capture, which auto-converts UObject* var-args to TWeakObjectPtr<T> storage —
					// so the saved schema is FWeakObjectProperty while the loaded function's matching
					// param is still FObjectProperty.  CopyOrConvertPropertyValue dereferences the
					// weak ref and writes the resolved UObject* into the target.
					const bool bSameClass = (DstProp->GetClass() == SrcProp->GetClass());
					const bool bWeakToStrong = (CastField<FWeakObjectProperty>(SrcProp) != nullptr
						&& CastField<FObjectProperty>(DstProp) != nullptr);
					if (bSameClass || bWeakToStrong)
					{
						CopyOrConvertPropertyValue(DstProp, Target.Data, SrcProp, PayloadData);
					}
					else
					{
						// Cross-type bridge: route through FProperty::ConvertFromType, which is the
						// same migration path tagged-property loading uses for runtime type promotion.
						// Failure leaves the target field default-initialized.
						TryConvertPropertyValueViaTag(DstProp, Target.Data, SrcProp, PayloadData);
					}
				}
				// PayloadStruct/PayloadData are released by ON_SCOPE_EXIT; Target owns the final state.
				return nullptr;
			}

			TSharedPtr<FDynamicDelegatePropertyPayload> Result = MakeShared<FDynamicDelegatePropertyPayload>(MoveTemp(SerializedSchema), PayloadStruct, PayloadData);
			PayloadData = nullptr; // null the payload to ensure it doesn't get destroyed, since we've transferred ownership of it to FDynamicDelegatePropertyPayload
			return Result;
		}

		virtual void SerializeSlot(FStructuredArchiveSlot Slot, const UE::Core::Private::IDynamicDelegatePayload<FWeakObjectPtr>& Payload) const override
		{
			FArchiveUObjectFromStructuredArchive Adapter(Slot);
			Serialize(Adapter.GetArchive(), Payload);
			Adapter.Close();
		}

		virtual TSharedPtr<UE::Core::Private::IDynamicDelegatePayload<FWeakObjectPtr>> DeserializeSlot(FStructuredArchiveSlot Slot, UE::Core::Private::IDynamicDelegatePayload<FWeakObjectPtr>* TargetPayload) const override
		{
			FArchiveUObjectFromStructuredArchive Adapter(Slot);
			TSharedPtr<UE::Core::Private::IDynamicDelegatePayload<FWeakObjectPtr>> Result = Deserialize(Adapter.GetArchive(), TargetPayload);
			Adapter.Close();
			return Result;
		}
	};
} // namespace UE::CoreUObject::Private

void RegisterDynamicDelegatePayloadCallbacks()
{
	// Constructor will do the registration.
	static const UE::CoreUObject::Private::FDelegatePayloadCoreUObjectOps Ops;
}

#endif // UE_USE_DYNAMIC_DELEGATE_PAYLOADS
