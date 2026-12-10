// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PyWrapperObject.h"
#include "PyWrapperOwnerContext.h"
#include "PyWrapperElementEditor.h"
#include "PyWrapperTypeRegistry.h"
#include "PyGIL.h"
#include "PyCore.h"
#include "PyUtil.h"
#include "PyConversion.h"
#include "PyReferenceCollector.h"
#include "UObject/Package.h"
#include "UObject/Class.h"
#include "UObject/MetaData.h"
#include "UObject/ObjectRedirector.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectHash.h"
#include "UObject/StructOnScope.h"
#include "UObject/PropertyPortFlags.h"
#include "Engine/World.h"
#include "Misc/ScopeExit.h"
#include "Templates/Casts.h"
#include "BlueprintActionDatabase.h"

#if WITH_EDITOR
#include "PropertyAccessCheck.h"
#endif	// WITH_EDITOR

#include UE_INLINE_GENERATED_CPP_BY_NAME(PyWrapperObject)

#if WITH_PYTHON

extern PyTypeObject PyWrapperObjectPropertyEditorType;

namespace UE::Python::Private
{
	// A destroyed Python class's property, and an owned weakref object watching that class
	struct FRetiredPythonGeneratedClassPropertyDef
	{
		TSharedPtr<PyGenUtil::FPropertyDef> PropertyDef;
		PyObject* OwnerPyTypeWeakRef = nullptr;
	};

	// Keeps a destroyed Python class's properties and functions alive for references Python may still hold to them
	static TArray<FRetiredPythonGeneratedClassPropertyDef> GRetiredPythonGeneratedClassPropertyDefs;
	static TArray<TSharedPtr<PyGenUtil::FFunctionDef>> GRetiredPythonGeneratedClassFunctionDefs;
}
extern PyTypeObject PyWrapperObjectGetDefaultObjectDescrType;

// NOTE: _T = typing.TypeVar('_T') and Type is defined by the Python typing module.
static const char* PyWrapperObjectGetDefaultObjectDoc = "get_default_object(cls: Type[_T]) -> _T -- get the Unreal class default object (CDO) of this type (when called on a Class instance, gets the CDO of that class instead)";

void FreeUnreferencedRetiredPythonGeneratedClassDefs()
{
	// Needs Python alive
	if (!Py_IsInitialized())
	{
		return;
	}

	FPyScopedGIL GIL;
	UE::Python::Private::GRetiredPythonGeneratedClassFunctionDefs.RemoveAllSwap([](const TSharedPtr<PyGenUtil::FFunctionDef>& InFunctionDef)
	{
		return InFunctionDef->PyMethod.NumPythonReferences == 0;
	});

	UE::Python::Private::GRetiredPythonGeneratedClassPropertyDefs.RemoveAllSwap([](UE::Python::Private::FRetiredPythonGeneratedClassPropertyDef& InRetiredPropertyDef)
	{
		// No weak reference to check, so keep it to be safe
		if (!InRetiredPropertyDef.OwnerPyTypeWeakRef)
		{
			return false;
		}

		// The class is still alive, so Python still holds it
#if PY_VERSION_HEX >= 0x030D0000
		// PyWeakref_GetObject is deprecated in 3.13; PyWeakref_GetRef returns a strong reference (or fails)
		PyObject* OwnerPyType = nullptr;
		const int WeakRefResult = PyWeakref_GetRef(InRetiredPropertyDef.OwnerPyTypeWeakRef, &OwnerPyType);
		if (WeakRefResult != 0)
		{
			// Alive, or not a weak reference (as before, keep it to be safe)
			Py_XDECREF(OwnerPyType);
			if (WeakRefResult < 0)
			{
				PyErr_Clear();
			}
			return false;
		}
#else
		if (PyWeakref_GetObject(InRetiredPropertyDef.OwnerPyTypeWeakRef) != Py_None)
		{
			return false;
		}
#endif

		Py_DECREF(InRetiredPropertyDef.OwnerPyTypeWeakRef);
		InRetiredPropertyDef.OwnerPyTypeWeakRef = nullptr;
		return true;
	});
}

void InitializePyWrapperObject(PyGenUtil::FNativePythonModule& ModuleInfo)
{
	if (PyType_Ready(&PyWrapperObjectType) == 0)
	{
		static FPyWrapperObjectMetaData MetaData;
		FPyWrapperObjectMetaData::SetMetaData(&PyWrapperObjectType, &MetaData);
		ModuleInfo.AddType(&PyWrapperObjectType);

		// Replaces the 'get_default_object' class method with a descriptor that also binds to instances (the class method stays in tp_methods, as the stubs are generated from it)
		if (PyType_Ready(&PyWrapperObjectGetDefaultObjectDescrType) == 0)
		{
			FPyObjectPtr GetDefaultObjectDescr = FPyObjectPtr::StealReference(PyObject_New(PyObject, &PyWrapperObjectGetDefaultObjectDescrType));
			if (GetDefaultObjectDescr)
			{
				PyDict_SetItemString(PyWrapperObjectType.tp_dict, "get_default_object", GetDefaultObjectDescr);
				PyType_Modified(&PyWrapperObjectType);
			}
		}
	}

	PyType_Ready(&PyWrapperObjectPropertyEditorType);
}

FPyWrapperObject* FPyWrapperObject::New(PyTypeObject* InType)
{
	FPyWrapperObject* Self = (FPyWrapperObject*)FPyWrapperBase::New(InType);
	if (Self)
	{
		Self->ObjectInstance = nullptr;
		Self->ElementEditorCount = 0;
	}
	return Self;
}

void FPyWrapperObject::Free(FPyWrapperObject* InSelf)
{
	Deinit(InSelf);

	FPyWrapperBase::Free(InSelf);
}

int FPyWrapperObject::Init(FPyWrapperObject* InSelf, UObject* InValue)
{
	if (!PyWrapperElementEditorUtil::ValidateNoElementEditors((PyObject*)InSelf, InSelf->ElementEditorCount))
	{
		return -1;
	}

	Deinit(InSelf);

	const int BaseInit = FPyWrapperBase::Init(InSelf);
	if (BaseInit != 0)
	{
		return BaseInit;
	}

	check(InValue);

	InSelf->ObjectInstance = InValue;
	FPyWrapperObjectFactory::Get().MapInstance(InSelf->ObjectInstance, InSelf);
	return 0;
}

void FPyWrapperObject::Deinit(FPyWrapperObject* InSelf)
{
	if (InSelf->ObjectInstance)
	{
		FPyWrapperObjectFactory::Get().UnmapInstance(InSelf->ObjectInstance, InSelf);
	}
	InSelf->ObjectInstance = nullptr;
}

bool FPyWrapperObject::ValidateInternalState(FPyWrapperObject* InSelf)
{
	if (!InSelf->ObjectInstance)
	{
		PyUtil::SetPythonError(PyExc_Exception, Py_TYPE(InSelf), TEXT("Internal Error - ObjectInstance is null!"));
		return false;
	}

	return true;
}

void FPyWrapperObject::RetypeInstance(FPyWrapperObject* InSelf, UObject* InOldMappedObject, PyTypeObject* InNewType)
{
	check(PyGILState_Check());
	// The new type must describe the same memory as the old one
	check(PyType_IsSubtype(InNewType, &PyWrapperObjectType) && InNewType->tp_basicsize == Py_TYPE(InSelf)->tp_basicsize);

	PyTypeObject* OldPyType = Py_TYPE(InSelf);
	FPyWrapperObjectFactory::Get().UnmapInstance(InOldMappedObject, InSelf);

	// Instances only own a reference to heap types (taken by tp_alloc, released by subtype_dealloc), so mirror the __class__ assignment logic in CPython
	if (!!PyType_HasFeature(InNewType, Py_TPFLAGS_HEAPTYPE))
	{
		Py_INCREF(InNewType);
	}
	Py_SET_TYPE(InSelf, InNewType);
	if (!!PyType_HasFeature(OldPyType, Py_TPFLAGS_HEAPTYPE))
	{
		Py_DECREF(OldPyType);
	}

	if (InSelf->ObjectInstance)
	{
		FPyWrapperObjectFactory::Get().MapInstance(InSelf->ObjectInstance, InSelf);
	}
}

FPyWrapperObject* FPyWrapperObject::CastPyObject(PyObject* InPyObject, FPyConversionResult* OutCastResult)
{
	SetOptionalPyConversionResult(FPyConversionResult::Failure(), OutCastResult);

	if (PyObject_TypeCheck(InPyObject, &PyWrapperObjectType))
	{
		SetOptionalPyConversionResult(FPyConversionResult::Success(), OutCastResult);

		Py_INCREF(InPyObject);
		return (FPyWrapperObject*)InPyObject;
	}

	return nullptr;
}

FPyWrapperObject* FPyWrapperObject::CastPyObject(PyObject* InPyObject, PyTypeObject* InType, FPyConversionResult* OutCastResult)
{
	SetOptionalPyConversionResult(FPyConversionResult::Failure(), OutCastResult);

	if (PyObject_TypeCheck(InPyObject, InType) && (InType == &PyWrapperObjectType || PyObject_TypeCheck(InPyObject, &PyWrapperObjectType)))
	{
		SetOptionalPyConversionResult(Py_TYPE(InPyObject) == InType ? FPyConversionResult::Success() : FPyConversionResult::SuccessWithCoercion(), OutCastResult);

		Py_INCREF(InPyObject);
		return (FPyWrapperObject*)InPyObject;
	}

	return nullptr;
}

PyObject* FPyWrapperObject::GetPropertyValue(FPyWrapperObject* InSelf, const PyGenUtil::FGeneratedWrappedProperty& InPropDef, const char* InPythonAttrName)
{
	if (!ValidateInternalState(InSelf))
	{
		return nullptr;
	}

	return PyGenUtil::GetPropertyValue(InSelf->ObjectInstance->GetClass(), InSelf->ObjectInstance, InPropDef, InPythonAttrName, (PyObject*)InSelf, *PyUtil::GetErrorContext(InSelf));
}

int FPyWrapperObject::SetPropertyValue(FPyWrapperObject* InSelf, PyObject* InValue, const PyGenUtil::FGeneratedWrappedProperty& InPropDef, const char* InPythonAttrName, const EPropertyAccessChangeNotifyMode InNotifyMode, const uint64 InReadOnlyFlags)
{
	if (!ValidateInternalState(InSelf))
	{
		return -1;
	}

	const TUniquePtr<FPropertyAccessChangeNotify> ChangeNotify = FPyWrapperOwnerContext((PyObject*)InSelf, InPropDef.Prop).BuildChangeNotify(InNotifyMode);

	// If the object is a template, gather instances (including subclass CDOs) inheriting their property value from this template.
	// Those instances are passed into PyGenUtil::SetPropertyValue so that they will receive the value change as well.
	TArray<void*> ArchetypeInsts;
	const bool bIsObjectTemplate = PropertyAccessUtil::IsObjectTemplate(InSelf->ObjectInstance);
	if (bIsObjectTemplate)
	{
		PropertyAccessUtil::GetArchetypeInstancesInheritingPropertyValue_AsContainerData(InPropDef.Prop, InSelf->ObjectInstance, ArchetypeInsts);
	}

	return PyGenUtil::SetPropertyValue(InSelf->ObjectInstance->GetClass(), InSelf->ObjectInstance, InValue, InPropDef, InPythonAttrName, ChangeNotify.Get(), InReadOnlyFlags, bIsObjectTemplate, *PyUtil::GetErrorContext(InSelf), ArchetypeInsts, InSelf->ObjectInstance);
}

int FPyWrapperObject::SetEditorPropertyValue(FPyWrapperObject* InSelf, PyObject* InValue, const PyGenUtil::FGeneratedWrappedProperty& InPropDef, const char* InPythonAttrName, const EPropertyAccessChangeNotifyMode InNotifyMode)
{
	if (!ValidateInternalState(InSelf))
	{
		return -1;
	}

	// If the object is a template, gather instances (including subclass CDOs) inheriting their property value from this template.
	// Those instances are passed into PyGenUtil::SetPropertyValue so that they will receive the value change as well.
	TArray<void*> ArchetypeInsts;
	const bool bIsObjectTemplate = PropertyAccessUtil::IsObjectTemplate(InSelf->ObjectInstance);
	if (bIsObjectTemplate)
	{
		PropertyAccessUtil::GetArchetypeInstancesInheritingPropertyValue_AsContainerData(InPropDef.Prop, InSelf->ObjectInstance, ArchetypeInsts);
	}

	// The property is from 'self' or from the sparse class data, which is created if needed
	const UStruct* OwnerStruct = PyUtil::GetObjectPropertyOwnerStruct(InSelf->ObjectInstance, InPropDef.Prop);
	void* OwnerData = PyUtil::GetObjectPropertyContainer(InSelf->ObjectInstance, InPropDef.Prop, /*bInCreate*/true);
	if (!OwnerStruct || !OwnerData)
	{
		PyUtil::SetPythonError(PyExc_Exception, InSelf, *FString::Printf(TEXT("Failed to get sparse data for '%s'"), *InSelf->ObjectInstance->GetClass()->GetName()));
		return -1;
	}

	// Sparse class data is an extension of the CDO, so the same object gates it.
	const TUniquePtr<FPropertyAccessChangeNotify> ChangeNotify = FPyWrapperOwnerContext((PyObject*)InSelf, InPropDef.Prop).BuildChangeNotify(InNotifyMode);
	return PyGenUtil::SetPropertyValue(OwnerStruct, OwnerData, InValue, InPropDef, InPythonAttrName, ChangeNotify.Get(), PropertyAccessUtil::EditorReadOnlyFlags, bIsObjectTemplate, *PyUtil::GetErrorContext(InSelf), ArchetypeInsts, InSelf->ObjectInstance);
}

PyObject* FPyWrapperObject::CallGetterFunction(FPyWrapperObject* InSelf, const PyGenUtil::FGeneratedWrappedFunction& InFuncDef)
{
	if (!ValidateInternalState(InSelf))
	{
		return nullptr;
	}

	return CallFunction_Impl(InSelf->ObjectInstance, InFuncDef, InFuncDef.Func ? TCHAR_TO_UTF8(*InFuncDef.Func->GetName()) : "null", *PyUtil::GetErrorContext(InSelf));
}

int FPyWrapperObject::CallSetterFunction(FPyWrapperObject* InSelf, PyObject* InValue, const PyGenUtil::FGeneratedWrappedFunction& InFuncDef)
{
	if (!ValidateInternalState(InSelf))
	{
		return -1;
	}

	if (ensureAlways(InFuncDef.Func))
	{
		// Deprecated functions emit a warning
		if (InFuncDef.DeprecationMessage.IsSet())
		{
			if (PyUtil::SetPythonWarning(PyExc_DeprecationWarning, InSelf, *FString::Printf(TEXT("Function '%s.%s' is deprecated: %s"), *InFuncDef.Func->GetOwnerClass()->GetName(), *InFuncDef.Func->GetName(), *InFuncDef.DeprecationMessage.GetValue())) == -1)
			{
				// -1 from SetPythonWarning means the warning should be an exception
				return -1;
			}
		}

		// Setter functions should have a single input parameter and no output parameters
		if (InFuncDef.InputParams.Num() != 1 || InFuncDef.OutputParams.Num() != 0)
		{
			PyUtil::SetPythonError(PyExc_Exception, InSelf, *FString::Printf(TEXT("Setter function '%s.%s' on '%s' has the incorrect number of parameters (expected 1 input and 0 output, got %d input and %d output)"), *InFuncDef.Func->GetOwnerClass()->GetName(), *InFuncDef.Func->GetName(), *InSelf->ObjectInstance->GetName(), InFuncDef.InputParams.Num(), InFuncDef.OutputParams.Num()));
			return -1;
		}

		PY_UFUNCTION_STACK(FuncParams, InFuncDef.Func);
		if (InValue)
		{
			if (!PyConversion::NativizeProperty_InContainer(InValue, InFuncDef.InputParams[0].ParamProp, FuncParams.GetMemory(), 0))
			{
				PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert input parameter when calling function '%s.%s' on '%s'"), *InFuncDef.Func->GetOwnerClass()->GetName(), *InFuncDef.Func->GetName(), *InSelf->ObjectInstance->GetName()));
				return -1;
			}
		}
		if (!PyUtil::InvokeFunctionCall(InSelf->ObjectInstance, InFuncDef.Func, FuncParams.GetMemory(), *PyUtil::GetErrorContext(InSelf)))
		{
			return -1;
		}
	}

	return 0;
}

PyObject* FPyWrapperObject::CallFunction(PyTypeObject* InType, const PyGenUtil::FGeneratedWrappedFunction& InFuncDef, const char* InPythonFuncName)
{
	UClass* Class = FPyWrapperObjectMetaData::GetClass(InType);
	UObject* Obj = Class ? Class->GetDefaultObject() : nullptr;
	return CallFunction_Impl(Obj, InFuncDef, InPythonFuncName, *PyUtil::GetErrorContext(InType));
}

PyObject* FPyWrapperObject::CallFunction(PyTypeObject* InType, PyObject* InArgs, PyObject* InKwds, const PyGenUtil::FGeneratedWrappedFunction& InFuncDef, const char* InPythonFuncName)
{
	UClass* Class = FPyWrapperObjectMetaData::GetClass(InType);
	UObject* Obj = Class ? Class->GetDefaultObject() : nullptr;
	return CallFunction_Impl(Obj, InArgs, InKwds, InFuncDef, InPythonFuncName, *PyUtil::GetErrorContext(InType));
}

PyObject* FPyWrapperObject::CallFunction(FPyWrapperObject* InSelf, const PyGenUtil::FGeneratedWrappedFunction& InFuncDef, const char* InPythonFuncName)
{
	if (!ValidateInternalState(InSelf))
	{
		return nullptr;
	}

	return CallFunction_Impl(InSelf->ObjectInstance, InFuncDef, InPythonFuncName, *PyUtil::GetErrorContext(InSelf));
}

