// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PyWrapperVariant.h"

#include "Misc/Variant.h"
#include "PyConversion.h"
#include "PyGIL.h"
#include "PyPtr.h"
#include "PyUtil.h"
#include "PyWrapperName.h"
#include "PyWrapperTypeRegistry.h"
#include "PyWriteScope.h"
#include "UObject/Class.h"
#include "UObject/StructOnScope.h"
#include "UObject/TopLevelAssetPath.h"
#include "UObject/VariantStruct.h"

#if WITH_PYTHON

namespace UE::Python::Variant
{

namespace Private
{
	const UEnum* GetVariantTypesEnum()
	{
		static const UEnum* VariantTypesEnum = FindObject<UEnum>(FTopLevelAssetPath(TEXT("/Script/CoreUObject"), TEXT("EVariantTypes")));
		return VariantTypesEnum;
	}

	/** @return True if InType is an entry of VariantTypes; the reflected enum's generated _MAX entry is Custom+1, a custom type */
	bool IsVariantTypesEntry(EVariantTypes InType)
	{
		const int64 TypeValue = static_cast<int64>(InType);
		const UEnum* VariantTypesEnum = GetVariantTypesEnum();
		return VariantTypesEnum && TypeValue <= static_cast<int64>(EVariantTypes::Custom) && VariantTypesEnum->IsValidEnumValue(TypeValue);
	}

	/** @return The name of InType for error messages, e.g. Enum, or Custom+1 for a type registered outside Core */
	FString GetTypeName(EVariantTypes InType)
	{
		const int64 TypeValue = static_cast<int64>(InType);
		if (IsVariantTypesEntry(InType))
		{
			return GetVariantTypesEnum()->GetNameStringByValue(TypeValue);
		}
		return FString::Printf(TEXT("Custom+%lld"), TypeValue - static_cast<int64>(EVariantTypes::Custom));
	}

	/** @return A new reference to the native Python form of InVariant's value, or null with a Python error set */
	PyObject* ToPython(const FVariant& InVariant, PyObject* InErrorContext)
	{
		switch (InVariant.GetType())
		{
		case EVariantTypes::Empty:
			Py_RETURN_NONE;
		case EVariantTypes::Bool:
			return PyConversion::Pythonize(InVariant.GetValue<bool>());
		case EVariantTypes::Int8:
			return PyConversion::Pythonize(static_cast<int64>(InVariant.GetValue<int8>()));
		case EVariantTypes::Int16:
			return PyConversion::Pythonize(static_cast<int64>(InVariant.GetValue<int16>()));
		case EVariantTypes::Int32:
			return PyConversion::Pythonize(static_cast<int64>(InVariant.GetValue<int32>()));
		case EVariantTypes::Int64:
			return PyConversion::Pythonize(InVariant.GetValue<int64>());
		case EVariantTypes::UInt8:
			return PyConversion::Pythonize(static_cast<int64>(InVariant.GetValue<uint8>()));
		case EVariantTypes::UInt16:
			return PyConversion::Pythonize(static_cast<int64>(InVariant.GetValue<uint16>()));
		case EVariantTypes::UInt32:
			return PyConversion::Pythonize(static_cast<int64>(InVariant.GetValue<uint32>()));
		case EVariantTypes::UInt64:
			return PyConversion::Pythonize(InVariant.GetValue<uint64>());
		case EVariantTypes::Float:
			return PyConversion::Pythonize(static_cast<double>(InVariant.GetValue<float>()));
		case EVariantTypes::Double:
			return PyConversion::Pythonize(InVariant.GetValue<double>());
		case EVariantTypes::String:
			return PyConversion::Pythonize(InVariant.GetValue<FString>());
		case EVariantTypes::Name:
			return PyConversion::Pythonize(InVariant.GetValue<FName>());
		case EVariantTypes::Ansichar:
			{
				const ANSICHAR Char = InVariant.GetValue<ANSICHAR>();
				return PyConversion::Pythonize(FString::ConstructFromPtrSize(&Char, 1));
			}
		case EVariantTypes::Widechar:
			{
				const WIDECHAR Char = InVariant.GetValue<WIDECHAR>();
				return PyConversion::Pythonize(FString::ConstructFromPtrSize(&Char, 1));
			}
		case EVariantTypes::ByteArray:
			{
				const TArray<uint8> Bytes = InVariant.GetValue<TArray<uint8>>();
				return PyBytes_FromStringAndSize(reinterpret_cast<const char*>(Bytes.GetData()), Bytes.Num());
			}
		default:
			break;
		}

		if (const UScriptStruct* Struct = UE::Variant::GetStructForType(InVariant.GetType()))
		{
			FStructOnScope StructValue(Struct);
			UE::Variant::GetStructValue(InVariant, StructValue.GetStructMemory());
			PyObject* PyValue = nullptr;
			if (PyConversion::PythonizeStructInstance(const_cast<UScriptStruct*>(Struct), StructValue.GetStructMemory(), PyValue, PyConversion::ESetErrorState::Yes))
			{
				return PyValue;
			}
			return nullptr;
		}

		PyUtil::SetPythonError(PyExc_TypeError, InErrorContext, *FString::Printf(TEXT("This VariantValue holds a value of type %s, which has no Python form: Enum, NetworkGUID and custom variant types are not supported"), *GetTypeName(InVariant.GetType())));
		return nullptr;
	}

