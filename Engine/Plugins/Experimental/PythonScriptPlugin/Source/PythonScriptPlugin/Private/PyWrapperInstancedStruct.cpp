// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PyWrapperInstancedStruct.h"

#include "PyConversion.h"
#include "PyWrapperElementEditor.h"
#include "PyWrapperStruct.h"
#include "PyGIL.h"
#include "PyPtr.h"
#include "PyUtil.h"
#include "PyWrapperTypeRegistry.h"
#include "PyWriteScope.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_PYTHON

namespace UE::Python::InstancedStruct
{

namespace Private
{
	/**
	 * Sets Target from a Python value (a wrapped struct or None).
	 * @return false on failure, which sets a Python error unless the write scope that is open (if any) refused the value, which is for the caller to raise
	 */
	bool SetValue(FInstancedStruct& Target, PyObject* InPyValue, PyObject* InErrorContext)
	{
		if (InPyValue == Py_None)
		{
			Target.Reset();
			return true;
		}

		if (PyObject_TypeCheck(InPyValue, &PyWrapperStructType))
		{
			FPyWrapperStruct* PyStruct = (FPyWrapperStruct*)InPyValue;
			if (!FPyWrapperStruct::ValidateInternalState(PyStruct))
			{
				return false;
			}

			// The struct is copied as a whole, rather than converted one reference at a time
			if (!PyUtil::FWriteScope::PassesStructChecks(PyStruct->ScriptStruct, PyStruct->StructInstance))
			{
				return false;
			}

			if (IsInstancedStructType(PyStruct->ScriptStruct))
			{
				Target = *static_cast<const FInstancedStruct*>(PyStruct->StructInstance);
			}
			else
			{
				Target.InitializeAs(PyStruct->ScriptStruct, static_cast<const uint8*>(PyStruct->StructInstance));
			}
			return true;
		}

		PyUtil::SetPythonError(PyExc_TypeError, InErrorContext, *FString::Printf(TEXT("Cannot store '%s' in an InstancedStruct; expected an Unreal struct or None (to hold a default-constructed struct of a given type, use reset(struct_type))"), *PyUtil::GetFriendlyTypename(InPyValue)));
		return false;
	}

	/**
	 * Resolves a struct type given from Python (a ScriptStruct, or the Python type of a wrapped struct).
	 * @return The struct, or null (without setting an error) if InPyStructType is not a struct type.
	 */
	const UScriptStruct* ResolveStructType(PyObject* InPyStructType)
	{
		if (PyType_Check(InPyStructType) && PyType_IsSubtype((PyTypeObject*)InPyStructType, &PyWrapperStructType))
		{
			return FPyWrapperStructMetaData::GetStruct((PyTypeObject*)InPyStructType);
		}

		UObject* StructObject = nullptr;
		if (PyConversion::Nativize(InPyStructType, StructObject, PyConversion::ESetErrorState::No))
		{
			return Cast<UScriptStruct>(StructObject);
		}
		return nullptr;
	}

	FInstancedStruct* GetInstancedStruct(FPyWrapperStruct* InSelf)
	{
		if (!FPyWrapperStruct::ValidateInternalState(InSelf))
		{
			return nullptr;
		}
		return static_cast<FInstancedStruct*>(InSelf->StructInstance);
	}

	struct FMethods
	{
		static PyObject* GetValue(FPyWrapperStruct* InSelf)
		{
			FInstancedStruct* Instanced = GetInstancedStruct(InSelf);
			if (!Instanced)
			{
				return nullptr;
			}
			if (!Instanced->IsValid())
			{
				Py_RETURN_NONE;
			}

			UScriptStruct* ValueStruct = const_cast<UScriptStruct*>(Instanced->GetScriptStruct());
			return (PyObject*)FPyWrapperStructFactory::Get().CreateInstance(ValueStruct, Instanced->GetMutableMemory(), FPyWrapperOwnerContext(), EPyConversionMethod::Copy);
		}

		static PyObject* SetValue(FPyWrapperStruct* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			FInstancedStruct* Instanced = GetInstancedStruct(InSelf);
			if (!Instanced)
			{
				return nullptr;
			}

			PyObject* PyValue = nullptr;
			static const char* ArgsKwdList[] = { "value", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "O:set_value", (char**)ArgsKwdList, &PyValue))
			{
				return nullptr;
			}