PyObject* FPyWrapperObject::CallFunction(FPyWrapperObject* InSelf, PyObject* InArgs, PyObject* InKwds, const PyGenUtil::FGeneratedWrappedFunction& InFuncDef, const char* InPythonFuncName)
{
	if (!ValidateInternalState(InSelf))
	{
		return nullptr;
	}

	return CallFunction_Impl(InSelf->ObjectInstance, InArgs, InKwds, InFuncDef, InPythonFuncName, *PyUtil::GetErrorContext(InSelf));
}

PyObject* FPyWrapperObject::CallFunction_Impl(UObject* InObj, const PyGenUtil::FGeneratedWrappedFunction& InFuncDef, const char* InPythonFuncName, const TCHAR* InErrorCtxt)
{
	if (!InFuncDef.Func)
	{
		PyUtil::SetPythonError(PyExc_RuntimeError, InErrorCtxt, *FString::Printf(TEXT("Function '%s' was invalidated by its type being rebuilt. You must refresh this reference from its original source before using it"), UTF8_TO_TCHAR(InPythonFuncName)));
		return nullptr;
	}

	if (InObj)
	{
		// Deprecated functions emit a warning
		if (InFuncDef.DeprecationMessage.IsSet())
		{
			if (PyUtil::SetPythonWarning(PyExc_DeprecationWarning, InErrorCtxt, *FString::Printf(TEXT("Function '%s' on '%s' is deprecated: %s"), UTF8_TO_TCHAR(InPythonFuncName), *InFuncDef.Func->GetOwnerClass()->GetName(), *InFuncDef.DeprecationMessage.GetValue())) == -1)
			{
				// -1 from SetPythonWarning means the warning should be an exception
				return nullptr;
			}
		}

		if (InFuncDef.Func->ChildProperties == nullptr)
		{
			// No return value
			if (!PyUtil::InvokeFunctionCall(InObj, InFuncDef.Func, nullptr, InErrorCtxt))
			{
				return nullptr;
			}
		}
		else
		{
			// Return value requires that we create a params struct to hold the result
			PY_UFUNCTION_STACK(FuncParams, InFuncDef.Func);
			if (!PyUtil::InvokeFunctionCall(InObj, InFuncDef.Func, FuncParams.GetMemory(), InErrorCtxt))
			{
				return nullptr;
			}
			return PyGenUtil::PackReturnValues(FuncParams.GetMemory(), InFuncDef.OutputParams, InErrorCtxt, *FString::Printf(TEXT("function '%s.%s' on '%s'"), *InFuncDef.Func->GetOwnerClass()->GetName(), *InFuncDef.Func->GetName(), *InObj->GetName()));
		}
	}

	Py_RETURN_NONE;
}

PyObject* FPyWrapperObject::CallFunction_Impl(UObject* InObj, PyObject* InArgs, PyObject* InKwds, const PyGenUtil::FGeneratedWrappedFunction& InFuncDef, const char* InPythonFuncName, const TCHAR* InErrorCtxt)
{
	if (!InFuncDef.Func)
	{
		PyUtil::SetPythonError(PyExc_RuntimeError, InErrorCtxt, *FString::Printf(TEXT("Function '%s' was invalidated by its type being rebuilt. You must refresh this reference from its original source before using it"), UTF8_TO_TCHAR(InPythonFuncName)));
		return nullptr;
	}

	TArray<PyObject*> Params;
	if (!PyGenUtil::ParseMethodParameters(InArgs, InKwds, InFuncDef.InputParams, InPythonFuncName, Params))
	{
		return nullptr;
	}

	if (InObj)
	{
		// Deprecated functions emit a warning
		if (InFuncDef.DeprecationMessage.IsSet())
		{
			if (PyUtil::SetPythonWarning(PyExc_DeprecationWarning, InErrorCtxt, *FString::Printf(TEXT("Function '%s' on '%s' is deprecated: %s"), UTF8_TO_TCHAR(InPythonFuncName), *InFuncDef.Func->GetOwnerClass()->GetName(), *InFuncDef.DeprecationMessage.GetValue())) == -1)
			{
				// -1 from SetPythonWarning means the warning should be an exception
				return nullptr;
			}
		}

		PY_UFUNCTION_STACK(FuncParams, InFuncDef.Func);
		PyGenUtil::ApplyParamDefaults(FuncParams.GetMemory(), InFuncDef.InputParams);
		for (int32 ParamIndex = 0; ParamIndex < Params.Num(); ++ParamIndex)
		{
			const PyGenUtil::FGeneratedWrappedMethodParameter& ParamDef = InFuncDef.InputParams[ParamIndex];

			PyObject* PyValue = Params[ParamIndex];
			if (PyValue)
			{
				if (!PyConversion::NativizeProperty_InContainer(PyValue, ParamDef.ParamProp, FuncParams.GetMemory(), 0))
				{
					PyUtil::SetPythonError(PyExc_TypeError, InErrorCtxt, *FString::Printf(TEXT("Failed to convert parameter '%s' when calling function '%s.%s' on '%s'"), UTF8_TO_TCHAR(ParamDef.ParamName.GetData()), *InFuncDef.Func->GetOwnerClass()->GetName(), *InFuncDef.Func->GetName(), *InObj->GetName()));
					return nullptr;
				}
			}
		}
		if (!PyUtil::InvokeFunctionCall(InObj, InFuncDef.Func, FuncParams.GetMemory(), InErrorCtxt))
		{
			return nullptr;
		}
		return PyGenUtil::PackReturnValues(FuncParams.GetMemory(), InFuncDef.OutputParams, InErrorCtxt, *FString::Printf(TEXT("function '%s.%s' on '%s'"), *InFuncDef.Func->GetOwnerClass()->GetName(), *InFuncDef.Func->GetName(), *InObj->GetName()));
	}

	Py_RETURN_NONE;
}

PyObject* FPyWrapperObject::CallClassMethodNoArgs_Impl(PyTypeObject* InType, void* InClosure)
{
	const PyGenUtil::FGeneratedWrappedMethod* Closure = (PyGenUtil::FGeneratedWrappedMethod*)InClosure;
	return CallFunction(InType, Closure->MethodFunc, Closure->MethodName.GetData());
}

PyObject* FPyWrapperObject::CallClassMethodWithArgs_Impl(PyTypeObject* InType, PyObject* InArgs, PyObject* InKwds, void* InClosure)
{
	const PyGenUtil::FGeneratedWrappedMethod* Closure = (PyGenUtil::FGeneratedWrappedMethod*)InClosure;
	return CallFunction(InType, InArgs, InKwds, Closure->MethodFunc, Closure->MethodName.GetData());
}

PyObject* FPyWrapperObject::CallMethodNoArgs_Impl(FPyWrapperObject* InSelf, void* InClosure)
{
	const PyGenUtil::FGeneratedWrappedMethod* Closure = (PyGenUtil::FGeneratedWrappedMethod*)InClosure;
	return CallFunction(InSelf, Closure->MethodFunc, Closure->MethodName.GetData());
}

PyObject* FPyWrapperObject::CallMethodWithArgs_Impl(FPyWrapperObject* InSelf, PyObject* InArgs, PyObject* InKwds, void* InClosure)
{
	const PyGenUtil::FGeneratedWrappedMethod* Closure = (PyGenUtil::FGeneratedWrappedMethod*)InClosure;
	return CallFunction(InSelf, InArgs, InKwds, Closure->MethodFunc, Closure->MethodName.GetData());
}

PyObject* FPyWrapperObject::CallDynamicFunction_Impl(FPyWrapperObject* InSelf, PyObject* InArgs, PyObject* InKwds, const PyGenUtil::FGeneratedWrappedFunction& InFuncDef, const PyGenUtil::FGeneratedWrappedMethodParameter& InSelfParam, const char* InPythonFuncName)
{
	TArray<PyObject*> Params;
	if ((InArgs || InKwds) && !PyGenUtil::ParseMethodParameters(InArgs, InKwds, InFuncDef.InputParams, InPythonFuncName, Params))
	{
		return nullptr;
	}

	if (ensureAlways(InFuncDef.Func))
	{
		UClass* Class = InFuncDef.Func->GetOwnerClass();
		UObject* Obj = Class->GetDefaultObject();

		// Deprecated functions emit a warning
		if (InFuncDef.DeprecationMessage.IsSet())
		{
			if (PyUtil::SetPythonWarning(PyExc_DeprecationWarning, InSelf, *FString::Printf(TEXT("Function '%s' on '%s' is deprecated: %s"), UTF8_TO_TCHAR(InPythonFuncName), *Class->GetName(), *InFuncDef.DeprecationMessage.GetValue())) == -1)
			{
				// -1 from SetPythonWarning means the warning should be an exception
				return nullptr;
			}
		}

		PY_UFUNCTION_STACK(FuncParams, InFuncDef.Func);
		PyGenUtil::ApplyParamDefaults(FuncParams.GetMemory(), InFuncDef.InputParams);
		const FObjectPropertyBase* SelfProp = CastField<FObjectPropertyBase>(InSelfParam.ParamProp);
		if (ensureAlways(SelfProp))
		{
			// A method stored before its object's class was reparented must not run on an object that no longer has it
			const UClass* SelfClass = SelfProp->PropertyClass;
			if (SelfClass && !InSelf->ObjectInstance->IsA(SelfClass))
			{
				PyUtil::SetPythonError(PyExc_RuntimeError, InSelf, *FString::Printf(TEXT("Function '%s' was invalidated by its object no longer being a '%s'. You must refresh this reference from its original source before using it"), *InFuncDef.Func->GetName(), *SelfClass->GetName()));
				return nullptr;
			}

			void* SelfArgInstance = SelfProp->ContainerPtrToValuePtr<void>(FuncParams.GetMemory());
			SelfProp->SetObjectPropertyValue(SelfArgInstance, InSelf->ObjectInstance);
		}
		for (int32 ParamIndex = 0; ParamIndex < Params.Num(); ++ParamIndex)
		{
			const PyGenUtil::FGeneratedWrappedMethodParameter& ParamDef = InFuncDef.InputParams[ParamIndex];

			PyObject* PyValue = Params[ParamIndex];
			if (PyValue)
			{
				if (!PyConversion::NativizeProperty_InContainer(PyValue, ParamDef.ParamProp, FuncParams.GetMemory(), 0))
				{
					PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert parameter '%s' when calling function '%s.%s' on '%s'"), UTF8_TO_TCHAR(ParamDef.ParamName.GetData()), *Class->GetName(), *InFuncDef.Func->GetName(), *Obj->GetName()));
					return nullptr;
				}
			}
		}
		const FString ErrorCtxt = PyUtil::GetErrorContext(InSelf);
		if (!PyUtil::InvokeFunctionCall(Obj, InFuncDef.Func, FuncParams.GetMemory(), *ErrorCtxt))
		{
			return nullptr;
		}
		return PyGenUtil::PackReturnValues(FuncParams.GetMemory(), InFuncDef.OutputParams, *ErrorCtxt, *FString::Printf(TEXT("function '%s.%s' on '%s'"), *Class->GetName(), *InFuncDef.Func->GetName(), *Obj->GetName()));
	}

	Py_RETURN_NONE;
}

PyObject* FPyWrapperObject::CallDynamicMethodNoArgs_Impl(FPyWrapperObject* InSelf, void* InClosure)
{
	if (!ValidateInternalState(InSelf))
	{
		return nullptr;
	}

	const PyGenUtil::FGeneratedWrappedDynamicMethod* Closure = (PyGenUtil::FGeneratedWrappedDynamicMethod*)InClosure;
	return CallDynamicFunction_Impl(InSelf, nullptr, nullptr, Closure->MethodFunc, Closure->SelfParam, Closure->MethodName.GetData());
}

PyObject* FPyWrapperObject::CallDynamicMethodWithArgs_Impl(FPyWrapperObject* InSelf, PyObject* InArgs, PyObject* InKwds, void* InClosure)
{
	if (!ValidateInternalState(InSelf))
	{
		return nullptr;
	}

	const PyGenUtil::FGeneratedWrappedDynamicMethod* Closure = (PyGenUtil::FGeneratedWrappedDynamicMethod*)InClosure;
	return CallDynamicFunction_Impl(InSelf, InArgs, InKwds, Closure->MethodFunc, Closure->SelfParam, Closure->MethodName.GetData());
}

PyObject* FPyWrapperObject::Getter_Impl(FPyWrapperObject* InSelf, void* InClosure)
{
	const PyGenUtil::FGeneratedWrappedGetSet* Closure = (PyGenUtil::FGeneratedWrappedGetSet*)InClosure;
	if (!Closure->GetFunc.Func && !Closure->Prop.Prop)
	{
		PyUtil::SetPythonError(PyExc_RuntimeError, InSelf, *FString::Printf(TEXT("Property '%s' was invalidated by its type being rebuilt. You must refresh this reference from its original source before using it"), UTF8_TO_TCHAR(Closure->GetSetName.GetData())));
		return nullptr;
	}

	return Closure->GetFunc.Func
		? CallGetterFunction(InSelf, Closure->GetFunc)
		: GetPropertyValue(InSelf, Closure->Prop, Closure->GetSetName.GetData());
}

int FPyWrapperObject::Setter_Impl(FPyWrapperObject* InSelf, PyObject* InValue, void* InClosure)
{
	const PyGenUtil::FGeneratedWrappedGetSet* Closure = (PyGenUtil::FGeneratedWrappedGetSet*)InClosure;
	if (!Closure->SetFunc.Func && !Closure->Prop.Prop)
	{
		PyUtil::SetPythonError(PyExc_RuntimeError, InSelf, *FString::Printf(TEXT("Property '%s' was invalidated by its type being rebuilt. You must refresh this reference from its original source before using it"), UTF8_TO_TCHAR(Closure->GetSetName.GetData())));
		return -1;
	}

#if WITH_EDITOR
	// When editor property access is enforced, 'foo.bar = 5' behaves as 'foo.set_editor_property("bar", 5)'. That writes the
	// property directly, as the property editor does, so a setter function of the property is not called (an accessor that
	// has a setter function but no property has nothing to write, so still calls it).
	if (Closure->Prop.Prop && PyUtil::ShouldEnforceEditorPropertyAccess())
	{
		return SetEditorPropertyValue(InSelf, InValue, Closure->Prop, Closure->GetSetName.GetData(), EPropertyAccessChangeNotifyMode::Default);
	}
#endif	// WITH_EDITOR

	return Closure->SetFunc.Func
		? CallSetterFunction(InSelf, InValue, Closure->SetFunc)
		: SetPropertyValue(InSelf, InValue, Closure->Prop, Closure->GetSetName.GetData());
}

static PyGenUtil::FGeneratedWrappedProperty FindEditorPropertyImpl(FPyWrapperObject* InSelf, const FName InPythonPropName)
{
	PyGenUtil::FGeneratedWrappedProperty WrappedPropDef;

	const UClass* Class = InSelf->ObjectInstance->GetClass();
	const FName ResolvedName = FPyWrapperObjectMetaData::ResolvePropertyName(InSelf, InPythonPropName);

	const FProperty* ResolvedProp = Class->FindPropertyByName(ResolvedName);
	if (InSelf->ObjectInstance->HasAnyFlags(RF_ClassDefaultObject) && (!ResolvedProp || ResolvedProp->HasAnyPropertyFlags(CPF_Deprecated)))
	{
		// Look for a sparse member of the same name - the sparse data is treated as an extension of the class default object by the details panel
		if (const UStruct* SparseDataStruct = Class->GetSparseClassDataStruct())
		{
			if (const FProperty* SparseProp = SparseDataStruct->FindPropertyByName(ResolvedName))
			{
				ResolvedProp = SparseProp;
			}
		}
	}

	// A property that is marked as not to be exported to Python isn't found by name either
	if (!ResolvedProp || ResolvedProp->HasMetaData(PyGenUtil::ScriptNoExportMetaDataKey))
	{
		PyUtil::SetPythonError(PyExc_Exception, InSelf, *FString::Printf(TEXT("Failed to find property '%s' for attribute '%s' on '%s'"), *ResolvedName.ToString(), *InPythonPropName.ToString(), *Class->GetName()));
		return WrappedPropDef;
	}

	// If the owner class is set then this property is from 'self', otherwise it's from the sparse class data
	const bool bPropertyIsOwnedBySelf = ResolvedProp->GetOwnerClass() != nullptr;

	TOptional<FString> PropDeprecationMessage;
	if (bPropertyIsOwnedBySelf)
	{
		FString PropDeprecationMessageStr;
		if (FPyWrapperObjectMetaData::IsPropertyDeprecated(InSelf, InPythonPropName, &PropDeprecationMessageStr))
		{
			PropDeprecationMessage = MoveTemp(PropDeprecationMessageStr);
		}
	}
	
	if (PropDeprecationMessage.IsSet())
	{
		WrappedPropDef.SetProperty(ResolvedProp, PyGenUtil::FGeneratedWrappedProperty::SPF_None);
		WrappedPropDef.DeprecationMessage = MoveTemp(PropDeprecationMessage);
	}
	else
	{
		WrappedPropDef.SetProperty(ResolvedProp);
	}

	return WrappedPropDef;
}

/** Traits for editing the properties of a wrapped object via 'edit_property' and 'modify_property' */
struct FPyWrapperObjectPropertyEditorTraits : public TPyWrapperPropertyEditorTraits<FPyWrapperObject, FPyWrapperObjectPropertyEditorTraits>
{
	static PyTypeObject* GetEditorType()
	{
		return &PyWrapperObjectPropertyEditorType;
	}

	static PyGenUtil::FGeneratedWrappedProperty FindProperty(FPyWrapperObject* InInstance, const FName InName)
	{
		return FindEditorPropertyImpl(InInstance, InName);
	}

	static const UStruct* GetPropertyOwnerStruct(FPyWrapperObject* InInstance, const FProperty* InProp)
	{
		return InInstance->ObjectInstance ? PyUtil::GetObjectPropertyOwnerStruct(InInstance->ObjectInstance, InProp) : nullptr;
	}