	/**
	 * Sets OutVariant from a native Python value.
	 * @return false if the value has no variant form, which sets a Python error only when bSetError is true
	 */
	bool FromPython(PyObject* InPyValue, FVariant& OutVariant, PyObject* InErrorContext, const bool bSetError)
	{
		if (InPyValue == Py_None)
		{
			OutVariant.Empty();
			return true;
		}

		// bool is a subclass of int in Python, so check it first
		if (PyBool_Check(InPyValue))
		{
			OutVariant = InPyValue == Py_True;
			return true;
		}

		if (PyLong_Check(InPyValue))
		{
			int64 IntValue = 0;
			if (PyConversion::Nativize(InPyValue, IntValue, PyConversion::ESetErrorState::No))
			{
				OutVariant = IntValue;
				return true;
			}
			uint64 UnsignedValue = 0;
			if (!PyConversion::Nativize(InPyValue, UnsignedValue, bSetError ? PyConversion::ESetErrorState::Yes : PyConversion::ESetErrorState::No))
			{
				return false;
			}
			OutVariant = UnsignedValue;
			return true;
		}

		if (PyFloat_Check(InPyValue))
		{
			OutVariant = PyFloat_AsDouble(InPyValue);
			return true;
		}

		if (PyUnicode_Check(InPyValue))
		{
			FString StringValue;
			if (!PyConversion::Nativize(InPyValue, StringValue, bSetError ? PyConversion::ESetErrorState::Yes : PyConversion::ESetErrorState::No))
			{
				return false;
			}
			OutVariant = StringValue;
			return true;
		}

		if (PyBytes_Check(InPyValue))
		{
			const char* Data = PyBytes_AsString(InPyValue);
			const Py_ssize_t Size = PyBytes_Size(InPyValue);
			if (Size > MAX_int32)
			{
				if (bSetError)
				{
					PyUtil::SetPythonError(PyExc_OverflowError, InErrorContext, TEXT("Cannot store more than 2147483647 bytes in a VariantValue"));
				}
				return false;
			}
			OutVariant = TArray<uint8>(reinterpret_cast<const uint8*>(Data), static_cast<int32>(Size));
			return true;
		}

		if (PyObject_TypeCheck(InPyValue, &PyWrapperNameType))
		{
			OutVariant = ((FPyWrapperName*)InPyValue)->Value;
			return true;
		}

		if (PyObject_TypeCheck(InPyValue, &PyWrapperStructType))
		{
			FPyWrapperStruct* PyStruct = (FPyWrapperStruct*)InPyValue;
			if (!FPyWrapperStruct::ValidateInternalState(PyStruct))
			{
				return false;
			}

			if (IsVariantType(PyStruct->ScriptStruct))
			{
				OutVariant = *static_cast<const FVariant*>(PyStruct->StructInstance);
				return true;
			}

			if (UE::Variant::SetStructValue(OutVariant, PyStruct->ScriptStruct, PyStruct->StructInstance))
			{
				return true;
			}
		}

		if (bSetError)
		{
			PyUtil::SetPythonError(PyExc_TypeError, InErrorContext, *FString::Printf(TEXT("Cannot store '%s' in a VariantValue; expected None, bool, int, float, str, bytes, Name, or a core struct such as Vector or IntPoint"), *PyUtil::GetFriendlyTypename(InPyValue)));
		}
		return false;
	}

