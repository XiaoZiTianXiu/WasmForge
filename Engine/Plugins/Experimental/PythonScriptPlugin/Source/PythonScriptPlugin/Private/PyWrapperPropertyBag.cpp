// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PyWrapperPropertyBag.h"

#include "PyConversion.h"
#include "PyGIL.h"
#include "PyPtr.h"
#include "PyUtil.h"
#include "PyWrapperElementEditor.h"
#include "PyWrapperTypeRegistry.h"
#include "PyWriteScope.h"
#include "PropertyAccessCheck.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/PropertyAccessUtil.h"

#if WITH_PYTHON

namespace UE::Python::PropertyBag
{

namespace Private
{
	FInstancedPropertyBag* GetPropertyBag(FPyWrapperStruct* InSelf)
	{
		if (!FPyWrapperStruct::ValidateInternalState(InSelf))
		{
			return nullptr;
		}
		return static_cast<FInstancedPropertyBag*>(InSelf->StructInstance);
	}

	/** Where a property's value lives in the bag, which is only good until the next change to the bag's layout */
	struct FValueLocation
	{
		const FPropertyBagPropertyDesc* Desc = nullptr;
		const FProperty* Prop = nullptr;
		void* Address = nullptr;
	};

	bool ParseName(FPyWrapperStruct* InSelf, PyObject* InPyName, const char* InArgName, FName& OutName)
	{
		if (!PyConversion::Nativize(InPyName, OutName, PyConversion::ESetErrorState::No))
		{
			PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert '%s' (%s) to 'Name'"), UTF8_TO_TCHAR(InArgName), *PyUtil::GetFriendlyTypename(InPyName)));
			return false;
		}
		return true;
	}

	bool FindValue(FPyWrapperStruct* InSelf, FInstancedPropertyBag& InBag, const FName InName, FValueLocation& OutLocation)
	{
		const FPropertyBagPropertyDesc* Desc = InBag.FindPropertyDescByName(InName);
		const FStructView Value = InBag.GetMutableValue();
		if (!Desc || !Desc->CachedProperty || !Value.IsValid())
		{
			PyUtil::SetPythonError(PyExc_KeyError, InSelf, *FString::Printf(TEXT("Property '%s' was not found"), *InName.ToString()));
			return false;
		}

		OutLocation.Desc = Desc;
		OutLocation.Prop = Desc->CachedProperty;
		OutLocation.Address = OutLocation.Prop->ContainerPtrToValuePtr<void>(Value.GetMemory());
		return true;
	}

	PyObject* PythonizeDesc(const FPropertyBagPropertyDesc& InDesc)
	{
		PyObject* PyDesc = nullptr;
		if (!PyConversion::PythonizeStructInstance(FPropertyBagPropertyDesc::StaticStruct(), &InDesc, PyDesc, PyConversion::ESetErrorState::Yes))
		{
			return nullptr;
		}
		return PyDesc;
	}

	bool NativizeDesc(FPyWrapperStruct* InSelf, PyObject* InPyDesc, FPropertyBagPropertyDesc& OutDesc)
	{
		if (!PyConversion::NativizeStructInstance(InPyDesc, FPropertyBagPropertyDesc::StaticStruct(), &OutDesc, PyConversion::ESetErrorState::No))
		{
			PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert '%s' to 'PropertyBagPropertyDesc'"), *PyUtil::GetFriendlyTypename(InPyDesc)));
			return false;
		}
		return true;
	}

	template <typename T>
	bool ParseEnum(FPyWrapperStruct* InSelf, PyObject* InPyValue, const char* InArgName, T& OutValue)
	{
		if (!InPyValue || InPyValue == Py_None)
		{
			return true;
		}
		if (!PyConversion::NativizeEnumEntry(InPyValue, StaticEnum<T>(), OutValue, PyConversion::ESetErrorState::No))
		{
			PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert '%s' (%s) to '%s'"), UTF8_TO_TCHAR(InArgName), *PyUtil::GetFriendlyTypename(InPyValue), *StaticEnum<T>()->GetName()));
			return false;
		}
		return true;
	}

	bool ParseTypeObject(FPyWrapperStruct* InSelf, PyObject* InPyValue, const char* InArgName, const UObject*& OutObject)
	{
		if (!InPyValue || InPyValue == Py_None)
		{
			return true;
		}

		UObject* Object = nullptr;
		if (!PyConversion::Nativize(InPyValue, Object, PyConversion::ESetErrorState::No))
		{
			PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert '%s' (%s) to 'Object'; expected a class, struct or enum"), UTF8_TO_TCHAR(InArgName), *PyUtil::GetFriendlyTypename(InPyValue)));
			return false;
		}
		OutObject = Object;
		return true;
	}

	/** Raises the Python exception for a failed layout alteration, and returns false, or returns true if the alteration succeeded */
	bool CheckAlteration(FPyWrapperStruct* InSelf, const EPropertyBagAlterationResult InResult, const FString& InName)
	{
		switch (InResult)
		{
		case EPropertyBagAlterationResult::Success:
			return true;
		case EPropertyBagAlterationResult::SourcePropertyNotFound:
		case EPropertyBagAlterationResult::TargetPropertyNotFound:
			PyUtil::SetPythonError(PyExc_KeyError, InSelf, *FString::Printf(TEXT("Property '%s' was not found"), *InName));
			break;
		case EPropertyBagAlterationResult::TargetPropertyAlreadyExists:
			PyUtil::SetPythonError(PyExc_ValueError, InSelf, *FString::Printf(TEXT("Property '%s' already exists"), *InName));
			break;
		case EPropertyBagAlterationResult::PropertyNameEmpty:
			PyUtil::SetPythonError(PyExc_ValueError, InSelf, TEXT("The property name is empty"));
			break;
		case EPropertyBagAlterationResult::PropertyNameInvalidCharacters:
			PyUtil::SetPythonError(PyExc_ValueError, InSelf, *FString::Printf(TEXT("Property name '%s' contains invalid characters"), *InName));
			break;
		case EPropertyBagAlterationResult::PropertyKeyTypeNotHashable:
			PyUtil::SetPythonError(PyExc_ValueError, InSelf, *FString::Printf(TEXT("The key type of map property '%s' is not hashable"), *InName));
			break;
		default:
			PyUtil::SetPythonError(PyExc_RuntimeError, InSelf, *FString::Printf(TEXT("Failed to alter property '%s' in the property bag"), *InName));
			break;
		}
		return false;
	}