			// Setting the value overwrites the struct on its owner, if it has one, so is a write to the property that holds it
			PYUTIL_BEGIN_CONTAINER_WRITE(WriteScope, InSelf, PyUtil::FWriteScope::EContainerWrite::Store, nullptr)

			if (!Private::SetValue(*Instanced, PyValue, (PyObject*)InSelf))
			{
				WriteScope.RaiseIfDenied(InSelf);
				return nullptr;
			}
			Py_RETURN_NONE;
		}

		static PyObject* GetStructType(FPyWrapperStruct* InSelf)
		{
			FInstancedStruct* Instanced = GetInstancedStruct(InSelf);
			if (!Instanced)
			{
				return nullptr;
			}
			return PyConversion::Pythonize(const_cast<UScriptStruct*>(Instanced->GetScriptStruct()));
		}

		static PyObject* Reset(FPyWrapperStruct* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			FInstancedStruct* Instanced = GetInstancedStruct(InSelf);
			if (!Instanced)
			{
				return nullptr;
			}

			PyObject* PyStructType = nullptr;
			static const char* ArgsKwdList[] = { "struct_type", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "|O:reset", (char**)ArgsKwdList, &PyStructType))
			{
				return nullptr;
			}

			const UScriptStruct* NewStructType = nullptr;
			if (PyStructType && PyStructType != Py_None)
			{
				NewStructType = ResolveStructType(PyStructType);
				if (!NewStructType)
				{
					PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Cannot reset an InstancedStruct to '%s'; expected a ScriptStruct or an Unreal struct type"), *PyUtil::GetFriendlyTypename(PyStructType)));
					return nullptr;
				}
			}

			// Resetting overwrites the struct on its owner, if it has one, so is a write to the property that holds it, though it stores nothing from script
			PYUTIL_BEGIN_CONTAINER_WRITE(WriteScope, InSelf, PyUtil::FWriteScope::EContainerWrite::Modify, nullptr)

			Instanced->InitializeAs(NewStructType);
			Py_RETURN_NONE;
		}

		static PyObject* IsValid(FPyWrapperStruct* InSelf)
		{
			FInstancedStruct* Instanced = GetInstancedStruct(InSelf);
			if (!Instanced)
			{
				return nullptr;
			}
			return PyConversion::Pythonize(Instanced->IsValid());
		}
	};
}

extern PyTypeObject PyWrapperInstancedStructEditorType;

/** Traits for editing the struct held by a wrapped instanced struct via 'edit_value' and 'modify_value' */
struct FPyWrapperInstancedStructEditorTraits
{
	typedef PyUtil::FPropValueOnScope FElementOnScope;

	/**
	 * The type of the struct being edited, along with a snapshot of its value, as the instanced struct may be changed while it's being edited.
	 * The value of the snapshot owns a property describing the struct, as an instanced struct has no property for the struct it holds.
	 * The type is kept alive (and declared before the snapshot, so it outlives it), as the property and the snapshot rely on it.
	 */
	struct FElementKey
	{
		TStrongObjectPtr<UScriptStruct> Struct;
		TPyWrapperElementSnapshot<FElementOnScope> Snapshot;
	};

	static constexpr bool bElementIsKey = false;

	static constexpr bool bHasKeyArg = false;

	static constexpr const char* EditArgsFormat = "|O:edit_value";

	static constexpr const char* ModifyArgsFormat = "O|O:modify_value";

	static PyTypeObject* GetEditorType()
	{
		return &PyWrapperInstancedStructEditorType;
	}

	static bool ParseElementKey(FPyWrapperStruct* InInstance, PyObject* InPyKeyObj, FElementKey& OutKey)
	{
		FInstancedStruct* Instanced = Private::GetInstancedStruct(InInstance);
		if (!Instanced)
		{
			return false;
		}

		if (!Instanced->IsValid())
		{
			PyUtil::SetPythonError(PyExc_Exception, InInstance, TEXT("Cannot edit an empty InstancedStruct (use set_value or reset to give it a value)"));
			return false;
		}

		OutKey.Struct.Reset(const_cast<UScriptStruct*>(Instanced->GetScriptStruct()));
		PyUtil::FConstPropOnScope StructProp = PyUtil::FConstPropOnScope::OwnedReference(PyUtil::CreateProperty(PyUtil::FPropertyDef(FStructProperty::StaticClass(), OutKey.Struct.Get()), 1, nullptr, OutKey.Struct->GetFName()));
		if (!StructProp)
		{
			PyUtil::SetPythonError(PyExc_Exception, InInstance, *FString::Printf(TEXT("Internal Error - Failed to create a property for '%s'"), *OutKey.Struct->GetName()));
			return false;
		}

		return OutKey.Snapshot.Init((PyObject*)InInstance, MakeUnique<FElementOnScope>(MoveTemp(StructProp)), Instanced->GetMutableMemory());
	}

