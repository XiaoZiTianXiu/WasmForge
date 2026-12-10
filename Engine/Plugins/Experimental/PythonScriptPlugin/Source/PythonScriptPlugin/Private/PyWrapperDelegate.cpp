// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PyWrapperDelegate.h"
#include "PyWrapperObject.h"
#include "PyWrapperTypeRegistry.h"
#include "PyGIL.h"
#include "PyUtil.h"
#include "PyGenUtil.h"
#include "PyConversion.h"
#include "PyReferenceCollector.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "UObject/StructOnScope.h"
#include "UObject/SparseDelegate.h"
#include "UObject/StrongObjectPtr.h"
#include "Templates/Casts.h"
#include "Misc/ScopeExit.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PyWrapperDelegate)

const FName UPythonCallableForDelegate::GeneratedFuncName = "CallPython";

DEFINE_FUNCTION(UPythonCallableForDelegate::CallPythonNative)
{
#if WITH_PYTHON
	// Note: This function *must not* return until InvokePythonCallableFromUnrealFunctionThunk has been called, as we need to step over the correct amount of data from the bytecode stack!

	const UFunction* Func = Stack.CurrentNativeFunction;

	// The callable may rebuild its delegate type and get unbound, which would leave nothing else keeping this proxy alive
	TStrongObjectPtr<UPythonCallableForDelegate> KeepAliveDuringCall(P_THIS);

	// Execute Python code within this block
	{
		FPyScopedGIL GIL;
		if (!PyGenUtil::InvokePythonCallableFromUnrealFunctionThunk(FPyObjectPtr(), P_THIS->PyCallable, Func, Context, Stack, RESULT_PARAM))
		{
			PyUtil::ReThrowPythonError();
		}
	}
#endif	// WITH_PYTHON
}

#if WITH_PYTHON
void UPythonCallableForDelegate::BeginDestroy()
{
	ReleasePythonResources();
	Super::BeginDestroy();
}

void UPythonCallableForDelegate::ReleasePythonResources()
{
	// This may be called after Python has already shut down
	if (Py_IsInitialized())
	{
		FPyScopedGIL GIL;
		PyCallable.Reset();
	}
	else
	{
		// Release ownership if Python has been shut down to avoid attempting to delete the object (which is already dead)
		PyCallable.Release();
	}
}

PyObject* UPythonCallableForDelegate::GetCallable() const
{
	return (PyObject*)PyCallable.GetPtr();
}

void UPythonCallableForDelegate::SetCallable(PyObject* InCallable)
{
	FPyScopedGIL GIL;
	PyCallable = FPyObjectPtr::NewReference(InCallable);
}
#endif	// WITH_PYTHON

#if WITH_PYTHON

void InitializePyWrapperDelegate(PyGenUtil::FNativePythonModule& ModuleInfo)
{
	if (PyType_Ready(&PyWrapperDelegateType) == 0)
	{
		static FPyWrapperDelegateMetaData MetaData;
		FPyWrapperDelegateMetaData::SetMetaData(&PyWrapperDelegateType, &MetaData);
		ModuleInfo.AddType(&PyWrapperDelegateType);
	}

	if (PyType_Ready(&PyWrapperMulticastDelegateType) == 0)
	{
		static FPyWrapperMulticastDelegateMetaData MetaData;
		FPyWrapperMulticastDelegateMetaData::SetMetaData(&PyWrapperMulticastDelegateType, &MetaData);
		ModuleInfo.AddType(&PyWrapperMulticastDelegateType);
		if (PyType_Ready(&PyWrapperInlineMulticastDelegateType) == 0)
		{
			ModuleInfo.AddType(&PyWrapperInlineMulticastDelegateType);
		}
		if (PyType_Ready(&PyWrapperSparseMulticastDelegateType) == 0)
		{
			ModuleInfo.AddType(&PyWrapperSparseMulticastDelegateType);
		}
	}
}


namespace PyDelegateUtil
{

/**
 * Tests for callable equality using Python's own equality semantics.
 * Bound methods are created on each attribute access so can't be compared by identity, but their __eq__ compares both __func__ and __self__.
 * Other callables (functions, lambdas, etc) fall back to identity comparison unless they define their own __eq__.
 *
 * Lhs & Rhs need to be callables!
 */
bool AreCallablesEqual(PyObject* Lhs, PyObject* Rhs)
{
	check(PyCallable_Check(Lhs) && PyCallable_Check(Rhs));

	const int Result = PyObject_RichCompareBool(Lhs, Rhs, Py_EQ);
	if (Result < 0)
	{
		// A custom __eq__ raised, so treat the callables as not equal
		PyUtil::LogPythonError();
		return false;
	}

	return Result == 1;
}

bool PythonArgsToDelegate_ObjectAndName(PyObject* InArgs, const PyGenUtil::FGeneratedWrappedFunction& InDelegateSignature, FScriptDelegate& OutDelegate, const TCHAR* InFuncCtxt, const TCHAR* InErrorCtxt)
{
	if (!InDelegateSignature.Func)
	{
		PyUtil::SetPythonError(PyExc_TypeError, InErrorCtxt, TEXT("Cannot bind a named function to a delegate without a signature"));
		return false;
	}

	PyObject* PyObj = nullptr;
	PyObject* PyFuncNameObj = nullptr;
	if (!PyArg_ParseTuple(InArgs, TCHAR_TO_UTF8(*FString::Printf(TEXT("OO:%s"), InFuncCtxt)), &PyObj, &PyFuncNameObj))
	{
		return false;
	}

	UObject* Obj = nullptr;
	if (!PyConversion::Nativize(PyObj, Obj))
	{
		PyUtil::SetPythonError(PyExc_TypeError, InErrorCtxt, *FString::Printf(TEXT("Failed to convert argument 0 (%s) to 'Object'"), *PyUtil::GetFriendlyTypename(PyObj)));
		return false;
	}

	FName FuncName;
	if (!PyConversion::Nativize(PyFuncNameObj, FuncName))
	{
		PyUtil::SetPythonError(PyExc_TypeError, InErrorCtxt, *FString::Printf(TEXT("Failed to convert argument 1 (%s) to 'Name'"), *PyUtil::GetFriendlyTypename(PyFuncNameObj)));
		return false;
	}

	if (Obj)
	{
		check(PyObj);

		// Is the function name we've been given a Python alias? If so, we need to resolve that now
		FuncName = FPyWrapperObjectMetaData::ResolveFunctionName(Py_TYPE(PyObj), FuncName);
		const UFunction* Func = Obj->FindFunction(FuncName);

		// Valid signature?
		if (Func && !InDelegateSignature.Func->IsSignatureCompatibleWith(Func))
		{
			PyUtil::SetPythonError(PyExc_TypeError, InErrorCtxt, *FString::Printf(TEXT("Function '%s' on '%s' does not match the signature required by the delegate '%s'"), *Func->GetName(), *Obj->GetName(), *InDelegateSignature.Func->GetName()));
			return false;
		}
	}

	OutDelegate.BindUFunction(Obj, FuncName);
	return true;
}

/** Remember the function a delegate was just bound to by name, so a rebuild of the signature can unbind it if it no longer matches */
void AddPythonBoundFunctionName(const PyGenUtil::FGeneratedWrappedFunction& InDelegateSignature, const FScriptDelegate& InDelegate)
{
	if (InDelegate.GetUObject())
	{
		FPyWrapperTypeRegistry::Get().AddPythonBoundFunctionName(InDelegateSignature.Func, InDelegate.GetFunctionName());
	}
}

bool PythonArgsToPythonCallable(PyObject* InArgs, PyObject*& OutPyCallable, const TCHAR* InFuncCtxt, const TCHAR* InErrorCtxt)
{
	PyObject* PyObj = nullptr;
	if (!PyArg_ParseTuple(InArgs, TCHAR_TO_UTF8(*FString::Printf(TEXT("O:%s"), InFuncCtxt)), &PyObj))
	{
		return false;
	}

	if (!PyCallable_Check(PyObj))
	{
		PyUtil::SetPythonError(PyExc_TypeError, InErrorCtxt, *FString::Printf(TEXT("Given argument is of type '%s' which isn't callable"), *PyUtil::GetFriendlyTypename(PyObj)));
		return false;
	}

	OutPyCallable = PyObj;
	return true;
}

bool PythonCallableToDelegate(PyObject* InPyCallable, const PyGenUtil::FGeneratedWrappedFunction& InDelegateSignature, const UClass* InPythonCallableForDelegateClass, FScriptDelegate& OutDelegate, const TCHAR* InErrorCtxt)
{
	if (!InPythonCallableForDelegateClass)
	{
		PyUtil::SetPythonError(PyExc_Exception, InErrorCtxt, TEXT("Delegate wrapper proxy class is null! Cannot create binding"));
		return false;
	}

	// Inspect the arguments from the Python callable
	// If this fails, don't error as it may be a C++ wrapped function we were passed (and inspect doesn't work with those)
	TArray<FString> CallableArgNames;
	if (PyUtil::InspectFunctionArgs(InPyCallable, CallableArgNames))
	{
		// If the callable is a method with a bound "self", remove the first argument
		const bool bHasSelf = PyMethod_Check(InPyCallable) && PyMethod_GET_SELF(InPyCallable);
		if (bHasSelf && CallableArgNames.Num() > 0)
		{
			CallableArgNames.RemoveAt(0, EAllowShrinking::No);
		}

		if (InDelegateSignature.InputParams.Num() != CallableArgNames.Num())
		{
			PyUtil::SetPythonError(PyExc_Exception, InErrorCtxt, *FString::Printf(TEXT("Callable has the incorrect number of arguments (expected %d, got %d)"), InDelegateSignature.InputParams.Num(), CallableArgNames.Num()));
			return false;
		}
	}

	// Note: -----------------------------------------------------------------------------------------------------------------------------------------------------------
	//  Delegates only hold a weak reference to the object. Wrapped delegates will attempt to keep the proxy object alive as long as it is referenced in Python, 
	//  but once Python is no longer referencing it, there is no guarantee that the proxy won't be GC'd unless C++ code explicitly keeps the delegate object alive.
	//  This is a known and accepted state of delegates as they currently stand. In the future we may revisit this and attempt to improve the lifetime management.
	UPythonCallableForDelegate* PythonCallableForDelegate = NewObject<UPythonCallableForDelegate>(GetTransientPackage(), (UClass*)InPythonCallableForDelegateClass);
	PythonCallableForDelegate->SetCallable(InPyCallable);
	OutDelegate.BindUFunction(PythonCallableForDelegate, UPythonCallableForDelegate::GeneratedFuncName);
	return true;
}

bool PythonArgsToDelegate_Callable(PyObject* InArgs, const PyGenUtil::FGeneratedWrappedFunction& InDelegateSignature, const UClass* InPythonCallableForDelegateClass, FScriptDelegate& OutDelegate, const TCHAR* InFuncCtxt, const TCHAR* InErrorCtxt)
{
	PyObject* PyCallable = nullptr;
	if (!PythonArgsToPythonCallable(InArgs, PyCallable, InFuncCtxt, InErrorCtxt))
	{
		return false;
	}
	return PythonCallableToDelegate(PyCallable, InDelegateSignature, InPythonCallableForDelegateClass, OutDelegate, InErrorCtxt);
}

// Keeps the delegate type's meta-data alive while a bind runs Python, and reports if the type was rebuilt meanwhile
template <typename MetaDataType, typename WrapperType>
class TBindScope
{
public:
	explicit TBindScope(WrapperType* InSelf)
		: MetaData(MetaDataType::GetMetaData(Py_TYPE(InSelf)))
	{
		if (MetaData)
		{
			++MetaData->NumCallsInProgress;
		}
	}