	static void* GetPropertyContainerPtr(FPyWrapperObject* InInstance, const FProperty* InProp, const bool bInCreate)
	{
		return InInstance->ObjectInstance ? PyUtil::GetObjectPropertyContainer(InInstance->ObjectInstance, InProp, bInCreate) : nullptr;
	}
};

/** Context manager used to edit a property of a wrapped object */
typedef TPyWrapperElementEditor<FPyWrapperObject, FPyWrapperObjectPropertyEditorTraits> FPyWrapperObjectPropertyEditor;

PyTypeObject PyWrapperObjectPropertyEditorType = InitializePyWrapperElementEditorType<FPyWrapperObject, FPyWrapperObjectPropertyEditorTraits>("ObjectPropertyEditor", "Type for all Unreal exposed object property editors");

PyTypeObject InitializePyWrapperObjectType()
{
	struct FFuncs
	{
		static PyObject* New(PyTypeObject* InType, PyObject* InArgs, PyObject* InKwds)
		{
			return (PyObject*)FPyWrapperObject::New(InType);
		}

		static void Dealloc(FPyWrapperObject* InSelf)
		{
			FPyWrapperObject::Free(InSelf);
		}

		static int Init(FPyWrapperObject* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			// Checked before creating the new object (as well as by FPyWrapperObject::Init), as it would otherwise be created and then discarded
			if (!PyWrapperElementEditorUtil::ValidateNoElementEditors((PyObject*)InSelf, InSelf->ElementEditorCount))
			{
				return -1;
			}

			UObject* InitValue = nullptr;

			UObject* ObjectOuter = GetTransientPackage();
			FName ObjectName;

			// Parse the args
			{
				PyObject* PyOuterObj = nullptr;
				PyObject* PyNameObj = nullptr;

				static const char *ArgsKwdList[] = { "outer", "name", nullptr };
				if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "|OO:call", (char**)ArgsKwdList, &PyOuterObj, &PyNameObj))
				{
					return -1;
				}

				if (PyOuterObj && !PyConversion::Nativize(PyOuterObj, ObjectOuter))
				{
					PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert 'outer' (%s) to 'Object'"), *PyUtil::GetFriendlyTypename(PyOuterObj)));
					return -1;
				}

				if (PyNameObj && !PyConversion::Nativize(PyNameObj, ObjectName))
				{
					PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert 'name' (%s) to 'Name'"), *PyUtil::GetFriendlyTypename(PyNameObj)));
					return -1;
				}
			}

			// Deprecated classes emit a warning
			{
				FString DeprecationMessage;
				if (FPyWrapperObjectMetaData::IsClassDeprecated(InSelf, &DeprecationMessage) &&
					PyUtil::SetPythonWarning(PyExc_DeprecationWarning, InSelf, *FString::Printf(TEXT("Class '%s' is deprecated: %s"), UTF8_TO_TCHAR(Py_TYPE(InSelf)->tp_name), *DeprecationMessage)) == -1
					)
				{
					// -1 from SetPythonWarning means the warning should be an exception
					return -1;
				}
			}

			// Create the instance
			UClass* ObjClass = FPyWrapperObjectMetaData::GetClass(InSelf);
			if (!ObjClass)
			{
				// A type generated from Python loses its class when it's redefined (eg, by the file that defines it being executed again), as its class is replaced by the class of the new type
				PyUtil::SetPythonError(PyExc_Exception, InSelf, *FString::Printf(TEXT("Type '%s' is missing its class! Was the type reinstanced?"), UTF8_TO_TCHAR(Py_TYPE(InSelf)->tp_name)));
				return -1;
			}
			InitValue = PyUtil::NewObject(ObjClass, ObjectOuter, ObjectName, nullptr, *PyUtil::GetErrorContext(InSelf));
			if (!InitValue)
			{
				// PyUtil::NewObject should have set an error state
				return -1;
			}

			return FPyWrapperObject::Init(InSelf, InitValue);
		}

		static PyObject* Str(FPyWrapperObject* InSelf)
		{
			if (!FPyWrapperObject::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			return PyUnicode_FromFormat("<Object '%s' (%p) Class '%s'>", TCHAR_TO_UTF8(*InSelf->ObjectInstance->GetPathName()), InSelf->ObjectInstance.Get(), TCHAR_TO_UTF8(*InSelf->ObjectInstance->GetClass()->GetName()));
		}

		static PyUtil::FPyHashType Hash(FPyWrapperObject* InSelf)
		{
			if (!FPyWrapperObject::ValidateInternalState(InSelf))
			{
				return -1;
			}

			const PyUtil::FPyHashType PyHash = (PyUtil::FPyHashType)GetTypeHash(InSelf->ObjectInstance);
			return PyHash != -1 ? PyHash : 0;
		}
	};

	struct FMethods
	{
		static PyObject* PostInit(FPyWrapperObject* InSelf)
		{
			Py_RETURN_NONE;
		}

		static PyObject* Cast(PyTypeObject* InType, PyObject* InArgs)
		{
			PyObject* PyObj = nullptr;
			if (PyArg_ParseTuple(InArgs, "O:cast", &PyObj))
			{
				PyObject* PyCastResult = (PyObject*)FPyWrapperObject::CastPyObject(PyObj, InType);
				if (!PyCastResult)
				{
					PyUtil::SetPythonError(PyExc_TypeError, InType, *FString::Printf(TEXT("Cannot cast type '%s' to '%s'"), *PyUtil::GetFriendlyTypename(PyObj), *PyUtil::GetFriendlyTypename(InType)));
				}
				return PyCastResult;
			}

			return nullptr;
		}

		static PyObject* GetDefaultObject(PyTypeObject* InType)
		{
			UClass* Class = FPyWrapperObjectMetaData::GetClass(InType);
			UObject* CDO = Class ? Class->GetDefaultObject() : nullptr;
			return PyConversion::Pythonize(CDO);
		}

		static PyObject* StaticClass(PyTypeObject* InType)
		{
			UClass* Class = FPyWrapperObjectMetaData::GetClass(InType);
			return PyConversion::PythonizeClass(Class);
		}

		static PyObject* GetClass(FPyWrapperObject* InSelf)
		{
			if (!FPyWrapperObject::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			return PyConversion::PythonizeClass(InSelf->ObjectInstance->GetClass());
		}

		static PyObject* GetOuter(FPyWrapperObject* InSelf)
		{
			if (!FPyWrapperObject::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			return PyConversion::Pythonize(InSelf->ObjectInstance->GetOuter());
		}

		static PyObject* GetTypedOuter(FPyWrapperObject* InSelf, PyObject* InArgs)
		{
			if (!FPyWrapperObject::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			PyObject* PyOuterType = nullptr;
			if (!PyArg_ParseTuple(InArgs, "O:get_typed_outer", &PyOuterType))
			{
				return nullptr;
			}

			UClass* OuterType = nullptr;
			if (!PyConversion::NativizeClass(PyOuterType, OuterType, UObject::StaticClass()))
			{
				return nullptr;
			}

			return PyConversion::Pythonize(InSelf->ObjectInstance->GetTypedOuter(OuterType));
		}

		static PyObject* GetOutermost(FPyWrapperObject* InSelf)
		{
			if (!FPyWrapperObject::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			return PyConversion::Pythonize(InSelf->ObjectInstance->GetOutermost());
		}

		static PyObject* IsPackageExternal(FPyWrapperObject* InSelf)
		{
			if (!FPyWrapperObject::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			const bool bIsPackageExternal = InSelf->ObjectInstance->IsPackageExternal();
			return PyConversion::Pythonize(bIsPackageExternal);
		}

		static PyObject* GetPackage(FPyWrapperObject* InSelf)
		{
			if (!FPyWrapperObject::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			return PyConversion::Pythonize(InSelf->ObjectInstance->GetPackage());
		}

		static PyObject* GetName(FPyWrapperObject* InSelf)
		{
			if (!FPyWrapperObject::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			return PyConversion::Pythonize(InSelf->ObjectInstance->GetName());
		}

		static PyObject* GetFName(FPyWrapperObject* InSelf)
		{
			if (!FPyWrapperObject::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			return PyConversion::Pythonize(InSelf->ObjectInstance->GetFName());
		}

		static PyObject* GetFullName(FPyWrapperObject* InSelf)
		{
			if (!FPyWrapperObject::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			return PyConversion::Pythonize(InSelf->ObjectInstance->GetFullName());
		}

		static PyObject* GetPathName(FPyWrapperObject* InSelf)
		{
			if (!FPyWrapperObject::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			return PyConversion::Pythonize(InSelf->ObjectInstance->GetPathName());
		}

		static PyObject* GetWorld(FPyWrapperObject* InSelf)
		{
			if (!FPyWrapperObject::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			return PyConversion::Pythonize(InSelf->ObjectInstance->GetWorld());
		}

		static PyObject* Modify(FPyWrapperObject* InSelf, PyObject* InArgs)
		{
			if (!FPyWrapperObject::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			PyObject* PyAlwaysMarkDirty = nullptr;
			if (!PyArg_ParseTuple(InArgs, "|O:modify", &PyAlwaysMarkDirty))
			{
				return nullptr;
			}

			bool bAlwaysMarkDirty = true;
			if (PyAlwaysMarkDirty && !PyConversion::Nativize(PyAlwaysMarkDirty, bAlwaysMarkDirty))
			{
				return nullptr;
			}

			const bool bResult = InSelf->ObjectInstance->Modify(bAlwaysMarkDirty);
			return PyConversion::Pythonize(bResult);
		}

		static PyObject* Rename(FPyWrapperObject* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			if (!FPyWrapperObject::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			PyObject* PyNameObj = nullptr;
			PyObject* PyOuterObj = nullptr;

			static const char *ArgsKwdList[] = { "name", "outer", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "|OO:rename", (char**)ArgsKwdList, &PyNameObj, &PyOuterObj))
			{
				return nullptr;
			}

			FName NewName;
			if (PyNameObj && PyNameObj != Py_None && !PyConversion::Nativize(PyNameObj, NewName))
			{
				PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert 'name' (%s) to 'Name'"), *PyUtil::GetFriendlyTypename(PyNameObj)));
				return nullptr;
			}

			UObject* NewOuter = nullptr;
			if (PyOuterObj && !PyConversion::Nativize(PyOuterObj, NewOuter))
			{
				PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert 'outer' (%s) to 'Object'"), *PyUtil::GetFriendlyTypename(PyOuterObj)));
				return nullptr;
			}

#if UE59_COMPAT
			// UE59 (5.9-first, UE-406799): renaming onto an existing object is a fatal error in UObject::Rename;
			// test first (REN_Test) and raise instead of taking the editor down.
			if (!NewName.IsNone() && !InSelf->ObjectInstance->Rename(*NewName.ToString(), NewOuter, REN_Test))
			{
				PyUtil::SetPythonError(PyExc_ValueError, InSelf, *FString::Printf(TEXT("Cannot rename '%s' to '%s': an object with that name already exists in the outer (or the rename is not allowed)"),
					*InSelf->ObjectInstance->GetPathName(), *NewName.ToString()));
				return nullptr;
			}
#endif
			const bool bResult = InSelf->ObjectInstance->Rename(NewName.IsNone() ? nullptr : *NewName.ToString(), NewOuter);

			return PyConversion::Pythonize(bResult);
		}

		static PyObject* GetEditorProperty(FPyWrapperObject* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			if (!FPyWrapperObject::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			PyObject* PyNameObj = nullptr;

			static const char *ArgsKwdList[] = { "name", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "O:get_editor_property", (char**)ArgsKwdList, &PyNameObj))
			{
				return nullptr;
			}

			FName Name;
			if (!PyConversion::Nativize(PyNameObj, Name))
			{
				PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert 'name' (%s) to 'Name'"), *PyUtil::GetFriendlyTypename(PyNameObj)));
				return nullptr;
			}

			const PyGenUtil::FGeneratedWrappedProperty WrappedPropDef = FindEditorPropertyImpl(InSelf, Name);
			if (!WrappedPropDef.Prop)
			{
				return nullptr;
			}

			// The property is from 'self' or from the sparse class data, which is created if needed (rather than read from the archetype), as the value may be a reference that is modified in-place
			const UStruct* OwnerStruct = PyUtil::GetObjectPropertyOwnerStruct(InSelf->ObjectInstance, WrappedPropDef.Prop);
			const void* OwnerData = PyUtil::GetObjectPropertyContainer(InSelf->ObjectInstance, WrappedPropDef.Prop, /*bInCreate*/true);
			if (!OwnerStruct || !OwnerData)
			{
				PyUtil::SetPythonError(PyExc_Exception, InSelf, *FString::Printf(TEXT("Failed to get sparse data for '%s'"), *InSelf->ObjectInstance->GetClass()->GetName()));
				return nullptr;
			}

			return PyGenUtil::GetPropertyValue(OwnerStruct, OwnerData, WrappedPropDef, TCHAR_TO_UTF8(*Name.ToString()), (PyObject*)InSelf, *PyUtil::GetErrorContext(InSelf));
		}

		static PyObject* SetEditorProperty(FPyWrapperObject* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			if (!FPyWrapperObject::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			PyObject* PyNameObj = nullptr;
			PyObject* PyValueObj = nullptr;
			PyObject* PyNotifyModeObj = nullptr;

			static const char *ArgsKwdList[] = { "name", "value", "notify_mode", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "OO|O:set_editor_property", (char**)ArgsKwdList, &PyNameObj, &PyValueObj, &PyNotifyModeObj))
			{
				return nullptr;
			}

			FName Name;
			if (!PyConversion::Nativize(PyNameObj, Name))
			{
				PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert 'name' (%s) to 'Name'"), *PyUtil::GetFriendlyTypename(PyNameObj)));
				return nullptr;
			}

			EPropertyAccessChangeNotifyMode NotifyMode = EPropertyAccessChangeNotifyMode::Default;
			if (!PyWrapperElementEditorUtil::ParseNotifyMode((PyObject*)InSelf, PyNotifyModeObj, NotifyMode))
			{
				return nullptr;
			}

			const PyGenUtil::FGeneratedWrappedProperty WrappedPropDef = FindEditorPropertyImpl(InSelf, Name);
			if (!WrappedPropDef.Prop)
			{
				return nullptr;
			}

			const int Result = FPyWrapperObject::SetEditorPropertyValue(InSelf, PyValueObj, WrappedPropDef, TCHAR_TO_UTF8(*Name.ToString()), NotifyMode);
			if (Result != 0)
			{
				return nullptr;
			}

			Py_RETURN_NONE;
		}

		static PyObject* SetEditorProperties(FPyWrapperObject* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			if (!FPyWrapperObject::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			PyObject* PyPropertyInfoDict = nullptr;
			if (!PyArg_ParseTuple(InArgs, "O:set_editor_properties", &PyPropertyInfoDict))
			{
				return nullptr;
			}

			if (!PyUtil::IsMappingType(PyPropertyInfoDict))
			{
				PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("'property_info' (%s) is expected to be a mapping type (eg, dict)"), *PyUtil::GetFriendlyTypename(PyPropertyInfoDict)));
				return nullptr;
			}

			// Build up the list of properties and their new values
			typedef TTuple<FName, PyGenUtil::FGeneratedWrappedProperty, FPyObjectPtr> FPropertyInfoPair;
			TArray<FPropertyInfoPair> PropertyInfos;
			{
				FPyObjectPtr PyPropertyInfoDictIter = FPyObjectPtr::StealReference(PyObject_GetIter(PyPropertyInfoDict));
				if (PyPropertyInfoDictIter)
				{
					FPyObjectPtr PyKeyItem;
					while ((PyKeyItem = FPyObjectPtr::StealReference(PyIter_Next(PyPropertyInfoDictIter))))
					{
						FName Name;
						if (!PyConversion::Nativize(PyKeyItem, Name))
						{
							PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert dict key (%s) to 'Name'"), *PyUtil::GetFriendlyTypename(PyKeyItem)));
							return nullptr;
						}

						PyGenUtil::FGeneratedWrappedProperty WrappedPropDef = FindEditorPropertyImpl(InSelf, Name);
						if (!WrappedPropDef.Prop)
						{
							return nullptr;
						}

						FPyObjectPtr PyValueItem = FPyObjectPtr::StealReference(PyObject_GetItem(PyPropertyInfoDict, PyKeyItem));
						if (ensure(PyValueItem))
						{
							PropertyInfos.Add(MakeTuple(Name, MoveTemp(WrappedPropDef), MoveTemp(PyValueItem)));
						}
					}

					// Iteration error?
					if (PyErr_Occurred())
					{
						return nullptr;
					}
				}
			}

			// At this point we know that every property we were asked to set was found, but not that the values are going to be compatible
			// Checking value coercion is tricky without actually doing the conversion, so we'll assume that this point that we need to do the change notifies
			InSelf->ObjectInstance->PreEditChange(nullptr);
			ON_SCOPE_EXIT
			{
				InSelf->ObjectInstance->PostEditChange();
			};

			// Try and set the value of each property
			UClass* Class = InSelf->ObjectInstance->GetClass();
			const bool bIsObjectTemplate = PropertyAccessUtil::IsObjectTemplate(InSelf->ObjectInstance);
			for (const FPropertyInfoPair& PropertyInfo : PropertyInfos)
			{
				const FName Name = PropertyInfo.Get<0>();
				const PyGenUtil::FGeneratedWrappedProperty& WrappedPropDef = PropertyInfo.Get<1>();
				PyObject* PyValueObj = PropertyInfo.Get<2>().GetPtr();

				// If the object is a template, gather instances (including subclass CDOs) inheriting their property value from this template.
				// Those instances are passed into PyGenUtil::SetPropertyValue so that they will receive the value change as well.
				// Each property can have a different set of archetype instances that are inheriting the value.
				TArray<void*> ArchetypeInsts;
				if (bIsObjectTemplate)
				{
					PropertyAccessUtil::GetArchetypeInstancesInheritingPropertyValue_AsContainerData(WrappedPropDef.Prop, InSelf->ObjectInstance, ArchetypeInsts);
				}

				// The property is from 'self' or from the sparse class data, which is created if needed
				const UStruct* OwnerStruct = PyUtil::GetObjectPropertyOwnerStruct(InSelf->ObjectInstance, WrappedPropDef.Prop);
				void* OwnerData = PyUtil::GetObjectPropertyContainer(InSelf->ObjectInstance, WrappedPropDef.Prop, /*bInCreate*/true);
				if (!OwnerStruct || !OwnerData)
				{
					PyUtil::SetPythonError(PyExc_Exception, InSelf, *FString::Printf(TEXT("Failed to get sparse data for '%s'"), *Class->GetName()));
					return nullptr;
				}

				// Sparse class data is an extension of the CDO, so the same object gates it.
				const int Result = PyGenUtil::SetPropertyValue(OwnerStruct, OwnerData, PyValueObj, WrappedPropDef, TCHAR_TO_UTF8(*Name.ToString()), nullptr, PropertyAccessUtil::EditorReadOnlyFlags, bIsObjectTemplate, *PyUtil::GetErrorContext(InSelf), ArchetypeInsts, InSelf->ObjectInstance);
				if (Result != 0)
				{
					return nullptr;
				}
			}

			Py_RETURN_NONE;
		}

		static PyObject* CallMethod(FPyWrapperObject* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			if (!FPyWrapperObject::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			PyObject* PyNameObj = nullptr;
			PyObject* PyArgsObj = nullptr;
			PyObject* PyKwargsObj = nullptr;

			static const char* ArgsKwdList[] = { "name", "args", "kwargs", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "O|OO:call_method", (char**)ArgsKwdList, &PyNameObj, &PyArgsObj, &PyKwargsObj))
			{
				return nullptr;
			}

			FName Name;
			if (!PyConversion::Nativize(PyNameObj, Name))
			{
				PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert 'name' (%s) to 'Name'"), *PyUtil::GetFriendlyTypename(PyNameObj)));
				return nullptr;
			}

			// Args must be a tuple
			if (PyArgsObj && !PyTuple_Check(PyArgsObj))
			{
				PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("'args' (%s) must be 'tuple'"), *PyUtil::GetFriendlyTypename(PyArgsObj)));
				return nullptr;
			}

			// Kwargs must be a dict
			if (PyKwargsObj && !PyDict_Check(PyKwargsObj))
			{
				PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("'kwargs' (%s) must be 'dict'"), *PyUtil::GetFriendlyTypename(PyKwargsObj)));
				return nullptr;
			}

			// Find the named function we want to call
			const UFunction* Func = InSelf->ObjectInstance->GetClass()->FindFunctionByName(Name);
			if (!Func)
			{
				PyUtil::SetPythonError(PyExc_Exception, InSelf, *FString::Printf(TEXT("Failed to find function '%s' on '%s'"), *Name.ToString(), *InSelf->ObjectInstance->GetClass()->GetName()));
				return nullptr;
			}

			// Args must always be set to a tuple, even if empty, for the parameter validation to work
			FPyObjectPtr EmptyArgs;
			if (!PyArgsObj)
			{
				EmptyArgs = FPyObjectPtr::StealReference(PyTuple_New(0));
				PyArgsObj = EmptyArgs;
			}

			// Build temporary glue for this function and call it
			const FString PythonFunctionName = PyGenUtil::PythonizeName(Func->GetName(), PyGenUtil::EPythonizeNameCase::Lower);
			PyGenUtil::FGeneratedWrappedFunction GeneratedWrappedFunction;
			GeneratedWrappedFunction.SetFunction(Func);
			return FPyWrapperObject::CallFunction(InSelf, PyArgsObj, PyKwargsObj, GeneratedWrappedFunction, TCHAR_TO_UTF8(*PythonFunctionName));
		}
	};

	// NOTE: _T = typing.TypeVar('_T') and Any/Type/Union/Mapping/Optional are defines by the Python typing module.
	static PyMethodDef PyMethods[] = {
		{ PyGenUtil::PostInitFuncName, PyCFunctionCast(&FMethods::PostInit), METH_NOARGS, "_post_init(self) -> None -- called during Unreal object initialization (equivalent to PostInitProperties in C++)" },
		{ "cast", PyCFunctionCast(&FMethods::Cast), METH_VARARGS | METH_CLASS, "cast(cls: Type[_T], object: object) -> _T -- cast the given object to this Unreal object type or raise an exception if the cast is not possible" },
		{ "get_default_object", PyCFunctionCast(&FMethods::GetDefaultObject), METH_NOARGS | METH_CLASS, PyWrapperObjectGetDefaultObjectDoc },
		{ "static_class", PyCFunctionCast(&FMethods::StaticClass), METH_NOARGS | METH_CLASS, "static_class(cls) -> Class -- get the Unreal class of this type" },
		{ "get_class", PyCFunctionCast(&FMethods::GetClass), METH_NOARGS, "get_class(self) -> Class -- get the Unreal class of this instance" },
		{ "get_outer", PyCFunctionCast(&FMethods::GetOuter), METH_NOARGS, "get_outer(self) -> Any -- get the outer object from this instance (if any)" },
		{ "get_typed_outer", PyCFunctionCast(&FMethods::GetTypedOuter), METH_VARARGS, "get_typed_outer(self, type: Union[Class, type]) -> Any -- get the first outer object of the given type from this instance (if any)" },
		{ "get_outermost", PyCFunctionCast(&FMethods::GetOutermost), METH_NOARGS, "get_outermost(self) -> Package -- get the outermost object (the package) from this instance" },
		{ "is_package_external", PyCFunctionCast(&FMethods::IsPackageExternal), METH_NOARGS, "is_package_external(self) -> bool -- returns true if this instance has a different package than its outer's package" },
		{ "get_package", PyCFunctionCast(&FMethods::GetPackage), METH_NOARGS, "get_package(self) -> Package -- get the package directly associated with this instance" },
		{ "get_name", PyCFunctionCast(&FMethods::GetName), METH_NOARGS, "get_name(self) -> str -- get the name of this instance" },
		{ "get_fname", PyCFunctionCast(&FMethods::GetFName), METH_NOARGS, "get_fname(self) -> Name -- get the name of this instance" },
		{ "get_full_name", PyCFunctionCast(&FMethods::GetFullName), METH_NOARGS, "get_full_name(self) -> str -- get the full name (class name + full path) of this instance" },
		{ "get_path_name", PyCFunctionCast(&FMethods::GetPathName), METH_NOARGS, "get_path_name(self) -> str -- get the path name of this instance" },
		{ "get_world", PyCFunctionCast(&FMethods::GetWorld), METH_NOARGS, "get_world(self) -> Optional[World] -- get the world associated with this instance (if any)" },
		{ "modify", PyCFunctionCast(&FMethods::Modify), METH_VARARGS, "modify(self, always_mark_dirty: bool = True) -> bool -- inform that this instance is about to be modified (tracks changes for undo/redo if transactional)" },
		{ "rename", PyCFunctionCast(&FMethods::Rename), METH_VARARGS | METH_KEYWORDS, "rename(self, name: Union[Name, str]=\"None\", outer: Optional[Object]=None) -> bool -- rename this instance and/or change its outer" },
		{ "get_editor_property", PyCFunctionCast(&FMethods::GetEditorProperty), METH_VARARGS | METH_KEYWORDS, "get_editor_property(self, name: str) -> object -- get the value of any property visible to the editor" },
		{ "set_editor_property", PyCFunctionCast(&FMethods::SetEditorProperty), METH_VARARGS | METH_KEYWORDS, "set_editor_property(self, name: str, value: object, notify_mode: PropertyAccessChangeNotifyMode=PropertyAccessChangeNotifyMode.DEFAULT) -> None -- set the value of any property visible to the editor, ensuring that the pre/post change notifications are called" },
		{ "set_editor_properties", PyCFunctionCast(&FMethods::SetEditorProperties), METH_VARARGS, "set_editor_properties(self, properties: Mapping[str, object]) -> None -- set the value of any properties visible to the editor (from a name->value dict), ensuring that the pre/post change notifications are called" },
		{ "edit_property", PyCFunctionCast(&FPyWrapperObjectPropertyEditor::Edit), METH_VARARGS | METH_KEYWORDS, "edit_property(self, name: Union[Name, str], notify_mode: PropertyAccessChangeNotifyMode = PropertyAccessChangeNotifyMode.DEFAULT) -> ContextManager[Any] -- get a context manager that binds an editor for the given property of this Unreal object (as for get_editor_property), whose 'value' attribute is a copy that's written back when the 'with' block exits without raising (as for set_editor_property, with edits made to the copy validated against this Unreal object), emitting change notifications according to notify_mode (by default, only if the value changed) (raises RuntimeError and discards the edit if the property was changed since the editor was created)" },
		{ "modify_property", PyCFunctionCast(&FPyWrapperObjectPropertyEditor::Modify), METH_VARARGS | METH_KEYWORDS, "modify_property(self, name: Union[Name, str], func: Callable[[Any], None], notify_mode: PropertyAccessChangeNotifyMode = PropertyAccessChangeNotifyMode.DEFAULT) -> None -- call func with an editor whose 'value' attribute is a copy of the given property of this Unreal object (as for get_editor_property), and write it back if func doesn't raise (as for set_editor_property, with edits made to the copy validated against this Unreal object), emitting change notifications according to notify_mode (by default, only if the value changed) (raises RuntimeError and discards the edit if the property was changed since the editor was created)" },
		{ "call_method", PyCFunctionCast(&FMethods::CallMethod), METH_VARARGS | METH_KEYWORDS, "call_method(self, name: str, *args: Tuple[object, ...], **kwargs: Mapping[str, object]) -> Any -- call a method on this object via Unreal reflection using the given ordered (a tuple passed as args) or named (a dict passed as kwargs) argument data - allows calling methods that don't have Python glue" },
		{ nullptr, nullptr, 0, nullptr }
	};

	PyTypeObject PyType = {
		PyVarObject_HEAD_INIT(nullptr, 0)
		"_ObjectBase", /* tp_name */
		sizeof(FPyWrapperObject), /* tp_basicsize */
	};

	PyType.tp_base = &PyWrapperBaseType;
	PyType.tp_new = (newfunc)&FFuncs::New;
	PyType.tp_dealloc = (destructor)&FFuncs::Dealloc;
	PyType.tp_init = (initproc)&FFuncs::Init;
	PyType.tp_str = (reprfunc)&FFuncs::Str;
	PyType.tp_repr = (reprfunc)&FFuncs::Str;
	PyType.tp_hash = (hashfunc)&FFuncs::Hash;

	PyType.tp_methods = PyMethods;

	PyType.tp_flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_BASETYPE;
	PyType.tp_doc = "Type for all Unreal exposed object instances";

	return PyType;
}

PyTypeObject PyWrapperObjectType = InitializePyWrapperObjectType();

/**
 * Type of the 'get_default_object' descriptor of wrapped objects, which acts as a class method when accessed on a type, but binds to the instance when accessed on an instance.
 * A class method alone would resolve against the type of a wrapped class (Class), so would get the CDO of Class rather than the CDO of the wrapped class.
 */
PyTypeObject InitializePyWrapperObjectGetDefaultObjectDescrType()
{
	struct FFuncs
	{
		static PyObject* GetTypeDefaultObject(PyObject* InType, PyObject* InUnused)
		{
			UClass* Class = FPyWrapperObjectMetaData::GetClass((PyTypeObject*)InType);
			UObject* CDO = Class ? Class->GetDefaultObject() : nullptr;
			return PyConversion::Pythonize(CDO);
		}

		static PyObject* GetInstanceDefaultObject(PyObject* InSelf, PyObject* InUnused)
		{
			FPyWrapperObject* Self = (FPyWrapperObject*)InSelf;
			if (!FPyWrapperObject::ValidateInternalState(Self))
			{
				return nullptr;
			}

			// A wrapped class gets the CDO of the class it wraps; any other instance gets the CDO of its type, as the class method does
			if (UClass* Class = Cast<UClass>(Self->ObjectInstance))
			{
				return PyConversion::Pythonize(Class->GetDefaultObject());
			}
			return GetTypeDefaultObject((PyObject*)Py_TYPE(InSelf), nullptr);
		}

		static PyObject* DescrGet(PyObject* InSelf, PyObject* InObj, PyObject* InType)
		{
			static PyMethodDef TypeMethodDef = { "get_default_object", PyCFunctionCast(&GetTypeDefaultObject), METH_NOARGS, PyWrapperObjectGetDefaultObjectDoc };
			static PyMethodDef InstanceMethodDef = { "get_default_object", PyCFunctionCast(&GetInstanceDefaultObject), METH_NOARGS, PyWrapperObjectGetDefaultObjectDoc };

			if (InObj && InObj != Py_None)
			{
				if (!PyObject_TypeCheck(InObj, &PyWrapperObjectType))
				{
					PyErr_Format(PyExc_TypeError, "descriptor 'get_default_object' for '%s' objects doesn't apply to '%s' object", PyWrapperObjectType.tp_name, Py_TYPE(InObj)->tp_name);
					return nullptr;
				}
				return PyCFunction_NewEx(&InstanceMethodDef, InObj, nullptr);
			}

			if (!InType || !PyType_Check(InType) || !PyType_IsSubtype((PyTypeObject*)InType, &PyWrapperObjectType))
			{
				PyErr_Format(PyExc_TypeError, "descriptor 'get_default_object' needs a subtype of '%s'", PyWrapperObjectType.tp_name);
				return nullptr;
			}
			return PyCFunction_NewEx(&TypeMethodDef, InType, nullptr);
		}
	};

	PyTypeObject PyType = {
		PyVarObject_HEAD_INIT(nullptr, 0)
		"get_default_object_descriptor", /* tp_name */
		sizeof(PyObject), /* tp_basicsize */
	};

	PyType.tp_descr_get = (descrgetfunc)&FFuncs::DescrGet;

	PyType.tp_flags = Py_TPFLAGS_DEFAULT;
	PyType.tp_doc = PyWrapperObjectGetDefaultObjectDoc;

	return PyType;
}

PyTypeObject PyWrapperObjectGetDefaultObjectDescrType = InitializePyWrapperObjectGetDefaultObjectDescrType();

void FPyWrapperObjectMetaData::AddTypeReferencedObjects(FReferenceCollector& Collector)
{
	Collector.AddReferencedObject(Class);
}

void FPyWrapperObjectMetaData::AddInstanceReferencedObjects(FPyWrapperBase* Instance, FReferenceCollector& Collector)
{
	FPyWrapperObject* Self = static_cast<FPyWrapperObject*>(Instance);

	UObject* OldInstance = Self->ObjectInstance;
	Collector.AddReferencedObject(Self->ObjectInstance);

	// Object instance has been re-pointed, make sure we're still the correct type
	if (Self->ObjectInstance != OldInstance)
	{
		PyTypeObject* NewPyType = Self->ObjectInstance ? FPyWrapperTypeRegistry::Get().GetWrappedClassType(Self->ObjectInstance->GetClass()) : nullptr;
		if (NewPyType && PyType_IsSubtype(NewPyType, &PyWrapperObjectType) && NewPyType->tp_basicsize == Py_TYPE(Self)->tp_basicsize)
		{
			FPyWrapperObject::RetypeInstance(Self, OldInstance, NewPyType);
		}
		else
		{
			FPyWrapperObjectFactory::Get().UnmapInstance(OldInstance, Self);
			Self->ObjectInstance = nullptr;
		}
	}

	// We also need to ARO delegates on this object to catch ones that are wrapping Python callables (also recursing into nested structs and containers)
	if (Self->ObjectInstance)
	{
		FPyReferenceCollector::AddReferencedObjectsFromStruct(Collector, Self->ObjectInstance->GetClass(), Self->ObjectInstance, EPyReferenceCollectorFlags::IncludeDelegates | EPyReferenceCollectorFlags::IncludeStructs | EPyReferenceCollectorFlags::IncludeContainers);
	}
}

UClass* FPyWrapperObjectMetaData::GetClass(PyTypeObject* PyType)
{
	FPyWrapperObjectMetaData* PyWrapperMetaData = FPyWrapperObjectMetaData::GetMetaData(PyType);
	return PyWrapperMetaData ? PyWrapperMetaData->Class : nullptr;
}

UClass* FPyWrapperObjectMetaData::GetClass(FPyWrapperObject* Instance)
{
	return GetClass(Py_TYPE(Instance));
}

FName FPyWrapperObjectMetaData::ResolvePropertyName(PyTypeObject* PyType, const FName InPythonPropertyName)
{
	if (FPyWrapperObjectMetaData* PyWrapperMetaData = FPyWrapperObjectMetaData::GetMetaData(PyType))
	{
		if (const FName* MappedPropName = PyWrapperMetaData->PythonProperties.Find(InPythonPropertyName))
		{
			return *MappedPropName;
		}

		if (const UClass* SuperClass = PyWrapperMetaData->Class ? PyWrapperMetaData->Class->GetSuperClass() : nullptr)
		{
			PyTypeObject* SuperClassPyType = FPyWrapperTypeRegistry::Get().GetWrappedClassType(SuperClass);
			return ResolvePropertyName(SuperClassPyType, InPythonPropertyName);
		}
	}

	return InPythonPropertyName;
}

FName FPyWrapperObjectMetaData::ResolvePropertyName(FPyWrapperObject* Instance, const FName InPythonPropertyName)
{
	return ResolvePropertyName(Py_TYPE(Instance), InPythonPropertyName);
}

bool FPyWrapperObjectMetaData::IsPropertyDeprecated(PyTypeObject* PyType, const FName InPythonPropertyName, FString* OutDeprecationMessage)
{
	if (FPyWrapperObjectMetaData* PyWrapperMetaData = FPyWrapperObjectMetaData::GetMetaData(PyType))
	{
		if (const FString* DeprecationMessage = PyWrapperMetaData->PythonDeprecatedProperties.Find(InPythonPropertyName))
		{
			if (OutDeprecationMessage)
			{
				*OutDeprecationMessage = *DeprecationMessage;
			}
			return true;
		}

		if (const UClass* SuperClass = PyWrapperMetaData->Class ? PyWrapperMetaData->Class->GetSuperClass() : nullptr)
		{
			PyTypeObject* SuperClassPyType = FPyWrapperTypeRegistry::Get().GetWrappedClassType(SuperClass);
			return IsPropertyDeprecated(SuperClassPyType, InPythonPropertyName, OutDeprecationMessage);
		}
	}

	return false;
}

bool FPyWrapperObjectMetaData::IsPropertyDeprecated(FPyWrapperObject* Instance, const FName InPythonPropertyName, FString* OutDeprecationMessage)
{
	return IsPropertyDeprecated(Py_TYPE(Instance), InPythonPropertyName, OutDeprecationMessage);
}

FName FPyWrapperObjectMetaData::ResolveFunctionName(PyTypeObject* PyType, const FName InPythonMethodName)
{
	if (FPyWrapperObjectMetaData* PyWrapperMetaData = FPyWrapperObjectMetaData::GetMetaData(PyType))
	{
		if (const FName* MappedFuncName = PyWrapperMetaData->PythonMethods.Find(InPythonMethodName))
		{
			return *MappedFuncName;
		}

		if (const UClass* SuperClass = PyWrapperMetaData->Class ? PyWrapperMetaData->Class->GetSuperClass() : nullptr)
		{
			PyTypeObject* SuperClassPyType = FPyWrapperTypeRegistry::Get().GetWrappedClassType(SuperClass);
			return ResolveFunctionName(SuperClassPyType, InPythonMethodName);
		}
	}

	return InPythonMethodName;
}

FName FPyWrapperObjectMetaData::ResolveFunctionName(FPyWrapperObject* Instance, const FName InPythonMethodName)
{
	return ResolveFunctionName(Py_TYPE(Instance), InPythonMethodName);
}

bool FPyWrapperObjectMetaData::IsFunctionDeprecated(PyTypeObject* PyType, const FName InPythonMethodName, FString* OutDeprecationMessage)
{
	if (FPyWrapperObjectMetaData* PyWrapperMetaData = FPyWrapperObjectMetaData::GetMetaData(PyType))
	{
		if (const FString* DeprecationMessage = PyWrapperMetaData->PythonDeprecatedMethods.Find(InPythonMethodName))
		{
			if (OutDeprecationMessage)
			{
				*OutDeprecationMessage = *DeprecationMessage;
			}
			return true;
		}

		if (const UClass* SuperClass = PyWrapperMetaData->Class ? PyWrapperMetaData->Class->GetSuperClass() : nullptr)
		{
			PyTypeObject* SuperClassPyType = FPyWrapperTypeRegistry::Get().GetWrappedClassType(SuperClass);
			return IsFunctionDeprecated(SuperClassPyType, InPythonMethodName, OutDeprecationMessage);
		}
	}

	return false;
}

bool FPyWrapperObjectMetaData::IsFunctionDeprecated(FPyWrapperObject* Instance, const FName InPythonMethodName, FString* OutDeprecationMessage)
{
	return IsFunctionDeprecated(Py_TYPE(Instance), InPythonMethodName, OutDeprecationMessage);
}

bool FPyWrapperObjectMetaData::IsClassDeprecated(PyTypeObject* PyType, FString* OutDeprecationMessage)
{
	if (FPyWrapperObjectMetaData* PyWrapperMetaData = FPyWrapperObjectMetaData::GetMetaData(PyType))
	{
		if (PyWrapperMetaData->DeprecationMessage.IsSet())
		{
			if (OutDeprecationMessage)
			{
				*OutDeprecationMessage = PyWrapperMetaData->DeprecationMessage.GetValue();
			}
			return true;
		}
	}

	return false;
}

bool FPyWrapperObjectMetaData::IsClassDeprecated(FPyWrapperObject* Instance, FString* OutDeprecationMessage)
{
	return IsClassDeprecated(Py_TYPE(Instance), OutDeprecationMessage);
}

namespace PyInterfaceUtil
{

/**
 * Find the original declaration of an event: the interface function if the class or one of its parents
 * implements an interface declaring it, otherwise the function on the topmost class that defines it.
 *
 * An override is a copy of the function it overrides and keeps no link to it, so comparing declarations
 * is the only way to tell whether two overrides belong to the same event.
 */
const UFunction* FindEventDeclaration(const UClass* InClass, const UFunction* InFunc)
{
	if (InFunc->GetOwnerClass()->HasAnyClassFlags(CLASS_Interface))
	{
		return InFunc;
	}

	const FName FuncName = InFunc->GetFName();
	const UFunction* Declaration = InFunc;
	for (const UClass* Class = InClass; Class; Class = Class->GetSuperClass())
	{
		for (const FImplementedInterface& Interface : Class->Interfaces)
		{
			if (const UFunction* InterfaceFunc = Interface.Class ? Interface.Class->FindFunctionByName(FuncName) : nullptr)
			{
				return InterfaceFunc;
			}
		}

		const UFunction* ClassFunc = Class->FindFunctionByName(FuncName, EIncludeSuperFlag::ExcludeSuper);
		if (ClassFunc && ClassFunc->GetOwnerClass() == Class)
		{
			Declaration = ClassFunc;
		}
	}
	return Declaration;
}

/**
 * Whether a script class may implement the interface. Uses the same rules as
 * FKismetEditorUtilities::IsClassABlueprintImplementableInterface, which can't be called from here because it
 * lives in an editor module.
 */
bool CanScriptImplementInterface(const UClass* InInterfaceClass)
{
	static const FName CannotImplementInterfaceInBlueprintKey = TEXT("CannotImplementInterfaceInBlueprint");
	static const FName IsBlueprintBaseKey = TEXT("IsBlueprintBase");

	if (!InInterfaceClass->HasAnyClassFlags(CLASS_Interface) || InInterfaceClass->HasAnyClassFlags(CLASS_NewerVersionExists))
	{
		return false;
	}
	if (InInterfaceClass->HasMetaData(CannotImplementInterfaceInBlueprintKey))
	{
		return false;
	}
	if (InInterfaceClass->HasMetaDataHierarchical(IsBlueprintBaseKey))
	{
		return InInterfaceClass->GetBoolMetaDataHierarchical(IsBlueprintBaseKey);
	}

	// With no IsBlueprintBase metadata, the interface can be implemented if it declares at least one event.
	// UHT only allows events on interfaces that script can implement.
	for (TFieldIterator<UFunction> FuncIt(InInterfaceClass, EFieldIteratorFlags::IncludeSuper); FuncIt; ++FuncIt)
	{
		if (FuncIt->HasAnyFunctionFlags(FUNC_BlueprintEvent))
		{
			return true;
		}
	}
	return false;
}

/**
 * The class that lists the interface, or one it derives from, in its ProhibitedInterfaces metadata: the parent
 * class or one of its ancestors. Null if none does. Ancestors are checked because a Python parent class has no
 * metadata of its own, so a prohibition on a C++ class above it would otherwise be skipped.
 */
const UClass* FindInterfaceProhibitor(const UClass* InParentClass, const UClass* InInterfaceClass)
{
	static const FName ProhibitedInterfacesKey = TEXT("ProhibitedInterfaces");
	for (const UClass* Class = InParentClass; Class; Class = Class->GetSuperClass())
	{
		if (!Class->HasMetaData(ProhibitedInterfacesKey))
		{
			continue;
		}

		TArray<FString> ProhibitedNames;
		Class->GetMetaData(ProhibitedInterfacesKey).ParseIntoArray(ProhibitedNames, TEXT(","), true);
		for (FString& ProhibitedName : ProhibitedNames)
		{
			// Names are listed with their C++ prefix, as "IMyInterface", so drop the first character to get the
			// class name. The interface is prohibited if it is that interface or a child of it.
			ProhibitedName.TrimStartAndEndInline();
			const FStringView ProhibitedClassName = FStringView(ProhibitedName).RightChop(1);
			for (const UClass* InterfaceClass = InInterfaceClass; InterfaceClass; InterfaceClass = InterfaceClass->GetSuperClass())
			{
				if (InterfaceClass->GetName() == ProhibitedClassName)
				{
					return Class;
				}
			}
		}
	}
	return nullptr;
}

/**
 * Whether a plain Python method takes the same number of input parameters as the event (not counting self),
 * which suggests it was meant to override the event. Returns true if the method's parameters can't be inspected.
 */
bool CouldOverride(PyObject* InPyFunc, const UFunction* InEvent)
{
	TArray<FString> ArgNames;
	if (!PyUtil::InspectFunctionArgs(InPyFunc, ArgNames))
	{
		PyErr_Clear();
		return true;
	}

	int32 NumEventInputs = 0;
	for (TFieldIterator<FProperty> ParamIt(InEvent); ParamIt; ++ParamIt)
	{
		if (PyUtil::IsInputParameter(*ParamIt))
		{
			++NumEventInputs;
		}
	}

	return ArgNames.Num() - 1 == NumEventInputs;
}

} // namespace PyInterfaceUtil

class FPythonGeneratedClassBuilder
{
public:
	FPythonGeneratedClassBuilder(UClass* InSuperClass, PyTypeObject* InPyType)
		: ClassName()
		, PyType(InPyType)
		, OldClass(nullptr)
		, NewClass(nullptr)
	{
		UObject* ClassOuter = nullptr;
		PyUtil::GetGeneratedTypeOuterAndName(PyType, ClassOuter, ClassName);

		// Find any existing class with the name we want to use
		OldClass = FindObject<UPythonGeneratedClass>(ClassOuter, *ClassName);

		// Create a new class with a temporary name; we will rename it as part of Finalize
		const FString NewClassName = MakeUniqueObjectName(ClassOuter, UPythonGeneratedClass::StaticClass(), *FString::Printf(TEXT("%s_NEWINST"), *ClassName)).ToString();
		NewClass = NewObject<UPythonGeneratedClass>(ClassOuter, *NewClassName, RF_Public | RF_Transient);
		NewClass->SetMetaData(TEXT("DisplayName"), *PyUtil::GetGeneratedTypeDisplayName(PyType));
		NewClass->SetMetaData(TEXT("BlueprintType"), TEXT("true"));
		NewClass->SetSuperStruct(InSuperClass);
	}

	FPythonGeneratedClassBuilder(UPythonGeneratedClass* InOldClass, UClass* InSuperClass)
		: ClassName(InOldClass->GetName())
		, PyType(InOldClass->PyType)
		, OldClass(InOldClass)
		, NewClass(nullptr)
	{
		UObject* ClassOuter = InOldClass->GetOuter();

		// Create a new class with a temporary name; we will rename it as part of Finalize
		const FString NewClassName = MakeUniqueObjectName(ClassOuter, UPythonGeneratedClass::StaticClass(), *FString::Printf(TEXT("%s_NEWINST"), *ClassName)).ToString();
		NewClass = NewObject<UPythonGeneratedClass>(ClassOuter, *NewClassName, RF_Public | RF_Transient);
		NewClass->SetMetaData(TEXT("DisplayName"), *PyUtil::GetGeneratedTypeDisplayName(PyType));
		NewClass->SetMetaData(TEXT("BlueprintType"), TEXT("true"));
		NewClass->SetSuperStruct(InSuperClass);
	}

	/** What AddImplementedInterfacesFromBases does with an interface the class isn't allowed to implement. */
	enum class ERefusedInterface : uint8
	{
		/** Fail, with a Python error. */
		Fail,
		/** Log the error and build the class without the interface. */
		Drop,
	};

	/**
	 * Add each Unreal interface listed among the Python type's bases, after the first, to the interfaces the
	 * new class implements. Call before adding functions, so that a method can override an interface's event.
	 * Returns false and sets a Python error if an interface is refused and InRefused is Fail.
	 */
	bool AddImplementedInterfacesFromBases(const ERefusedInterface InRefused)
	{
		const UClass* SuperClass = NewClass->GetSuperClass();
		const Py_ssize_t NumBases = PyTuple_Size(PyType->tp_bases);
		for (Py_ssize_t BaseIndex = 0; BaseIndex < NumBases; ++BaseIndex)
		{
			PyTypeObject* BasePyType = (PyTypeObject*)PyTuple_GetItem(PyType->tp_bases, BaseIndex);
			if (BasePyType == PyType->tp_base)
			{
				continue;
			}

			// Skip bases that aren't Unreal types. They are plain Python mixins and add nothing to the Unreal class.
			UClass* BaseClass = FPyWrapperObjectMetaData::GetClass(BasePyType);
			if (!BaseClass)
			{
				continue;
			}

			// A Python type derives from its first Unreal class only, so ignore any other class base. Warn about it
			// unless it is an ancestor of the first, which adds nothing anyway. It is a warning, not an error,
			// because existing scripts may list extra class bases.
			if (!BaseClass->HasAnyClassFlags(CLASS_Interface))
			{
				if (!SuperClass->IsChildOf(BaseClass))
				{
					UE_LOGF(LogPython, Warning, "%ls: Base '%ls' is ignored. A Python type derives from one Unreal class only, its first Unreal base '%ls'; any other Unreal base must be an interface.",
						*PyUtil::GetCleanTypename(PyType), *BaseClass->GetName(), *SuperClass->GetName());
				}
				continue;
			}

			if (!AddImplementedInterface(BaseClass, BasePyType))
			{
				if (InRefused == ERefusedInterface::Fail)
				{
					return false;
				}

				PyUtil::LogPythonError();
				const FString PythonTypeName = PyUtil::GetCleanTypename(PyType);
				UE_LOGF(LogPython, Warning,
					"'%ls' no longer implements interface '%ls' after its parent class was redefined. Define '%ls' again in Python to fix it.",
					*PythonTypeName, *BaseClass->GetName(), *PythonTypeName);
			}
		}
		return true;
	}

	/**
	 * Add an Unreal interface listed as a Python base to the interfaces the new class implements. This lets
	 * the class override the interface's Blueprint events, and makes ImplementsInterface return true for it.
	 * Returns false and sets a Python error if the class isn't allowed to implement the interface.
	 */
	bool AddImplementedInterface(UClass* InInterfaceClass, PyTypeObject* InInterfacePyType)
	{
		// Nothing to add if the parent already implements it. Its events are found through the parent. It is
		// still recorded, so that a plain method named like one of its events is refused as for any other.
		const UClass* SuperClass = NewClass->GetSuperClass();
		if (SuperClass->ImplementsInterface(InInterfaceClass))
		{
			RelistedInterfaces.Emplace(InInterfaceClass, InInterfacePyType);
			return true;
		}

		if (!PyInterfaceUtil::CanScriptImplementInterface(InInterfaceClass))
		{
			PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Interface '%s' cannot be implemented outside C++"), *InInterfaceClass->GetName()));
			return false;
		}
		if (const UClass* Prohibitor = PyInterfaceUtil::FindInterfaceProhibitor(SuperClass, InInterfaceClass))
		{
			PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("'%s' does not allow its subclasses to implement interface '%s'"), *Prohibitor->GetName(), *InInterfaceClass->GetName()));
			return false;
		}

		// Unreal finds events by name, and an interface the class lists is searched before its parent. An event
		// whose name the parent or another listed interface already uses for a different event would take over
		// calls to that event, so refuse the interface. Names are compared as Unreal names, whatever the events
		// are called in Python.
		for (TFieldIterator<UFunction> FuncIt(InInterfaceClass, EFieldIteratorFlags::IncludeSuper); FuncIt; ++FuncIt)
		{
			const UFunction* InterfaceFunc = *FuncIt;
			if (!InterfaceFunc->HasAnyFunctionFlags(FUNC_BlueprintEvent))
			{
				continue;
			}

			const UClass* OtherOwner = nullptr;
			if (const UFunction* InheritedFunc = SuperClass->FindFunctionByName(InterfaceFunc->GetFName()))
			{
				const UFunction* InheritedDeclaration = PyInterfaceUtil::FindEventDeclaration(SuperClass, InheritedFunc);
				if (InheritedDeclaration != InterfaceFunc)
				{
					OtherOwner = InheritedDeclaration->GetOwnerClass();
				}
			}
			for (const TPair<const UClass*, PyTypeObject*>& DeclaredInterface : DeclaredInterfaces)
			{
				const UFunction* DeclaredFunc = DeclaredInterface.Key->FindFunctionByName(InterfaceFunc->GetFName());
				if (!OtherOwner && DeclaredFunc && DeclaredFunc != InterfaceFunc)
				{
					OtherOwner = DeclaredFunc->GetOwnerClass();
				}
			}

			if (OtherOwner)
			{
				PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Event '%s' of interface '%s' is also declared by '%s'; a class cannot implement both"),
					*InterfaceFunc->GetName(), *InInterfaceClass->GetName(), *OtherOwner->GetName()));
				return false;
			}
		}

		NewClass->Interfaces.Emplace(InInterfaceClass, 0, /*bImplementedByK2*/true);
		NewClass->ClassFlags |= (InInterfaceClass->ClassFlags & CLASS_ScriptInherit); // Same as the Blueprint compiler
		DeclaredInterfaces.Emplace(InInterfaceClass, InInterfacePyType);
		return true;
	}

	/**
	 * Add an empty script function for each native interface event the class doesn't override.
	 *
	 * Calling Execute_ on an event with no override would find the interface's own function and run its
	 * C++ implementation on an object that doesn't implement the interface in C++, which crashes. The empty
	 * function returns the event's default outputs instead, the same as an unimplemented interface event in
	 * a Blueprint.
	 */
	void AddInterfaceEventStubs()
	{
		for (const FImplementedInterface& Interface : NewClass->Interfaces)
		{
			if (!Interface.bImplementedByK2 || !Interface.Class)
			{
				continue;
			}

			for (TFieldIterator<UFunction> FuncIt(Interface.Class, EFieldIteratorFlags::IncludeSuper); FuncIt; ++FuncIt)
			{
				const UFunction* InterfaceFunc = *FuncIt;
				if (!InterfaceFunc->HasAllFunctionFlags(FUNC_BlueprintEvent | FUNC_Native))
				{
					continue;
				}

				const UFunction* ExistingFunc = NewClass->FindFunctionByName(InterfaceFunc->GetFName());
				if (ExistingFunc && ExistingFunc->GetOwnerClass() != InterfaceFunc->GetOwnerClass())
				{
					continue;
				}

				FObjectDuplicationParameters StubDuplicationParams(const_cast<UFunction*>(InterfaceFunc), NewClass);
				StubDuplicationParams.DestName = InterfaceFunc->GetFName();
				StubDuplicationParams.InternalFlagMask &= ~EInternalObjectFlags::Native;
				UFunction* StubFunc = CastChecked<UFunction>(StaticDuplicateObjectEx(StubDuplicationParams));
				StubFunc->FunctionFlags &= ~FUNC_Native;
				StubFunc->SetNativeFunc(nullptr);
				StubFunc->Script.Empty();
				NewClass->AddFunctionToFunctionMap(StubFunc, StubFunc->GetFName());
				StubFunc->Bind();
				StubFunc->StaticLink(true);
			}
		}
	}

	/**
	 * Check for plain methods that have the same name as an event but aren't marked as overriding it. Without
	 * @unreal.ufunction(override=True), Python keeps such a method as an ordinary method that Unreal never
	 * calls, and nothing reports it.
	 *
	 * A method named like an interface event is an error. A method named like a parent class event, with the
	 * same parameters, only logs a warning, because a script may hide a parent event with a method of the same
	 * name on purpose.
	 *
	 * Returns false and sets a Python error if a method is refused.
	 */
	bool ValidatePlainMethods()
	{
		const UClass* SuperClass = NewClass->GetSuperClass();

		PyObject* FieldKey = nullptr;
		PyObject* FieldValue = nullptr;
		Py_ssize_t FieldIndex = 0;
		while (PyDict_Next(PyType->tp_dict, &FieldIndex, &FieldKey, &FieldValue))
		{
			if (!PyFunction_Check(FieldValue))
			{
				continue;
			}

			const FString FieldName = PyUtil::PyObjectToUEString(FieldKey);
			if (FieldName.StartsWith(TEXT("_")))
			{
				continue;
			}

			for (const TArray<TPair<const UClass*, PyTypeObject*>>* ListedInterfaces : { &DeclaredInterfaces, &RelistedInterfaces })
			{
				for (const TPair<const UClass*, PyTypeObject*>& ListedInterface : *ListedInterfaces)
				{
					const FName InterfaceFuncName = FPyWrapperObjectMetaData::ResolveFunctionName(ListedInterface.Value, *FieldName);
					const UFunction* InterfaceFunc = ListedInterface.Key->FindFunctionByName(InterfaceFuncName);
					if (InterfaceFunc && InterfaceFunc->HasAnyFunctionFlags(FUNC_BlueprintEvent))
					{
						PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Method '%s' is named like event '%s' of interface '%s' but does not override it; decorate it with @unreal.ufunction(override=True)"),
							*FieldName, *InterfaceFunc->GetName(), *ListedInterface.Key->GetName()));
						return false;
					}
				}
			}

			// Only warn for events declared in C++. A Python parent's methods are also events, and replacing
			// one with a plain method in a subclass is normal Python. Also only warn when the method takes the
			// event's parameters. A method with different parameters is a helper that happens to share the name.
			const FName SuperFuncName = FPyWrapperObjectMetaData::ResolveFunctionName(PyType->tp_base, *FieldName);
			const UFunction* SuperFunc = SuperClass->FindFunctionByName(SuperFuncName);
			if (SuperFunc && SuperFunc->HasAnyFunctionFlags(FUNC_BlueprintEvent)
				&& !Cast<UPythonGeneratedClass>(PyInterfaceUtil::FindEventDeclaration(SuperClass, SuperFunc)->GetOwnerClass())
				&& PyInterfaceUtil::CouldOverride(FieldValue, SuperFunc))
			{
				UE_LOGF(LogPython, Warning, "%ls: Method '%ls' is named like event '%ls' of '%ls' but does not override it, so Unreal never calls it; decorate it with @unreal.ufunction(override=True)",
					*PyUtil::GetCleanTypename(PyType), *FieldName, *SuperFunc->GetName(), *SuperFunc->GetOwnerClass()->GetName());
			}
		}

		return true;
	}

	~FPythonGeneratedClassBuilder()
	{
		// If NewClass is still set at this point, if means Finalize wasn't called and we should destroy the partially built class
		if (NewClass)
		{
			NewClass->ClearFlags(RF_Public | RF_Standalone);
			NewClass = nullptr;

			Py_BEGIN_ALLOW_THREADS
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			Py_END_ALLOW_THREADS
		}
	}

	UPythonGeneratedClass* Finalize(FPyObjectPtr InPyPostInitFunction)
	{
		// Add the stubs last, after every override has been added (including ones copied when re-parenting),
		// so that only events with no override get one.
		AddInterfaceEventStubs();

		// Set the post-init function
		NewClass->PyPostInitFunction = InPyPostInitFunction;
		if (!NewClass->PyPostInitFunction)
		{
			return nullptr;
		}

		// Replace the definitions with real descriptors
		if (!RegisterDescriptors())
		{
			return nullptr;
		}

		// Generate ToolTip using the Python doc string
		if (PyType->tp_doc)
		{
			static const FName ToolTipKey = "ToolTip";
			NewClass->SetMetaData(ToolTipKey, UTF8_TO_TCHAR(PyType->tp_doc));
		}

		// Let Python know that we've changed its type
		PyType_Modified(PyType);

		// We can no longer fail, so prepare the old class for removal and set the correct name on the new class
		if (OldClass)
		{
			PrepareOldClassForReinstancing();
		}

		const FString CleanPyTypeName = PyUtil::GetCleanTypename(PyType);

		FNameBuilder CleanCDOName;
		CleanCDOName.Append(DEFAULT_OBJECT_PREFIX);
		CleanCDOName.Append(CleanPyTypeName);

		Py_BEGIN_ALLOW_THREADS
		NewClass->ClassRedirector = CreatePythonTypeLegacyRedirector(CleanPyTypeName, FTopLevelAssetPath(NewClass->GetOuter()->GetFName(), *ClassName));
		if (NewClass->ClassRedirector)
		{
			NewClass->ClassRedirector->DestinationObject = NewClass;
		}
		else
		{
			// If the class doesn't have a redirector, then we also need to remove any existing redirector for the CDO (before the real CDO is created below)
			if (UObjectRedirector* ExistingCDORedirector = FindObject<UObjectRedirector>(GetPythonTypeContainer(), *CleanCDOName))
			{
				ExistingCDORedirector->DestinationObject = nullptr;
				ExistingCDORedirector->ClearFlags(RF_Public | RF_Standalone);
				ExistingCDORedirector->Rename(*FString::Printf(TEXT("%s_DELETED"), *CleanCDOName), nullptr, REN_DontCreateRedirectors);
			}
		}
		NewClass->Rename(*ClassName, nullptr, REN_DontCreateRedirectors);

		// Finalize the class
		NewClass->Bind();
		NewClass->StaticLink(true);
		NewClass->AssembleReferenceTokenStream();
		Py_END_ALLOW_THREADS

		// Add the object meta-data to the type
		NewClass->PyMetaData.Class = NewClass;
		FPyWrapperObjectMetaData::SetMetaData(PyType, &NewClass->PyMetaData);

		// Map the Unreal class to the Python type
		NewClass->PyType = FPyTypeObjectPtr::NewReference(PyType);
		FPyWrapperTypeRegistry::Get().RegisterWrappedClassType(NewClass, PyType, false);

		// Ensure the CDO exists and add a redirector for it if needed
		Py_BEGIN_ALLOW_THREADS
		if (UObject* NewClassCDO = NewClass->GetDefaultObject())
		{
			if (NewClass->ClassRedirector)
			{
				// If the class has a redirector, then we also need to redirect the CDO
				NewClass->CDORedirector = NewObject<UObjectRedirector>(GetPythonTypeContainer(), FName(CleanCDOName), RF_Public | RF_Transient);
				NewClass->CDORedirector->DestinationObject = NewClassCDO;
			}
		}
		Py_END_ALLOW_THREADS

		// Re-instance the old class and re-parent any derived classes to this new type
		if (OldClass)
		{
			FPyWrapperTypeReinstancer::Get().AddPendingClass(OldClass, NewClass);
			UPythonGeneratedClass::ReparentDerivedClasses(OldClass, NewClass);
		}	

		if (FBlueprintActionDatabase* ActionDB = FBlueprintActionDatabase::TryGet())
		{
			Py_BEGIN_ALLOW_THREADS
			// Notify Blueprints that there is a new class to add to the action list
			ActionDB->RefreshClassActions(NewClass);

			if (OldClass)
			{
				ActionDB->RefreshClassActions(OldClass);
			}
			Py_END_ALLOW_THREADS
		}

		// Null the NewClass pointer so the destructor doesn't kill it
		UPythonGeneratedClass* FinalizedClass = NewClass;
		NewClass = nullptr;
		return FinalizedClass;
	}

	bool CreatePropertyFromDefinition(const FString& InFieldName, FPyFPropertyDef* InPyPropDef)
	{
		UClass* SuperClass = NewClass->GetSuperClass();

		// Resolve the property name to match any previously exported properties from the parent type
		const FName PropName = FPyWrapperObjectMetaData::ResolvePropertyName(PyType->tp_base, *InFieldName);
		if (SuperClass->FindPropertyByName(PropName))
		{
			PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Property '%s' (%s) cannot override a property from the base type"), *InFieldName, *PyUtil::GetFriendlyTypename(InPyPropDef->PropType)));
			return false;
		}

		// Create the property from its definition
		FProperty* Prop = PyUtil::CreateProperty(InPyPropDef->PropType, 1, NewClass, PropName);
		if (!Prop)
		{
			PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Failed to create property for '%s' (%s)"), *InFieldName, *PyUtil::GetFriendlyTypename(InPyPropDef->PropType)));
			return false;
		}
		Prop->PropertyFlags |= (CPF_Edit | CPF_BlueprintVisible);
		FPyFPropertyDef::ApplyMetaData(InPyPropDef, Prop);
		NewClass->AddCppProperty(Prop);

		// Resolve any getter/setter function names
		const FName GetterFuncName = FPyWrapperObjectMetaData::ResolveFunctionName(PyType->tp_base, *InPyPropDef->GetterFuncName);
		const FName SetterFuncName = FPyWrapperObjectMetaData::ResolveFunctionName(PyType->tp_base, *InPyPropDef->SetterFuncName);
		if (!GetterFuncName.IsNone())
		{
			Prop->SetMetaData(PyGenUtil::BlueprintGetterMetaDataKey, *GetterFuncName.ToString());
		}
		if (!SetterFuncName.IsNone())
		{
			Prop->SetMetaData(PyGenUtil::BlueprintSetterMetaDataKey, *SetterFuncName.ToString());
		}

		// Build the definition data for the new property accessor
		PyGenUtil::FPropertyDef& PropDef = *NewClass->PropertyDefs.Add_GetRef(MakeShared<PyGenUtil::FPropertyDef>());
		PropDef.GeneratedWrappedGetSet.GetSetName = PyGenUtil::TCHARToUTF8Buffer(*InFieldName);
		PropDef.GeneratedWrappedGetSet.GetSetDoc = PyGenUtil::TCHARToUTF8Buffer(*FString::Printf(TEXT("type: %s\n%s"), *PyGenUtil::GetPropertyPythonType(Prop), *PyGenUtil::GetFieldTooltip(Prop)));
		PropDef.GeneratedWrappedGetSet.Prop.SetProperty(Prop);
		PropDef.GeneratedWrappedGetSet.GetFunc.SetFunction(NewClass->FindFunctionByName(GetterFuncName));
		PropDef.GeneratedWrappedGetSet.SetFunc.SetFunction(NewClass->FindFunctionByName(SetterFuncName));
		PropDef.GeneratedWrappedGetSet.GetCallback = (getter)&FPyWrapperObject::Getter_Impl;
		PropDef.GeneratedWrappedGetSet.SetCallback = (setter)&FPyWrapperObject::Setter_Impl;
		PropDef.GeneratedWrappedGetSet.ToPython(PropDef.PyGetSet);

		// If this property has a getter or setter, also make an internal version with the get/set function cleared so that Python can read/write the internal property value
		if (PropDef.GeneratedWrappedGetSet.GetFunc.Func || PropDef.GeneratedWrappedGetSet.SetFunc.Func)
		{
			PyGenUtil::FPropertyDef& InternalPropDef = *NewClass->PropertyDefs.Add_GetRef(MakeShared<PyGenUtil::FPropertyDef>());
			InternalPropDef.GeneratedWrappedGetSet.GetSetName = PyGenUtil::TCHARToUTF8Buffer(*FString::Printf(TEXT("_%s"), *InFieldName));
			InternalPropDef.GeneratedWrappedGetSet.GetSetDoc = PropDef.GeneratedWrappedGetSet.GetSetDoc;
			InternalPropDef.GeneratedWrappedGetSet.Prop.SetProperty(Prop);
			InternalPropDef.GeneratedWrappedGetSet.GetCallback = (getter)&FPyWrapperObject::Getter_Impl;
			InternalPropDef.GeneratedWrappedGetSet.SetCallback = (setter)&FPyWrapperObject::Setter_Impl;
			InternalPropDef.GeneratedWrappedGetSet.ToPython(InternalPropDef.PyGetSet);
		}

		return true;
	}

	// Also checks the non-None side of an Optional (T, None) tuple, since PyUtil::CalculatePropertyDef resolves through both wrappers.
	static FPyFPropertyDef* FindPropertyDefMetaData(PyObject* InTypeObj)
	{
		if (PyObject_TypeCheck(InTypeObj, &PyFPropertyDefType))
		{
			return (FPyFPropertyDef*)InTypeObj;
		}
		if (PyObject* PyValueObj = nullptr;
			PyUtil::IsOptionalPropertyDef(InTypeObj, &PyValueObj))
		{
			return FindPropertyDefMetaData(PyValueObj);
		}
		return nullptr;
	}

	// Mirrors CreatePropertyFromDefinition's FPyFPropertyDef handling, but for a function param/return value.
	FProperty* CreateFunctionArgProperty(PyObject* InTypeObj, FFieldVariant InOuter, const FName InName)
	{
		FProperty* Prop = PyUtil::CreateProperty(InTypeObj, 1, InOuter, InName);
		if (Prop)
		{
			if (FPyFPropertyDef* PyPropDef = FindPropertyDefMetaData(InTypeObj))
			{
				FPyFPropertyDef::ApplyMetaData(PyPropDef, Prop);
			}
		}
		return Prop;
	}

	bool CreateFunctionFromDefinition(const FString& InFieldName, FPyUFunctionDef* InPyFuncDef)
	{
		UClass* SuperClass = NewClass->GetSuperClass();

		// Validate the function definition makes sense
		if (EnumHasAllFlags(InPyFuncDef->FuncFlags, EPyUFunctionDefFlags::Override))
		{
			if (EnumHasAnyFlags(InPyFuncDef->FuncFlags, EPyUFunctionDefFlags::Static | EPyUFunctionDefFlags::Getter | EPyUFunctionDefFlags::Setter))
			{
				PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Method '%s' specified as 'override' cannot also specify 'static', 'getter', or 'setter'"), *InFieldName));
				return false;
			}
			if (InPyFuncDef->FuncRetType != Py_None || InPyFuncDef->FuncParamTypes != Py_None)
			{
				PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Method '%s' specified as 'override' cannot also specify 'ret' or 'params'"), *InFieldName));
				return false;
			}
		}
		if (EnumHasAllFlags(InPyFuncDef->FuncFlags, EPyUFunctionDefFlags::Static) && EnumHasAnyFlags(InPyFuncDef->FuncFlags, EPyUFunctionDefFlags::Getter | EPyUFunctionDefFlags::Setter))
		{
			PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Method '%s' specified as 'static' cannot also specify 'getter' or 'setter'"), *InFieldName));
			return false;
		}
		if (EnumHasAllFlags(InPyFuncDef->FuncFlags, EPyUFunctionDefFlags::Getter))
		{
			if (EnumHasAnyFlags(InPyFuncDef->FuncFlags, EPyUFunctionDefFlags::Setter))
			{
				PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Method '%s' specified as 'getter' cannot also specify 'setter'"), *InFieldName));
				return false;
			}
			if (EnumHasAnyFlags(InPyFuncDef->FuncFlags, EPyUFunctionDefFlags::Impure))
			{
				PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Method '%s' specified as 'getter' must also specify 'pure=True'"), *InFieldName));
				return false;
			}
		}

		// Resolve the function name to match any previously exported functions from the parent type
		FName FuncName = FPyWrapperObjectMetaData::ResolveFunctionName(PyType->tp_base, *InFieldName);
		const UFunction* SuperFunc = SuperClass->FindFunctionByName(FuncName);

		// Then look for an event with this name on each implemented interface. If two different declarations
		// share the name, refuse the method: Unreal finds events by name, so one override would answer for both.
		for (const TPair<const UClass*, PyTypeObject*>& DeclaredInterface : DeclaredInterfaces)
		{
			const UClass* InterfaceClass = DeclaredInterface.Key;
			const FName InterfaceFuncName = FPyWrapperObjectMetaData::ResolveFunctionName(DeclaredInterface.Value, *InFieldName);
			if (const UFunction* InterfaceFunc = InterfaceClass->FindFunctionByName(InterfaceFuncName))
			{
				// Finding the same event twice, for example through a child interface and its parent, is fine.
				if (SuperFunc && PyInterfaceUtil::FindEventDeclaration(SuperClass, SuperFunc) != InterfaceFunc
					&& SuperFunc != InterfaceFunc)
				{
					PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Method '%s' is declared by both '%s' and '%s'; a class cannot implement both"),
						*InFieldName, *SuperFunc->GetOwnerClass()->GetName(), *InterfaceClass->GetName()));
					return false;
				}
				SuperFunc = InterfaceFunc;
				FuncName = InterfaceFuncName;
			}
		}

		// If nothing matched, look through the interfaces the parent classes implement. These aren't in
		// DeclaredInterfaces, so their events' Python names are resolved here, to the parent's override or to
		// the interface's declaration.
		for (const UClass* Class = SuperClass; Class && !SuperFunc; Class = Class->GetSuperClass())
		{
			for (const FImplementedInterface& Interface : Class->Interfaces)
			{
				PyTypeObject* InterfacePyType = Interface.Class ? FPyWrapperTypeRegistry::Get().GetWrappedClassType(Interface.Class) : nullptr;
				if (!InterfacePyType)
				{
					continue;
				}

				const FName InterfaceFuncName = FPyWrapperObjectMetaData::ResolveFunctionName(InterfacePyType, *InFieldName);
				if (const UFunction* InheritedFunc = SuperClass->FindFunctionByName(InterfaceFuncName))
				{
					SuperFunc = InheritedFunc;
					FuncName = InterfaceFuncName;
					break;
				}
			}
		}
		if (SuperFunc && !EnumHasAllFlags(InPyFuncDef->FuncFlags, EPyUFunctionDefFlags::Override))
		{
			PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Method '%s' cannot override a method from the base type (did you forget to specify 'override=True'?)"), *InFieldName));
			return false;
		}
		if (EnumHasAllFlags(InPyFuncDef->FuncFlags, EPyUFunctionDefFlags::Override))
		{
			if (!SuperFunc)
			{
				PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Method '%s' was set to 'override', but no method was found to override"), *InFieldName));
				return false;
			}
			if (!SuperFunc->HasAnyFunctionFlags(FUNC_BlueprintEvent))
			{
				PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Method '%s' was set to 'override', but the method found to override was not a blueprint event"), *InFieldName));
				return false;
			}
		}

		// Inspect the argument names and defaults from the Python function
		TArray<FString> FuncArgNames;
		TArray<FPyObjectPtr> FuncArgDefaults;
		if (!PyUtil::InspectFunctionArgs(InPyFuncDef->Func, FuncArgNames, &FuncArgDefaults))
		{
			PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Failed to inspect the arguments for '%s'"), *InFieldName));
			return false;
		}

		// Create the function, either from the definition, or from the super-function found to override
		NewClass->AddNativeFunction(*FuncName.ToString(), &UPythonGeneratedClass::CallPythonFunction); // Need to do this before the call to DuplicateObject in the case that the super-function already has FUNC_Native
		UFunction* Func = nullptr;
		if (SuperFunc)
		{
			FObjectDuplicationParameters FuncDuplicationParams(const_cast<UFunction*>(SuperFunc), NewClass);
			FuncDuplicationParams.DestName = FuncName;
			FuncDuplicationParams.InternalFlagMask &= ~EInternalObjectFlags::Native;
			Func = CastChecked<UFunction>(StaticDuplicateObjectEx(FuncDuplicationParams));

			// The function runs natively through CallPythonFunction, which reads its parameters from the frame
			// only when the function has no script. A Blueprint super-function, such as a Blueprint Interface
			// event, carries script bytecode that must not be copied.
			Func->Script.Empty();
		}
		else
		{
			Func = NewObject<UFunction>(NewClass, FuncName);
		}
		if (!SuperFunc)
		{
			Func->FunctionFlags |= FUNC_Public;
			// The function is not in the linked list of class fields, insert it so that field iterators & funcs work
			Func->Next = NewClass->Children;
			NewClass->Children = Func;
		}
		if (EnumHasAllFlags(InPyFuncDef->FuncFlags, EPyUFunctionDefFlags::Static))
		{
			Func->FunctionFlags |= FUNC_Static;
		}
		if (EnumHasAllFlags(InPyFuncDef->FuncFlags, EPyUFunctionDefFlags::Pure))
		{
			Func->FunctionFlags |= FUNC_BlueprintPure;
		}
		if (EnumHasAllFlags(InPyFuncDef->FuncFlags, EPyUFunctionDefFlags::Impure))
		{
			Func->FunctionFlags &= ~FUNC_BlueprintPure;
		}
		if (EnumHasAllFlags(InPyFuncDef->FuncFlags, EPyUFunctionDefFlags::Getter))
		{
			Func->SetMetaData(PyGenUtil::BlueprintGetterMetaDataKey, TEXT(""));
		}
		if (EnumHasAllFlags(InPyFuncDef->FuncFlags, EPyUFunctionDefFlags::Setter))
		{
			Func->SetMetaData(PyGenUtil::BlueprintSetterMetaDataKey, TEXT(""));
		}
		Func->FunctionFlags |= (FUNC_Native | FUNC_Event | FUNC_BlueprintEvent | FUNC_BlueprintCallable);
		FPyUFunctionDef::ApplyMetaData(InPyFuncDef, Func);
		NewClass->AddFunctionToFunctionMap(Func, Func->GetFName());
		if (!Func->HasAnyFunctionFlags(FUNC_Static))
		{
			// Check for a malformed function rather than assert in the remove
			if (FuncArgNames.Num() > 0 && FuncArgDefaults.Num() > 0)
			{
				// Strip the zero'th 'self' argument when processing a non-static function
				FuncArgNames.RemoveAt(0, EAllowShrinking::No);
				FuncArgDefaults.RemoveAt(0, EAllowShrinking::No);
			}
			else
			{
				PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Incorrect number of arguments specified for '%s' (missing self?)"), *InFieldName));
				return false;
			}
		}
		// Build the arguments struct if not overriding a function
		if (!SuperFunc)
		{
			// Make sure the number of function arguments matches the number of argument types specified
			const int32 NumArgTypes = (InPyFuncDef->FuncParamTypes && InPyFuncDef->FuncParamTypes != Py_None) ? PySequence_Size(InPyFuncDef->FuncParamTypes) : 0;
			if (NumArgTypes != FuncArgNames.Num())
			{
				PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Incorrect number of arguments specified for '%s' (expected %d, got %d)"), *InFieldName, NumArgTypes, FuncArgNames.Num()));
				return false;
			}

			// Adding properties to a function inserts them into a linked list, so we add the return and output values first so that they appear at the end
			if (InPyFuncDef->FuncRetType && InPyFuncDef->FuncRetType != Py_None)
			{
				// A def can't wrap the whole packed-return tuple: there's no single property to attach
				// its meta-data to, since each tuple element becomes its own output property below.
				if (PyObject_TypeCheck(InPyFuncDef->FuncRetType, &PyFPropertyDefType))
				{
					PyObject* RetPropType = ((FPyFPropertyDef*)InPyFuncDef->FuncRetType)->PropType;
					if (RetPropType && PyTuple_Check(RetPropType) && !PyUtil::IsOptionalPropertyDef(RetPropType))
					{
						PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Cannot apply meta-data to a packed return tuple for function '%s'; wrap each element instead, eg) ret=(uproperty(int, meta=...), str)"), *InFieldName));
						return false;
					}
				}

				// If we have a tuple, then we actually want to return a bool but add every type within the tuple as output parameters
				const bool bIsPackedReturn = PyTuple_Check(InPyFuncDef->FuncRetType) && !PyUtil::IsOptionalPropertyDef(InPyFuncDef->FuncRetType);

				PyObject* RetType = bIsPackedReturn ? (PyObject*)&PyBool_Type : InPyFuncDef->FuncRetType;
				FProperty* RetProp = CreateFunctionArgProperty(RetType, Func, TEXT("ReturnValue"));
				if (!RetProp)
				{
					PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Failed to create return property (%s) for function '%s'"), *PyUtil::GetFriendlyTypename(RetType), *InFieldName));
					return false;
				}
				RetProp->PropertyFlags |= (CPF_Parm | CPF_OutParm | CPF_ReturnParm);
				Func->AddCppProperty(RetProp);

				if (bIsPackedReturn)
				{
					// Adding properties to a function inserts them into a linked list, so we loop backwards to get the order right
					const int32 NumOutArgs = PyTuple_Size(InPyFuncDef->FuncRetType);
					for (int32 ArgIndex = NumOutArgs - 1; ArgIndex >= 0; --ArgIndex)
					{
						FPyObjectPtr ArgTypeObj = FPyObjectPtr::StealReference(PySequence_GetItem(InPyFuncDef->FuncRetType, ArgIndex));
						FProperty* ArgProp = CreateFunctionArgProperty(ArgTypeObj, Func, *FString::Printf(TEXT("OutValue%d"), ArgIndex));
						if (!ArgProp)
						{
							PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Failed to create output property (%s) for function '%s' at index %d"), *PyUtil::GetFriendlyTypename(ArgTypeObj), *InFieldName, ArgIndex));
							return false;
						}
						ArgProp->PropertyFlags |= (CPF_Parm | CPF_OutParm);
						Func->AddCppProperty(ArgProp);
						Func->FunctionFlags |= FUNC_HasOutParms;
					}
				}
			}

			// Adding properties to a function inserts them into a linked list, so we loop backwards to get the order right
			for (int32 ArgIndex = FuncArgNames.Num() - 1; ArgIndex >= 0; --ArgIndex)
			{
				FPyObjectPtr ArgTypeObj = FPyObjectPtr::StealReference(PySequence_GetItem(InPyFuncDef->FuncParamTypes, ArgIndex));
				FProperty* ArgProp = CreateFunctionArgProperty(ArgTypeObj, Func, *FuncArgNames[ArgIndex]);
				if (!ArgProp)
				{
					PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Failed to create property (%s) for function '%s' argument '%s'"), *PyUtil::GetFriendlyTypename(ArgTypeObj), *InFieldName, *FuncArgNames[ArgIndex]));
					return false;
				}
				ArgProp->PropertyFlags |= CPF_Parm;
				Func->AddCppProperty(ArgProp);
			}
		}
		// Apply the defaults to the function arguments and build the Python method params
		PyGenUtil::FGeneratedWrappedFunction GeneratedWrappedFunction;
		GeneratedWrappedFunction.SetFunction(Func);
		// SetFunction doesn't always use the correct names or defaults for generated classes
		for (int32 InputArgIndex = 0; InputArgIndex < GeneratedWrappedFunction.InputParams.Num(); ++InputArgIndex)
		{
			PyGenUtil::FGeneratedWrappedMethodParameter& GeneratedWrappedMethodParam = GeneratedWrappedFunction.InputParams[InputArgIndex];
			const FProperty* Param = GeneratedWrappedMethodParam.ParamProp;

			const FName DefaultValueMetaDataKey = *FString::Printf(TEXT("CPP_Default_%s"), *Param->GetName());

			TOptional<FString> ResolvedDefaultValue;
			if (FuncArgDefaults.IsValidIndex(InputArgIndex) && FuncArgDefaults[InputArgIndex])
			{
				// Convert the default value to the given property...
				PyUtil::FPropValueOnScope DefaultValue(PyUtil::FConstPropOnScope::ExternalReference(Param));
				if (!DefaultValue.IsValid() || !DefaultValue.SetValue(FuncArgDefaults[InputArgIndex], *PyUtil::GetErrorContext(PyType)))
				{
					PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Failed to convert default value for function '%s' argument '%s' (%s)"), *InFieldName, *FuncArgNames[InputArgIndex], *Param->GetClass()->GetName()));
					return false;
				}

				// ... and export it as meta-data
				FString ExportedDefaultValue;
				if (!DefaultValue.GetProp()->ExportText_Direct(ExportedDefaultValue, DefaultValue.GetValue(), DefaultValue.GetValue(), nullptr, PPF_None))
				{
					PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Failed to export default value for function '%s' argument '%s' (%s)"), *InFieldName, *FuncArgNames[InputArgIndex], *Param->GetClass()->GetName()));
					return false;
				}

				ResolvedDefaultValue = ExportedDefaultValue;
			}
			if (!ResolvedDefaultValue.IsSet() && SuperFunc && SuperFunc->HasAnyFunctionFlags(FUNC_HasDefaults))
			{
				if (SuperFunc->HasMetaData(DefaultValueMetaDataKey))
				{
					ResolvedDefaultValue = SuperFunc->GetMetaData(DefaultValueMetaDataKey);
				}
			}
			if (ResolvedDefaultValue.IsSet())
			{
				Func->SetMetaData(DefaultValueMetaDataKey, *ResolvedDefaultValue.GetValue());
				Func->FunctionFlags |= FUNC_HasDefaults;
			}

			GeneratedWrappedMethodParam.ParamName = PyGenUtil::TCHARToUTF8Buffer(FuncArgNames.IsValidIndex(InputArgIndex) ? *FuncArgNames[InputArgIndex] : *Param->GetName());
			GeneratedWrappedMethodParam.ParamDefaultValue = MoveTemp(ResolvedDefaultValue);
		}
		Func->Bind();
		Func->StaticLink(true);

		if (GeneratedWrappedFunction.InputParams.Num() != FuncArgNames.Num())
		{
			PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Incorrect number of arguments specified for '%s' (expected %d, got %d)"), *InFieldName, GeneratedWrappedFunction.InputParams.Num(), FuncArgNames.Num()));
			return false;
		}

		// Apply the doc string as the function tooltip
		{
			static const FName ToolTipKey = TEXT("ToolTip");

			const FString DocString = PyUtil::GetDocString(InPyFuncDef->Func);
			if (!DocString.IsEmpty())
			{
				Func->SetMetaData(ToolTipKey, *DocString);
			}
		}

		// Build the definition data for the new method
		PyGenUtil::FFunctionDef& FuncDef = *NewClass->FunctionDefs.Add_GetRef(MakeShared<PyGenUtil::FFunctionDef>());
		FuncDef.GeneratedWrappedMethod.MethodName = PyGenUtil::TCHARToUTF8Buffer(*InFieldName);
		FuncDef.GeneratedWrappedMethod.MethodDoc = PyGenUtil::TCHARToUTF8Buffer(*PyGenUtil::GetFieldTooltip(Func));
		FuncDef.GeneratedWrappedMethod.MethodFunc = MoveTemp(GeneratedWrappedFunction);
		FuncDef.GeneratedWrappedMethod.MethodFlags = FuncArgNames.Num() > 0 ? METH_VARARGS | METH_KEYWORDS : METH_NOARGS;
		if (Func->HasAnyFunctionFlags(FUNC_Static))
		{
			FuncDef.GeneratedWrappedMethod.MethodFlags |= METH_CLASS;
			FuncDef.GeneratedWrappedMethod.MethodCallback = FuncArgNames.Num() > 0 ? PyCFunctionWithClosureCast(&FPyWrapperObject::CallClassMethodWithArgs_Impl) : PyCFunctionWithClosureCast(&FPyWrapperObject::CallClassMethodNoArgs_Impl);
		}
		else
		{
			FuncDef.GeneratedWrappedMethod.MethodCallback = FuncArgNames.Num() > 0 ? PyCFunctionWithClosureCast(&FPyWrapperObject::CallMethodWithArgs_Impl) : PyCFunctionWithClosureCast(&FPyWrapperObject::CallMethodNoArgs_Impl);
		}
		FuncDef.GeneratedWrappedMethod.ToPython(FuncDef.PyMethod);
		FuncDef.PyFunction = FPyObjectPtr::NewReference(InPyFuncDef->Func);
		FuncDef.bIsHidden = EnumHasAnyFlags(InPyFuncDef->FuncFlags, EPyUFunctionDefFlags::Getter | EPyUFunctionDefFlags::Setter);

		return true;
	}

	bool CopyPropertiesFromOldClass()
	{
		check(OldClass);

		NewClass->PropertyDefs.Reserve(OldClass->PropertyDefs.Num());
		for (const TSharedPtr<PyGenUtil::FPropertyDef>& OldPropDef : OldClass->PropertyDefs)
		{
			const FProperty* OldProp = OldPropDef->GeneratedWrappedGetSet.Prop.Prop;
			const UFunction* OldGetter = OldPropDef->GeneratedWrappedGetSet.GetFunc.Func;
			const UFunction* OldSetter = OldPropDef->GeneratedWrappedGetSet.SetFunc.Func;

			FProperty* Prop = CastFieldChecked<FProperty>(FField::Duplicate(OldProp, NewClass, OldProp->GetFName()));
			if (!Prop)
			{
				PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Failed to duplicate property for '%s'"), UTF8_TO_TCHAR(OldPropDef->PyGetSet.name)));
				return false;
			}

			FField::CopyMetaData(OldProp, Prop);
			NewClass->AddCppProperty(Prop);

			PyGenUtil::FPropertyDef& PropDef = *NewClass->PropertyDefs.Add_GetRef(MakeShared<PyGenUtil::FPropertyDef>());
			PropDef.GeneratedWrappedGetSet = OldPropDef->GeneratedWrappedGetSet;
			PropDef.GeneratedWrappedGetSet.Prop.SetProperty(Prop);
			if (OldGetter)
			{
				PropDef.GeneratedWrappedGetSet.GetFunc.SetFunction(NewClass->FindFunctionByName(OldGetter->GetFName()));
			}
			if (OldSetter)
			{
				PropDef.GeneratedWrappedGetSet.SetFunc.SetFunction(NewClass->FindFunctionByName(OldSetter->GetFName()));
			}
			PropDef.GeneratedWrappedGetSet.ToPython(PropDef.PyGetSet);
		}

		return true;
	}

	bool CopyFunctionsFromOldClass()
	{
		check(OldClass);

		NewClass->FunctionDefs.Reserve(OldClass->FunctionDefs.Num());
		for (const TSharedPtr<PyGenUtil::FFunctionDef>& OldFuncDef : OldClass->FunctionDefs)
		{
			const UFunction* OldFunc = OldFuncDef->GeneratedWrappedMethod.MethodFunc.Func;

			NewClass->AddNativeFunction(*OldFunc->GetName(), &UPythonGeneratedClass::CallPythonFunction);
			UFunction* Func = DuplicateObject<UFunction>(OldFunc, NewClass, OldFunc->GetFName());
			if (!Func)
			{
				PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Failed to duplicate function for '%s'"), UTF8_TO_TCHAR(OldFuncDef->PyMethod.MethodName)));
				return false;
			}

			FMetaData::CopyMetadata((UFunction*)OldFunc, Func);
			NewClass->AddFunctionToFunctionMap(Func, Func->GetFName());

			Func->Bind();
			Func->StaticLink(true);

			PyGenUtil::FFunctionDef& FuncDef = *NewClass->FunctionDefs.Add_GetRef(MakeShared<PyGenUtil::FFunctionDef>());
			FuncDef.GeneratedWrappedMethod = OldFuncDef->GeneratedWrappedMethod;
			FuncDef.GeneratedWrappedMethod.MethodFunc.SetFunction(Func);
			FuncDef.PyFunction = OldFuncDef->PyFunction;
			FuncDef.bIsHidden = OldFuncDef->bIsHidden;
			FuncDef.GeneratedWrappedMethod.ToPython(FuncDef.PyMethod);
		}

		return true;
	}