	/** The class that a property of the given type refers to, if its type is a class or a reference to an object or class */
	const UClass* GetReferencedClass(const EPropertyBagPropertyType InType, const UObject* InTypeObject)
	{
		switch (InType)
		{
		case EPropertyBagPropertyType::Object:
		case EPropertyBagPropertyType::SoftObject:
		case EPropertyBagPropertyType::Class:
		case EPropertyBagPropertyType::SoftClass:
			return Cast<UClass>(InTypeObject);
		default:
			return nullptr;
		}
	}

	/**
	 * Writes to the bag as an edit of its owning property, in the way that a container wrapper writes back an element:
	 * the owner is notified before and after, a bag that the pre-change notification (which may run any code) has changed is
	 * validated again before it's written, and the archetype instances that inherit the bag from a template are given the written bag.
	 * @param bInIdenticalValue Whether the write wouldn't change the bag, which is notified of but not written.
	 * @param InWrite Writes to the bag, returning whether it did. Mustn't set a Python error, as the post-change notification must pair with the pre-change one.
	 * @return The result of InWrite, which is Success if there was nothing to write, or the reason the bag couldn't be written
	 */
	EPropertyBagAlterationResult WriteBag(FPyWrapperStruct* InSelf, const EPropertyAccessChangeNotifyMode InNotifyMode, const bool bInIdenticalValue, const TFunctionRef<EPropertyBagAlterationResult(FInstancedPropertyBag&)>& InWrite)
	{
		const TUniquePtr<FPropertyAccessChangeNotify> ChangeNotify = InSelf->OwnerContext.BuildChangeNotify(InNotifyMode);

		// The GIL is only released for the notifications, as the bag must only be accessed with it held since other Python threads may also access it
		Py_BEGIN_ALLOW_THREADS
		PropertyAccessUtil::EmitPreChangeNotify(ChangeNotify.Get(), bInIdenticalValue);
		Py_END_ALLOW_THREADS

		EPropertyBagAlterationResult Result = EPropertyBagAlterationResult::Success;
		if (!bInIdenticalValue)
		{
			FInstancedPropertyBag* Bag = GetPropertyBag(InSelf);
			if (Bag)
			{
				// Gathered after the pre-change notification, as inheriting the bag is decided by comparing against it before it's written
				TArray<void*> ArchetypeInstBags;
				PyUtil::GetArchetypeInstancesInheritingOwnerPropertyValue(InSelf->OwnerContext, Bag, ArchetypeInstBags);

				Result = InWrite(*Bag);
				if (Result == EPropertyBagAlterationResult::Success)
				{
					// Each inheriting bag was identical to this one before the write, so it is given the written bag
					for (void* ArchetypeInstBag : ArchetypeInstBags)
					{
						InSelf->OwnerContext.GetOwnerProperty()->CopyCompleteValue(ArchetypeInstBag, Bag);
					}
				}
			}
			else
			{
				Result = EPropertyBagAlterationResult::InternalError;
			}
		}

		// Always emitted so that it pairs with the pre-change notification, even if nothing was written
		Py_BEGIN_ALLOW_THREADS
		PropertyAccessUtil::EmitPostChangeNotify(ChangeNotify.Get(), bInIdenticalValue);
		Py_END_ALLOW_THREADS

		return Result;
	}

	/** What an edit of the layout of a bag needs of the bag as it is, which is found before anything is notified */
	struct FLayoutCheck
	{
		/** Why the edit can't be made, or Success */
		EPropertyBagAlterationResult Result = EPropertyBagAlterationResult::Success;
		/** What is at fault if the edit can't be made, as it should appear in the error */
		FString Name;
		/** Whether the edit would leave the bag as it is, so isn't made (or notified) */
		bool bNoChange = false;

		static FLayoutCheck Fail(const EPropertyBagAlterationResult InResult, const FName InName)
		{
			return { InResult, InName.ToString(), false };
		}

		static FLayoutCheck Fail(const EPropertyBagAlterationResult InResult, const FString& InName)
		{
			return { InResult, InName, false };
		}

		static FLayoutCheck NoChange()
		{
			return { EPropertyBagAlterationResult::Success, FString(), true };
		}
	};