	~TBindScope()
	{
		if (MetaData)
		{
			--MetaData->NumCallsInProgress;
		}
	}

	TBindScope(const TBindScope&) = delete;
	TBindScope& operator=(const TBindScope&) = delete;

	// Whether the delegate's type was rebuilt since this scope began
	bool WasTypeRebuilt(WrapperType* InSelf) const
	{
		return MetaDataType::GetMetaData(Py_TYPE(InSelf)) != MetaData;
	}

	// Formatting a pending Python error can run Python, so callers undo their bind before calling this
	static void SetTypeRebuiltError(WrapperType* InSelf)
	{
		PyUtil::SetPythonError(PyExc_Exception, InSelf, TEXT("The delegate's type was rebuilt while binding, bind again"));
	}

	// A failed bind checked the callable against the signature from before a rebuild, so its error is replaced with the rebuild one
	void ReplaceErrorIfTypeRebuilt(WrapperType* InSelf) const
	{
		if (WasTypeRebuilt(InSelf))
		{
			PyErr_Clear();
			SetTypeRebuiltError(InSelf);
		}
	}

private:
	MetaDataType* MetaData = nullptr;
};

template <typename WrapperType>
WrapperType* CastPyObject(
	PyObject* InPyObject,
	PyTypeObject* InBaseType,
	PyTypeObject* InType,
	FPyConversionResult* OutCastResult)
{
	SetOptionalPyConversionResult(FPyConversionResult::Failure(), OutCastResult);

	// Delegate proxy lifetime rules require callers to explicitly wrap Python callables before casting.
	if (!PyObject_TypeCheck(InPyObject, InBaseType) || (InType && InType != InBaseType && !PyObject_TypeCheck(InPyObject, InType)))
	{
		return nullptr;
	}

	WrapperType* Self = reinterpret_cast<WrapperType*>(InPyObject);
	if (!WrapperType::ValidateInternalState(Self))
	{
		return nullptr;
	}

	SetOptionalPyConversionResult(!InType || Py_TYPE(InPyObject) == InType ? FPyConversionResult::Success() : FPyConversionResult::SuccessWithCoercion(), OutCastResult);
	Py_INCREF(InPyObject);
	return Self;
}

} // namespace PyDelegateUtil


template <typename DelegateType>
struct TPyDelegateInvocation
{
};

template <>
struct TPyDelegateInvocation<FScriptDelegate>
{
	static bool CanCall(const FScriptDelegate& Delegate)
	{
		return Delegate.IsBound();
	}

	static void Call(const FScriptDelegate& Delegate, void* Params)
	{
		Delegate.ProcessDelegate<UObject>(Params);
	}
};

template <>
struct TPyDelegateInvocation<FMulticastScriptDelegate>
{
	static bool CanCall(const FMulticastScriptDelegate& Delegate)
	{
		return true;
	}

	static void Call(const FMulticastScriptDelegate& Delegate, void* Params)
	{
		Delegate.ProcessDelegate<UObject>(Params);
	}
};


template <typename WrapperType, typename MetaDataType, typename DelegateType, typename FactoryType>
struct TPyWrapperDelegateImpl
{
	static WrapperType* New(PyTypeObject* InType)
	{
		WrapperType* Self = (WrapperType*)FPyWrapperBase::New(InType);
		if (Self)
		{
			new(&Self->OwnerContext) FPyWrapperOwnerContext();
			Self->DelegateInstance = nullptr;
			new(&Self->InternalDelegateInstance) DelegateType();
		}
		return Self;
	}

	static void Free(WrapperType* InSelf)
	{
		WrapperType::Deinit(InSelf);

		InSelf->OwnerContext.~FPyWrapperOwnerContext();
		InSelf->InternalDelegateInstance.~DelegateType();
		FPyWrapperBase::Free(InSelf);
	}

	static int Init(WrapperType* InSelf)
	{
		WrapperType::Deinit(InSelf);

		const int BaseInit = FPyWrapperBase::Init(InSelf);
		if (BaseInit != 0)
		{
			return BaseInit;
		}

		InSelf->DelegateInstance = &InSelf->InternalDelegateInstance;

		FactoryType::Get().MapInstance(InSelf->DelegateInstance, InSelf);
		return 0;
	}

	static int Init(WrapperType* InSelf, const FPyWrapperOwnerContext& InOwnerContext, DelegateType* InValue, const EPyConversionMethod InConversionMethod)
	{
		InOwnerContext.AssertValidConversionMethod(InConversionMethod);

		WrapperType::Deinit(InSelf);

		const int BaseInit = FPyWrapperBase::Init(InSelf);
		if (BaseInit != 0)
		{
			return BaseInit;
		}

		check(InValue);

		DelegateType* DelegateInstanceToUse = &InSelf->InternalDelegateInstance;
		switch (InConversionMethod)
		{
		case EPyConversionMethod::Copy:
		case EPyConversionMethod::Steal:
			InSelf->InternalDelegateInstance = *InValue;
			break;

		case EPyConversionMethod::Reference:
			DelegateInstanceToUse = InValue;
			break;

		default:
			checkf(false, TEXT("Unknown EPyConversionMethod"));
			break;
		}

		check(DelegateInstanceToUse);

		InSelf->OwnerContext = InOwnerContext;
		InSelf->DelegateInstance = DelegateInstanceToUse;

		FactoryType::Get().MapInstance(InSelf->DelegateInstance, InSelf);
		return 0;
	}

	static void Deinit(WrapperType* InSelf)
	{
		if (InSelf->DelegateInstance)
		{
			FactoryType::Get().UnmapInstance(InSelf->DelegateInstance, InSelf);
		}

		InSelf->OwnerContext.Reset();
		InSelf->DelegateInstance = nullptr;
		InSelf->InternalDelegateInstance.Clear();
	}

	static bool ValidateInternalState(WrapperType* InSelf)
	{
		if (!InSelf->DelegateInstance)
		{
			PyUtil::SetPythonError(PyExc_Exception, Py_TYPE(InSelf), TEXT("Internal Error - DelegateInstance is null!"));
			return false;
		}

		if (!PyUtil::IsWrappedValueMemoryValid((PyObject*)InSelf))
		{
			PyUtil::SetPythonError(PyExc_Exception, Py_TYPE(InSelf), TEXT("Delegate is no longer valid as the object that owns it has been destroyed"));
			return false;
		}

		return true;
	}


};