	FVariant* GetVariant(FPyWrapperStruct* InSelf)
	{
		if (!FPyWrapperStruct::ValidateInternalState(InSelf))
		{
			return nullptr;
		}
		return static_cast<FVariant*>(InSelf->StructInstance);
	}

	struct FMethods
	{
		static PyObject* GetValue(FPyWrapperStruct* InSelf)
		{
			FVariant* Variant = GetVariant(InSelf);
			if (!Variant)
			{
				return nullptr;
			}
			return ToPython(*Variant, (PyObject*)InSelf);
		}

		static PyObject* SetValue(FPyWrapperStruct* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			FVariant* Variant = GetVariant(InSelf);
			if (!Variant)
			{
				return nullptr;
			}

			PyObject* PyValue = nullptr;
			static const char* ArgsKwdList[] = { "value", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "O:set_value", (char**)ArgsKwdList, &PyValue))
			{
				return nullptr;
			}

			FVariant NewValue;
			if (!FromPython(PyValue, NewValue, (PyObject*)InSelf, true))
			{
				return nullptr;
			}

			// Setting the value overwrites the variant on its owner, if it has one, so is a write to the property that holds it
			PYUTIL_BEGIN_CONTAINER_WRITE(WriteScope, InSelf, PyUtil::FWriteScope::EContainerWrite::Store, nullptr)

			*Variant = MoveTemp(NewValue);
			Py_RETURN_NONE;
		}

		static PyObject* GetType(FPyWrapperStruct* InSelf)
		{
			FVariant* Variant = GetVariant(InSelf);
			if (!Variant)
			{
				return nullptr;
			}
			if (IsVariantTypesEntry(Variant->GetType()))
			{
				return PyConversion::PythonizeEnumEntry(static_cast<int64>(Variant->GetType()), GetVariantTypesEnum());
			}
			PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("This VariantValue holds the custom type %s, which has no VariantTypes value"), *GetTypeName(Variant->GetType())));
			return nullptr;
		}

		static PyObject* IsEmpty(FPyWrapperStruct* InSelf)
		{
			FVariant* Variant = GetVariant(InSelf);
			if (!Variant)
			{
				return nullptr;
			}
			return PyConversion::Pythonize(Variant->IsEmpty());
		}
	};
}

bool IsVariantType(const UScriptStruct* InStruct)
{
	return InStruct == TBaseStructure<FVariant>::Get();
}

FPyWrapperStruct* WrapValue(PyObject* InPyValue, PyTypeObject* InType)
{
	FVariant Value;
	if (!Private::FromPython(InPyValue, Value, nullptr, false))
	{
		return nullptr;
	}

	FPyWrapperStructPtr NewStruct = FPyWrapperStructPtr::StealReference(FPyWrapperStruct::New(InType));
	if (!NewStruct || FPyWrapperStruct::Init(NewStruct) != 0)
	{
		return nullptr;
	}

	FVariant* Variant = Private::GetVariant(NewStruct);
	if (!Variant)
	{
		return nullptr;
	}
	*Variant = MoveTemp(Value);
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

	FVariant* Variant = Private::GetVariant(InSelf);
	if (!Variant)
	{
		return -1;
	}
	// Built apart and moved in: assigning to an FVariant in place keeps its old serialized bytes past the new value's end
	FVariant NewValue;
	if (PyValue && !Private::FromPython(PyValue, NewValue, (PyObject*)InSelf, true))
	{
		return -1;
	}
	*Variant = MoveTemp(NewValue);
	return 0;
}

void AddMethods(PyTypeObject* InPyType)
{
	static PyMethodDef PyMethods[] = {
		{ "get_value", PyCFunctionCast(&Private::FMethods::GetValue), METH_NOARGS, "get_value(self) -> Any -- get the value held by this variant as a native Python value (None, bool, int, float, str, bytes, Name, or a core struct such as Vector or IntPoint)" },
		{ "set_value", PyCFunctionCast(&Private::FMethods::SetValue), METH_VARARGS | METH_KEYWORDS, "set_value(self, value: Any) -> None -- store a native Python value in this variant (int is stored as Int64, or UInt64 above the Int64 range; float as Double; str as String), or empty it if value is None" },
		{ "get_type", PyCFunctionCast(&Private::FMethods::GetType), METH_NOARGS, "get_type(self) -> VariantTypes -- get the type of the value held by this variant" },
		{ "is_empty", PyCFunctionCast(&Private::FMethods::IsEmpty), METH_NOARGS, "is_empty(self) -> bool -- True if this variant holds no value" },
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