	/**
	 * Makes an edit of the layout of the bag as an edit of the bag's owning property: checked against the edit gates, and notifying the owner.
	 * Nothing is notified for an edit that can't be made, or that wouldn't change the bag.
	 * @param InNewDescs The properties that InAlter adds (or replaces), whose descriptions are checked as the bag would check them, and whose types are checked against the global Class Viewer filter when editor property access is enforced.
	 * @param InCheck Checks what InAlter needs of the bag as it is (such as the properties it names), before anything is notified.
	 * @param InAlter Makes the edit, returning why it couldn't, which is for the failures that InCheck can't know of (as it may be run after the bag has been changed by the pre-change notification).
	 * @param InName What is at fault if InAlter fails, as it should appear in the error.
	 * @return Whether the edit was made (or needed no change). If not, a Python error is set, and the bag is as it was.
	 */
	bool AlterLayout(FPyWrapperStruct* InSelf, PyObject* InPyNotifyMode, const TConstArrayView<FPropertyBagPropertyDesc> InNewDescs, const TFunctionRef<FLayoutCheck(const FInstancedPropertyBag&)>& InCheck, const TFunctionRef<EPropertyBagAlterationResult(FInstancedPropertyBag&)>& InAlter, const FString& InName)
	{
		FInstancedPropertyBag* Bag = GetPropertyBag(InSelf);
		if (!Bag)
		{
			return false;
		}

		EPropertyAccessChangeNotifyMode NotifyMode = EPropertyAccessChangeNotifyMode::Default;
		if (!PyWrapperElementEditorUtil::ParseNotifyMode((PyObject*)InSelf, InPyNotifyMode, NotifyMode))
		{
			return false;
		}

		{
			// Only open for the gates, as the change notifications later on must not be checked against this write
			PYUTIL_BEGIN_CONTAINER_WRITE(WriteScope, InSelf, PyUtil::FWriteScope::EContainerWrite::Modify, false)
		}

#if WITH_EDITOR
		// The layout is the owner's to decide, but only when asked to enforce the editor's gates, as script that fills in a bag from code is the case FixedLayout exists to allow
		const FProperty* OwnerProp = InSelf->OwnerContext.GetOwnerProperty();
		if (OwnerProp && OwnerProp->HasMetaData(TEXT("FixedLayout")) && PyUtil::ShouldEnforceEditorPropertyAccess())
		{
			PyUtil::SetPythonError(PyExc_Exception, InSelf, *FString::Printf(TEXT("Property '%s' has a fixed layout, so its properties cannot be added, removed or changed"), *OwnerProp->GetName()));
			return false;
		}
#endif

		// A property typed to a class is a use of that class, like a value of it
		if (PyUtil::ShouldEnforceEditorPropertyAccess())
		{
			for (const FPropertyBagPropertyDesc& Desc : InNewDescs)
			{
				const UClass* RefusedClass = nullptr;
				for (const UClass* Class : { GetReferencedClass(Desc.ValueType, Desc.ValueTypeObject), GetReferencedClass(Desc.KeyType, Desc.KeyTypeObject) })
				{
					if (Class && !UE::PropertyEditor::IsClassAllowed(Class))
					{
						RefusedClass = Class;
						break;
					}
				}
				if (RefusedClass)
				{
					PyUtil::SetPythonError(PyExc_Exception, InSelf, *FString::Printf(TEXT("Property '%s' cannot be of class '%s': excluded by the project's class filter"), *Desc.Name.ToString(), *RefusedClass->GetName()));
					return false;
				}
			}
		}

		// Everything that can be known to be wrong is found before anything is notified
		FLayoutCheck Check = InCheck(*Bag);
		if (Check.Result == EPropertyBagAlterationResult::Success && !InNewDescs.IsEmpty())
		{
			// The bag's own checks of new properties (such as their names and map keys) are made by adding them to an empty bag, which costs next to nothing
			FInstancedPropertyBag EmptyBag;
			Check = FLayoutCheck::Fail(EmptyBag.AddProperties(InNewDescs, true), InNewDescs.Num() == 1 ? InNewDescs[0].Name.ToString() : FString());
		}
		if (Check.Result != EPropertyBagAlterationResult::Success)
		{
			return CheckAlteration(InSelf, Check.Result, Check.Name);
		}
		if (Check.bNoChange)
		{
			return true;
		}

		return CheckAlteration(InSelf, WriteBag(InSelf, NotifyMode, /*bInIdenticalValue*/false, InAlter), InName);
	}

	struct FMethods
	{
		static PyObject* GetNumProperties(FPyWrapperStruct* InSelf)
		{
			const FInstancedPropertyBag* Bag = GetPropertyBag(InSelf);
			if (!Bag)
			{
				return nullptr;
			}
			return PyConversion::Pythonize(Bag->GetNumPropertiesInBag());
		}

		static PyObject* GetPropertyDescs(FPyWrapperStruct* InSelf)
		{
			const FInstancedPropertyBag* Bag = GetPropertyBag(InSelf);
			if (!Bag)
			{
				return nullptr;
			}

			FPyObjectPtr PyList = FPyObjectPtr::StealReference(PyList_New(0));
			if (const UPropertyBag* BagStruct = Bag->GetPropertyBagStruct())
			{
				for (const FPropertyBagPropertyDesc& Desc : BagStruct->GetPropertyDescs())
				{
					FPyObjectPtr PyDesc = FPyObjectPtr::StealReference(PythonizeDesc(Desc));
					if (!PyDesc || PyList_Append(PyList, PyDesc) != 0)
					{
						return nullptr;
					}
				}
			}
			return PyList.Release();
		}

		static PyObject* FindPropertyDesc(FPyWrapperStruct* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			PyObject* PyName = nullptr;
			static const char* ArgsKwdList[] = { "name", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "O:find_property_desc", (char**)ArgsKwdList, &PyName))
			{
				return nullptr;
			}

			const FInstancedPropertyBag* Bag = GetPropertyBag(InSelf);
			FName Name;
			if (!Bag || !ParseName(InSelf, PyName, "name", Name))
			{
				return nullptr;
			}

			const FPropertyBagPropertyDesc* Desc = Bag->FindPropertyDescByName(Name);
			if (!Desc)
			{
				Py_RETURN_NONE;
			}
			return PythonizeDesc(*Desc);
		}

		static PyObject* HasProperty(FPyWrapperStruct* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			PyObject* PyName = nullptr;
			static const char* ArgsKwdList[] = { "name", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "O:has_property", (char**)ArgsKwdList, &PyName))
			{
				return nullptr;
			}

			const FInstancedPropertyBag* Bag = GetPropertyBag(InSelf);
			FName Name;
			if (!Bag || !ParseName(InSelf, PyName, "name", Name))
			{
				return nullptr;
			}
			return PyConversion::Pythonize(Bag->FindPropertyDescByName(Name) != nullptr);
		}

		static PyObject* GetPropertyValue(FPyWrapperStruct* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			PyObject* PyName = nullptr;
			static const char* ArgsKwdList[] = { "name", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "O:get_property_value", (char**)ArgsKwdList, &PyName))
			{
				return nullptr;
			}

			FInstancedPropertyBag* Bag = GetPropertyBag(InSelf);
			FName Name;
			FValueLocation Location;
			if (!Bag || !ParseName(InSelf, PyName, "name", Name) || !FindValue(InSelf, *Bag, Name, Location))
			{
				return nullptr;
			}