template <typename WrapperType, typename MetaDataType, typename DelegateType>
struct TPyWrapperDelegateInvocation
{
	static PyObject* CallDelegate(WrapperType* InSelf, PyObject* InArgs)
	{
		typedef TPyDelegateInvocation<DelegateType> FDelegateInvocation;

		if (!WrapperType::ValidateInternalState(InSelf))
		{
			return nullptr;
		}

		if (!FDelegateInvocation::CanCall(WrapperType::GetDelegate(InSelf)))
		{
			PyUtil::SetPythonError(PyExc_Exception, InSelf, TEXT("Cannot call an unbound delegate"));
			return nullptr;
		}

		// Keeps this meta-data, and the signature below, alive if a bound function rebuilds this delegate's type
		MetaDataType* MetaData = MetaDataType::GetMetaData(Py_TYPE(InSelf));
		if (MetaData)
		{
			++MetaData->NumCallsInProgress;
		}
		ON_SCOPE_EXIT
		{
			if (MetaData)
			{
				--MetaData->NumCallsInProgress;
			}
		};

		const PyGenUtil::FGeneratedWrappedFunction& DelegateSignature = MetaDataType::GetDelegateSignature(InSelf);
		if (!DelegateSignature.Func)
		{
			PyUtil::SetPythonError(PyExc_TypeError, InSelf, TEXT("Cannot call a delegate without a signature"));
			return nullptr;
		}

		if (DelegateSignature.Func->ChildProperties == nullptr)
		{
			// Simple case, no parameters or return value
			// A callback may clear sparse storage or reinitialize its wrapper.
			const DelegateType Delegate = WrapperType::GetDelegate(InSelf);
			FDelegateInvocation::Call(Delegate, nullptr);
			Py_RETURN_NONE;
		}

		// Complex case, parameters or return value
		TArray<PyObject*> Params;
		if (!PyGenUtil::ParseMethodParameters(InArgs, nullptr, DelegateSignature.InputParams, "delegate", Params))
		{
			return nullptr;
		}

		// The proxy's copy of the signature keeps its properties when a recompile destroys the signature's, so the values can still be destroyed
		const UFunction* ParamLayoutFunc = DelegateSignature.Func;
		if (const UClass* PythonCallableForDelegateClass = MetaData ? MetaData->PythonCallableForDelegateClass.Get() : nullptr)
		{
			if (const UFunction* PythonCallableFunc = PythonCallableForDelegateClass->FindFunctionByName(UPythonCallableForDelegate::GeneratedFuncName))
			{
				ParamLayoutFunc = PythonCallableFunc;
			}
		}
		PY_UFUNCTION_STACK(DelegateParams, ParamLayoutFunc);

		// Same for the values written in and read back, since converting an argument or running the callable can recompile the Blueprint
		const TArray<PyGenUtil::FGeneratedWrappedMethodParameter>* InputParams = &DelegateSignature.InputParams;
		const TArray<PyGenUtil::FGeneratedWrappedMethodParameter>* OutputParams = &DelegateSignature.OutputParams;
		TArray<PyGenUtil::FGeneratedWrappedMethodParameter> ParamLayoutInputParams;
		TArray<PyGenUtil::FGeneratedWrappedMethodParameter> ParamLayoutOutputParams;
		if (ParamLayoutFunc != DelegateSignature.Func)
		{
			// Matched in the order the signature lists its inputs and outputs
			ParamLayoutInputParams = DelegateSignature.InputParams;
			ParamLayoutOutputParams = DelegateSignature.OutputParams;
			int32 InputIndex = 0;
			int32 OutputIndex = 0;

			const FProperty* ReturnProp = ParamLayoutFunc->GetReturnProperty();
			if (ReturnProp && ParamLayoutOutputParams.Num() > 0)
			{
				ParamLayoutOutputParams[OutputIndex++].ParamProp = ReturnProp;
			}

			for (TFieldIterator<const FProperty> ParamIt(ParamLayoutFunc); ParamIt; ++ParamIt)
			{
				if (PyUtil::IsInputParameter(*ParamIt) && InputIndex < ParamLayoutInputParams.Num())
				{
					ParamLayoutInputParams[InputIndex++].ParamProp = *ParamIt;
				}
				if (PyUtil::IsOutputParameter(*ParamIt) && OutputIndex < ParamLayoutOutputParams.Num())
				{
					ParamLayoutOutputParams[OutputIndex++].ParamProp = *ParamIt;
				}
			}
			InputParams = &ParamLayoutInputParams;
			OutputParams = &ParamLayoutOutputParams;
		}
		PyGenUtil::ApplyParamDefaults(DelegateParams.GetMemory(), *InputParams);
		for (int32 ParamIndex = 0; ParamIndex < Params.Num(); ++ParamIndex)
		{
			const PyGenUtil::FGeneratedWrappedMethodParameter& ParamDef = (*InputParams)[ParamIndex];

			PyObject* PyValue = Params[ParamIndex];
			if (PyValue)
			{
				if (!PyConversion::NativizeProperty_InContainer(PyValue, ParamDef.ParamProp, DelegateParams.GetMemory(), 0))
				{
					PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert parameter '%s' when calling delegate"), UTF8_TO_TCHAR(ParamDef.ParamName.GetData())));
					return nullptr;
				}
			}
		}
		if (!WrapperType::ValidateInternalState(InSelf))
		{
			return nullptr;
		}

		// Converting an argument can run Python that unbinds a single-cast delegate, and calling an unbound one asserts
		if (!FDelegateInvocation::CanCall(WrapperType::GetDelegate(InSelf)))
		{
			PyUtil::SetPythonError(PyExc_Exception, InSelf, TEXT("Cannot call an unbound delegate"));
			return nullptr;
		}

		// A recompile while converting the arguments may have changed the parameters the bound functions now expect
		const PyGenUtil::FGeneratedWrappedFunction& CurrentSignature = MetaDataType::GetDelegateSignature(InSelf);
		if (CurrentSignature.Func != DelegateSignature.Func && (!CurrentSignature.Func || !CurrentSignature.Func->IsSignatureCompatibleWith(ParamLayoutFunc)))
		{
			PyUtil::SetPythonError(PyExc_RuntimeError, InSelf, TEXT("Cannot call the delegate because its parameters changed while its arguments were converted"));
			return nullptr;
		}

		const DelegateType Delegate = WrapperType::GetDelegate(InSelf);
		FDelegateInvocation::Call(Delegate, DelegateParams.GetMemory());
		return PyGenUtil::PackReturnValues(DelegateParams.GetMemory(), *OutputParams, *PyUtil::GetErrorContext(InSelf), TEXT("delegate"));
	}
};

typedef TPyWrapperDelegateImpl<FPyWrapperDelegate, FPyWrapperDelegateMetaData, FScriptDelegate, FPyWrapperDelegateFactory> FPyWrapperDelegateImpl;
typedef TPyWrapperDelegateImpl<FPyWrapperMulticastDelegate, FPyWrapperMulticastDelegateMetaData, FMulticastScriptDelegate, FPyWrapperMulticastDelegateFactory> FPyWrapperMulticastDelegateImpl;


FPyWrapperDelegate* FPyWrapperDelegate::New(PyTypeObject* InType)
{
	return FPyWrapperDelegateImpl::New(InType);
}

void FPyWrapperDelegate::Free(FPyWrapperDelegate* InSelf)
{
	FPyWrapperDelegateImpl::Free(InSelf);
}

int FPyWrapperDelegate::Init(FPyWrapperDelegate* InSelf)
{
	return FPyWrapperDelegateImpl::Init(InSelf);
}

int FPyWrapperDelegate::Init(FPyWrapperDelegate* InSelf, const FPyWrapperOwnerContext& InOwnerContext, FScriptDelegate* InValue, const EPyConversionMethod InConversionMethod)
{
	return FPyWrapperDelegateImpl::Init(InSelf, InOwnerContext, InValue, InConversionMethod);
}

void FPyWrapperDelegate::Deinit(FPyWrapperDelegate* InSelf)
{
	FPyWrapperDelegateImpl::Deinit(InSelf);
}

bool FPyWrapperDelegate::ValidateInternalState(FPyWrapperDelegate* InSelf)
{
	return FPyWrapperDelegateImpl::ValidateInternalState(InSelf);
}

FPyWrapperDelegate* FPyWrapperDelegate::CastPyObject(PyObject* InPyObject, FPyConversionResult* OutCastResult)
{
	return PyDelegateUtil::CastPyObject<FPyWrapperDelegate>(InPyObject, &PyWrapperDelegateType, nullptr, OutCastResult);
}

FPyWrapperDelegate* FPyWrapperDelegate::CastPyObject(PyObject* InPyObject, PyTypeObject* InType, FPyConversionResult* OutCastResult)
{
	return PyDelegateUtil::CastPyObject<FPyWrapperDelegate>(InPyObject, &PyWrapperDelegateType, InType, OutCastResult);
}

PyObject* FPyWrapperDelegate::CallDelegate(FPyWrapperDelegate* InSelf, PyObject* InArgs)
{
	return TPyWrapperDelegateInvocation<FPyWrapperDelegate, FPyWrapperDelegateMetaData, FScriptDelegate>::CallDelegate(InSelf, InArgs);
}


FPyWrapperMulticastDelegate* FPyWrapperMulticastDelegate::New(PyTypeObject* InType)
{
	if (!PyType_IsSubtype(InType, &PyWrapperInlineMulticastDelegateType))
	{
		PyUtil::SetPythonError(PyExc_TypeError, InType, TEXT("Inline multicast storage requires an inline delegate type"));
		return nullptr;
	}
	return FPyWrapperMulticastDelegateImpl::New(InType);
}

void FPyWrapperMulticastDelegate::Free(FPyWrapperMulticastDelegate* InSelf)
{
	FPyWrapperMulticastDelegateImpl::Free(InSelf);
}

int FPyWrapperMulticastDelegate::Init(FPyWrapperMulticastDelegate* InSelf)
{
	return FPyWrapperMulticastDelegateImpl::Init(InSelf);
}

int FPyWrapperMulticastDelegate::Init(FPyWrapperMulticastDelegate* InSelf, const FPyWrapperOwnerContext& InOwnerContext, FMulticastScriptDelegate* InValue, const EPyConversionMethod InConversionMethod)
{
	return FPyWrapperMulticastDelegateImpl::Init(InSelf, InOwnerContext, InValue, InConversionMethod);
}

void FPyWrapperMulticastDelegate::Deinit(FPyWrapperMulticastDelegate* InSelf)
{
	FPyWrapperMulticastDelegateImpl::Deinit(InSelf);
}

bool FPyWrapperMulticastDelegate::ValidateInternalState(FPyWrapperMulticastDelegate* InSelf)
{
	return FPyWrapperMulticastDelegateImpl::ValidateInternalState(InSelf);
}

