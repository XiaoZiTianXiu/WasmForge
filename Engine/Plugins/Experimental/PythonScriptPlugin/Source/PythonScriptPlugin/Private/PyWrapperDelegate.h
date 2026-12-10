// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PyWrapperBase.h"
#include "PyPtr.h"
#include "PyWrapperOwnerContext.h"
#include "UObject/ObjectKey.h"
#include "UObject/FieldPath.h"
#include "Templates/Function.h"
#include "Misc/TVariant.h"

#include <atomic>

#include "PyWrapperDelegate.generated.h"

/**
 * UObject proxy base used to wrap a callable Python object so that it can be used with an Unreal delegate
 * @note This can't go inside the WITH_PYTHON block due to UHT parsing limitations (it doesn't understand that macro)
 */
UCLASS(HideDropDown)
class UPythonCallableForDelegate : public UObject, public IPythonResourceOwner
{
	GENERATED_BODY()

public:
	/** Name given to the generated function that we should bind to the Unreal delegate */
	static const FName GeneratedFuncName;

	/** Native function implementation used by the signature correct Unreal functions added to the derived classes (the ones that are bound to the delegate itself) */
	DECLARE_FUNCTION(CallPythonNative);

#if WITH_PYTHON

public:
	//~ UObject interface
	virtual void BeginDestroy() override;

	//~ IPythonResourceOwner interface
	virtual void ReleasePythonResources() override;

	/** Get the Python callable object on this instance (borrowed reference) */
	PyObject* GetCallable() const;

	/** Set the Python callable object on this instance */
	void SetCallable(PyObject* InCallable);

private:
	/** The callable Python callable object this object wraps (if any) */
	FPyObjectPtr PyCallable;

#else	// WITH_PYTHON

public:
	//~ IPythonResourceOwner interface
	virtual void ReleasePythonResources() override {}

#endif	// WITH_PYTHON
};

#if WITH_PYTHON

class FMulticastSparseDelegateProperty;

/** Python type for FPyWrapperDelegate */
extern PyTypeObject PyWrapperDelegateType;

/** Common Python interface for both multicast storage types. */
extern PyTypeObject PyWrapperMulticastDelegateType;

/** Python types with the concrete multicast storage layouts. */
extern PyTypeObject PyWrapperInlineMulticastDelegateType;
extern PyTypeObject PyWrapperSparseMulticastDelegateType;

/** Initialize the PyWrapperDelegate types and add them to the given Python module */
void InitializePyWrapperDelegate(PyGenUtil::FNativePythonModule& ModuleInfo);

/** Common ownership context without imposing an invocation-list layout. */
struct FPyWrapperDelegateBase : public FPyWrapperBase
{
	FPyWrapperOwnerContext OwnerContext;
};

/** Base type for pointer-backed Unreal delegate instances. */
template <typename DelegateType, typename BaseType = FPyWrapperDelegateBase>
struct TPyWrapperDelegate : public BaseType
{
	/** Wrapped delegate instance */
	DelegateType* DelegateInstance;

	/** Internal delegate instance (DelegateInstance is set to this when we own the instance) */
	DelegateType InternalDelegateInstance;

	/** Access the invocation list after validating the wrapper. */
	static const DelegateType& GetDelegate(TPyWrapperDelegate* InSelf)
	{
		return *InSelf->DelegateInstance;
	}
};

/** Base meta-data for all Unreal exposed delegate types */
template <typename WrapperType>
struct TPyWrapperDelegateMetaData : public FPyWrapperBaseMetaData
{
	PY_OVERRIDE_GETSET_METADATA(TPyWrapperDelegateMetaData)

	TPyWrapperDelegateMetaData()
		: PythonCallableForDelegateClass(nullptr)
	{
	}

	/** Get the delegate signature from the given type */
	static PyGenUtil::FGeneratedWrappedFunction& GetDelegateSignature(PyTypeObject* PyType)
	{
		TPyWrapperDelegateMetaData* PyWrapperMetaData = TPyWrapperDelegateMetaData::GetMetaData(PyType);
		static PyGenUtil::FGeneratedWrappedFunction NullDelegateSignature = PyGenUtil::FGeneratedWrappedFunction();
		return PyWrapperMetaData ? PyWrapperMetaData->DelegateSignature : NullDelegateSignature;
	}

	/** Get the delegate signature from the type of the given instance */
	static PyGenUtil::FGeneratedWrappedFunction& GetDelegateSignature(WrapperType* Instance)
	{
		return GetDelegateSignature(Py_TYPE(Instance));
	}