			PyObject* PyValue = nullptr;
			if (!PyConversion::PythonizeProperty_Direct(Location.Prop, Location.Address, PyValue, EPyConversionMethod::Copy))
			{
				return nullptr;
			}
			return PyValue;
		}

		static PyObject* SetPropertyValue(FPyWrapperStruct* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			PyObject* PyName = nullptr;
			PyObject* PyValue = nullptr;
			PyObject* PyNotifyMode = nullptr;
			static const char* ArgsKwdList[] = { "name", "value", "notify_mode", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "OO|O:set_property_value", (char**)ArgsKwdList, &PyName, &PyValue, &PyNotifyMode))
			{
				return nullptr;
			}

			FInstancedPropertyBag* Bag = GetPropertyBag(InSelf);
			FName Name;
			EPropertyAccessChangeNotifyMode NotifyMode = EPropertyAccessChangeNotifyMode::Default;
			if (!Bag || !ParseName(InSelf, PyName, "name", Name) || !PyWrapperElementEditorUtil::ParseNotifyMode((PyObject*)InSelf, PyNotifyMode, NotifyMode))
			{
				return nullptr;
			}

			FValueLocation Location;
			if (!FindValue(InSelf, *Bag, Name, Location))
			{
				return nullptr;
			}

			// Convert into a temporary rather than directly into the bag, as the change notifications may run code that modifies the bag
			PyUtil::FPropValueOnScope NewValue(PyUtil::FConstPropOnScope::ExternalReference(Location.Prop));
			{
				// Checks the references the value stores as for any other write to the property being written
				// Only open for the conversion, as the change notifications later on must not be checked against this write
				PyUtil::FWriteScope WriteScope(InSelf->OwnerContext, PyUtil::FWriteScope::EContainerWrite::Store);
				if (WriteScope.RaiseIfDenied(InSelf))
				{
					return nullptr;
				}
				if (!NewValue.SetValue(PyValue, *PyUtil::GetErrorContext(InSelf)))
				{
					WriteScope.RaiseIfDenied(InSelf);
					return nullptr;
				}
			}

			// Not recomputed after the pre-change notification, as the post-change notification must match it
			const bool bIdenticalValue = PyWrapperElementEditorUtil::IsCompleteValueIdentical(Location.Prop, Location.Address, NewValue.GetValue());
			const EPropertyBagAlterationResult Result = WriteBag(InSelf, NotifyMode, bIdenticalValue, [&](FInstancedPropertyBag& LiveBag)
			{
				// The pre-change notification may have changed the layout of the bag, so the value must be found again, and be the one the new value was made for
				FStructView LiveValue = LiveBag.GetMutableValue();
				const FPropertyBagPropertyDesc* LiveDesc = LiveBag.FindPropertyDescByName(Name);
				if (!LiveDesc || LiveDesc->CachedProperty != Location.Prop || !LiveValue.IsValid())
				{
					return EPropertyBagAlterationResult::SourcePropertyNotFound;
				}
				Location.Prop->CopyCompleteValue(Location.Prop->ContainerPtrToValuePtr<void>(LiveValue.GetMemory()), NewValue.GetValue());
				return EPropertyBagAlterationResult::Success;
			});
			if (!CheckAlteration(InSelf, Result, Name.ToString()))
			{
				return nullptr;
			}
			Py_RETURN_NONE;
		}

		static PyObject* AddProperty(FPyWrapperStruct* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			PyObject* PyName = nullptr;
			PyObject* PyValueType = nullptr;
			PyObject* PyValueTypeObject = nullptr;
			PyObject* PyContainerType = nullptr;
			PyObject* PyKeyType = nullptr;
			PyObject* PyKeyTypeObject = nullptr;
			PyObject* PyOverwrite = nullptr;
			PyObject* PyNotifyMode = nullptr;
			static const char* ArgsKwdList[] = { "name", "value_type", "value_type_object", "container_type", "key_type", "key_type_object", "overwrite", "notify_mode", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "OO|OOOOOO:add_property", (char**)ArgsKwdList, &PyName, &PyValueType, &PyValueTypeObject, &PyContainerType, &PyKeyType, &PyKeyTypeObject, &PyOverwrite, &PyNotifyMode))
			{
				return nullptr;
			}

			FName Name;
			EPropertyBagPropertyType ValueType = EPropertyBagPropertyType::None;
			EPropertyBagContainerType ContainerType = EPropertyBagContainerType::None;
			EPropertyBagPropertyType KeyType = EPropertyBagPropertyType::None;
			const UObject* ValueTypeObject = nullptr;
			const UObject* KeyTypeObject = nullptr;
			bool bOverwrite = true;
			if (!ParseName(InSelf, PyName, "name", Name)
				|| !ParseEnum(InSelf, PyValueType, "value_type", ValueType)
				|| !ParseEnum(InSelf, PyContainerType, "container_type", ContainerType)
				|| !ParseEnum(InSelf, PyKeyType, "key_type", KeyType)
				|| !ParseTypeObject(InSelf, PyValueTypeObject, "value_type_object", ValueTypeObject)
				|| !ParseTypeObject(InSelf, PyKeyTypeObject, "key_type_object", KeyTypeObject))
			{
				return nullptr;
			}
			if (PyOverwrite && !PyConversion::Nativize(PyOverwrite, bOverwrite))
			{
				return nullptr;
			}
			if (ValueType == EPropertyBagPropertyType::None || ValueType == EPropertyBagPropertyType::Count)
			{
				PyUtil::SetPythonError(PyExc_ValueError, InSelf, TEXT("'value_type' must be a property type"));
				return nullptr;
			}

			const FPropertyBagPropertyDesc Desc(Name, ContainerType, ValueType, ValueTypeObject, CPF_Edit, KeyType, KeyTypeObject);
			const bool bAdded = AlterLayout(InSelf, PyNotifyMode, MakeArrayView(&Desc, 1),
				[&](const FInstancedPropertyBag& Bag)
				{
					return !bOverwrite && Bag.FindPropertyDescByName(Name) ? FLayoutCheck::Fail(EPropertyBagAlterationResult::TargetPropertyAlreadyExists, Name) : FLayoutCheck();
				},
				[&](FInstancedPropertyBag& Bag)
				{
					return Bag.AddProperties(MakeArrayView(&Desc, 1), bOverwrite);
				},
				Name.ToString());
			if (!bAdded)
			{
				return nullptr;
			}
			Py_RETURN_NONE;
		}

		static PyObject* AddProperties(FPyWrapperStruct* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			PyObject* PyDescs = nullptr;
			PyObject* PyOverwrite = nullptr;
			PyObject* PyNotifyMode = nullptr;
			static const char* ArgsKwdList[] = { "descs", "overwrite", "notify_mode", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "O|OO:add_properties", (char**)ArgsKwdList, &PyDescs, &PyOverwrite, &PyNotifyMode))
			{
				return nullptr;
			}

			bool bOverwrite = true;
			if (PyOverwrite && !PyConversion::Nativize(PyOverwrite, bOverwrite))
			{
				return nullptr;
			}

			FPyObjectPtr PySequence = FPyObjectPtr::StealReference(PySequence_Fast(PyDescs, "'descs' must be a sequence of PropertyBagPropertyDesc"));
			if (!PySequence)
			{
				return nullptr;
			}

			TArray<FPropertyBagPropertyDesc> Descs;
			const Py_ssize_t NumDescs = PySequence_Fast_GET_SIZE(PySequence.Get());
			Descs.Reserve((int32)NumDescs);
			for (Py_ssize_t Index = 0; Index < NumDescs; ++Index)
			{
				if (!NativizeDesc(InSelf, PySequence_Fast_GET_ITEM(PySequence.Get(), Index), Descs.AddDefaulted_GetRef()))
				{
					return nullptr;
				}
			}

			const bool bAdded = AlterLayout(InSelf, PyNotifyMode, Descs,
				[&](const FInstancedPropertyBag& Bag)
				{
					if (!bOverwrite)
					{
						for (const FPropertyBagPropertyDesc& Desc : Descs)
						{
							if (Bag.FindPropertyDescByName(Desc.Name))
							{
								return FLayoutCheck::Fail(EPropertyBagAlterationResult::TargetPropertyAlreadyExists, Desc.Name);
							}
						}
					}
					return FLayoutCheck();
				},
				[&](FInstancedPropertyBag& Bag)
				{
					return Bag.AddProperties(Descs, bOverwrite);
				},
				FString());
			if (!bAdded)
			{
				return nullptr;
			}
			Py_RETURN_NONE;
		}

		static PyObject* RemoveProperty(FPyWrapperStruct* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			PyObject* PyName = nullptr;
			PyObject* PyNotifyMode = nullptr;
			static const char* ArgsKwdList[] = { "name", "notify_mode", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "O|O:remove_property", (char**)ArgsKwdList, &PyName, &PyNotifyMode))
			{
				return nullptr;
			}

			FName Name;
			if (!ParseName(InSelf, PyName, "name", Name))
			{
				return nullptr;
			}

			const bool bRemoved = AlterLayout(InSelf, PyNotifyMode, {},
				[&](const FInstancedPropertyBag& Bag)
				{
					return Bag.FindPropertyDescByName(Name) ? FLayoutCheck() : FLayoutCheck::Fail(EPropertyBagAlterationResult::SourcePropertyNotFound, Name);
				},
				[&](FInstancedPropertyBag& Bag)
				{
					return Bag.RemovePropertyByName(Name);
				},
				Name.ToString());
			if (!bRemoved)
			{
				return nullptr;
			}
			Py_RETURN_NONE;
		}

		static PyObject* RenameProperty(FPyWrapperStruct* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			PyObject* PyName = nullptr;
			PyObject* PyNewName = nullptr;
			PyObject* PyNotifyMode = nullptr;
			static const char* ArgsKwdList[] = { "name", "new_name", "notify_mode", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "OO|O:rename_property", (char**)ArgsKwdList, &PyName, &PyNewName, &PyNotifyMode))
			{
				return nullptr;
			}

			FName Name;
			FName NewName;
			if (!ParseName(InSelf, PyName, "name", Name) || !ParseName(InSelf, PyNewName, "new_name", NewName))
			{
				return nullptr;
			}

			// The new name is checked as the name of a new property would be, to find out if the bag will accept it
			const FPropertyBagPropertyDesc NewNameDesc(NewName, EPropertyBagPropertyType::Int32);
			const bool bRenamed = AlterLayout(InSelf, PyNotifyMode, MakeArrayView(&NewNameDesc, 1),
				[&](const FInstancedPropertyBag& Bag)
				{
					if (!Bag.FindPropertyDescByName(Name))
					{
						return FLayoutCheck::Fail(EPropertyBagAlterationResult::SourcePropertyNotFound, Name);
					}
					// The bag sanitizes the new name unless it is made to be strict about it, so what is taken is decided by the name it would give
					if (Bag.FindPropertyDescByName(NewName) || Bag.FindPropertyDescByName(FInstancedPropertyBag::SanitizePropertyName(NewName)))
					{
						return FLayoutCheck::Fail(EPropertyBagAlterationResult::TargetPropertyAlreadyExists, NewName);
					}
					return FLayoutCheck();
				},
				[&](FInstancedPropertyBag& Bag)
				{
					return Bag.RenameProperty(Name, NewName);
				},
				Name.ToString());
			if (!bRenamed)
			{
				return nullptr;
			}
			Py_RETURN_NONE;
		}

		static PyObject* DuplicateProperty(FPyWrapperStruct* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			PyObject* PyName = nullptr;
			PyObject* PyNewName = nullptr;
			PyObject* PyNotifyMode = nullptr;
			static const char* ArgsKwdList[] = { "name", "new_name", "notify_mode", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "O|OO:duplicate_property", (char**)ArgsKwdList, &PyName, &PyNewName, &PyNotifyMode))
			{
				return nullptr;
			}

			FName Name;
			FName NewName;
			if (!ParseName(InSelf, PyName, "name", Name) || (PyNewName && PyNewName != Py_None && !ParseName(InSelf, PyNewName, "new_name", NewName)))
			{
				return nullptr;
			}

			const FPropertyBagPropertyDesc NewNameDesc(NewName, EPropertyBagPropertyType::Int32);
			const TConstArrayView<FPropertyBagPropertyDesc> NewDescs = NewName.IsNone() ? TConstArrayView<FPropertyBagPropertyDesc>() : TConstArrayView<FPropertyBagPropertyDesc>(&NewNameDesc, 1);
			const bool bDuplicated = AlterLayout(InSelf, PyNotifyMode, NewDescs,
				[&](const FInstancedPropertyBag& Bag)
				{
					if (!Bag.FindPropertyDescByName(Name))
					{
						return FLayoutCheck::Fail(EPropertyBagAlterationResult::SourcePropertyNotFound, Name);
					}
					if (!NewName.IsNone() && Bag.FindPropertyDescByName(NewName))
					{
						return FLayoutCheck::Fail(EPropertyBagAlterationResult::TargetPropertyAlreadyExists, NewName);
					}
					return FLayoutCheck();
				},
				[&](FInstancedPropertyBag& Bag)
				{
					return Bag.DuplicateProperty(Name, &NewName);
				},
				Name.ToString());
			if (!bDuplicated)
			{
				return nullptr;
			}
			return PyConversion::Pythonize(NewName);
		}

		static PyObject* ReorderProperty(FPyWrapperStruct* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			PyObject* PySource = nullptr;
			PyObject* PyTarget = nullptr;
			PyObject* PyInsertBefore = nullptr;
			PyObject* PyNotifyMode = nullptr;
			static const char* ArgsKwdList[] = { "source", "target", "insert_before", "notify_mode", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "OO|OO:reorder_property", (char**)ArgsKwdList, &PySource, &PyTarget, &PyInsertBefore, &PyNotifyMode))
			{
				return nullptr;
			}

			bool bInsertBefore = true;
			if (PyInsertBefore && !PyConversion::Nativize(PyInsertBefore, bInsertBefore))
			{
				return nullptr;
			}

			// Properties are given by name or, for both, by index
			int32 SourceIndex = INDEX_NONE;
			int32 TargetIndex = INDEX_NONE;
			FName SourceName;
			FName TargetName;
			const bool bByIndex = PyLong_Check(PySource) && PyLong_Check(PyTarget);
			if (bByIndex)
			{
				if (!PyConversion::Nativize(PySource, SourceIndex) || !PyConversion::Nativize(PyTarget, TargetIndex))
				{
					return nullptr;
				}
			}
			else if (!ParseName(InSelf, PySource, "source", SourceName) || !ParseName(InSelf, PyTarget, "target", TargetName))
			{
				return nullptr;
			}

			const bool bReordered = AlterLayout(InSelf, PyNotifyMode, {},
				[&](const FInstancedPropertyBag& Bag)
				{
					int32 Source = SourceIndex;
					int32 Target = TargetIndex;
					FString SourceDescription = FString::FromInt(SourceIndex);
					FString TargetDescription = FString::FromInt(TargetIndex);
					if (!bByIndex)
					{
						const FPropertyBagPropertyDesc* SourceDesc = Bag.FindPropertyDescByName(SourceName);
						const FPropertyBagPropertyDesc* TargetDesc = Bag.FindPropertyDescByName(TargetName);
						Source = SourceDesc ? SourceDesc->GetCachedIndex() : INDEX_NONE;
						Target = TargetDesc ? TargetDesc->GetCachedIndex() : INDEX_NONE;
						SourceDescription = SourceName.ToString();
						TargetDescription = TargetName.ToString();
					}

					// As the bag decides, a property is not moved relative to itself, whether or not it exists
					if (Source == Target)
					{
						return Source == INDEX_NONE && !bByIndex ? FLayoutCheck::Fail(EPropertyBagAlterationResult::SourcePropertyNotFound, SourceDescription) : FLayoutCheck::NoChange();
					}
					if (Source < 0 || Source >= Bag.GetNumPropertiesInBag())
					{
						return FLayoutCheck::Fail(EPropertyBagAlterationResult::SourcePropertyNotFound, SourceDescription);
					}
					if (Target < 0 || Target >= Bag.GetNumPropertiesInBag())
					{
						return FLayoutCheck::Fail(EPropertyBagAlterationResult::TargetPropertyNotFound, TargetDescription);
					}
					return FLayoutCheck();
				},
				[&](FInstancedPropertyBag& Bag)
				{
					return bByIndex ? Bag.ReorderProperty(SourceIndex, TargetIndex, bInsertBefore) : Bag.ReorderProperty(SourceName, TargetName, bInsertBefore);
				},
				bByIndex ? FString::FromInt(SourceIndex) : SourceName.ToString());
			if (!bReordered)
			{
				return nullptr;
			}
			Py_RETURN_NONE;
		}

		static PyObject* Reset(FPyWrapperStruct* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			PyObject* PyNotifyMode = nullptr;
			static const char* ArgsKwdList[] = { "notify_mode", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "|O:reset", (char**)ArgsKwdList, &PyNotifyMode))
			{
				return nullptr;
			}

			const bool bReset = AlterLayout(InSelf, PyNotifyMode, {},
				[](const FInstancedPropertyBag& Bag)
				{
					return Bag.GetNumPropertiesInBag() == 0 ? FLayoutCheck::NoChange() : FLayoutCheck();
				},
				[](FInstancedPropertyBag& Bag)
				{
					Bag.Reset();
					return EPropertyBagAlterationResult::Success;
				},
				FString());
			if (!bReset)
			{
				return nullptr;
			}
			Py_RETURN_NONE;
		}