private:
	bool RegisterDescriptors()
	{
		for (const TSharedPtr<PyGenUtil::FPropertyDef>& PropDef : NewClass->PropertyDefs)
		{
			FPyObjectPtr GetSetDesc = FPyObjectPtr::StealReference(PyDescr_NewGetSet(PyType, &PropDef->PyGetSet));
			if (!GetSetDesc)
			{
				PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Failed to create descriptor for '%s'"), UTF8_TO_TCHAR(PropDef->PyGetSet.name)));
				return false;
			}
			if (PyDict_SetItemString(PyType->tp_dict, PropDef->PyGetSet.name, GetSetDesc) != 0)
			{
				PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Failed to assign descriptor for '%s'"), UTF8_TO_TCHAR(PropDef->PyGetSet.name)));
				return false;
			}
		}

		for (const TSharedPtr<PyGenUtil::FFunctionDef>& FuncDef : NewClass->FunctionDefs)
		{
			if (FuncDef->bIsHidden)
			{
				PyDict_DelItemString(PyType->tp_dict, FuncDef->PyMethod.MethodName);
			}
			else
			{
				FPyObjectPtr MethodDesc = FPyObjectPtr::StealReference(FPyMethodWithClosureDef::NewMethodDescriptor(PyType, &FuncDef->PyMethod));
				if (!MethodDesc)
				{
					PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Failed to create descriptor for '%s'"), UTF8_TO_TCHAR(FuncDef->PyMethod.MethodName)));
					return false;
				}
				if (PyDict_SetItemString(PyType->tp_dict, FuncDef->PyMethod.MethodName, MethodDesc) != 0)
				{
					PyUtil::SetPythonError(PyExc_Exception, PyType, *FString::Printf(TEXT("Failed to assign descriptor for '%s'"), UTF8_TO_TCHAR(FuncDef->PyMethod.MethodName)));
					return false;
				}
			}
		}

		return true;
	}

	void PrepareOldClassForReinstancing()
	{
		check(OldClass);

		const FString OldClassName = MakeUniqueObjectName(OldClass->GetOuter(), OldClass->GetClass(), *FString::Printf(TEXT("%s_REINST"), *OldClass->GetName())).ToString();
		OldClass->ClassFlags |= CLASS_NewerVersionExists;
		OldClass->SetFlags(RF_NewerVersionExists);
		OldClass->ClearFlags(RF_Public | RF_Standalone);
		OldClass->Rename(*OldClassName, nullptr, REN_DontCreateRedirectors);
		OldClass->UnregisterGeneratedType();
	}

	FString ClassName;
	PyTypeObject* PyType;

	/** Each interface added by AddImplementedInterface, with the Python type that names its methods. */
	TArray<TPair<const UClass*, PyTypeObject*>> DeclaredInterfaces;

	/** Each interface listed as a base that the parent already implements, with the Python type that names its methods. */
	TArray<TPair<const UClass*, PyTypeObject*>> RelistedInterfaces;
	UPythonGeneratedClass* OldClass;
	UPythonGeneratedClass* NewClass;
};