FPyWrapperSparseMulticastDelegate* FPyWrapperSparseMulticastDelegate::New(PyTypeObject* InType)
{
	if (!PyType_IsSubtype(InType, &PyWrapperSparseMulticastDelegateType))
	{
		PyUtil::SetPythonError(PyExc_TypeError, InType, TEXT("Sparse multicast storage requires a sparse delegate type"));
		return nullptr;
	}
	FPyWrapperSparseMulticastDelegate* Self = static_cast<FPyWrapperSparseMulticastDelegate*>(FPyWrapperBase::New(InType));
	if (Self)
	{
		new(&Self->OwnerContext) FPyWrapperOwnerContext();
		new(&Self->Storage) FStorage();
	}
	return Self;
}

void FPyWrapperSparseMulticastDelegate::Free(FPyWrapperSparseMulticastDelegate* InSelf)
{
	Deinit(InSelf);
	InSelf->Storage.~FStorage();
	InSelf->OwnerContext.~FPyWrapperOwnerContext();
	FPyWrapperBase::Free(InSelf);
}

int FPyWrapperSparseMulticastDelegate::Init(FPyWrapperSparseMulticastDelegate* InSelf)
{
	return Init(InSelf, FMulticastScriptDelegate());
}

int FPyWrapperSparseMulticastDelegate::Init(FPyWrapperSparseMulticastDelegate* InSelf, const FMulticastScriptDelegate& InValue)
{
	Deinit(InSelf);
	const int BaseInit = FPyWrapperBase::Init(InSelf);
	if (BaseInit != 0)
	{
		return BaseInit;
	}
	InSelf->Storage.Set<FMulticastScriptDelegate>(InValue);
	return 0;
}

int FPyWrapperSparseMulticastDelegate::Init(
	FPyWrapperSparseMulticastDelegate* InSelf,
	const FPyWrapperOwnerContext& InOwnerContext,
	const FMulticastSparseDelegateProperty* InProperty,
	void* InValue,
	const EPyConversionMethod InConversionMethod)
{
	InOwnerContext.AssertValidConversionMethod(InConversionMethod);
	if (InConversionMethod != EPyConversionMethod::Reference)
	{
		const FMulticastScriptDelegate* Value = InProperty->GetMulticastDelegate(InValue);
		const int Result = Init(InSelf, Value ? *Value : FMulticastScriptDelegate());
		if (Result == 0)
		{
			InSelf->OwnerContext = InOwnerContext;
		}
		return Result;
	}

	Deinit(InSelf);
	const int BaseInit = FPyWrapperBase::Init(InSelf);
	if (BaseInit != 0)
	{
		return BaseInit;
	}

	const USparseDelegateFunction* Signature = CastChecked<USparseDelegateFunction>(InProperty->SignatureFunction);
	FSparseDelegateReference Reference;
	Reference.Owner = FSparseDelegateStorage::ResolveSparseOwner(
		*static_cast<FSparseDelegate*>(InValue), Signature->OwningClassName, Signature->DelegateName);
	Reference.Property = const_cast<FMulticastSparseDelegateProperty*>(InProperty);
	Reference.Address = InValue;
	InSelf->Storage.Set<FSparseDelegateReference>(MoveTemp(Reference));
	InSelf->OwnerContext = InOwnerContext;
	FPyWrapperSparseMulticastDelegateFactory::Get().MapInstance(
		FPyWrapperSparseMulticastDelegateKey(InValue, InSelf->Storage.Get<FSparseDelegateReference>().Owner), InSelf);
	return 0;
}

void FPyWrapperSparseMulticastDelegate::Deinit(FPyWrapperSparseMulticastDelegate* InSelf)
{
	if (const FSparseDelegateReference* Reference = InSelf->Storage.TryGet<FSparseDelegateReference>())
	{
		FPyWrapperSparseMulticastDelegateFactory::Get().UnmapInstance(
			FPyWrapperSparseMulticastDelegateKey(Reference->Address, Reference->Owner), InSelf);
	}
	InSelf->Storage.Set<FEmptyVariantState>(FEmptyVariantState());
	InSelf->OwnerContext.Reset();
}

bool FPyWrapperSparseMulticastDelegate::IsSparseDelegateValid(FPyWrapperSparseMulticastDelegate* InSelf, const bool bEvenIfUnreachable)
{
	const FSparseDelegateReference* Reference = InSelf->Storage.TryGet<FSparseDelegateReference>();
	if (!Reference)
	{
		return InSelf->Storage.IsType<FMulticastScriptDelegate>();
	}
	UObject* Owner = bEvenIfUnreachable ? Reference->Owner.ResolveObjectPtrEvenIfUnreachable() : Reference->Owner.ResolveObjectPtr();
	const FMulticastSparseDelegateProperty* Property = Reference->Property.Get();
	return Owner && Property && Owner->IsA(Property->GetOwnerClass())
		&& Property->ContainerPtrToValuePtr<void>(Owner) == Reference->Address;
}

bool FPyWrapperSparseMulticastDelegate::ValidateInternalState(FPyWrapperSparseMulticastDelegate* InSelf)
{
	if (!PyUtil::IsWrappedValueMemoryValid(reinterpret_cast<PyObject*>(InSelf)) || !IsSparseDelegateValid(InSelf))
	{
		PyUtil::SetPythonError(PyExc_Exception, InSelf, TEXT("Sparse delegate is no longer valid as its owner or property has been destroyed"));
		return false;
	}
	return true;
}

const FMulticastScriptDelegate& FPyWrapperSparseMulticastDelegate::GetDelegate(FPyWrapperSparseMulticastDelegate* InSelf)
{
	if (const FSparseDelegateReference* Reference = InSelf->Storage.TryGet<FSparseDelegateReference>())
	{
		const FMulticastScriptDelegate* Delegate = Reference->Property->GetMulticastDelegate(Reference->Address);
		static const FMulticastScriptDelegate EmptyDelegate;
		return Delegate ? *Delegate : EmptyDelegate;
	}
	return InSelf->Storage.Get<FMulticastScriptDelegate>();
}

static bool IsSparseMulticastDelegate(const FPyWrapperMulticastDelegateBase* InSelf)
{
	return PyObject_TypeCheck(InSelf, &PyWrapperSparseMulticastDelegateType) != 0;
}

FPyWrapperMulticastDelegateBase* FPyWrapperMulticastDelegateBase::New(PyTypeObject* InType)
{
	if (PyType_IsSubtype(InType, &PyWrapperSparseMulticastDelegateType))
	{
		return FPyWrapperSparseMulticastDelegate::New(InType);
	}
	// The public common base has no payload; direct construction produces its inline subtype.
	return FPyWrapperMulticastDelegate::New(InType == &PyWrapperMulticastDelegateType ? &PyWrapperInlineMulticastDelegateType : InType);
}

void FPyWrapperMulticastDelegateBase::Free(FPyWrapperMulticastDelegateBase* InSelf)
{
	if (IsSparseMulticastDelegate(InSelf))
	{
		FPyWrapperSparseMulticastDelegate::Free(static_cast<FPyWrapperSparseMulticastDelegate*>(InSelf));
	}
	else
	{
		FPyWrapperMulticastDelegate::Free(static_cast<FPyWrapperMulticastDelegate*>(InSelf));
	}
}

int FPyWrapperMulticastDelegateBase::Init(FPyWrapperMulticastDelegateBase* InSelf)
{
	return IsSparseMulticastDelegate(InSelf)
		? FPyWrapperSparseMulticastDelegate::Init(static_cast<FPyWrapperSparseMulticastDelegate*>(InSelf))
		: FPyWrapperMulticastDelegate::Init(static_cast<FPyWrapperMulticastDelegate*>(InSelf));
}

bool FPyWrapperMulticastDelegateBase::ValidateInternalState(FPyWrapperMulticastDelegateBase* InSelf)
{
	return IsSparseMulticastDelegate(InSelf)
		? FPyWrapperSparseMulticastDelegate::ValidateInternalState(static_cast<FPyWrapperSparseMulticastDelegate*>(InSelf))
		: FPyWrapperMulticastDelegate::ValidateInternalState(static_cast<FPyWrapperMulticastDelegate*>(InSelf));
}

const FMulticastScriptDelegate& FPyWrapperMulticastDelegateBase::GetDelegate(FPyWrapperMulticastDelegateBase* InSelf)
{
	return IsSparseMulticastDelegate(InSelf)
		? FPyWrapperSparseMulticastDelegate::GetDelegate(static_cast<FPyWrapperSparseMulticastDelegate*>(InSelf))
		: FPyWrapperMulticastDelegate::GetDelegate(static_cast<FPyWrapperMulticastDelegate*>(InSelf));
}

bool FPyWrapperMulticastDelegateBase::IsOwned(FPyWrapperMulticastDelegateBase* InSelf)
{
	if (IsSparseMulticastDelegate(InSelf))
	{
		return static_cast<FPyWrapperSparseMulticastDelegate*>(InSelf)->Storage.IsType<FMulticastScriptDelegate>();
	}
	const FPyWrapperMulticastDelegate* Self = static_cast<FPyWrapperMulticastDelegate*>(InSelf);
	return Self->DelegateInstance == &Self->InternalDelegateInstance;
}

bool FPyWrapperMulticastDelegateBase::MutateDelegate(FPyWrapperMulticastDelegateBase* InSelf, TFunctionRef<void(FMulticastScriptDelegate&)> InMutation)
{
	// Argument conversion and callable equality can execute Python and invalidate the owner.
	if (!ValidateInternalState(InSelf))
	{
		return false;
	}
	if (IsSparseMulticastDelegate(InSelf))
	{
		FPyWrapperSparseMulticastDelegate* Self = static_cast<FPyWrapperSparseMulticastDelegate*>(InSelf);
		if (const FPyWrapperSparseMulticastDelegate::FSparseDelegateReference* Reference = Self->Storage.TryGet<FPyWrapperSparseMulticastDelegate::FSparseDelegateReference>())
		{
			FMulticastScriptDelegate Delegate = GetDelegate(InSelf);
			InMutation(Delegate);
			Reference->Property->SetMulticastDelegate(Reference->Address, MoveTemp(Delegate));
		}
		else
		{
			InMutation(Self->Storage.Get<FMulticastScriptDelegate>());
		}
	}
	else
	{
		InMutation(*static_cast<FPyWrapperMulticastDelegate*>(InSelf)->DelegateInstance);
	}
	return true;
}