#if WITH_EDITOR
		static PyObject* HasPropertyMetadata(FPyWrapperStruct* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			PyObject* PyName = nullptr;
			PyObject* PyKey = nullptr;
			static const char* ArgsKwdList[] = { "name", "key", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "OO:has_property_metadata", (char**)ArgsKwdList, &PyName, &PyKey))
			{
				return nullptr;
			}

			const FInstancedPropertyBag* Bag = GetPropertyBag(InSelf);
			FName Name;
			FName Key;
			if (!Bag || !ParseName(InSelf, PyName, "name", Name) || !ParseName(InSelf, PyKey, "key", Key))
			{
				return nullptr;
			}

			const FPropertyBagPropertyDesc* Desc = Bag->FindPropertyDescByName(Name);
			if (!Desc)
			{
				PyUtil::SetPythonError(PyExc_KeyError, InSelf, *FString::Printf(TEXT("Property '%s' was not found"), *Name.ToString()));
				return nullptr;
			}
			return PyConversion::Pythonize(Desc->HasMetaData(Key));
		}

		static PyObject* GetPropertyMetadata(FPyWrapperStruct* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			PyObject* PyName = nullptr;
			PyObject* PyKey = nullptr;
			static const char* ArgsKwdList[] = { "name", "key", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "OO:get_property_metadata", (char**)ArgsKwdList, &PyName, &PyKey))
			{
				return nullptr;
			}

			const FInstancedPropertyBag* Bag = GetPropertyBag(InSelf);
			FName Name;
			FName Key;
			if (!Bag || !ParseName(InSelf, PyName, "name", Name) || !ParseName(InSelf, PyKey, "key", Key))
			{
				return nullptr;
			}

			const FPropertyBagPropertyDesc* Desc = Bag->FindPropertyDescByName(Name);
			if (!Desc)
			{
				PyUtil::SetPythonError(PyExc_KeyError, InSelf, *FString::Printf(TEXT("Property '%s' was not found"), *Name.ToString()));
				return nullptr;
			}
			if (!Desc->HasMetaData(Key))
			{
				Py_RETURN_NONE;
			}
			return PyConversion::Pythonize(Desc->GetMetaData(Key));
		}

		/**
		 * Changes the metadata of a property, by replacing the property with a changed copy of itself, which keeps its identity and value.
		 * @param InAlterDesc Changes the copy of the description, returning false if that leaves it as it was.
		 */
		static PyObject* AlterPropertyMetadata(FPyWrapperStruct* InSelf, PyObject* InPyName, PyObject* InPyKey, PyObject* InPyNotifyMode, const TFunctionRef<bool(FPropertyBagPropertyDesc&, const FName)>& InAlterDesc)
		{
			FName Name;
			FName Key;
			if (!ParseName(InSelf, InPyName, "name", Name) || !ParseName(InSelf, InPyKey, "key", Key))
			{
				return nullptr;
			}

			const bool bAltered = AlterLayout(InSelf, InPyNotifyMode, {},
				[&](const FInstancedPropertyBag& Bag)
				{
					const FPropertyBagPropertyDesc* Existing = Bag.FindPropertyDescByName(Name);
					if (!Existing)
					{
						return FLayoutCheck::Fail(EPropertyBagAlterationResult::SourcePropertyNotFound, Name);
					}

					FPropertyBagPropertyDesc Desc = *Existing;
					return InAlterDesc(Desc, Key) ? FLayoutCheck() : FLayoutCheck::NoChange();
				},
				[&](FInstancedPropertyBag& Bag)
				{
					const FPropertyBagPropertyDesc* Existing = Bag.FindPropertyDescByName(Name);
					if (!Existing)
					{
						return EPropertyBagAlterationResult::SourcePropertyNotFound;
					}

					FPropertyBagPropertyDesc Desc = *Existing;
					InAlterDesc(Desc, Key);
					return Bag.AddProperties(MakeArrayView(&Desc, 1), true);
				},
				Name.ToString());
			if (!bAltered)
			{
				return nullptr;
			}
			Py_RETURN_NONE;
		}

		static PyObject* SetPropertyMetadata(FPyWrapperStruct* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			PyObject* PyName = nullptr;
			PyObject* PyKey = nullptr;
			PyObject* PyValue = nullptr;
			PyObject* PyNotifyMode = nullptr;
			static const char* ArgsKwdList[] = { "name", "key", "value", "notify_mode", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "OOO|O:set_property_metadata", (char**)ArgsKwdList, &PyName, &PyKey, &PyValue, &PyNotifyMode))
			{
				return nullptr;
			}

			FString Value;
			if (!PyConversion::Nativize(PyValue, Value))
			{
				PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert 'value' (%s) to 'str'"), *PyUtil::GetFriendlyTypename(PyValue)));
				return nullptr;
			}

			return AlterPropertyMetadata(InSelf, PyName, PyKey, PyNotifyMode, [&Value](FPropertyBagPropertyDesc& Desc, const FName Key)
			{
				if (Desc.HasMetaData(Key) && Desc.GetMetaData(Key) == Value)
				{
					return false;
				}
				Desc.SetMetaData(Key, Value);
				return true;
			});
		}

		static PyObject* RemovePropertyMetadata(FPyWrapperStruct* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			PyObject* PyName = nullptr;
			PyObject* PyKey = nullptr;
			PyObject* PyNotifyMode = nullptr;
			static const char* ArgsKwdList[] = { "name", "key", "notify_mode", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "OO|O:remove_property_metadata", (char**)ArgsKwdList, &PyName, &PyKey, &PyNotifyMode))
			{
				return nullptr;
			}

			return AlterPropertyMetadata(InSelf, PyName, PyKey, PyNotifyMode, [](FPropertyBagPropertyDesc& Desc, const FName Key)
			{
				if (!Desc.HasMetaData(Key))
				{
					return false;
				}
				Desc.RemoveMetadata(Key);
				return true;
			});
		}