void UPythonGeneratedClass::AddReferencedObjects(UObject* InThis, FReferenceCollector& Collector)
{
	Super::AddReferencedObjects(InThis, Collector);

	UPythonGeneratedClass* This = CastChecked<UPythonGeneratedClass>(InThis);
	Collector.AddReferencedObject(This->ClassRedirector, This);
	Collector.AddReferencedObject(This->CDORedirector, This);
}

void UPythonGeneratedClass::PostRename(UObject* OldOuter, const FName OldName)
{
	Super::PostRename(OldOuter, OldName);

	if (PyType)
	{
		FPyWrapperTypeRegistry::Get().UnregisterWrappedClassType(FSoftObjectPath::ConstructFromAssetPath(FTopLevelAssetPath(OldOuter->GetFName(), OldName)), PyType, false);
		FPyWrapperTypeRegistry::Get().RegisterWrappedClassType(this, PyType, false);
	}
}

void UPythonGeneratedClass::PostInitInstance(UObject* InObj, FObjectInstancingGraph* InstanceGraph)
{
	Super::PostInitInstance(InObj, InstanceGraph);

	// Execute Python code within this block
	{
		FPyScopedGIL GIL;

		if (PyPostInitFunction)
		{
			TGuardValue<bool> IsRunningUserScriptGuard(UE::Python::Private::GIsRunningUserScript, true);

			FPyObjectPtr PySelf = FPyObjectPtr::StealReference((PyObject*)FPyWrapperObjectFactory::Get().CreateInstance(InObj));
			if (PySelf && ensureAlwaysMsgf(PySelf->ob_type == PyType, TEXT("Object '%s' (class: %s) had an unexpected PyType when calling PostInitInstance! Self is '%s' but we expected '%s'"), *InObj->GetPathName(), *GetPathName(), *PyUtil::GetFriendlyTypename(PySelf), *PyUtil::GetFriendlyTypename(PyType)))
			{
				FPyObjectPtr PyArgs = FPyObjectPtr::StealReference(PyTuple_New(1));
				PyTuple_SetItem(PyArgs, 0, PySelf.Release()); // SetItem steals the reference

				FPyObjectPtr Result = FPyObjectPtr::StealReference(PyObject_CallObject(PyPostInitFunction, PyArgs));
				if (!Result)
				{
					PyUtil::ReThrowPythonError();
				}
			}
		}
	}
}