PyObject* FPyWrapperMulticastDelegateBase::Copy(FPyWrapperMulticastDelegateBase* InSelf)
{
	if (!ValidateInternalState(InSelf))
	{
		return nullptr;
	}
	FMulticastScriptDelegate Delegate = GetDelegate(InSelf);
	FPyWrapperMulticastDelegateBasePtr Copy = FPyWrapperMulticastDelegateBasePtr::StealReference(New(Py_TYPE(InSelf)));
	if (!Copy)
	{
		return nullptr;
	}
	const int InitResult = IsSparseMulticastDelegate(InSelf)
		? FPyWrapperSparseMulticastDelegate::Init(static_cast<FPyWrapperSparseMulticastDelegate*>(Copy.GetPtr()), Delegate)
		: FPyWrapperMulticastDelegate::Init(static_cast<FPyWrapperMulticastDelegate*>(Copy.GetPtr()), FPyWrapperOwnerContext(), &Delegate, EPyConversionMethod::Copy);
	return InitResult == 0 ? reinterpret_cast<PyObject*>(Copy.Release()) : nullptr;
}

FPyWrapperMulticastDelegateBase* FPyWrapperMulticastDelegateBase::CastPyObject(PyObject* InPyObject, FPyConversionResult* OutCastResult)
{
	return PyDelegateUtil::CastPyObject<FPyWrapperMulticastDelegateBase>(InPyObject, &PyWrapperMulticastDelegateType, nullptr, OutCastResult);
}

FPyWrapperMulticastDelegateBase* FPyWrapperMulticastDelegateBase::CastPyObject(PyObject* InPyObject, PyTypeObject* InType, FPyConversionResult* OutCastResult)
{
	return PyDelegateUtil::CastPyObject<FPyWrapperMulticastDelegateBase>(InPyObject, &PyWrapperMulticastDelegateType, InType, OutCastResult);
}

PyObject* FPyWrapperMulticastDelegateBase::CallDelegate(FPyWrapperMulticastDelegateBase* InSelf, PyObject* InArgs)
{
	return TPyWrapperDelegateInvocation<FPyWrapperMulticastDelegateBase, FPyWrapperMulticastDelegateMetaData, FMulticastScriptDelegate>::CallDelegate(InSelf, InArgs);
}


