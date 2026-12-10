// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PyWriteScope.h"

#include "PyGenUtil.h"
#include "PyWrapperObject.h"
#include "PyWrapperOwnerContext.h"
#include "PyWrapperStruct.h"

#include "StructUtils/InstancedStruct.h"
#include "Templates/Casts.h"
#include "UObject/Class.h"
#include "UObject/PropertyAccessUtil.h"
#include "UObject/PropertyOptional.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/UnrealType.h"

#if WITH_EDITOR
#include "PropertyAccessCheck.h"
#endif // WITH_EDITOR

#if WITH_PYTHON

namespace PyUtil
{

namespace
{

#if WITH_EDITOR
// The innermost armed scope on this thread, if any.
thread_local FWriteScope* GArmedWriteScope = nullptr;
#endif

// Reason suffix for a property-flags denial, shared by every build configuration.
const TCHAR* DescribeFlagsDenial(EPropertyAccessResultFlags Access)
{
	if (EnumHasAnyFlags(Access, EPropertyAccessResultFlags::ReadOnly))
	{
		return TEXT("is read-only and cannot be set");
	}
	if (EnumHasAnyFlags(Access, EPropertyAccessResultFlags::CannotEditTemplate))
	{
		return TEXT("cannot be edited on templates");
	}
	if (EnumHasAnyFlags(Access, EPropertyAccessResultFlags::CannotEditInstance))
	{
		return TEXT("cannot be edited on instances");
	}
	if (EnumHasAnyFlags(Access, EPropertyAccessResultFlags::AccessProtected))
	{
		return TEXT("is protected and cannot be set");
	}
	return TEXT("cannot be set");
}

#if WITH_EDITOR
// Whether a value of Prop can hold a reference to an object, so is worth looking inside
bool MayHoldReference(const FProperty* Prop)
{
	if (CastField<FObjectPropertyBase>(Prop) || CastField<FInterfaceProperty>(Prop) || CastField<FStructProperty>(Prop))
	{
		return true;
	}
	if (const FArrayProperty* ArrayProp = CastField<FArrayProperty>(Prop))
	{
		return MayHoldReference(ArrayProp->Inner);
	}
	if (const FSetProperty* SetProp = CastField<FSetProperty>(Prop))
	{
		return MayHoldReference(SetProp->ElementProp);
	}
	if (const FMapProperty* MapProp = CastField<FMapProperty>(Prop))
	{
		return MayHoldReference(MapProp->KeyProp) || MayHoldReference(MapProp->ValueProp);
	}
	if (const FOptionalProperty* OptionalProp = CastField<FOptionalProperty>(Prop))
	{
		return MayHoldReference(OptionalProp->GetValueProperty());
	}
	return false;
}

FString DescribeAccessDenial(const UE::PropertyEditor::FPropertyAccessResult& AccessCheck)
{
	using UE::PropertyEditor::EPropertyAccessDenial;
	switch (AccessCheck.Denial)
	{
	case EPropertyAccessDenial::CannotEditChange:
		return TEXT("is not currently editable (CanEditChange)");
	case EPropertyAccessDenial::DisabledByEditCondition:
		return FString::Printf(TEXT("is disabled by its EditCondition (%s)"), *AccessCheck.Detail);
	case EPropertyAccessDenial::PermissionListFiltered:
		return TEXT("is not permitted by the active property allow-list");
	default:
		// Everything else came from the property-flags gate, which shares one message shape.
		return DescribeFlagsDenial(AccessCheck.AccessFlags);
	}
}
#endif // WITH_EDITOR

} // namespace

FWriteScope::FWriteScope(const UStruct* InOwnerStruct, const void* InOwnerData, const FProperty* InProp, const UObject* InOwnerObject,
	const uint64 InReadOnlyFlags, const bool bInOwnerIsTemplate, const EPropertyWriteKind InWriteKind)
	: Property(InProp)
	, OwnerStruct(InOwnerStruct)
	, OwnerObject(InOwnerObject)
{
	// The property flags would reject a property exposed only by Python meta-data as protected
	const bool bPythonMetaDataOnly = PyGenUtil::IsPythonMetaDataOnlyProperty(InProp);

	// Such a property has no flags to make it read-only, so PythonReadOnly is enforced here (as the caller's read-only flags would enforce CPF_EditConst)
	if (bPythonMetaDataOnly && PyGenUtil::IsPythonMetaDataReadOnlyProperty(InProp, InReadOnlyFlags))
	{
		Denial = TEXT("is read-only and cannot be set");
		return;
	}

#if WITH_EDITOR
	// A value under construction has no editable identity yet: its EditConditions read from
	// default-constructed sibling fields, so gating it would reject ordinary conversions such as a
	// dict into a struct whose members are all guarded by bOverride_ flags.
	if (InWriteKind == EPropertyWriteKind::Edit && ShouldEnforceEditorPropertyAccess())
	{
		UE::PropertyEditor::FCanSetPropertyContext AccessContext;
		AccessContext.Property = InProp;
		AccessContext.OwnerStruct = InOwnerStruct;
		AccessContext.ContainerMemory = InOwnerData;
		AccessContext.OwnerObject = InOwnerObject;
		AccessContext.ReadOnlyFlags = InReadOnlyFlags;
		AccessContext.OwnerIsTemplateOverride = bInOwnerIsTemplate;
		AccessContext.bIgnorePropertyFlags = bPythonMetaDataOnly;
		const UE::PropertyEditor::FPropertyAccessResult AccessCheck = UE::PropertyEditor::CheckCanSetProperty(AccessContext);
		if (!AccessCheck.IsAllowed())
		{
			Denial = DescribeAccessDenial(AccessCheck);
			return;
		}

		Arm();
		return;
	}
#endif // WITH_EDITOR

	const EPropertyAccessResultFlags AccessResult = bPythonMetaDataOnly ? EPropertyAccessResultFlags::Success : PropertyAccessUtil::CanSetPropertyValue(InProp, InReadOnlyFlags, bInOwnerIsTemplate);
	if (EnumHasAnyFlags(AccessResult, EPropertyAccessResultFlags::PermissionDenied))
	{
		Denial = DescribeFlagsDenial(AccessResult);
	}
}

FWriteScope::FWriteScope(const FPyWrapperOwnerContext& InContainerOwner, const EContainerWrite InWrite)
	: Property(InContainerOwner.GetOwnerProperty())
{
#if WITH_EDITOR
	PyObject* OwnerPyObject = InContainerOwner.GetOwnerObject();
	if (!Property || !OwnerPyObject || !ShouldEnforceEditorPropertyAccess())
	{
		return;
	}

	if (PyObject_TypeCheck(OwnerPyObject, &PyWrapperObjectType) && !((FPyWrapperObject*)OwnerPyObject)->ObjectInstance)
	{
		return;
	}

	// The property is held by an object (or the sparse class data of its class) or a struct, resolved as ValidateCanEditOwnerProperty does;
	// a container nested in another container has neither, and gets the property-only check.
	void* OwnerData = nullptr;
	ResolveOwnerPropertyContainer(InContainerOwner, OwnerStruct, OwnerData);
	// The object is found through any copies (eg, the value of an element editor), as that is what the copy is written back to (as for ValidateCanEditOwnerProperty)
	OwnerObject = GetOwnerObject(OwnerPyObject);

	// As for a write to the property itself, which has no flags to make it read-only or protected if it is exposed only by Python meta-data
	const bool bPythonMetaDataOnly = PyGenUtil::IsPythonMetaDataOnlyProperty(Property);
	if (bPythonMetaDataOnly && PyGenUtil::IsPythonMetaDataReadOnlyProperty(Property, PropertyAccessUtil::EditorReadOnlyFlags))
	{
		Denial = TEXT("is read-only and cannot be set");
		return;
	}

	UE::PropertyEditor::FCanSetPropertyContext AccessContext;
	AccessContext.Property = Property;
	AccessContext.OwnerStruct = OwnerStruct;
	AccessContext.ContainerMemory = OwnerData;
	AccessContext.OwnerObject = OwnerObject;
	AccessContext.bIgnorePropertyFlags = bPythonMetaDataOnly;
	const UE::PropertyEditor::FPropertyAccessResult AccessCheck = UE::PropertyEditor::CheckCanSetProperty(AccessContext);
	if (!AccessCheck.IsAllowed())
	{
		Denial = DescribeAccessDenial(AccessCheck);
		return;
	}

	if (InWrite == EContainerWrite::Store)
	{
		Arm();
	}
#endif // WITH_EDITOR
}

FWriteScope::~FWriteScope()
{
#if WITH_EDITOR
	if (bArmed)
	{
		// Armed scopes are a stack, so this must be the innermost, or restoring Previous would leave a destroyed scope armed
		ensureMsgf(GArmedWriteScope == this, TEXT("FWriteScope was destroyed out of order"));
		GArmedWriteScope = Previous;
	}
#endif
}

void FWriteScope::Arm()
{
#if WITH_EDITOR
	Previous = GArmedWriteScope;
	GArmedWriteScope = this;
	bArmed = true;
#endif
}

FString FWriteScope::GetContainerDenialMessage() const
{
	// A denial is only recorded for a write to a property
	check(Property);

	// A container nested in another container has no owning struct
	if (OwnerStruct)
	{
		return FString::Printf(TEXT("Property '%s' on '%s' %s"), *Property->GetName(), *OwnerStruct->GetName(), *Denial);
	}
	return FString::Printf(TEXT("Property '%s' %s"), *Property->GetName(), *Denial);
}

bool FWriteScope::PassesChecks(const UObject* Target)
{
#if WITH_EDITOR
	// Nothing to check against, so don't make the path
	return !GArmedWriteScope || !Target || PassesChecks(FSoftObjectPath(Target));
#else
	return true;
#endif
}

bool FWriteScope::PassesChecks(const FSoftObjectPath& Target)
{
#if WITH_EDITOR
	FWriteScope* Scope = GArmedWriteScope;
	if (!Scope || Target.IsNull())
	{
		return true;
	}

	// A class is subject to the class filter. One that is not loaded can't be judged by it, as that needs the class
	if (const UClass* TargetClass = Cast<UClass>(Target.ResolveObject()))
	{
		if (!UE::PropertyEditor::IsClassAllowed(TargetClass))
		{
			Scope->Denial = FString::Printf(TEXT("cannot reference '%s': excluded by the project's class filter"), *Target.ToString());
			return false;
		}
	}

	if (!UE::PropertyEditor::CanReferenceAsset(Scope->OwnerObject, Target))
	{
		Scope->Denial = FString::Printf(TEXT("cannot reference '%s': refused by the project's asset reference policy"), *Target.ToString());
		return false;
	}
#endif // WITH_EDITOR

	return true;
}

bool FWriteScope::PassesValueChecks(const FProperty* Prop, const void* Value)
{
#if WITH_EDITOR
	// Nothing to check against, so don't look inside the value
	if (!GArmedWriteScope || !Prop || !Value)
	{
		return true;
	}

	// A soft reference is checked by its path, as what it refers to may not be loaded (this includes a soft class)
	if (const FSoftObjectProperty* SoftObjectProp = CastField<FSoftObjectProperty>(Prop))
	{
		return PassesChecks(SoftObjectProp->GetPropertyValue(Value).ToSoftObjectPath());
	}
	if (const FObjectPropertyBase* ObjectProp = CastField<FObjectPropertyBase>(Prop))
	{
		return PassesChecks(ObjectProp->GetObjectPropertyValue(Value));
	}
	if (const FInterfaceProperty* InterfaceProp = CastField<FInterfaceProperty>(Prop))
	{
		return PassesChecks(InterfaceProp->GetPropertyValue(Value).GetObject());
	}
	if (const FStructProperty* StructProp = CastField<FStructProperty>(Prop))
	{
		return PassesStructChecks(StructProp->Struct, Value);
	}
	if (const FArrayProperty* ArrayProp = CastField<FArrayProperty>(Prop))
	{
		if (MayHoldReference(ArrayProp->Inner))
		{
			FScriptArrayHelper ArrayHelper(ArrayProp, Value);
			for (int32 Index = 0; Index < ArrayHelper.Num(); ++Index)
			{
				if (!PassesValueChecks(ArrayProp->Inner, ArrayHelper.GetRawPtr(Index)))
				{
					return false;
				}
			}
		}
		return true;
	}
	if (const FSetProperty* SetProp = CastField<FSetProperty>(Prop))
	{
		if (MayHoldReference(SetProp->ElementProp))
		{
			const FScriptSetHelper SetHelper(SetProp, Value);
			for (FScriptSetHelper::FIterator It(SetHelper); It; ++It)
			{
				if (!PassesValueChecks(SetProp->ElementProp, SetHelper.GetElementPtr(It)))
				{
					return false;
				}
			}
		}
		return true;
	}
	if (const FMapProperty* MapProp = CastField<FMapProperty>(Prop))
	{
		const bool bKeyMayHoldReference = MayHoldReference(MapProp->KeyProp);
		const bool bValueMayHoldReference = MayHoldReference(MapProp->ValueProp);
		if (bKeyMayHoldReference || bValueMayHoldReference)
		{
			const FScriptMapHelper MapHelper(MapProp, Value);
			for (FScriptMapHelper::FIterator It(MapHelper); It; ++It)
			{
				if ((bKeyMayHoldReference && !PassesValueChecks(MapProp->KeyProp, MapHelper.GetKeyPtr(It))) ||
					(bValueMayHoldReference && !PassesValueChecks(MapProp->ValueProp, MapHelper.GetValuePtr(It))))
				{
					return false;
				}
			}
		}
		return true;
	}
	if (const FOptionalProperty* OptionalProp = CastField<FOptionalProperty>(Prop))
	{
		// An unset optional holds no reference
		return !OptionalProp->IsSet(Value) || PassesValueChecks(OptionalProp->GetValueProperty(), OptionalProp->GetValuePointerForRead(Value));
	}
#endif // WITH_EDITOR

	return true;
}

bool FWriteScope::PassesStructChecks(const UStruct* Struct, const void* StructValue)
{
#if WITH_EDITOR
	if (!GArmedWriteScope || !Struct || !StructValue)
	{
		return true;
	}

	// A soft path holds the path of what it refers to, rather than a reference to an object (a soft class path is one too)
	if (Struct == FSoftObjectPath::StaticStruct() || Struct == FSoftClassPath::StaticStruct())
	{
		return PassesChecks(*static_cast<const FSoftObjectPath*>(StructValue));
	}

	// An instanced struct has no properties of its own to look at, as it holds the struct that has them
	if (Struct == FInstancedStruct::StaticStruct())
	{
		const FInstancedStruct* InstancedStruct = static_cast<const FInstancedStruct*>(StructValue);
		return !InstancedStruct->IsValid() || PassesStructChecks(InstancedStruct->GetScriptStruct(), InstancedStruct->GetMemory());
	}

	for (TFieldIterator<FProperty> It(Struct); It; ++It)
	{
		const FProperty* Prop = *It;
		if (!MayHoldReference(Prop))
		{
			continue;
		}
		for (int32 Index = 0; Index < Prop->ArrayDim; ++Index)
		{
			if (!PassesValueChecks(Prop, Prop->ContainerPtrToValuePtr<void>(StructValue, Index)))
			{
				return false;
			}
		}
	}
#endif // WITH_EDITOR

	return true;
}

} // namespace PyUtil

#endif // WITH_PYTHON