	/** The property describing the struct being edited, which is owned by the value of the snapshot */
	static const FProperty* GetStructProp(const FElementKey& InKey)
	{
		return InKey.Snapshot.Value->GetProp();
	}

	static PyObject* CopyElement(FPyWrapperStruct* InInstance, const FElementKey& InKey)
	{
		PyObject* PyValueObj = nullptr;
		if (!PyConversion::PythonizeProperty(GetStructProp(InKey), LocateElementPtr(InInstance, InKey), PyValueObj, EPyConversionMethod::Copy) || !PyValueObj)
		{
			PyUtil::SetPythonError(PyExc_TypeError, InInstance, *FString::Printf(TEXT("Failed to convert the struct held by the InstancedStruct (%s)"), *InKey.Struct->GetName()));
			return nullptr;
		}

		// Owned by the instanced struct without a property, as the temporary property describing the struct isn't a member of the instanced struct (and the copy may outlive it)
		PyUtil::SetCopyOwner(PyValueObj, FPyWrapperOwnerContext((PyObject*)InInstance));
		return PyValueObj;
	}

	static void* LocateElementPtr(FPyWrapperStruct* InInstance, const FElementKey& InKey)
	{
		FInstancedStruct* Instanced = static_cast<FInstancedStruct*>(InInstance->StructInstance);
		return Instanced->IsValid() && Instanced->GetScriptStruct() == InKey.Struct.Get() ? Instanced->GetMutableMemory() : nullptr;
	}

	static TUniquePtr<FElementOnScope> MakeElementValue(FPyWrapperStruct* InInstance, const FElementKey& InKey)
	{
		return MakeUnique<FElementOnScope>(PyUtil::FConstPropOnScope::ExternalReference(GetStructProp(InKey)));
	}

	static FPyWrapperOwnerContext GetWriteOwnerContext(FPyWrapperStruct* InInstance, const FElementKey& InKey)
	{
		return InInstance->OwnerContext;
	}

	static void* GetOwnerValuePtr(FPyWrapperStruct* InInstance, const FElementKey& InKey)
	{
		return InInstance->StructInstance;
	}

	static void AddElementNotifyInfo(FPyWrapperStruct* InInstance, const FElementKey& InKey, FPropertyAccessChangeNotify& InOutChangeNotify)
	{
	}

	static void SetElementInvalidatedError(FPyWrapperStruct* InInstance, const FElementKey& InKey)
	{
		PyUtil::SetPythonError(PyExc_RuntimeError, InInstance, TEXT("The struct held by the InstancedStruct was changed or removed since its editor was created; the edit was discarded"));
	}

	static int TraverseElementKey(const FElementKey& InKey, visitproc InVisit, void* InArg)
	{
		return InKey.Snapshot.Traverse(InVisit, InArg);
	}
};

/** Context manager used to edit the struct held by a wrapped instanced struct */
typedef TPyWrapperElementEditor<FPyWrapperStruct, FPyWrapperInstancedStructEditorTraits> FPyWrapperInstancedStructEditor;

PyTypeObject PyWrapperInstancedStructEditorType = InitializePyWrapperElementEditorType<FPyWrapperStruct, FPyWrapperInstancedStructEditorTraits>("InstancedStructEditor", "Type for all Unreal exposed instanced struct editors");

bool IsInstancedStructType(const UScriptStruct* InStruct)
{
	return InStruct == FInstancedStruct::StaticStruct();
}

FPyWrapperStruct* WrapValue(PyObject* InPyValue, PyTypeObject* InType)
{
	if (InPyValue != Py_None && !PyObject_TypeCheck(InPyValue, &PyWrapperStructType))
	{
		return nullptr;
	}

	FPyWrapperStructPtr NewStruct = FPyWrapperStructPtr::StealReference(FPyWrapperStruct::New(InType));
	if (!NewStruct || FPyWrapperStruct::Init(NewStruct) != 0)
	{
		return nullptr;
	}

	FInstancedStruct* Instanced = Private::GetInstancedStruct(NewStruct);
	if (!Instanced || !Private::SetValue(*Instanced, InPyValue, (PyObject*)NewStruct.Get()))
	{
		return nullptr;
	}
	return NewStruct.Release();
}