void UPythonGeneratedClass::BeginDestroy()
{
	ReleasePythonResources();
	Super::BeginDestroy();
}

void UPythonGeneratedClass::ReleasePythonResources()
{
	TArray<UE::Python::Private::FRetiredPythonGeneratedClassPropertyDef> RetiredPropertyDefs;

	// This may be called after Python has already shut down
	if (Py_IsInitialized())
	{
		FPyScopedGIL GIL;
		UnregisterGeneratedType();
		FPyWrapperObjectMetaData::SetMetaData(PyType.Get(), nullptr);

		// Weak, a strong reference would keep the class from ever being collected
		for (const TSharedPtr<PyGenUtil::FPropertyDef>& PropertyDef : PropertyDefs)
		{
			// If PyType is null it means that it failed to finalize, so return null to keep it alive to be safe
			PyObject* OwnerPyTypeWeakRef = nullptr;
			if (PyType)
			{
				OwnerPyTypeWeakRef = PyWeakref_NewRef((PyObject*)PyType.Get(), nullptr);

				// A failure is handled here by keeping the property, so clear its error before it leaks into the next Python call
				if (!OwnerPyTypeWeakRef)
				{
					PyErr_Clear();
				}
			}
			RetiredPropertyDefs.Add({ PropertyDef, OwnerPyTypeWeakRef });
		}

		PyType.Reset();
		PyPostInitFunction.Reset();
		for (const TSharedPtr<PyGenUtil::FFunctionDef>& FunctionDef : FunctionDefs)
		{
			FunctionDef->PyFunction.Reset();
		}
	}
	else
	{
		// Release ownership if Python has been shut down to avoid attempting to delete the objects (which are already dead)
		PyType.Release();
		PyPostInitFunction.Release();
		for (const TSharedPtr<PyGenUtil::FFunctionDef>& FunctionDef : FunctionDefs)
		{
			FunctionDef->PyFunction.Release();
		}
	}

	// Retired, not destroyed, held methods point into these, and the nulls make them raise
	for (const TSharedPtr<PyGenUtil::FPropertyDef>& PropertyDef : PropertyDefs)
	{
		PropertyDef->GeneratedWrappedGetSet.Prop.Prop = nullptr;
		PropertyDef->GeneratedWrappedGetSet.GetFunc.Func = nullptr;
		PropertyDef->GeneratedWrappedGetSet.SetFunc.Func = nullptr;
	}
	for (const TSharedPtr<PyGenUtil::FFunctionDef>& FunctionDef : FunctionDefs)
	{
		FunctionDef->GeneratedWrappedMethod.MethodFunc.Func = nullptr;
	}
	UE::Python::Private::GRetiredPythonGeneratedClassPropertyDefs.Append(MoveTemp(RetiredPropertyDefs));
	UE::Python::Private::GRetiredPythonGeneratedClassFunctionDefs.Append(MoveTemp(FunctionDefs));

	PropertyDefs.Reset();
	FunctionDefs.Reset();
	PyMetaData = FPyWrapperObjectMetaData();
}