#endif // WITH_EDITOR
	};
}

bool IsPropertyBagType(const UScriptStruct* InStruct)
{
	return InStruct == FInstancedPropertyBag::StaticStruct();
}

void AddMethods(PyTypeObject* InPyType)
{
	static PyMethodDef PyMethods[] = {
		{ "get_num_properties", PyCFunctionCast(&Private::FMethods::GetNumProperties), METH_NOARGS, "get_num_properties(self) -> int -- get the number of properties in this property bag" },
		{ "get_property_descs", PyCFunctionCast(&Private::FMethods::GetPropertyDescs), METH_NOARGS, "get_property_descs(self) -> List[PropertyBagPropertyDesc] -- get a copy of the description of each property in this property bag, in order" },
		{ "find_property_desc", PyCFunctionCast(&Private::FMethods::FindPropertyDesc), METH_VARARGS | METH_KEYWORDS, "find_property_desc(self, name: Name) -> Optional[PropertyBagPropertyDesc] -- get a copy of the description of the named property, or None if there is no such property" },
		{ "has_property", PyCFunctionCast(&Private::FMethods::HasProperty), METH_VARARGS | METH_KEYWORDS, "has_property(self, name: Name) -> bool -- True if this property bag has a property of the given name" },
		{ "get_property_value", PyCFunctionCast(&Private::FMethods::GetPropertyValue), METH_VARARGS | METH_KEYWORDS, "get_property_value(self, name: Name) -> Any -- get a copy of the value of the named property (raises KeyError if there is no such property)" },
		{ "set_property_value", PyCFunctionCast(&Private::FMethods::SetPropertyValue), METH_VARARGS | METH_KEYWORDS, "set_property_value(self, name: Name, value: Any, notify_mode: PropertyAccessChangeNotifyMode = PropertyAccessChangeNotifyMode.DEFAULT) -> None -- set the value of the named property in place, emitting change notifications for the owner of this property bag according to notify_mode (by default, only if the value changed), and propagating the change to the archetype instances that inherit this property bag from a template (raises KeyError if there is no such property)" },
		{ "add_property", PyCFunctionCast(&Private::FMethods::AddProperty), METH_VARARGS | METH_KEYWORDS, "add_property(self, name: Name, value_type: PropertyBagPropertyType, value_type_object: Optional[Object] = None, container_type: PropertyBagContainerType = PropertyBagContainerType.NONE, key_type: PropertyBagPropertyType = PropertyBagPropertyType.NONE, key_type_object: Optional[Object] = None, overwrite: bool = True, notify_mode: PropertyAccessChangeNotifyMode = PropertyAccessChangeNotifyMode.DEFAULT) -> None -- add a property to this property bag. value_type_object is the class, struct or enum for a property of those types, and key_type and key_type_object describe the key of a map. If a property of that name exists, overwrite replaces it, which is how to change its type or container type (its value is kept where it can be converted) while raising ValueError if it is False" },
		{ "add_properties", PyCFunctionCast(&Private::FMethods::AddProperties), METH_VARARGS | METH_KEYWORDS, "add_properties(self, descs: Sequence[PropertyBagPropertyDesc], overwrite: bool = True, notify_mode: PropertyAccessChangeNotifyMode = PropertyAccessChangeNotifyMode.DEFAULT) -> None -- add properties to this property bag in one go, which is much cheaper than adding them one at a time, and can describe nested containers. As for add_property, overwrite replaces a property of the same name" },
		{ "remove_property", PyCFunctionCast(&Private::FMethods::RemoveProperty), METH_VARARGS | METH_KEYWORDS, "remove_property(self, name: Name, notify_mode: PropertyAccessChangeNotifyMode = PropertyAccessChangeNotifyMode.DEFAULT) -> None -- remove the named property from this property bag (raises KeyError if there is no such property)" },
		{ "rename_property", PyCFunctionCast(&Private::FMethods::RenameProperty), METH_VARARGS | METH_KEYWORDS, "rename_property(self, name: Name, new_name: Name, notify_mode: PropertyAccessChangeNotifyMode = PropertyAccessChangeNotifyMode.DEFAULT) -> None -- rename a property in this property bag (raises KeyError if there is no such property, or ValueError if new_name is taken)" },
		{ "duplicate_property", PyCFunctionCast(&Private::FMethods::DuplicateProperty), METH_VARARGS | METH_KEYWORDS, "duplicate_property(self, name: Name, new_name: Optional[Name] = None, notify_mode: PropertyAccessChangeNotifyMode = PropertyAccessChangeNotifyMode.DEFAULT) -> Name -- copy a property and its value, under new_name or a name made from the original, and return the name of the copy" },
		{ "reorder_property", PyCFunctionCast(&Private::FMethods::ReorderProperty), METH_VARARGS | METH_KEYWORDS, "reorder_property(self, source: Union[Name, int], target: Union[Name, int], insert_before: bool = True, notify_mode: PropertyAccessChangeNotifyMode = PropertyAccessChangeNotifyMode.DEFAULT) -> None -- move the source property to before (or after, if insert_before is False) the target property, with both given by name or both by index" },
		{ "reset", PyCFunctionCast(&Private::FMethods::Reset), METH_VARARGS | METH_KEYWORDS, "reset(self, notify_mode: PropertyAccessChangeNotifyMode = PropertyAccessChangeNotifyMode.DEFAULT) -> None -- remove every property from this property bag" },
#if WITH_EDITOR
		{ "has_property_metadata", PyCFunctionCast(&Private::FMethods::HasPropertyMetadata), METH_VARARGS | METH_KEYWORDS, "has_property_metadata(self, name: Name, key: Name) -> bool -- True if the named property has the given metadata, such as Category, ToolTip or UIMin (raises KeyError if there is no such property)" },
		{ "get_property_metadata", PyCFunctionCast(&Private::FMethods::GetPropertyMetadata), METH_VARARGS | METH_KEYWORDS, "get_property_metadata(self, name: Name, key: Name) -> Optional[str] -- get the value of the given metadata of the named property, or None if it has none (raises KeyError if there is no such property)" },
		{ "set_property_metadata", PyCFunctionCast(&Private::FMethods::SetPropertyMetadata), METH_VARARGS | METH_KEYWORDS, "set_property_metadata(self, name: Name, key: Name, value: str, notify_mode: PropertyAccessChangeNotifyMode = PropertyAccessChangeNotifyMode.DEFAULT) -> None -- set the given metadata of the named property, which keeps the property's value (raises KeyError if there is no such property)" },
		{ "remove_property_metadata", PyCFunctionCast(&Private::FMethods::RemovePropertyMetadata), METH_VARARGS | METH_KEYWORDS, "remove_property_metadata(self, name: Name, key: Name, notify_mode: PropertyAccessChangeNotifyMode = PropertyAccessChangeNotifyMode.DEFAULT) -> None -- remove the given metadata from the named property (raises KeyError if there is no such property)" },
#endif // WITH_EDITOR
		{ nullptr, nullptr, 0, nullptr }
	};

	FPyScopedGIL GIL;
	for (PyMethodDef* MethodDef = PyMethods; MethodDef->ml_name; ++MethodDef)
	{
		FPyObjectPtr MethodDescriptor = FPyObjectPtr::StealReference(PyDescr_NewMethod(InPyType, MethodDef));
		if (MethodDescriptor)
		{
			PyDict_SetItemString(InPyType->tp_dict, MethodDef->ml_name, MethodDescriptor);
		}
	}
	PyType_Modified(InPyType);
}

}

#endif	// WITH_PYTHON