	/** Get the generated class type used to wrap Python callables for this delegate type */
	static const UClass* GetPythonCallableForDelegateClass(PyTypeObject* PyType)
	{
		TPyWrapperDelegateMetaData* PyWrapperMetaData = TPyWrapperDelegateMetaData::GetMetaData(PyType);
		return PyWrapperMetaData ? PyWrapperMetaData->PythonCallableForDelegateClass : nullptr;
	}

	/** Get the generated class type used to wrap Python callables for this delegate type */
	static const UClass* GetPythonCallableForDelegateClass(WrapperType* Instance)
	{
		return GetPythonCallableForDelegateClass(Py_TYPE(Instance));
	}

	/** Add object references from this type meta-data to the given collector */
	virtual void AddTypeReferencedObjects(FReferenceCollector& Collector) override
	{
		Collector.AddReferencedObject(DelegateSignature.Func);
		Collector.AddReferencedObject(PythonCallableForDelegateClass);
	}

	/** Get the reflection meta data type object associated with this wrapper type if there is one or nullptr if not. */
	virtual const UField* GetMetaType() const override
	{
		return DelegateSignature.Func;
	}

	/** Unreal function representing the signature for the delegate */
	PyGenUtil::FGeneratedWrappedFunction DelegateSignature;

	/** Generated class type used to wrap Python callables for this delegate type */
	TObjectPtr<const UClass> PythonCallableForDelegateClass;

	/** Calls through this meta-data that are still running, which keep it alive if its type is rebuilt meanwhile */
	std::atomic<int32> NumCallsInProgress = 0;
};

/** Type for all Unreal exposed delegate instances */
struct FPyWrapperDelegate : public TPyWrapperDelegate<FScriptDelegate>
{
	/** New this wrapper instance (called via tp_new for Python, or directly in C++) */
	static FPyWrapperDelegate* New(PyTypeObject* InType);

	/** Free this wrapper instance (called via tp_dealloc for Python) */
	static void Free(FPyWrapperDelegate* InSelf);

	/** Initialize this wrapper instance (called via tp_init for Python, or directly in C++) */
	static int Init(FPyWrapperDelegate* InSelf);

	/** Initialize this wrapper instance to the given value (called via tp_init for Python, or directly in C++) */
	static int Init(FPyWrapperDelegate* InSelf, const FPyWrapperOwnerContext& InOwnerContext, FScriptDelegate* InValue, const EPyConversionMethod InConversionMethod);

	/** Deinitialize this wrapper instance (called via Init and Free to restore the instance to its New state) */
	static void Deinit(FPyWrapperDelegate* InSelf);

	/** Called to validate the internal state of this wrapper instance prior to operating on it (should be called by all functions that expect to operate on an initialized type; will set an error state on failure) */
	static bool ValidateInternalState(FPyWrapperDelegate* InSelf);

	/** Cast the given Python object to this wrapped type (returns a new reference) */
	static FPyWrapperDelegate* CastPyObject(PyObject* InPyObject, FPyConversionResult* OutCastResult = nullptr);

	/** Cast the given Python object to this wrapped type, or attempt to convert the type into a new wrapped instance (returns a new reference) */
	static FPyWrapperDelegate* CastPyObject(PyObject* InPyObject, PyTypeObject* InType, FPyConversionResult* OutCastResult = nullptr);

	/** Call the delegate */
	static PyObject* CallDelegate(FPyWrapperDelegate* InSelf, PyObject* InArgs);
};

/** Meta-data for all Unreal exposed delegate types */
struct FPyWrapperDelegateMetaData : public TPyWrapperDelegateMetaData<FPyWrapperDelegate>
{
	PY_METADATA_METHODS(FPyWrapperDelegateMetaData, FGuid(0xCB3D0485, 0x8A3A443E, 0xBEE336F4, 0x82888A81))

	/** Add object references from the given Python object to the given collector */
	virtual void AddInstanceReferencedObjects(FPyWrapperBase* Instance, FReferenceCollector& Collector) override;
};

/** Shared Python operations; concrete wrappers supply their own storage. */
struct FPyWrapperMulticastDelegateBase : public FPyWrapperDelegateBase
{
	/** Select the concrete allocation and lifecycle from the Python type. */
	static FPyWrapperMulticastDelegateBase* New(PyTypeObject* InType);
	static void Free(FPyWrapperMulticastDelegateBase* InSelf);
	static int Init(FPyWrapperMulticastDelegateBase* InSelf);

	/** Validate before accessing storage; failures set a Python error. */
	static bool ValidateInternalState(FPyWrapperMulticastDelegateBase* InSelf);

	/** Access current bindings after validation, including an empty unbound sparse event. */
	static const FMulticastScriptDelegate& GetDelegate(FPyWrapperMulticastDelegateBase* InSelf);