PyTypeObject InitializePyWrapperDelegateType()
{
	struct FFuncs
	{
		static PyObject* New(PyTypeObject* InType, PyObject* InArgs, PyObject* InKwds)
		{
			return (PyObject*)FPyWrapperDelegate::New(InType);
		}

		static void Dealloc(FPyWrapperDelegate* InSelf)
		{
			FPyWrapperDelegate::Free(InSelf);
		}

		static int Init(FPyWrapperDelegate* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			const int BaseInit = FPyWrapperDelegate::Init(InSelf);
			if (BaseInit != 0)
			{
				return BaseInit;
			}

			const PyDelegateUtil::TBindScope<FPyWrapperDelegateMetaData, FPyWrapperDelegate> BindScope(InSelf);
			const PyGenUtil::FGeneratedWrappedFunction& DelegateSignature = FPyWrapperDelegateMetaData::GetDelegateSignature(InSelf);
			const UClass* PythonCallableForDelegateClass = FPyWrapperDelegateMetaData::GetPythonCallableForDelegateClass(InSelf);

			const int32 ArgsCount = PyTuple_Size(InArgs);
			if (ArgsCount == 1)
			{
				// One argument is assumed to be a callable
				FScriptDelegate Delegate;
				if (!PyDelegateUtil::PythonArgsToDelegate_Callable(InArgs, DelegateSignature, PythonCallableForDelegateClass, Delegate, TEXT("call"), *PyUtil::GetErrorContext(InSelf)))
				{
					BindScope.ReplaceErrorIfTypeRebuilt(InSelf);
					return -1;
				}
				if (BindScope.WasTypeRebuilt(InSelf))
				{
					BindScope.SetTypeRebuiltError(InSelf);
					return -1;
				}
				// Inspecting the callable can run Python that destroys the owner or reinitializes this wrapper, which detaches it from its owner by design so the bind goes to its own storage
				if (!FPyWrapperDelegate::ValidateInternalState(InSelf))
				{
					return -1;
				}
				*InSelf->DelegateInstance = Delegate;
			}
			else if (ArgsCount > 0)
			{
				// Anything else is assumed to be an object and name pair
				if (!PyDelegateUtil::PythonArgsToDelegate_ObjectAndName(InArgs, DelegateSignature, *InSelf->DelegateInstance, TEXT("call"), *PyUtil::GetErrorContext(InSelf)))
				{
					return -1;
				}
				PyDelegateUtil::AddPythonBoundFunctionName(DelegateSignature, *InSelf->DelegateInstance);
			}

			return 0;
		}

		static PyObject* Str(FPyWrapperDelegate* InSelf)
		{
			if (!FPyWrapperDelegate::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			return PyUnicode_FromFormat("<Delegate '%s' (%p) %s>", TCHAR_TO_UTF8(*PyUtil::GetFriendlyTypename(InSelf)), InSelf->DelegateInstance, TCHAR_TO_UTF8(*InSelf->DelegateInstance->ToString<UObject>()));
		}

		static PyObject* Call(FPyWrapperDelegate* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			if (InKwds && PyDict_Size(InKwds) != 0)
			{
				PyUtil::SetPythonError(PyExc_Exception, InSelf, TEXT("Cannot call a delegate with keyword arguments"));
				return nullptr;
			}

			return FPyWrapperDelegate::CallDelegate(InSelf, InArgs);
		}
	};

	struct FNumberFuncs
	{
		static int Bool(FPyWrapperDelegate* InSelf)
		{
			if (!FPyWrapperDelegate::ValidateInternalState(InSelf))
			{
				return -1;
			}

			return InSelf->DelegateInstance->IsBound() ? 1 : 0;
		}
	};

	struct FMethods
	{
		static PyObject* Cast(PyTypeObject* InType, PyObject* InArgs)
		{
			PyObject* PyObj = nullptr;
			if (PyArg_ParseTuple(InArgs, "O:cast", &PyObj))
			{
				PyObject* PyCastResult = (PyObject*)FPyWrapperDelegate::CastPyObject(PyObj, InType);
				if (!PyCastResult)
				{
					PyUtil::SetPythonError(PyExc_TypeError, InType, *FString::Printf(TEXT("Cannot cast type '%s' to '%s'"), *PyUtil::GetFriendlyTypename(PyObj), *PyUtil::GetFriendlyTypename(InType)));
				}
				return PyCastResult;
			}

			return nullptr;
		}

		static PyObject* Copy(FPyWrapperDelegate* InSelf)
		{
			if (!FPyWrapperDelegate::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			const PyGenUtil::FGeneratedWrappedFunction& DelegateSignature = FPyWrapperDelegateMetaData::GetDelegateSignature(InSelf);
			return (PyObject*)FPyWrapperDelegateFactory::Get().CreateInstance(DelegateSignature.Func, InSelf->DelegateInstance, FPyWrapperOwnerContext(), EPyConversionMethod::Copy);
		}

		static PyObject* IsBound(FPyWrapperDelegate* InSelf)
		{
			if (!FPyWrapperDelegate::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			if (InSelf->DelegateInstance->IsBound())
			{
				Py_RETURN_TRUE;
			}

			Py_RETURN_FALSE;
		}

		static PyObject* BindDelegate(FPyWrapperDelegate* InSelf, PyObject* InArgs)
		{
			if (!FPyWrapperDelegate::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			PyObject* PyObj = nullptr;
			if (!PyArg_ParseTuple(InArgs, "O:bind_delegate", &PyObj))
			{
				return nullptr;
			}

			FPyWrapperDelegatePtr PyOtherDelegate = FPyWrapperDelegatePtr::StealReference(FPyWrapperDelegate::CastPyObject(PyObj, Py_TYPE(InSelf)));
			if (!PyOtherDelegate)
			{
				PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert argument 0 (%s) to '%s'"), *PyUtil::GetFriendlyTypename(PyObj), *PyUtil::GetFriendlyTypename(InSelf)));
				return nullptr;
			}

			*InSelf->DelegateInstance = *PyOtherDelegate->DelegateInstance;

			Py_RETURN_NONE;
		}

		static PyObject* BindFunction(FPyWrapperDelegate* InSelf, PyObject* InArgs)
		{
			if (!FPyWrapperDelegate::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			const PyGenUtil::FGeneratedWrappedFunction& DelegateSignature = FPyWrapperDelegateMetaData::GetDelegateSignature(InSelf);
			if (!PyDelegateUtil::PythonArgsToDelegate_ObjectAndName(InArgs, DelegateSignature, *InSelf->DelegateInstance, TEXT("bind_function"), *PyUtil::GetErrorContext(InSelf)))
			{
				return nullptr;
			}

			PyDelegateUtil::AddPythonBoundFunctionName(DelegateSignature, *InSelf->DelegateInstance);

			Py_RETURN_NONE;
		}

		static PyObject* BindCallable(FPyWrapperDelegate* InSelf, PyObject* InArgs)
		{
			if (!FPyWrapperDelegate::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			const PyDelegateUtil::TBindScope<FPyWrapperDelegateMetaData, FPyWrapperDelegate> BindScope(InSelf);
			const PyGenUtil::FGeneratedWrappedFunction& DelegateSignature = FPyWrapperDelegateMetaData::GetDelegateSignature(InSelf);
			const UClass* PythonCallableForDelegateClass = FPyWrapperDelegateMetaData::GetPythonCallableForDelegateClass(InSelf);
			FScriptDelegate Delegate;
			if (!PyDelegateUtil::PythonArgsToDelegate_Callable(InArgs, DelegateSignature, PythonCallableForDelegateClass, Delegate, TEXT("bind_callable"), *PyUtil::GetErrorContext(InSelf)))
			{
				BindScope.ReplaceErrorIfTypeRebuilt(InSelf);
				return nullptr;
			}
			if (BindScope.WasTypeRebuilt(InSelf))
			{
				BindScope.SetTypeRebuiltError(InSelf);
				return nullptr;
			}
			// Inspecting the callable can run Python that destroys the owner or reinitializes this wrapper, which detaches it from its owner by design so the bind goes to its own storage
			if (!FPyWrapperDelegate::ValidateInternalState(InSelf))
			{
				return nullptr;
			}
			*InSelf->DelegateInstance = Delegate;

			Py_RETURN_NONE;
		}

		static PyObject* Unbind(FPyWrapperDelegate* InSelf)
		{
			if (!FPyWrapperDelegate::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			InSelf->DelegateInstance->Unbind();

			Py_RETURN_NONE;
		}

		static PyObject* Execute(FPyWrapperDelegate* InSelf, PyObject* InArgs)
		{
			return FPyWrapperDelegate::CallDelegate(InSelf, InArgs);
		}

		static PyObject* ExecuteIfBound(FPyWrapperDelegate* InSelf, PyObject* InArgs)
		{
			if (!FPyWrapperDelegate::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			if (InSelf->DelegateInstance->IsBound())
			{
				return FPyWrapperDelegate::CallDelegate(InSelf, InArgs);
			}

			Py_RETURN_NONE;
		}
	};

	// NOTE: The delegate couldn't be strictly type-hinted. The exact return/param types of the delegate are unknown here. In Python 3.11, we should be able
	//       to use typing.Self for return type of __copy__() and copy() methods.
	//       _T = typing.TypeVar('_T') and Type/Any/Callable/Union are defines by the Python typing module.
	static PyMethodDef PyMethods[] = {
		{ "cast", PyCFunctionCast(&FMethods::Cast), METH_VARARGS | METH_CLASS, "cast(cls: Type[_T], object: object) -> _T -- cast the given object to this Unreal delegate type" },
		{ "__copy__", PyCFunctionCast(&FMethods::Copy), METH_NOARGS, "__copy__(self) -> Any -- copy this Unreal delegate" },
		{ "copy", PyCFunctionCast(&FMethods::Copy), METH_NOARGS, "copy(self) -> Any -- copy this Unreal delegate" },
		{ "is_bound", PyCFunctionCast(&FMethods::IsBound), METH_NOARGS, "is_bound(self) -> bool -- is this Unreal delegate bound to something?" },
		{ "bind_delegate", PyCFunctionCast(&FMethods::BindDelegate), METH_VARARGS, "bind_delegate(self, delegate: DelegateBase) -> None -- bind this Unreal delegate to the same object and function as another delegate" },
		{ "bind_function", PyCFunctionCast(&FMethods::BindFunction), METH_VARARGS, "bind_function(self, obj: Object, name: Union[Name, str]) -> None -- bind this Unreal delegate to a named Unreal function on the given object instance" },
		{ "bind_callable", PyCFunctionCast(&FMethods::BindCallable), METH_VARARGS, "bind_callable(self, callable: Callable[..., Any]) -> None -- bind this Unreal delegate to a Python callable" },
		{ "unbind", PyCFunctionCast(&FMethods::Unbind), METH_NOARGS, "unbind(self) -> None -- unbind this Unreal delegate" },
		{ "execute", PyCFunctionCast(&FMethods::Execute), METH_VARARGS, "execute(self, *args: Any) -> Any -- call this Unreal delegate, but error if it's unbound" },
		{ "execute_if_bound", PyCFunctionCast(&FMethods::ExecuteIfBound), METH_VARARGS, "x.execute_if_bound(self, *args: Any) -> Any -- call this Unreal delegate, but only if it's bound to something" },
		{ nullptr, nullptr, 0, nullptr }
	};

	PyTypeObject PyType = {
		PyVarObject_HEAD_INIT(nullptr, 0)
		"DelegateBase", /* tp_name */
		sizeof(FPyWrapperDelegate), /* tp_basicsize */
	};

	PyType.tp_base = &PyWrapperBaseType;
	PyType.tp_new = (newfunc)&FFuncs::New;
	PyType.tp_dealloc = (destructor)&FFuncs::Dealloc;
	PyType.tp_init = (initproc)&FFuncs::Init;
	PyType.tp_str = (reprfunc)&FFuncs::Str;
	PyType.tp_repr = (reprfunc)&FFuncs::Str;
	PyType.tp_call = (ternaryfunc)&FFuncs::Call;

	PyType.tp_methods = PyMethods;

	PyType.tp_flags = Py_TPFLAGS_DEFAULT;
	PyType.tp_doc = "Type for all Unreal exposed delegate instances";

	static PyNumberMethods PyNumber;
	PyNumber.nb_bool = (inquiry)&FNumberFuncs::Bool;
	PyType.tp_as_number = &PyNumber;

	return PyType;
}

static TStrongObjectPtr<UPythonCallableForDelegate> FindCallableProxy(FPyWrapperMulticastDelegateBase* InSelf, PyObject* InCallable)
{
	// Python equality may clear the delegate and run GC, so keep every candidate alive during the search.
	TArray<TStrongObjectPtr<UPythonCallableForDelegate>> Proxies;
	for (UObject* Object : FPyWrapperMulticastDelegateBase::GetDelegate(InSelf).GetAllObjects())
	{
		if (UPythonCallableForDelegate* Proxy = Cast<UPythonCallableForDelegate>(Object))
		{
			Proxies.Emplace(Proxy);
		}
	}
	for (TStrongObjectPtr<UPythonCallableForDelegate>& Proxy : Proxies)
	{
		if (Proxy->GetCallable() && PyDelegateUtil::AreCallablesEqual(Proxy->GetCallable(), InCallable))
		{
			return MoveTemp(Proxy);
		}
	}
	return TStrongObjectPtr<UPythonCallableForDelegate>();
}

PyTypeObject InitializePyWrapperMulticastDelegateType()
{
	struct FFuncs
	{
		static PyObject* New(PyTypeObject* InType, PyObject* InArgs, PyObject* InKwds)
		{
			return (PyObject*)FPyWrapperMulticastDelegateBase::New(InType);
		}

		static void Dealloc(FPyWrapperMulticastDelegateBase* InSelf)
		{
			FPyWrapperMulticastDelegateBase::Free(InSelf);
		}

		static int Init(FPyWrapperMulticastDelegateBase* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			const int BaseInit = FPyWrapperMulticastDelegateBase::Init(InSelf);
			if (BaseInit != 0)
			{
				return BaseInit;
			}

			if (PyTuple_Size(InArgs) > 0)
			{
				const PyGenUtil::FGeneratedWrappedFunction& DelegateSignature = FPyWrapperMulticastDelegateMetaData::GetDelegateSignature(InSelf);

				FScriptDelegate Delegate;
				if (!PyDelegateUtil::PythonArgsToDelegate_ObjectAndName(InArgs, DelegateSignature, Delegate, TEXT("call"), *PyUtil::GetErrorContext(InSelf)))
				{
					return -1;
				}
				if (!FPyWrapperMulticastDelegateBase::MutateDelegate(InSelf, [&Delegate](FMulticastScriptDelegate& InDelegate)
				{
					InDelegate.Add(Delegate);
				}))
				{
					return -1;
				}
				PyDelegateUtil::AddPythonBoundFunctionName(DelegateSignature, Delegate);
			}

			return 0;
		}

		static PyObject* Str(FPyWrapperMulticastDelegateBase* InSelf)
		{
			if (!FPyWrapperMulticastDelegateBase::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			return PyUnicode_FromFormat("<Multicast delegate '%s' (%p) %s>", TCHAR_TO_UTF8(*PyUtil::GetFriendlyTypename(InSelf)), InSelf, TCHAR_TO_UTF8(*FPyWrapperMulticastDelegateBase::GetDelegate(InSelf).ToString<UObject>()));
		}

		static PyObject* Call(FPyWrapperMulticastDelegateBase* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			if (InKwds && PyDict_Size(InKwds) != 0)
			{
				PyUtil::SetPythonError(PyExc_Exception, InSelf, TEXT("Cannot call a delegate with keyword arguments"));
				return nullptr;
			}

			return FPyWrapperMulticastDelegateBase::CallDelegate(InSelf, InArgs);
		}
	};

	struct FNumberFuncs
	{
		static int Bool(FPyWrapperMulticastDelegateBase* InSelf)
		{
			if (!FPyWrapperMulticastDelegateBase::ValidateInternalState(InSelf))
			{
				return -1;
			}

			return FPyWrapperMulticastDelegateBase::GetDelegate(InSelf).IsBound() ? 1 : 0;
		}
	};

	struct FMethods
	{
		static PyObject* Cast(PyTypeObject* InType, PyObject* InArgs)
		{
			PyObject* PyObj = nullptr;
			if (PyArg_ParseTuple(InArgs, "O:cast", &PyObj))
			{
				PyObject* PyCastResult = (PyObject*)FPyWrapperMulticastDelegateBase::CastPyObject(PyObj, InType);
				if (!PyCastResult)
				{
					PyUtil::SetPythonError(PyExc_TypeError, InType, *FString::Printf(TEXT("Cannot cast type '%s' to '%s'"), *PyUtil::GetFriendlyTypename(PyObj), *PyUtil::GetFriendlyTypename(InType)));
				}
				return PyCastResult;
			}

			return nullptr;
		}

		static PyObject* Copy(FPyWrapperMulticastDelegateBase* InSelf)
		{
			return FPyWrapperMulticastDelegateBase::Copy(InSelf);
		}

		static PyObject* IsBound(FPyWrapperMulticastDelegateBase* InSelf)
		{
			if (!FPyWrapperMulticastDelegateBase::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			if (FPyWrapperMulticastDelegateBase::GetDelegate(InSelf).IsBound())
			{
				Py_RETURN_TRUE;
			}

			Py_RETURN_FALSE;
		}

		static PyObject* AddFunction(FPyWrapperMulticastDelegateBase* InSelf, PyObject* InArgs)
		{
			if (!FPyWrapperMulticastDelegateBase::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			const PyGenUtil::FGeneratedWrappedFunction& DelegateSignature = FPyWrapperMulticastDelegateMetaData::GetDelegateSignature(InSelf);

			FScriptDelegate Delegate;
			if (!PyDelegateUtil::PythonArgsToDelegate_ObjectAndName(InArgs, DelegateSignature, Delegate, TEXT("add_function"), *PyUtil::GetErrorContext(InSelf)))
			{
				return nullptr;
			}

			if (!FPyWrapperMulticastDelegateBase::MutateDelegate(InSelf, [&Delegate](FMulticastScriptDelegate& InDelegate)
			{
				InDelegate.Add(Delegate);
			}))
			{
				return nullptr;
			}

			PyDelegateUtil::AddPythonBoundFunctionName(DelegateSignature, Delegate);

			Py_RETURN_NONE;
		}

		static PyObject* AddCallable(FPyWrapperMulticastDelegateBase* InSelf, PyObject* InArgs)
		{
			if (!FPyWrapperMulticastDelegateBase::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			const PyDelegateUtil::TBindScope<FPyWrapperMulticastDelegateMetaData, FPyWrapperMulticastDelegateBase> BindScope(InSelf);
			const PyGenUtil::FGeneratedWrappedFunction& DelegateSignature = FPyWrapperMulticastDelegateMetaData::GetDelegateSignature(InSelf);
			const UClass* PythonCallableForDelegateClass = FPyWrapperMulticastDelegateMetaData::GetPythonCallableForDelegateClass(InSelf);

			FScriptDelegate Delegate;
			if (!PyDelegateUtil::PythonArgsToDelegate_Callable(InArgs, DelegateSignature, PythonCallableForDelegateClass, Delegate, TEXT("add_callable"), *PyUtil::GetErrorContext(InSelf)))
			{
				BindScope.ReplaceErrorIfTypeRebuilt(InSelf);
				return nullptr;
			}
			if (BindScope.WasTypeRebuilt(InSelf))
			{
				BindScope.SetTypeRebuiltError(InSelf);
				return nullptr;
			}

			if (!FPyWrapperMulticastDelegateBase::MutateDelegate(InSelf, [&Delegate](FMulticastScriptDelegate& InDelegate)
			{
				InDelegate.Add(Delegate);
			}))
			{
				return nullptr;
			}

			Py_RETURN_NONE;
		}

		static PyObject* AddFunctionUnique(FPyWrapperMulticastDelegateBase* InSelf, PyObject* InArgs)
		{
			if (!FPyWrapperMulticastDelegateBase::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			const PyGenUtil::FGeneratedWrappedFunction& DelegateSignature = FPyWrapperMulticastDelegateMetaData::GetDelegateSignature(InSelf);

			FScriptDelegate Delegate;
			if (!PyDelegateUtil::PythonArgsToDelegate_ObjectAndName(InArgs, DelegateSignature, Delegate, TEXT("add_function_unique"), *PyUtil::GetErrorContext(InSelf)))
			{
				return nullptr;
			}

			if (!FPyWrapperMulticastDelegateBase::MutateDelegate(InSelf, [&Delegate](FMulticastScriptDelegate& InDelegate)
			{
				InDelegate.AddUnique(Delegate);
			}))
			{
				return nullptr;
			}

			PyDelegateUtil::AddPythonBoundFunctionName(DelegateSignature, Delegate);

			Py_RETURN_NONE;
		}

		static PyObject* AddCallableUnique(FPyWrapperMulticastDelegateBase* InSelf, PyObject* InArgs)
		{
			if (!FPyWrapperMulticastDelegateBase::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			// We need to search for an entry using the current callable rather than use the normal AddUnique function, 
			// as that only checks the object and function name and each Python callable proxy is its own instance
			PyObject* PyCallable = nullptr;
			if (!PyDelegateUtil::PythonArgsToPythonCallable(InArgs, PyCallable, TEXT("add_callable_unique"), *PyUtil::GetErrorContext(InSelf)))
			{
				return nullptr;
			}

			const TStrongObjectPtr<UPythonCallableForDelegate> ExistingCallableProxy = FindCallableProxy(InSelf, PyCallable);
			// Equality may have removed the matching proxy from the current bindings.
			if (!FPyWrapperMulticastDelegateBase::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			if (!ExistingCallableProxy || !FPyWrapperMulticastDelegateBase::GetDelegate(InSelf).Contains(ExistingCallableProxy.Get(), UPythonCallableForDelegate::GeneratedFuncName))
			{
				const PyDelegateUtil::TBindScope<FPyWrapperMulticastDelegateMetaData, FPyWrapperMulticastDelegateBase> BindScope(InSelf);
				const PyGenUtil::FGeneratedWrappedFunction& DelegateSignature = FPyWrapperMulticastDelegateMetaData::GetDelegateSignature(InSelf);
				const UClass* PythonCallableForDelegateClass = FPyWrapperMulticastDelegateMetaData::GetPythonCallableForDelegateClass(InSelf);

				FScriptDelegate Delegate;
				if (!PyDelegateUtil::PythonCallableToDelegate(PyCallable, DelegateSignature, PythonCallableForDelegateClass, Delegate, *PyUtil::GetErrorContext(InSelf)))
				{
					BindScope.ReplaceErrorIfTypeRebuilt(InSelf);
					return nullptr;
				}
				if (BindScope.WasTypeRebuilt(InSelf))
				{
					BindScope.SetTypeRebuiltError(InSelf);
					return nullptr;
				}

				if (!FPyWrapperMulticastDelegateBase::MutateDelegate(InSelf, [&Delegate](FMulticastScriptDelegate& InDelegate)
				{
					InDelegate.Add(Delegate);
				}))
				{
					return nullptr;
				}
			}

			Py_RETURN_NONE;
		}

		static PyObject* RemoveFunction(FPyWrapperMulticastDelegateBase* InSelf, PyObject* InArgs)
		{
			if (!FPyWrapperMulticastDelegateBase::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			const PyGenUtil::FGeneratedWrappedFunction& DelegateSignature = FPyWrapperMulticastDelegateMetaData::GetDelegateSignature(InSelf);

			FScriptDelegate Delegate;
			if (!PyDelegateUtil::PythonArgsToDelegate_ObjectAndName(InArgs, DelegateSignature, Delegate, TEXT("remove_function"), *PyUtil::GetErrorContext(InSelf)))
			{
				return nullptr;
			}

			if (!FPyWrapperMulticastDelegateBase::MutateDelegate(InSelf, [&Delegate](FMulticastScriptDelegate& InDelegate)
			{
				InDelegate.Remove(Delegate);
			}))
			{
				return nullptr;
			}

			Py_RETURN_NONE;
		}

		static PyObject* RemoveCallable(FPyWrapperMulticastDelegateBase* InSelf, PyObject* InArgs)
		{
			if (!FPyWrapperMulticastDelegateBase::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			// We need to search for an entry using the current callable rather than use the normal Remove function, 
			// as that only checks the object and function name and each Python callable proxy is its own instance
			PyObject* PyCallable = nullptr;
			if (!PyDelegateUtil::PythonArgsToPythonCallable(InArgs, PyCallable, TEXT("remove_callable"), *PyUtil::GetErrorContext(InSelf)))
			{
				return nullptr;
			}

			const TStrongObjectPtr<UPythonCallableForDelegate> PythonCallableForDelegateToRemove = FindCallableProxy(InSelf, PyCallable);

			if (PythonCallableForDelegateToRemove)
			{
				if (!FPyWrapperMulticastDelegateBase::MutateDelegate(InSelf, [&PythonCallableForDelegateToRemove](FMulticastScriptDelegate& InDelegate)
				{
					InDelegate.RemoveAll(PythonCallableForDelegateToRemove.Get());
				}))
				{
					return nullptr;
				}
			}

			Py_RETURN_NONE;
		}

		static PyObject* RemoveObject(FPyWrapperMulticastDelegateBase* InSelf, PyObject* InArgs)
		{
			if (!FPyWrapperMulticastDelegateBase::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			PyObject* PyObj = nullptr;
			if (!PyArg_ParseTuple(InArgs, "O:remove_object", &PyObj))
			{
				return nullptr;
			}

			UObject* Obj = nullptr;
			if (!PyConversion::Nativize(PyObj, Obj))
			{
				return nullptr;
			}

			if (!FPyWrapperMulticastDelegateBase::MutateDelegate(InSelf, [&Obj](FMulticastScriptDelegate& InDelegate)
			{
				InDelegate.RemoveAll(Obj);
			}))
			{
				return nullptr;
			}

			Py_RETURN_NONE;
		}

		static PyObject* ContainsFunction(FPyWrapperMulticastDelegateBase* InSelf, PyObject* InArgs)
		{
			if (!FPyWrapperMulticastDelegateBase::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			const PyGenUtil::FGeneratedWrappedFunction& DelegateSignature = FPyWrapperMulticastDelegateMetaData::GetDelegateSignature(InSelf);

			FScriptDelegate Delegate;
			if (!PyDelegateUtil::PythonArgsToDelegate_ObjectAndName(InArgs, DelegateSignature, Delegate, TEXT("contains_function"), *PyUtil::GetErrorContext(InSelf)))
			{
				return nullptr;
			}

			if (!FPyWrapperMulticastDelegateBase::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			if (FPyWrapperMulticastDelegateBase::GetDelegate(InSelf).Contains(Delegate))
			{
				Py_RETURN_TRUE;
			}

			Py_RETURN_FALSE;
		}

		static PyObject* ContainsCallable(FPyWrapperMulticastDelegateBase* InSelf, PyObject* InArgs)
		{
			if (!FPyWrapperMulticastDelegateBase::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			// We need to search for an entry using the current callable rather than use the normal Contains function, 
			// as that only checks the object and function name and each Python callable proxy is its own instance
			PyObject* PyCallable = nullptr;
			if (!PyDelegateUtil::PythonArgsToPythonCallable(InArgs, PyCallable, TEXT("contains_callable"), *PyUtil::GetErrorContext(InSelf)))
			{
				return nullptr;
			}

			if (FindCallableProxy(InSelf, PyCallable))
			{
				Py_RETURN_TRUE;
			}

			Py_RETURN_FALSE;
		}

		static PyObject* Clear(FPyWrapperMulticastDelegateBase* InSelf)
		{
			if (!FPyWrapperMulticastDelegateBase::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			if (!FPyWrapperMulticastDelegateBase::MutateDelegate(InSelf, [](FMulticastScriptDelegate& InDelegate)
			{
				InDelegate.Clear();
			}))
			{
				return nullptr;
			}

			Py_RETURN_NONE;
		}

		static PyObject* Broadcast(FPyWrapperMulticastDelegateBase* InSelf, PyObject* InArgs)
		{
			return FPyWrapperMulticastDelegateBase::CallDelegate(InSelf, InArgs);
		}
	};
	// NOTE: The multicast delegate couldn't be strictly type-hinted. The exact param types of the delegate are unknown here. In Python 3.11, we should be able
	//       to use typing.Self for return type of __copy__() and copy() methods.
	//       _T = typing.TypeVar('_T') and Type/Any/Callable/Union are defines by the Python typing module.
	static PyMethodDef PyMethods[] = {
		{ "cast", PyCFunctionCast(&FMethods::Cast), METH_VARARGS | METH_CLASS, "cast(cls: Type[_T], object: object) -> _T -- cast the given object to this Unreal delegate type" },
		{ "__copy__", PyCFunctionCast(&FMethods::Copy), METH_NOARGS, "__copy__(self) -> Any -- copy this Unreal delegate" },
		{ "copy", PyCFunctionCast(&FMethods::Copy), METH_NOARGS, "copy(self) -> Any -- copy this Unreal delegate" },
		{ "is_bound", PyCFunctionCast(&FMethods::IsBound), METH_NOARGS, "is_bound(self) -> bool -- is this Unreal delegate bound to something?" },
		{ "add_function", PyCFunctionCast(&FMethods::AddFunction), METH_VARARGS, "add_function(self, obj: Object, name: Union[Name, str]) -> None -- add a binding to a named Unreal function on the given object instance to the invocation list of this Unreal delegate" },
		{ "add_callable", PyCFunctionCast(&FMethods::AddCallable), METH_VARARGS, "add_callable(self, callable: Callable[..., Any]) -> None -- add a binding to a Python callable to the invocation list of this Unreal delegate" },
		{ "add_function_unique", PyCFunctionCast(&FMethods::AddFunctionUnique), METH_VARARGS, "add_function_unique(self, obj: Object, name: Union[Name, str]) -> None -- add a unique binding to a named Unreal function on the given object instance to the invocation list of this Unreal delegate" },
		{ "add_callable_unique", PyCFunctionCast(&FMethods::AddCallableUnique), METH_VARARGS, "add_callable_unique(self, callable: Callable[..., Any]) -> None -- add a unique binding to a Python callable to the invocation list of this Unreal delegate" },
		{ "remove_function", PyCFunctionCast(&FMethods::RemoveFunction), METH_VARARGS, "remove_function(self, obj: Object, name: Union[Name, str]) -> None -- remove a binding to a named Unreal function on the given object instance from the invocation list of this Unreal delegate" },
		{ "remove_callable", PyCFunctionCast(&FMethods::RemoveCallable), METH_VARARGS, "remove_callable(self, callable: Callable[..., Any]) -> None -- remove a binding to a Python callable from the invocation list of this Unreal delegate" },
		{ "remove_object", PyCFunctionCast(&FMethods::RemoveObject), METH_VARARGS, "remove_object(self, obj: Object) -> None -- remove all bindings for the given object instance from the invocation list of this Unreal delegate" },
		{ "contains_function", PyCFunctionCast(&FMethods::ContainsFunction), METH_VARARGS, "contains_function(self, obj: Object, name: Union[Name, str]) -> bool -- does the invocation list of this Unreal delegate contain a binding to a named Unreal function on the given object instance" },
		{ "contains_callable", PyCFunctionCast(&FMethods::ContainsCallable), METH_VARARGS, "contains_callable(self, callable: Callable[..., Any]) -> bool -- does the invocation list of this Unreal delegate contain a binding to a Python callable" },
		{ "clear", PyCFunctionCast(&FMethods::Clear), METH_NOARGS, "x.clear() -> None -- clear the invocation list of this Unreal delegate" },
		{ "broadcast", PyCFunctionCast(&FMethods::Broadcast), METH_VARARGS, "x.broadcast(*args: Any) -> None -- invoke this Unreal multicast delegate" },
		{ nullptr, nullptr, 0, nullptr }
	};

	PyTypeObject PyType = {
		PyVarObject_HEAD_INIT(nullptr, 0)
		"MulticastDelegateBase", /* tp_name */
		sizeof(FPyWrapperMulticastDelegateBase), /* tp_basicsize */
	};

	PyType.tp_base = &PyWrapperBaseType;
	PyType.tp_new = (newfunc)&FFuncs::New;
	PyType.tp_dealloc = (destructor)&FFuncs::Dealloc;
	PyType.tp_init = (initproc)&FFuncs::Init;
	PyType.tp_str = (reprfunc)&FFuncs::Str;
	PyType.tp_repr = (reprfunc)&FFuncs::Str;
	PyType.tp_call = (ternaryfunc)&FFuncs::Call;

	PyType.tp_methods = PyMethods;

	PyType.tp_flags = Py_TPFLAGS_DEFAULT;
	PyType.tp_doc = "Type for all Unreal exposed multicast delegate instances";

	static PyNumberMethods PyNumber;
	PyNumber.nb_bool = (inquiry)&FNumberFuncs::Bool;
	PyType.tp_as_number = &PyNumber;

	return PyType;
}

static PyTypeObject InitializePyWrapperMulticastStorageType(const char* InName, const Py_ssize_t InSize)
{
	PyTypeObject PyType = {
		PyVarObject_HEAD_INIT(nullptr, 0)
		InName, /* tp_name */
		InSize, /* tp_basicsize */
	};
	PyType.tp_base = &PyWrapperMulticastDelegateType;
	PyType.tp_flags = Py_TPFLAGS_DEFAULT;
	return PyType;
}

PyTypeObject PyWrapperDelegateType = InitializePyWrapperDelegateType();
PyTypeObject PyWrapperMulticastDelegateType = InitializePyWrapperMulticastDelegateType();
PyTypeObject PyWrapperInlineMulticastDelegateType = InitializePyWrapperMulticastStorageType("InlineMulticastDelegateBase", sizeof(FPyWrapperMulticastDelegate));
PyTypeObject PyWrapperSparseMulticastDelegateType = InitializePyWrapperMulticastStorageType("SparseMulticastDelegateBase", sizeof(FPyWrapperSparseMulticastDelegate));

void FPyWrapperDelegateMetaData::AddInstanceReferencedObjects(FPyWrapperBase* Instance, FReferenceCollector& Collector)
{
	FPyWrapperDelegate* Self = static_cast<FPyWrapperDelegate*>(Instance);
	if (Self->DelegateInstance && PyUtil::IsWrappedValueMemoryValid((PyObject*)Self))
	{
		FPyReferenceCollector::AddReferencedObjectsFromDelegate(Collector, *Self->DelegateInstance);
	}
}

void FPyWrapperMulticastDelegateMetaData::AddInstanceReferencedObjects(FPyWrapperBase* Instance, FReferenceCollector& Collector)
{
	FPyWrapperMulticastDelegateBase* Self = static_cast<FPyWrapperMulticastDelegateBase*>(Instance);
	if (!PyUtil::IsWrappedValueMemoryValid(reinterpret_cast<PyObject*>(Self)))
	{
		return;
	}
	const bool bValidStorage = IsSparseMulticastDelegate(Self)
		? FPyWrapperSparseMulticastDelegate::IsSparseDelegateValid(static_cast<FPyWrapperSparseMulticastDelegate*>(Self), true)
		: static_cast<FPyWrapperMulticastDelegate*>(Self)->DelegateInstance != nullptr;
	if (bValidStorage)
	{
		FPyReferenceCollector::AddReferencedObjectsFromMulticastDelegate(Collector, FPyWrapperMulticastDelegateBase::GetDelegate(Self));
	}
}

#endif	// WITH_PYTHON