void UPythonGeneratedClass::UnregisterGeneratedType()
{
	if (PyType)
	{
		FPyWrapperTypeRegistry::Get().UnregisterWrappedClassType(this, PyType, false);
	}
}

bool UPythonGeneratedClass::IsFunctionImplementedInScript(FName InFunctionName) const
{
	UFunction* Function = FindFunctionByName(InFunctionName);
	return Function && Function->GetOuter() && Function->GetOuter()->IsA(UPythonGeneratedClass::StaticClass());
}

UPythonGeneratedClass* UPythonGeneratedClass::GenerateClass(PyTypeObject* InPyType)
{
	// Get the correct super class from the parent type in Python
	UClass* SuperClass = FPyWrapperObjectMetaData::GetClass(InPyType->tp_base);
	if (!SuperClass)
	{
		PyUtil::SetPythonError(PyExc_Exception, InPyType, TEXT("No super class could be found for this Python type"));
		return nullptr;
	}

	// The first base must be a class, not an interface. Python uses the first base's memory layout for the type.
	if (SuperClass->HasAnyClassFlags(CLASS_Interface))
	{
		PyUtil::SetPythonError(PyExc_Exception, InPyType, TEXT("The first base of this Python type is an interface; list a class first and interfaces after it"));
		return nullptr;
	}

	// Builder used to generate the class
	FPythonGeneratedClassBuilder PythonClassBuilder(SuperClass, InPyType);

	if (!PythonClassBuilder.AddImplementedInterfacesFromBases(FPythonGeneratedClassBuilder::ERefusedInterface::Fail))
	{
		return nullptr;
	}

	// Add the functions to this class
	// We have to process these first as properties may reference them as get/set functions
	{
		PyObject* FieldKey = nullptr;
		PyObject* FieldValue = nullptr;
		Py_ssize_t FieldIndex = 0;
		while (PyDict_Next(InPyType->tp_dict, &FieldIndex, &FieldKey, &FieldValue))
		{
			const FString FieldName = PyUtil::PyObjectToUEString(FieldKey);

			if (PyObject_TypeCheck(FieldValue, &PyUValueDefType))
			{
				// Values are not supported on classes
				PyUtil::SetPythonError(PyExc_Exception, InPyType, TEXT("Classes do not support values"));
				return nullptr;
			}

			if (PyObject_TypeCheck(FieldValue, &PyUFunctionDefType))
			{
				FPyUFunctionDef* PyFuncDef = (FPyUFunctionDef*)FieldValue;
				if (!PythonClassBuilder.CreateFunctionFromDefinition(FieldName, PyFuncDef))
				{
					return nullptr;
				}
			}
		}
	}

	if (!PythonClassBuilder.ValidatePlainMethods())
	{
		return nullptr;
	}

	// Add the properties to this class
	{
		PyObject* FieldKey = nullptr;
		PyObject* FieldValue = nullptr;
		Py_ssize_t FieldIndex = 0;
		while (PyDict_Next(InPyType->tp_dict, &FieldIndex, &FieldKey, &FieldValue))
		{
			const FString FieldName = PyUtil::PyObjectToUEString(FieldKey);

			if (PyObject_TypeCheck(FieldValue, &PyFPropertyDefType))
			{
				FPyFPropertyDef* PyPropDef = (FPyFPropertyDef*)FieldValue;
				if (!PythonClassBuilder.CreatePropertyFromDefinition(FieldName, PyPropDef))
				{
					return nullptr;
				}
			}
		}
	}

	// Finalize the class with its post-init function
	return PythonClassBuilder.Finalize(FPyObjectPtr::StealReference(PyGenUtil::GetPostInitFunc(InPyType)));
}