int Init(FPyWrapperStruct* InSelf, PyObject* InArgs, PyObject* InKwds)
{
	PyObject* PyValue = nullptr;
	static const char* ArgsKwdList[] = { "value", nullptr };
	if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "|O:call", (char**)ArgsKwdList, &PyValue))
	{
		return -1;
	}

	FInstancedStruct* Instanced = Private::GetInstancedStruct(InSelf);
	if (!Instanced)
	{
		return -1;
	}
	if (!PyValue)
	{
		return 0;
	}

	// A struct type (rather than a struct) makes a default-constructed struct of that type, as for reset
	if (PyValue != Py_None)
	{
		if (const UScriptStruct* StructType = Private::ResolveStructType(PyValue))
		{
			Instanced->InitializeAs(StructType);
			return 0;
		}
	}

	if (!Private::SetValue(*Instanced, PyValue, (PyObject*)InSelf))
	{
		return -1;
	}
	return 0;
}

void AddMethods(PyTypeObject* InPyType)
{
	// NOTE: _T = typing.TypeVar('_T') and Type/Any/Union/Optional are defined by the Python typing module.
	static PyMethodDef PyMethods[] = {
		{ "get_value", PyCFunctionCast(&Private::FMethods::GetValue), METH_NOARGS, "get_value(self) -> Optional[StructBase] -- get a copy of the struct held by this instanced struct (as its most specific wrapped type), or None if it is empty" },
		{ "set_value", PyCFunctionCast(&Private::FMethods::SetValue), METH_VARARGS | METH_KEYWORDS, "set_value(self, value: Optional[StructBase]) -> None -- store a copy of the given struct (of any type) in this instanced struct, or empty it if value is None" },
		{ "get_struct_type", PyCFunctionCast(&Private::FMethods::GetStructType), METH_NOARGS, "get_struct_type(self) -> Optional[ScriptStruct] -- get the type of the struct held by this instanced struct, or None if it is empty" },
		{ "reset", PyCFunctionCast(&Private::FMethods::Reset), METH_VARARGS | METH_KEYWORDS, "reset(self, struct_type: Optional[Union[ScriptStruct, Type[StructBase]]] = None) -> None -- empty this instanced struct, or reset it to a default-constructed struct of the given type" },
		{ "is_valid", PyCFunctionCast(&Private::FMethods::IsValid), METH_NOARGS, "is_valid(self) -> bool -- True if this instanced struct holds a struct" },
		{ "edit_value", PyCFunctionCast(&FPyWrapperInstancedStructEditor::Edit), METH_VARARGS | METH_KEYWORDS, "edit_value(self, notify_mode: PropertyAccessChangeNotifyMode = PropertyAccessChangeNotifyMode.DEFAULT) -> ContextManager[Any] -- get a context manager that binds an editor for the struct held by this instanced struct, whose 'value' attribute is a copy (as its most specific wrapped type) that's written back when the 'with' block exits without raising, emitting change notifications for the owner of this instanced struct according to notify_mode (by default, only if the value changed) (the edit, including edits made to the copy, is validated against the owner of this instanced struct, as for set_editor_property; the value is converted to the type of the held struct (so a derived struct is sliced), so use set_value to change the type; raises if this instanced struct is empty, and raises RuntimeError and discards the edit if the struct was changed or removed since the editor was created)" },
		{ "modify_value", PyCFunctionCast(&FPyWrapperInstancedStructEditor::Modify), METH_VARARGS | METH_KEYWORDS, "modify_value(self, func: Callable[[Any], None], notify_mode: PropertyAccessChangeNotifyMode = PropertyAccessChangeNotifyMode.DEFAULT) -> None -- call func with an editor whose 'value' attribute is a copy (as its most specific wrapped type) of the struct held by this instanced struct, and write it back if func doesn't raise, emitting change notifications for the owner of this instanced struct according to notify_mode (by default, only if the value changed) (the edit, including edits made to the copy, is validated against the owner of this instanced struct, as for set_editor_property; the value is converted to the type of the held struct (so a derived struct is sliced), so use set_value to change the type; raises if this instanced struct is empty, and raises RuntimeError and discards the edit if the struct was changed or removed since the editor was created)" },
		{ nullptr, nullptr, 0, nullptr }
	};

	FPyScopedGIL GIL;
	PyType_Ready(&PyWrapperInstancedStructEditorType);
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