	/** Apply a mutation to current storage. The callback must not execute Python. */
	static bool MutateDelegate(FPyWrapperMulticastDelegateBase* InSelf, TFunctionRef<void(FMulticastScriptDelegate&)> InMutation);

	/** Whether this wrapper owns a standalone snapshot rather than referencing a property. */
	static bool IsOwned(FPyWrapperMulticastDelegateBase* InSelf);

	/** Cast to the common interface, preserving signature checks (returns a new reference). */
	static FPyWrapperMulticastDelegateBase* CastPyObject(PyObject* InPyObject, FPyConversionResult* OutCastResult = nullptr);
	static FPyWrapperMulticastDelegateBase* CastPyObject(PyObject* InPyObject, PyTypeObject* InType, FPyConversionResult* OutCastResult = nullptr);

	/** Create a standalone snapshot of the same Python signature type. */
	static PyObject* Copy(FPyWrapperMulticastDelegateBase* InSelf);
	static PyObject* CallDelegate(FPyWrapperMulticastDelegateBase* InSelf, PyObject* InArgs);
};

/** Ordinary multicast storage retains the original pointer-backed wrapper layout. */
struct FPyWrapperMulticastDelegate : public TPyWrapperDelegate<FMulticastScriptDelegate, FPyWrapperMulticastDelegateBase>
{
	static FPyWrapperMulticastDelegate* New(PyTypeObject* InType);
	static void Free(FPyWrapperMulticastDelegate* InSelf);
	static int Init(FPyWrapperMulticastDelegate* InSelf);
	static int Init(FPyWrapperMulticastDelegate* InSelf, const FPyWrapperOwnerContext& InOwnerContext, FMulticastScriptDelegate* InValue, EPyConversionMethod InConversionMethod);
	static void Deinit(FPyWrapperMulticastDelegate* InSelf);
	static bool ValidateInternalState(FPyWrapperMulticastDelegate* InSelf);
};

/** Sparse references and standalone copies share storage, never an inline list plus sparse state. */
struct FPyWrapperSparseMulticastDelegate : public FPyWrapperMulticastDelegateBase
{
	struct FSparseDelegateReference
	{
		FObjectKey Owner;
		TFieldPath<FMulticastSparseDelegateProperty> Property;
		void* Address = nullptr;
	};
	using FStorage = TVariant<FEmptyVariantState, FSparseDelegateReference, FMulticastScriptDelegate>;
	FStorage Storage;

	static FPyWrapperSparseMulticastDelegate* New(PyTypeObject* InType);
	static void Free(FPyWrapperSparseMulticastDelegate* InSelf);
	static int Init(FPyWrapperSparseMulticastDelegate* InSelf);
	static int Init(FPyWrapperSparseMulticastDelegate* InSelf, const FMulticastScriptDelegate& InValue);
	static int Init(
		FPyWrapperSparseMulticastDelegate* InSelf,
		const FPyWrapperOwnerContext& InOwnerContext,
		const FMulticastSparseDelegateProperty* InProperty,
		void* InValue,
		EPyConversionMethod InConversionMethod);
	static void Deinit(FPyWrapperSparseMulticastDelegate* InSelf);
	static bool ValidateInternalState(FPyWrapperSparseMulticastDelegate* InSelf);

	/** Check ownership without setting Python errors, including during reference collection. */
	static bool IsSparseDelegateValid(FPyWrapperSparseMulticastDelegate* InSelf, bool bEvenIfUnreachable = false);
	static const FMulticastScriptDelegate& GetDelegate(FPyWrapperSparseMulticastDelegate* InSelf);
};

/** Meta-data for all Unreal exposed multicast delegate types */
struct FPyWrapperMulticastDelegateMetaData : public TPyWrapperDelegateMetaData<FPyWrapperMulticastDelegateBase>
{
	PY_METADATA_METHODS(FPyWrapperMulticastDelegateMetaData, FGuid(0x448FB4DA, 0x38DC4386, 0xBCAFF448, 0x29C0F3A4))

	/** Add object references from the given Python object to the given collector */
	virtual void AddInstanceReferencedObjects(FPyWrapperBase* Instance, FReferenceCollector& Collector) override;
};

typedef TPyPtr<FPyWrapperDelegate> FPyWrapperDelegatePtr;
typedef TPyPtr<FPyWrapperMulticastDelegateBase> FPyWrapperMulticastDelegateBasePtr;
typedef TPyPtr<FPyWrapperMulticastDelegate> FPyWrapperMulticastDelegatePtr;
typedef TPyPtr<FPyWrapperSparseMulticastDelegate> FPyWrapperSparseMulticastDelegatePtr;

#endif	// WITH_PYTHON