bool UPythonGeneratedClass::ReparentDerivedClasses(UPythonGeneratedClass* InOldParent, UPythonGeneratedClass* InNewParent)
{
	TArray<UClass*> DerivedClasses;
	GetDerivedClasses(InOldParent, DerivedClasses, /*bRecursive*/false);

	bool bSuccess = true;

	for (UClass* DerivedClass : DerivedClasses)
	{
		if (DerivedClass->HasAnyClassFlags(CLASS_NewerVersionExists))
		{
			continue;
		}

		// todo: Blueprint classes?

		if (UPythonGeneratedClass* PyDerivedClass = Cast<UPythonGeneratedClass>(DerivedClass))
		{
			bSuccess &= !!ReparentClass(PyDerivedClass, InNewParent);
		}
	}

	return bSuccess;
}

UPythonGeneratedClass* UPythonGeneratedClass::ReparentClass(UPythonGeneratedClass* InOldClass, UPythonGeneratedClass* InNewParent)
{
	// Builder used to generate the class
	FPythonGeneratedClassBuilder PythonClassBuilder(InOldClass, InNewParent);

	// Find the interfaces again rather than copying the old class's. The new parent may implement one of
	// them already, or prohibit it. A refused interface is dropped rather than failing the re-parent, as
	// reinstancing the parent would leave a class that wasn't re-parented pointing at the new parent anyway.
	PythonClassBuilder.AddImplementedInterfacesFromBases(FPythonGeneratedClassBuilder::ERefusedInterface::Drop);

	// Copy the data from the old class
	if (!PythonClassBuilder.CopyFunctionsFromOldClass())
	{
		return nullptr;
	}
	if (!PythonClassBuilder.CopyPropertiesFromOldClass())
	{
		return nullptr;
	}

	UPythonGeneratedClass* NewClass = PythonClassBuilder.Finalize(InOldClass->PyPostInitFunction);
	if (NewClass)
	{
		// Update the base of the Python type
		FString RebaseError;
		if (!PyUtil::RebasePythonType(NewClass->PyType, InNewParent->PyType, RebaseError))
		{
			const FString PythonTypeName = PyUtil::GetFriendlyTypename(NewClass->PyType.Get());
			const FString NewParentName = PyUtil::GetFriendlyTypename(InNewParent->PyType.Get());
			UE_LOGF(LogPython, Warning,
				"Could not rebase Python type '%ls' onto '%ls' after its parent class was redefined (%ls). "
				"Define '%ls' again in Python to bring it back in sync.", 
				*PythonTypeName, *NewParentName, *RebaseError, *PythonTypeName);
		}
	}
	return NewClass;
}

DEFINE_FUNCTION(UPythonGeneratedClass::CallPythonFunction)
{
	// Note: This function *must not* return until InvokePythonCallableFromUnrealFunctionThunk has been called, as we need to step over the correct amount of data from the bytecode stack!

	const UFunction* Func = Stack.CurrentNativeFunction;

	// Find the Python function to call
	TSharedPtr<PyGenUtil::FFunctionDef> FuncDef;
	{
		// Get the correct class from the UFunction so that we can perform static dispatch to the correct type
		const UPythonGeneratedClass* This = CastChecked<UPythonGeneratedClass>(Func->GetOwnerClass());

		const TSharedPtr<PyGenUtil::FFunctionDef>* FuncDefPtr = This->FunctionDefs.FindByPredicate([Func](const TSharedPtr<PyGenUtil::FFunctionDef>& InFuncDef)
		{
			return InFuncDef->GeneratedWrappedMethod.MethodFunc.Func == Func;
		});
		FuncDef = FuncDefPtr ? *FuncDefPtr : nullptr;

		if (!FuncDef.IsValid())
		{
			UE_LOGF(LogPython, Error, "Failed to find Python function for '%ls' on '%ls'", *Func->GetName(), *This->GetName());
		}
	}

	// Find the Python object to call the function on
	FPyObjectPtr PySelf;
	bool bSelfError = false;
	if (!Func->HasAnyFunctionFlags(FUNC_Static))
	{
		FPyScopedGIL GIL;
		PySelf = FPyObjectPtr::StealReference((PyObject*)FPyWrapperObjectFactory::Get().CreateInstance(P_THIS_OBJECT));
		if (!PySelf)
		{
			UE_LOGF(LogPython, Error, "Failed to create a Python wrapper for '%ls'", *P_THIS_OBJECT->GetName());
			bSelfError = true;
		}
	}

	// Execute Python code within this block
	{
		FPyScopedGIL GIL;
		if (!PyGenUtil::InvokePythonCallableFromUnrealFunctionThunk(PySelf, FuncDef ? FuncDef->PyFunction.GetPtr() : nullptr, Func, Context, Stack, RESULT_PARAM) || bSelfError)
		{
			PyUtil::ReThrowPythonError();
		}
		PySelf.Reset(); // Need to reset this while still under the GIL
	}
}

#endif	// WITH_PYTHON

