// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PyCore.h"
#include "IncludePython.h"
#include "PyConversion.h"
#include "PyGIL.h"
#include "PyGenUtil.h"
#include "PyPtr.h"
#include "PyUtil.h"
#include "PyReferenceCollector.h"
#include "PyWrapperTypeRegistry.h"
#include "IPythonScriptPlugin.h"

#include "PyWrapperBase.h"
#include "PyWrapperObject.h"
#include "PyWrapperStruct.h"
#include "PyWrapperEnum.h"
#include "PyWrapperDelegate.h"
#include "PyWrapperName.h"
#include "PyWrapperText.h"
#include "PyWrapperArray.h"
#include "PyWrapperFixedArray.h"
#include "PyWrapperSet.h"
#include "PyWrapperMap.h"
#include "PyWrapperFieldPath.h"
#include "PyWrapperMath.h"

#include "PythonScriptPlugin.h"
#include "Containers/Ticker.h"
#include "Delegates/IDelegateInstance.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/ObjectRedirector.h"
#include "Misc/SlowTask.h"
#include "Misc/ScopeExit.h"
#include "Misc/PackageName.h"
#include "Misc/OutputDeviceRedirector.h"

#if WITH_PYTHON

namespace PyCoreUtil
{

FTSTicker PythonCallbackTicker;

struct FPythonContentModuleTickerCallback
{
	FString ContentModuleName;
	FTSTicker::FDelegateHandle Handle;
	FDelegateHandle CallbackId;
	FPyAutoGILPtr Callable;
};
TArray<FPythonContentModuleTickerCallback> PythonTickerCallbacks;

struct FPythonContentModuleTeardownCallback
{
	FString ContentModuleName;
	FString AdditionalContentModuleName;
	FDelegateHandle Handle;
	FPyAutoGILPtr Callable;
};
TArray<FPythonContentModuleTeardownCallback> PythonContentModuleTeardownCallbacks;
// Protected by the GIL, including batches detached for nested teardown dispatch.
TArray<TArray<FPythonContentModuleTeardownCallback>*> PythonContentModuleTeardownBatches;

/**
 * Name of the Python Content Module the calling code belongs to, or empty if it belongs to none.
 * The executing frame's file is authoritative; a start-up script importing a module from another content module must not
 * claim that module's registrations. Globals and the active start-up content module only cover code with no real filename.
 */
FString GetCallingPythonContentModuleName()
{
	FPythonScriptPlugin* PythonPlugin = FPythonScriptPlugin::Get();
	if (!PythonPlugin)
	{
		return FString();
	}

	if (PyFrameObject* PyFrame = PyEval_GetFrame())
	{
		FPyObjectPtr PyCode = FPyObjectPtr::StealReference(reinterpret_cast<PyObject*>(PyFrame_GetCode(PyFrame)));
		const FString Filename = PyUtil::PyObjectToUEString(reinterpret_cast<PyCodeObject*>(PyCode.Get())->co_filename);
		if (!Filename.IsEmpty() && !Filename.StartsWith(TEXT("<")))
		{
			const FPythonContentModuleInfo* ContentModule = PythonPlugin->FindContentModuleForFilename(Filename);
			return ContentModule ? ContentModule->Name : FString();
		}
	}

	if (PyObject* PyGlobals = PyEval_GetGlobals())
	{
		PyObject* PyFile = PyDict_GetItemString(PyGlobals, "__file__");
		if (PyFile && PyUnicode_Check(PyFile))
		{
			if (const FPythonContentModuleInfo* ContentModule = PythonPlugin->FindContentModuleForFilename(PyUtil::PyObjectToUEString(PyFile)))
			{
				return ContentModule->Name;
			}
		}
	}

	if (const FPythonContentModuleInfo* ActiveContentModule = PythonPlugin->GetActiveContentModule())
	{
		return ActiveContentModule->Name;
	}

	return FString();
}

FDelegateHandle RegisterContentModuleTeardownCallback(const FString& InContentModuleName, const FString& InAdditionalContentModuleName, PyObject* InPyCallable)
{
	FPyScopedGIL GIL;
	FPythonContentModuleTeardownCallback& Callback = PythonContentModuleTeardownCallbacks.AddDefaulted_GetRef();
	Callback.ContentModuleName = InContentModuleName;
	Callback.AdditionalContentModuleName = InAdditionalContentModuleName;
	Callback.Handle = FDelegateHandle(FDelegateHandle::GenerateNewHandle);
	Callback.Callable = FPyAutoGILPtr(FPyObjectPtr::NewReference(InPyCallable));
	return Callback.Handle;
}

bool UnregisterContentModuleTeardownCallback(const FDelegateHandle& InHandle)
{
	FPyScopedGIL GIL;
	const auto MatchesHandle = [&InHandle](const FPythonContentModuleTeardownCallback& Callback)
	{
		return Callback.Handle == InHandle && Callback.Callable.Get();
	};
	const int32 CallbackIndex = PythonContentModuleTeardownCallbacks.IndexOfByPredicate(MatchesHandle);
	if (CallbackIndex != INDEX_NONE)
	{
		// Python finalizers may re-enter registration, so release the callable after the array is stable.
		FPythonContentModuleTeardownCallback RemovedCallback = MoveTemp(PythonContentModuleTeardownCallbacks[CallbackIndex]);
		PythonContentModuleTeardownCallbacks.RemoveAt(CallbackIndex);
		return true;
	}
	for (TArray<FPythonContentModuleTeardownCallback>* Batch : PythonContentModuleTeardownBatches)
	{
		if (FPythonContentModuleTeardownCallback* Callback = Batch->FindByPredicate(MatchesHandle))
		{
			// Leave the batch indices intact; dispatch skips entries whose callable was moved out.
			FPythonContentModuleTeardownCallback RemovedCallback = MoveTemp(*Callback);
			return true;
		}
	}

	return false;
}

/** Run and drop the teardown callbacks of the given content module, newest first. An empty content module name runs every remaining callback. */
void RunContentModuleTeardownCallbacks(const FString& InContentModuleName)
{
	if (!Py_IsInitialized())
	{
		return;
	}

	{
		FPyScopedGIL GIL;
		TArray<FPythonContentModuleTeardownCallback> CallbacksToRun;
		PythonContentModuleTeardownCallbacks.RemoveAll([&InContentModuleName, &CallbacksToRun](FPythonContentModuleTeardownCallback& Callback)
		{
			if (InContentModuleName.IsEmpty() || Callback.ContentModuleName == InContentModuleName || Callback.AdditionalContentModuleName == InContentModuleName)
			{
				CallbacksToRun.Add(MoveTemp(Callback));
				return true;
			}
			return false;
		});

		PythonContentModuleTeardownBatches.Add(&CallbacksToRun);
		ON_SCOPE_EXIT
		{
			PythonContentModuleTeardownBatches.Pop();
		};
		for (int32 CallbackIndex = CallbacksToRun.Num() - 1; CallbackIndex >= 0; --CallbackIndex)
		{
			FPythonContentModuleTeardownCallback Callback = MoveTemp(CallbacksToRun[CallbackIndex]);
			if (Callback.Callable.Get())
			{
				FPyObjectPtr Result = FPyObjectPtr::StealReference(PyObject_CallObject(Callback.Callable.Get().GetPtr(), nullptr));
				if (!Result)
				{
					PyUtil::LogPythonError();
				}
			}
		}
	}
}

/** Remove the ticker with the given callback id, if it is still registered. Returns whether it was. */
bool RemoveTickerCallback(const FDelegateHandle& InCallbackId)
{
	FPyScopedGIL GIL;
	const int32 CallbackIndex = PythonTickerCallbacks.IndexOfByPredicate([&InCallbackId](const FPythonContentModuleTickerCallback& Callback)
	{
		return Callback.CallbackId == InCallbackId;
	});

	if (CallbackIndex == INDEX_NONE)
	{
		return false;
	}

	// Releasing a callable can run Python finalizers that modify the registry.
	FPythonContentModuleTickerCallback RemovedCallback = MoveTemp(PythonTickerCallbacks[CallbackIndex]);
	FTSTicker::RemoveTicker(RemovedCallback.Handle);
	PythonTickerCallbacks.RemoveAtSwap(CallbackIndex);
	return true;
}

void RemoveContentModuleTickerCallbacks(const FString& InContentModuleName)
{
	FPyScopedGIL GIL;
	TArray<FPythonContentModuleTickerCallback> RemovedCallbacks;
	PythonTickerCallbacks.RemoveAllSwap([&InContentModuleName, &RemovedCallbacks](FPythonContentModuleTickerCallback& Callback)
	{
		if (Callback.ContentModuleName == InContentModuleName)
		{
			FTSTicker::RemoveTicker(Callback.Handle);
			RemovedCallbacks.Add(MoveTemp(Callback));
			return true;
		}
		return false;
	});
}

FPyTickerDelegateHandle* RegisterTickerCallback(const float InDelay, PyObject* InPyCallable)
{
	{
		FPyScopedGIL GIL;
		FPythonScriptPlugin* PythonPlugin = FPythonScriptPlugin::Get();
		if (PythonPlugin->IsPythonShuttingDown())
		{
			PyUtil::SetPythonError(PyExc_RuntimeError, TEXT("register_ticker_callback"), TEXT("Cannot register a ticker because Python is shutting down."));
			return nullptr;
		}

		const FString ContentModuleName = GetCallingPythonContentModuleName();
		if (!ContentModuleName.IsEmpty() && PythonPlugin->IsPythonContentModuleUnloading(ContentModuleName))
		{
			PyUtil::SetPythonError(PyExc_RuntimeError, TEXT("register_ticker_callback"), *FString::Printf(TEXT("Cannot register a ticker for Python Content Module '%s' because it is unloading."), *ContentModuleName));
			return nullptr;
		}

		// FTSTicker defers delegate destruction; the registry must release Python references during teardown.
		const FDelegateHandle CallbackId(FDelegateHandle::GenerateNewHandle);
		FTSTicker::FDelegateHandle TickerDelegateHandle = PythonCallbackTicker.AddTicker(TEXT("PythonTicker"), InDelay, [CallbackId](const float InDeltaTime)
		{
			if (!PyUtil::CanTickPython())
			{
				return true;
			}

			{
				FPyScopedGIL GIL;
				TGuardValue<bool> IsRunningUserScriptGuard(UE::Python::Private::GIsRunningUserScript, true);

				FPyObjectPtr PyCallable;
				if (const FPythonContentModuleTickerCallback* Callback = PythonTickerCallbacks.FindByPredicate([&CallbackId](const FPythonContentModuleTickerCallback& InCallback)
					{
						return InCallback.CallbackId == CallbackId;
					}))
				{
					// The invocation must survive unregistering itself or reallocating the registry.
					PyCallable = Callback->Callable.Get();
				}
				else
				{
					return false;
				}

				FPyObjectPtr PyArgs = FPyObjectPtr::StealReference(PyTuple_New(1));
				PyTuple_SetItem(PyArgs, 0, PyConversion::Pythonize(InDeltaTime)); // SetItem steals the reference

				bool bContinue = true;
				FPyObjectPtr Result = FPyObjectPtr::StealReference(PyObject_CallObject(PyCallable.GetPtr(), PyArgs));
				if (Result)
				{
					PyConversion::Nativize(Result, bContinue, PyConversion::ESetErrorState::No);
				}
				else
				{
					PyUtil::LogPythonError();
				}

				if (!bContinue)
				{
					RemoveTickerCallback(CallbackId);
				}
				return bContinue;
			}
		});

		if (TickerDelegateHandle.IsValid())
		{
			PythonTickerCallbacks.Add({ ContentModuleName, TickerDelegateHandle, CallbackId, FPyAutoGILPtr(FPyObjectPtr::NewReference(InPyCallable)) });
		}

		FPyTickerDelegateHandle* PyTickerDelegateHandle = FPyTickerDelegateHandle::CreateInstance(TickerDelegateHandle);
		if (!PyTickerDelegateHandle)
		{
			// Python would have no way to unregister the callback without its handle
			RemoveTickerCallback(CallbackId);
		}
		return PyTickerDelegateHandle;
	}
}

bool UnregisterTickerCallback(PyObject* InCallbackHandle)
{
	{
		FPyScopedGIL GIL;
		FPyTickerDelegateHandlePtr PyTickerDelegateHandle = FPyTickerDelegateHandlePtr::StealReference(FPyTickerDelegateHandle::CastPyObject(InCallbackHandle));
		if (!PyTickerDelegateHandle)
		{
			return false;
		}

		FTSTicker::FDelegateHandle& TickerDelegateHandle = PyTickerDelegateHandle->Value;
		if (TickerDelegateHandle.IsValid())
		{
			const int32 CallbackIndex = PythonTickerCallbacks.IndexOfByPredicate([&TickerDelegateHandle](const FPythonContentModuleTickerCallback& Callback)
			{
				return Callback.Handle == TickerDelegateHandle;
			});
			if (CallbackIndex != INDEX_NONE)
			{
				const FDelegateHandle CallbackId = PythonTickerCallbacks[CallbackIndex].CallbackId;
				RemoveTickerCallback(CallbackId);
			}
		}
	}

	return true;
}

/** Unregister every ticker whose callable compares equal to the given one. Sets a Python error and returns false if a comparison raised. */
bool UnregisterTickerCallbacksForCallable(PyObject* InPyCallable)
{
	FPyScopedGIL GIL;
	// Snapshot the registry, since comparing runs Python code that may modify it.
	TArray<TPair<FDelegateHandle, FPyObjectPtr>> Candidates;
	Candidates.Reserve(PythonTickerCallbacks.Num());
	for (const FPythonContentModuleTickerCallback& Callback : PythonTickerCallbacks)
	{
		Candidates.Emplace(Callback.CallbackId, Callback.Callable.Get());
	}
	TArray<FDelegateHandle> MatchingCallbackIds;
	if (!PyUtil::FindKeysForEqualCallable(Candidates, InPyCallable, MatchingCallbackIds))
	{
		return false;
	}

	for (const FDelegateHandle& CallbackId : MatchingCallbackIds)
	{
		RemoveTickerCallback(CallbackId);
	}
	return true;
}

void ClearTickerCallbacks()
{
	FPyScopedGIL GIL;
	TArray<FPythonContentModuleTickerCallback> RemovedCallbacks = MoveTemp(PythonTickerCallbacks);
	for (const FPythonContentModuleTickerCallback& Callback : RemovedCallbacks)
	{
		FTSTicker::RemoveTicker(Callback.Handle);
	}
	PythonCallbackTicker.Reset();
}

bool ConvertOptionalString(PyObject* InObj, FString& OutString, const TCHAR* InErrorCtxt, const TCHAR* InErrorMsg)
{
	OutString.Reset();
	if (InObj && InObj != Py_None)
	{
		if (!PyConversion::Nativize(InObj, OutString))
		{
			PyUtil::SetPythonError(PyExc_TypeError, InErrorCtxt, InErrorMsg);
			return false;
		}
	}
	return true;
}

bool ConvertOptionalFunctionFlag(PyObject* InObj, EPyUFunctionDefFlags& OutFlags, const EPyUFunctionDefFlags InTrueFlagBit, const EPyUFunctionDefFlags InFalseFlagBit, const TCHAR* InErrorCtxt, const TCHAR* InErrorMsg)
{
	if (InObj && InObj != Py_None)
	{
		bool bFlagValue = false;
		if (!PyConversion::Nativize(InObj, bFlagValue))
		{
			PyUtil::SetPythonError(PyExc_TypeError, InErrorCtxt, InErrorMsg);
			return false;
		}
		OutFlags |= (bFlagValue ? InTrueFlagBit : InFalseFlagBit);
	}
	return true;
}

void ApplyMetaData(PyObject* InMetaData, const TFunctionRef<void(const FString&, const FString&)>& InPredicate)
{
	if (PyDict_Check(InMetaData))
	{
		PyObject* MetaDataKey = nullptr;
		PyObject* MetaDataValue = nullptr;
		Py_ssize_t MetaDataIndex = 0;
		while (PyDict_Next(InMetaData, &MetaDataIndex, &MetaDataKey, &MetaDataValue))
		{
			const FString MetaDataKeyStr = PyUtil::PyObjectToUEString(MetaDataKey);
			const FString MetaDataValueStr = PyUtil::PyObjectToUEString(MetaDataValue);
			InPredicate(MetaDataKeyStr, MetaDataValueStr);
		}
	}
}

} // namespace PyCoreUtil

TStrongObjectPtr<UPackage>& GetPythonTypeContainerSingleton()
{
	static TStrongObjectPtr<UPackage> PythonTypeContainer;
	return PythonTypeContainer;
}

UObject* GetPythonTypeContainer()
{
	return GetPythonTypeContainerSingleton().Get();
}

UObjectRedirector* CreatePythonTypeLegacyRedirector(const FString& ShortName, const FTopLevelAssetPath& GeneratedPathName)
{
	UObject* RedirectorOuter = GetPythonTypeContainer();
	UObject* ExistingObject = FindObject<UObject>(RedirectorOuter, *ShortName);
	UObjectRedirector* Redirector = Cast<UObjectRedirector>(ExistingObject);

	// If the generated path name matches the redirector path name, then delete any existing redirector as we're about to create an object with that name
	if (FTopLevelAssetPath(RedirectorOuter->GetFName(), *ShortName) == GeneratedPathName)
	{
		if (Redirector)
		{
			Redirector->DestinationObject = nullptr;
			Redirector->ClearFlags(RF_Public | RF_Standalone);
			Redirector->Rename(*FString::Printf(TEXT("%s_DELETED"), *ShortName), nullptr, REN_DontCreateRedirectors);
		}
		return nullptr;
	}
	
	// Otherwise, create a redirector if one doesn't already exist
	// The caller is responsible for setting DestinationObject
	if (!Redirector && !ExistingObject)
	{
		Redirector = NewObject<UObjectRedirector>(RedirectorOuter, *ShortName, RF_Public | RF_Transient);
	}
	return Redirector;
}


FPyDelegateHandle* FPyDelegateHandle::CreateInstance(const FDelegateHandle& InValue)
{
	FPyDelegateHandlePtr NewInstance = FPyDelegateHandlePtr::StealReference(FPyDelegateHandle::New(&PyDelegateHandleType));
	if (NewInstance)
	{
		if (FPyDelegateHandle::Init(NewInstance, InValue) != 0)
		{
			PyUtil::LogPythonError();
			return nullptr;
		}
	}
	return NewInstance.Release();
}

FPyDelegateHandle* FPyDelegateHandle::CastPyObject(PyObject* InPyObject)
{
	if (PyObject_TypeCheck(InPyObject, &PyDelegateHandleType))
	{
		Py_INCREF(InPyObject);
		return (FPyDelegateHandle*)InPyObject;
	}

	return nullptr;
}


FPyTickerDelegateHandle* FPyTickerDelegateHandle::CreateInstance(const FTSTicker::FDelegateHandle& InValue)
{
	FPyTickerDelegateHandlePtr NewInstance = FPyTickerDelegateHandlePtr::StealReference(FPyTickerDelegateHandle::New(&PyTickerDelegateHandleType));
	if (NewInstance)
	{
		if (FPyTickerDelegateHandle::Init(NewInstance, InValue) != 0)
		{
			PyUtil::LogPythonError();
			return nullptr;
		}
	}
	return NewInstance.Release();
}

FPyTickerDelegateHandle* FPyTickerDelegateHandle::CastPyObject(PyObject* InPyObject)
{
	if (PyObject_TypeCheck(InPyObject, &PyTickerDelegateHandleType))
	{
		Py_INCREF(InPyObject);
		return (FPyTickerDelegateHandle*)InPyObject;
	}

	return nullptr;
}


FPyScopedSlowTask* FPyScopedSlowTask::New(PyTypeObject* InType)
{
	FPyScopedSlowTask* Self = (FPyScopedSlowTask*)InType->tp_alloc(InType, 0);
	if (Self)
	{
		Self->SlowTask = nullptr;
	}
	return Self;
}

void FPyScopedSlowTask::Free(FPyScopedSlowTask* InSelf)
{
	Deinit(InSelf);

	Py_TYPE(InSelf)->tp_free((PyObject*)InSelf);
}

int FPyScopedSlowTask::Init(FPyScopedSlowTask* InSelf, const float InAmountOfWork, const FText& InDefaultMessage, const bool InEnabled)
{
	Deinit(InSelf);

	InSelf->SlowTask = new FSlowTask(InAmountOfWork, InDefaultMessage, InEnabled);

	return 0;
}

void FPyScopedSlowTask::Deinit(FPyScopedSlowTask* InSelf)
{
	delete InSelf->SlowTask;
	InSelf->SlowTask = nullptr;
}

bool FPyScopedSlowTask::ValidateInternalState(FPyScopedSlowTask* InSelf)
{
	if (!InSelf->SlowTask)
	{
		PyUtil::SetPythonError(PyExc_Exception, Py_TYPE(InSelf), TEXT("Internal Error - SlowTask is null!"));
		return false;
	}

	return true;
}


template <typename ObjectType, typename SelfType>
bool PyTypeIterator_PassesFilter(SelfType* InSelf)
{
	FPersistentThreadSafeObjectIterator& Iter = *InSelf->Iterator;
	ObjectType* IterObj = CastChecked<ObjectType>(*Iter);
	return !InSelf->IteratorFilter || IterObj->IsChildOf(InSelf->IteratorFilter);
}


bool FPyClassIterator::PassesFilter(FPyClassIterator* InSelf)
{
	return PyTypeIterator_PassesFilter<UClass, FPyClassIterator>(InSelf);
}

UClass* FPyClassIterator::ExtractFilter(FPyClassIterator* InSelf, PyObject* InPyFilter)
{
	UClass* IterFilter = nullptr;
	if (!PyConversion::NativizeClass(InPyFilter, IterFilter, nullptr))
	{
		PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert 'type' (%s) to 'Class'"), *PyUtil::GetFriendlyTypename(InPyFilter)));
	}
	return IterFilter;
}


bool FPyStructIterator::PassesFilter(FPyStructIterator* InSelf)
{
	return PyTypeIterator_PassesFilter<UScriptStruct, FPyStructIterator>(InSelf);
}

UScriptStruct* FPyStructIterator::ExtractFilter(FPyStructIterator* InSelf, PyObject* InPyFilter)
{
	UScriptStruct* IterFilter = nullptr;
	if (!PyConversion::NativizeStruct(InPyFilter, IterFilter, nullptr))
	{
		PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert 'type' (%s) to 'Struct'"), *PyUtil::GetFriendlyTypename(InPyFilter)));
	}
	return IterFilter;
}


PyObject* FPyTypeIterator::GetIterValue(FPyTypeIterator* InSelf)
{
	FPersistentThreadSafeObjectIterator& Iter = *InSelf->Iterator;
	UStruct* IterObj = CastChecked<UStruct>(*Iter);

	PyTypeObject* IterType = nullptr;
	if (const UClass* IterClass = Cast<UClass>(IterObj))
	{
		IterType = FPyWrapperTypeRegistry::Get().GetWrappedClassType(IterClass);
	}
	if (const UScriptStruct* IterStruct = Cast<UScriptStruct>(IterObj))
	{
		// Lookup only: iteration must not wrap User Defined Structs, that happens at the conversion boundary
		IterType = FPyWrapperTypeRegistry::Get().GetWrappedStructType(IterStruct);
	}
	check(IterType);

	Py_INCREF(IterType);
	return (PyObject*)IterType;
}

bool FPyTypeIterator::PassesFilter(FPyTypeIterator* InSelf)
{
	if (!PyTypeIterator_PassesFilter<UStruct, FPyTypeIterator>(InSelf))
	{
		return false;
	}

	FPersistentThreadSafeObjectIterator& Iter = *InSelf->Iterator;
	UStruct* IterObj = CastChecked<UStruct>(*Iter);

	if (const UClass* IterClass = Cast<UClass>(IterObj))
	{
		return FPyWrapperTypeRegistry::Get().HasWrappedClassType(IterClass);
	}
	if (const UScriptStruct* IterStruct = Cast<UScriptStruct>(IterObj))
	{
		return FPyWrapperTypeRegistry::Get().HasWrappedStructType(IterStruct);
	}

	return false;
}

UStruct* FPyTypeIterator::ExtractFilter(FPyTypeIterator* InSelf, PyObject* InPyFilter)
{
	UStruct* IterFilter = nullptr;
	if (PyType_Check(InPyFilter))
	{
		if (PyType_IsSubtype((PyTypeObject*)InPyFilter, &PyWrapperObjectType))
		{
			IterFilter = FPyWrapperObjectMetaData::GetClass((PyTypeObject*)InPyFilter);
		}
		else if (PyType_IsSubtype((PyTypeObject*)InPyFilter, &PyWrapperStructType))
		{
			IterFilter = FPyWrapperStructMetaData::GetStruct((PyTypeObject*)InPyFilter);
		}
	}
	else
	{
		PyConversion::NativizeObject(InPyFilter, (UObject*&)IterFilter, nullptr);
	}
	if (!IterFilter || !(IterFilter->IsA<UClass>() || IterFilter->IsA<UScriptStruct>()))
	{
		PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert 'type' (%s) to 'Class' or 'Struct'"), *PyUtil::GetFriendlyTypename(InPyFilter)));
	}
	return IterFilter;
}


FPyUValueDef* FPyUValueDef::New(PyTypeObject* InType)
{
	FPyUValueDef* Self = (FPyUValueDef*)InType->tp_alloc(InType, 0);
	if (Self)
	{
		Self->Value = nullptr;
		Self->MetaData = nullptr;
	}
	return Self;
}

void FPyUValueDef::Free(FPyUValueDef* InSelf)
{
	Deinit(InSelf);
	Py_TYPE(InSelf)->tp_free((PyObject*)InSelf);
}

int FPyUValueDef::Init(FPyUValueDef* InSelf, PyObject* InValue, PyObject* InMetaData)
{
	Deinit(InSelf);

	Py_INCREF(InValue);
	InSelf->Value = InValue;

	Py_INCREF(InMetaData);
	InSelf->MetaData = InMetaData;

	return 0;
}

void FPyUValueDef::Deinit(FPyUValueDef* InSelf)
{
	Py_XDECREF(InSelf->Value);
	InSelf->Value = nullptr;

	Py_XDECREF(InSelf->MetaData);
	InSelf->MetaData = nullptr;
}

void FPyUValueDef::ApplyMetaData(FPyUValueDef* InSelf, const TFunctionRef<void(const FString&, const FString&)>& InPredicate)
{
	PyCoreUtil::ApplyMetaData(InSelf->MetaData, InPredicate);
}


FPyFPropertyDef* FPyFPropertyDef::New(PyTypeObject* InType)
{
	FPyFPropertyDef* Self = (FPyFPropertyDef*)InType->tp_alloc(InType, 0);
	if (Self)
	{
		Self->PropType = nullptr;
		Self->MetaData = nullptr;
		new(&Self->GetterFuncName) FString();
		new(&Self->SetterFuncName) FString();
	}
	return Self;
}

void FPyFPropertyDef::Free(FPyFPropertyDef* InSelf)
{
	Deinit(InSelf);

	InSelf->GetterFuncName.~FString();
	InSelf->SetterFuncName.~FString();
	Py_TYPE(InSelf)->tp_free((PyObject*)InSelf);
}

int FPyFPropertyDef::Init(FPyFPropertyDef* InSelf, PyObject* InPropType, PyObject* InMetaData, FString InGetterFuncName, FString InSetterFuncName)
{
	Deinit(InSelf);

	Py_INCREF(InPropType);
	InSelf->PropType = InPropType;

	Py_INCREF(InMetaData);
	InSelf->MetaData = InMetaData;

	InSelf->GetterFuncName = MoveTemp(InGetterFuncName);
	InSelf->SetterFuncName = MoveTemp(InSetterFuncName);

	return 0;
}

void FPyFPropertyDef::Deinit(FPyFPropertyDef* InSelf)
{
	Py_XDECREF(InSelf->PropType);
	InSelf->PropType = nullptr;

	Py_XDECREF(InSelf->MetaData);
	InSelf->MetaData = nullptr;

	InSelf->GetterFuncName.Reset();
	InSelf->SetterFuncName.Reset();
}

void FPyFPropertyDef::ApplyMetaData(FPyFPropertyDef* InSelf, FProperty* InProp)
{
	PyCoreUtil::ApplyMetaData(InSelf->MetaData, [InProp](const FString& InMetaDataKey, const FString& InMetaDataValue)
	{
		InProp->SetMetaData(*InMetaDataKey, *InMetaDataValue);
	});
}


FPyUFunctionDef* FPyUFunctionDef::New(PyTypeObject* InType)
{
	FPyUFunctionDef* Self = (FPyUFunctionDef*)InType->tp_alloc(InType, 0);
	if (Self)
	{
		Self->Func = nullptr;
		Self->FuncRetType = nullptr;
		Self->FuncParamTypes = nullptr;
		Self->MetaData = nullptr;
		Self->FuncFlags = EPyUFunctionDefFlags::None;
	}
	return Self;
}

void FPyUFunctionDef::Free(FPyUFunctionDef* InSelf)
{
	Deinit(InSelf);

	Py_TYPE(InSelf)->tp_free((PyObject*)InSelf);
}

int FPyUFunctionDef::Init(FPyUFunctionDef* InSelf, PyObject* InFunc, PyObject* InFuncRetType, PyObject* InFuncParamTypes, PyObject* InMetaData, EPyUFunctionDefFlags InFuncFlags)
{
	Deinit(InSelf);

	Py_INCREF(InFunc);
	InSelf->Func = InFunc;

	Py_INCREF(InFuncRetType);
	InSelf->FuncRetType = InFuncRetType;

	Py_INCREF(InFuncParamTypes);
	InSelf->FuncParamTypes = InFuncParamTypes;

	Py_INCREF(InMetaData);
	InSelf->MetaData = InMetaData;

	InSelf->FuncFlags = InFuncFlags;

	return 0;
}

void FPyUFunctionDef::Deinit(FPyUFunctionDef* InSelf)
{
	Py_XDECREF(InSelf->Func);
	InSelf->Func = nullptr;

	Py_XDECREF(InSelf->FuncRetType);
	InSelf->FuncRetType = nullptr;

	Py_XDECREF(InSelf->FuncParamTypes);
	InSelf->FuncParamTypes = nullptr;

	Py_XDECREF(InSelf->MetaData);
	InSelf->MetaData = nullptr;

	InSelf->FuncFlags = EPyUFunctionDefFlags::None;
}

void FPyUFunctionDef::ApplyMetaData(FPyUFunctionDef* InSelf, UFunction* InFunc)
{
	PyCoreUtil::ApplyMetaData(InSelf->MetaData, [InFunc](const FString& InMetaDataKey, const FString& InMetaDataValue)
	{
		InFunc->SetMetaData(*InMetaDataKey, *InMetaDataValue);
	});
}


PyTypeObject InitializePyScopedSlowTaskType()
{
	struct FFuncs
	{
		static PyObject* New(PyTypeObject* InType, PyObject* InArgs, PyObject* InKwds)
		{
			return (PyObject*)FPyScopedSlowTask::New(InType);
		}

		static void Dealloc(FPyScopedSlowTask* InSelf)
		{
			FPyScopedSlowTask::Free(InSelf);
		}

		static int Init(FPyScopedSlowTask* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			PyObject* PyWorkObj = nullptr;
			PyObject* PyDescObj = nullptr;
			PyObject* PyEnabledObj = nullptr;

			static const char *ArgsKwdList[] = { "work", "desc", "enabled", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "O|OO:call", (char**)ArgsKwdList, &PyWorkObj, &PyDescObj, &PyEnabledObj))
			{
				return -1;
			}

			float Work = 0.0f;
			if (!PyConversion::Nativize(PyWorkObj, Work))
			{
				PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert 'work' (%s) to 'float'"), *PyUtil::GetFriendlyTypename(PyWorkObj)));
				return -1;
			}

			FText Desc;
			if (PyDescObj && !PyConversion::Nativize(PyDescObj, Desc))
			{
				PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert 'desc' (%s) to 'Text'"), *PyUtil::GetFriendlyTypename(PyDescObj)));
				return -1;
			}

			bool bEnabled = true;
			if (PyEnabledObj && !PyConversion::Nativize(PyEnabledObj, bEnabled))
			{
				PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert 'enabled' (%s) to 'bool'"), *PyUtil::GetFriendlyTypename(PyEnabledObj)));
				return -1;
			}

			return FPyScopedSlowTask::Init(InSelf, Work, Desc, bEnabled);
		}
	};

	struct FMethods
	{
		static PyObject* EnterScope(FPyScopedSlowTask* InSelf)
		{
			if (!FPyScopedSlowTask::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			InSelf->SlowTask->Initialize();

			Py_INCREF(InSelf);
			return (PyObject*)InSelf;
		}

		static PyObject* ExitScope(FPyScopedSlowTask* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			if (!FPyScopedSlowTask::ValidateInternalState(InSelf))
			{
				return nullptr;
			}
			
			InSelf->SlowTask->Destroy();

			Py_RETURN_NONE;
		}

		static PyObject* MakeDialogDelayed(FPyScopedSlowTask* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			if (!FPyScopedSlowTask::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			PyObject* PyDelayObj = nullptr;
			PyObject* PyCanCancelObj = nullptr;
			PyObject* PyAllowInPIEObj = nullptr;

			static const char *ArgsKwdList[] = { "delay", "can_cancel", "allow_in_pie", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "O|OO:make_dialog_delayed", (char**)ArgsKwdList, &PyDelayObj, &PyCanCancelObj, &PyAllowInPIEObj))
			{
				return nullptr;
			}

			float Delay = 0.0f;
			if (!PyConversion::Nativize(PyDelayObj, Delay))
			{
				PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert 'delay' (%s) to 'float'"), *PyUtil::GetFriendlyTypename(PyDelayObj)));
				return nullptr;
			}

			bool bCanCancel = false;
			if (PyCanCancelObj && !PyConversion::Nativize(PyCanCancelObj, bCanCancel))
			{
				PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert 'can_cancel' (%s) to 'bool'"), *PyUtil::GetFriendlyTypename(PyCanCancelObj)));
				return nullptr;
			}

			bool bAllowInPIE = false;
			if (PyAllowInPIEObj && !PyConversion::Nativize(PyAllowInPIEObj, bAllowInPIE))
			{
				PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert 'allow_in_pie' (%s) to 'bool'"), *PyUtil::GetFriendlyTypename(PyAllowInPIEObj)));
				return nullptr;
			}

			InSelf->SlowTask->MakeDialogDelayed(Delay, bCanCancel, bAllowInPIE);

			Py_RETURN_NONE;
		}

		static PyObject* MakeDialog(FPyScopedSlowTask* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			if (!FPyScopedSlowTask::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			PyObject* PyCanCancelObj = nullptr;
			PyObject* PyAllowInPIEObj = nullptr;

			static const char *ArgsKwdList[] = { "can_cancel", "allow_in_pie", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "|OO:make_dialog", (char**)ArgsKwdList, &PyCanCancelObj, &PyAllowInPIEObj))
			{
				return nullptr;
			}

			bool bCanCancel = false;
			if (PyCanCancelObj && !PyConversion::Nativize(PyCanCancelObj, bCanCancel))
			{
				PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert 'can_cancel' (%s) to 'bool'"), *PyUtil::GetFriendlyTypename(PyCanCancelObj)));
				return nullptr;
			}

			bool bAllowInPIE = false;
			if (PyAllowInPIEObj && !PyConversion::Nativize(PyAllowInPIEObj, bAllowInPIE))
			{
				PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert 'allow_in_pie' (%s) to 'bool'"), *PyUtil::GetFriendlyTypename(PyAllowInPIEObj)));
				return nullptr;
			}

			InSelf->SlowTask->MakeDialog(bCanCancel, bAllowInPIE);

			Py_RETURN_NONE;
		}

		static PyObject* EnterProgressFrame(FPyScopedSlowTask* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			if (!FPyScopedSlowTask::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			PyObject* PyWorkObj = nullptr;
			PyObject* PyDescObj = nullptr;

			static const char *ArgsKwdList[] = { "work", "desc", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "|OO:enter_progress_frame", (char**)ArgsKwdList, &PyWorkObj, &PyDescObj))
			{
				return nullptr;
			}

			float Work = 1.0f;
			if (PyWorkObj && !PyConversion::Nativize(PyWorkObj, Work))
			{
				PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert 'work' (%s) to 'float'"), *PyUtil::GetFriendlyTypename(PyWorkObj)));
				return nullptr;
			}

			FText Desc;
			if (PyDescObj && !PyConversion::Nativize(PyDescObj, Desc))
			{
				PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert 'description' (%s) to 'Text'"), *PyUtil::GetFriendlyTypename(PyDescObj)));
				return nullptr;
			}

			InSelf->SlowTask->EnterProgressFrame(Work, Desc);

			Py_RETURN_NONE;
		}

		static PyObject* ShouldCancel(FPyScopedSlowTask* InSelf)
		{
			if (!FPyScopedSlowTask::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			const bool bShouldCancel = InSelf->SlowTask->ShouldCancel();
			return PyConversion::Pythonize(bShouldCancel);
		}
		
		static PyObject* TickProgress(FPyScopedSlowTask* InSelf)
		{
			if (!FPyScopedSlowTask::ValidateInternalState(InSelf))
			{
				return nullptr;
			}
			
			InSelf->SlowTask->TickProgress();
			
			Py_RETURN_NONE;
		}
	};

	static PyMethodDef PyMethods[] = {
		{ "__enter__", PyCFunctionCast(&FMethods::EnterScope), METH_NOARGS, "__enter__(self) -> ScopedSlowTask -- begin this slow task" },
		{ "__exit__", PyCFunctionCast(&FMethods::ExitScope), METH_VARARGS | METH_KEYWORDS, "__exit__(self, type: Optional[Type[BaseException]], value: Optional[BaseException], traceback: Optional[TracebackType]) -> bool -- end this slow task" },
		{ "make_dialog_delayed", PyCFunctionCast(&FMethods::MakeDialogDelayed), METH_VARARGS | METH_KEYWORDS, "make_dialog_delayed(self, delay: float, can_cancel: bool = False, allow_in_pie: bool = False) -> None -- creates a new dialog for this slow task after the given time delay (in seconds). If the task completes before this time, no dialog will be shown" },
		{ "make_dialog", PyCFunctionCast(&FMethods::MakeDialog), METH_VARARGS | METH_KEYWORDS, "make_dialog(self, can_cancel: bool = False, allow_in_pie: bool = False) -> None -- creates a new dialog for this slow task, if there is currently not one open" },
		{ "enter_progress_frame", PyCFunctionCast(&FMethods::EnterProgressFrame), METH_VARARGS | METH_KEYWORDS, "enter_progress_frame(self, work: float = 1.0, desc: Union[Text, str] = \"\") -> None -- indicate that we are to enter a frame that will take up the specified amount of work (completes any previous frames)" },
		{ "should_cancel", PyCFunctionCast(&FMethods::ShouldCancel), METH_NOARGS, "should_cancel(self) -> bool -- True if the user has requested that the slow task be canceled" },
		{ "tick_progress", PyCFunctionCast(&FMethods::TickProgress), METH_NOARGS, "tick_progress(self) -> None -- Let the UI refresh but doesn't advance progress" },
		{ nullptr, nullptr, 0, nullptr }
	};

	PyTypeObject PyType = {
		PyVarObject_HEAD_INIT(nullptr, 0)
		"ScopedSlowTask", /* tp_name */
		sizeof(FPyScopedSlowTask), /* tp_basicsize */
	};

	PyType.tp_new = (newfunc)&FFuncs::New;
	PyType.tp_dealloc = (destructor)&FFuncs::Dealloc;
	PyType.tp_init = (initproc)&FFuncs::Init;

	PyType.tp_methods = PyMethods;

	PyType.tp_flags = Py_TPFLAGS_DEFAULT;
	PyType.tp_doc = "Type used to create and managed a scoped slow task in Python";

	return PyType;
}


PyTypeObject InitializePyObjectIteratorType()
{
	struct FFuncs
	{
		static PyObject* New(PyTypeObject* InType, PyObject* InArgs, PyObject* InKwds)
		{
			return (PyObject*)FPyObjectIterator::New(InType);
		}

		static void Dealloc(FPyObjectIterator* InSelf)
		{
			FPyObjectIterator::Free(InSelf);
		}

		static int Init(FPyObjectIterator* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			PyObject* PyTypeObj = nullptr;

			static const char *ArgsKwdList[] = { "type", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "|O:call", (char**)ArgsKwdList, &PyTypeObj))
			{
				return -1;
			}

			UClass* IterClass = UObject::StaticClass();
			if (PyTypeObj)
			{
				if (PyTypeObj == Py_None)
				{
					PyUtil::SetPythonError(PyExc_Exception, InSelf, TEXT("'type' cannot be 'None'"));
					return -1;
				}
				if (!PyConversion::NativizeClass(PyTypeObj, IterClass, nullptr))
				{
					PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert 'type' (%s) to 'Class'"), *PyUtil::GetFriendlyTypename(PyTypeObj)));
					return -1;
				}
			}

			return FPyObjectIterator::Init(InSelf, IterClass, nullptr);
		}

		static FPyObjectIterator* GetIter(FPyObjectIterator* InSelf)
		{
			return FPyObjectIterator::GetIter(InSelf);
		}

		static PyObject* IterNext(FPyObjectIterator* InSelf)
		{
			return FPyObjectIterator::IterNext(InSelf);
		}
	};

	PyTypeObject PyType = {
		PyVarObject_HEAD_INIT(nullptr, 0)
		"ObjectIterator", /* tp_name */
		sizeof(FPyObjectIterator), /* tp_basicsize */
	};

	PyType.tp_new = (newfunc)&FFuncs::New;
	PyType.tp_dealloc = (destructor)&FFuncs::Dealloc;
	PyType.tp_init = (initproc)&FFuncs::Init;
	PyType.tp_iter = (getiterfunc)&FFuncs::GetIter;
	PyType.tp_iternext = (iternextfunc)&FFuncs::IterNext;

	PyType.tp_flags = Py_TPFLAGS_DEFAULT;
	PyType.tp_doc = "Type for iterating Unreal Object instances";

	return PyType;
}


template <typename ObjectType, typename SelfType>
PyTypeObject InitializePyTypeIteratorType(const char* InTypeName, const char* InTypeDoc)
{
	struct FFuncs
	{
		static PyObject* New(PyTypeObject* InType, PyObject* InArgs, PyObject* InKwds)
		{
			return (PyObject*)SelfType::New(InType);
		}

		static void Dealloc(SelfType* InSelf)
		{
			SelfType::Free(InSelf);
		}

		static int Init(SelfType* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			PyObject* PyTypeObj = nullptr;

			static const char *ArgsKwdList[] = { "type", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "O:call", (char**)ArgsKwdList, &PyTypeObj))
			{
				return -1;
			}

			ObjectType* IterFilter = SelfType::ExtractFilter(InSelf, PyTypeObj);
			if (!IterFilter)
			{
				return -1;
			}

			return SelfType::Init(InSelf, ObjectType::StaticClass(), IterFilter);
		}

		static SelfType* GetIter(SelfType* InSelf)
		{
			return SelfType::GetIter(InSelf);
		}

		static PyObject* IterNext(SelfType* InSelf)
		{
			return SelfType::IterNext(InSelf);
		}
	};

	PyTypeObject PyType = {
		PyVarObject_HEAD_INIT(nullptr, 0)
		InTypeName, /* tp_name */
		sizeof(SelfType), /* tp_basicsize */
	};

	PyType.tp_new = (newfunc)&FFuncs::New;
	PyType.tp_dealloc = (destructor)&FFuncs::Dealloc;
	PyType.tp_init = (initproc)&FFuncs::Init;
	PyType.tp_iter = (getiterfunc)&FFuncs::GetIter;
	PyType.tp_iternext = (iternextfunc)&FFuncs::IterNext;

	PyType.tp_flags = Py_TPFLAGS_DEFAULT;
	PyType.tp_doc = InTypeDoc;

	return PyType;
}


PyTypeObject InitializePyUValueDefType()
{
	struct FFuncs
	{
		static PyObject* New(PyTypeObject* InType, PyObject* InArgs, PyObject* InKwds)
		{
			return (PyObject*)FPyUValueDef::New(InType);
		}

		static void Dealloc(FPyUValueDef* InSelf)
		{
			FPyUValueDef::Free(InSelf);
		}

		static int Init(FPyUValueDef* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			PyObject* PyValueObj = nullptr;
			PyObject* PyMetaObj = nullptr;

			static const char *ArgsKwdList[] = { "val", "meta", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "OO:call", (char**)ArgsKwdList, &PyValueObj, &PyMetaObj))
			{
				return -1;
			}

			if (PyValueObj == Py_None)
			{
				PyUtil::SetPythonError(PyExc_Exception, InSelf, TEXT("'val' cannot be 'None'"));
				return -1;
			}

			return FPyUValueDef::Init(InSelf, PyValueObj, PyMetaObj);
		}
	};

	PyTypeObject PyType = {
		PyVarObject_HEAD_INIT(nullptr, 0)
		"ValueDef", /* tp_name */
		sizeof(FPyUValueDef), /* tp_basicsize */
	};

	PyType.tp_new = (newfunc)&FFuncs::New;
	PyType.tp_dealloc = (destructor)&FFuncs::Dealloc;
	PyType.tp_init = (initproc)&FFuncs::Init;

	PyType.tp_flags = Py_TPFLAGS_DEFAULT;
	PyType.tp_doc = "Type used to define constant values from Python";

	return PyType;
}


PyTypeObject InitializePyFPropertyDefType()
{
	struct FFuncs
	{
		static PyObject* New(PyTypeObject* InType, PyObject* InArgs, PyObject* InKwds)
		{
			return (PyObject*)FPyFPropertyDef::New(InType);
		}

		static void Dealloc(FPyFPropertyDef* InSelf)
		{
			FPyFPropertyDef::Free(InSelf);
		}

		static int Init(FPyFPropertyDef* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			PyObject* PyPropTypeObj = nullptr;
			PyObject* PyMetaObj = nullptr;
			PyObject* PyPropGetterObj = nullptr;
			PyObject* PyPropSetterObj = nullptr;

			static const char *ArgsKwdList[] = { "type", "meta", "getter", "setter", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "OOOO:call", (char**)ArgsKwdList, &PyPropTypeObj, &PyMetaObj, &PyPropGetterObj, &PyPropSetterObj))
			{
				return -1;
			}

			const FString ErrorCtxt = PyUtil::GetErrorContext(InSelf);

			FString PropGetter;
			if (!PyCoreUtil::ConvertOptionalString(PyPropGetterObj, PropGetter, *ErrorCtxt, TEXT("Failed to convert parameter 'getter' to a string (expected 'None' or 'str')")))
			{
				return -1;
			}

			FString PropSetter;
			if (!PyCoreUtil::ConvertOptionalString(PyPropSetterObj, PropSetter, *ErrorCtxt, TEXT("Failed to convert parameter 'setter' to a string (expected 'None' or 'str')")))
			{
				return -1;
			}

			return FPyFPropertyDef::Init(InSelf, PyPropTypeObj, PyMetaObj, MoveTemp(PropGetter), MoveTemp(PropSetter));
		}
	};

	PyTypeObject PyType = {
		PyVarObject_HEAD_INIT(nullptr, 0)
		"PropertyDef", /* tp_name */
		sizeof(FPyFPropertyDef), /* tp_basicsize */
	};

	PyType.tp_new = (newfunc)&FFuncs::New;
	PyType.tp_dealloc = (destructor)&FFuncs::Dealloc;
	PyType.tp_init = (initproc)&FFuncs::Init;

	PyType.tp_flags = Py_TPFLAGS_DEFAULT;
	PyType.tp_doc = "Type used to define FProperty fields from Python";

	return PyType;
}


PyTypeObject InitializePyUFunctionDefType()
{
	struct FFuncs
	{
		static PyObject* New(PyTypeObject* InType, PyObject* InArgs, PyObject* InKwds)
		{
			return (PyObject*)FPyUFunctionDef::New(InType);
		}

		static void Dealloc(FPyUFunctionDef* InSelf)
		{
			FPyUFunctionDef::Free(InSelf);
		}

		static int Init(FPyUFunctionDef* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			PyObject* PyFuncObj = nullptr;
			PyObject* PyMetaObj = nullptr;
			PyObject* PyFuncRetTypeObj = nullptr;
			PyObject* PyFuncParamTypesObj = nullptr;
			PyObject* PyFuncOverrideObj = nullptr;
			PyObject* PyFuncStaticObj = nullptr;
			PyObject* PyFuncPureObj = nullptr;
			PyObject* PyFuncGetterObj = nullptr;
			PyObject* PyFuncSetterObj = nullptr;

			static const char *ArgsKwdList[] = { "func", "meta", "ret", "params", "override", "static", "pure", "getter", "setter", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "OOOOOOOOO:call", (char**)ArgsKwdList, &PyFuncObj, &PyMetaObj, &PyFuncRetTypeObj, &PyFuncParamTypesObj, &PyFuncOverrideObj, &PyFuncStaticObj, &PyFuncPureObj, &PyFuncGetterObj, &PyFuncSetterObj))
			{
				return -1;
			}

			const FString ErrorCtxt = PyUtil::GetErrorContext(InSelf);

			EPyUFunctionDefFlags FuncFlags = EPyUFunctionDefFlags::None;
			if (!PyCoreUtil::ConvertOptionalFunctionFlag(PyFuncOverrideObj, FuncFlags, EPyUFunctionDefFlags::Override, EPyUFunctionDefFlags::None, *ErrorCtxt, TEXT("Failed to convert parameter 'override' to a flag (expected 'None' or 'bool')")))
			{
				return -1;
			}
			if (!PyCoreUtil::ConvertOptionalFunctionFlag(PyFuncStaticObj, FuncFlags, EPyUFunctionDefFlags::Static, EPyUFunctionDefFlags::None, *ErrorCtxt, TEXT("Failed to convert parameter 'static' to a flag (expected 'None' or 'bool')")))
			{
				return -1;
			}
			if (!PyCoreUtil::ConvertOptionalFunctionFlag(PyFuncPureObj, FuncFlags, EPyUFunctionDefFlags::Pure, EPyUFunctionDefFlags::Impure, *ErrorCtxt, TEXT("Failed to convert parameter 'pure' to a flag (expected 'None' or 'bool')")))
			{
				return -1;
			}
			if (!PyCoreUtil::ConvertOptionalFunctionFlag(PyFuncGetterObj, FuncFlags, EPyUFunctionDefFlags::Getter, EPyUFunctionDefFlags::None, *ErrorCtxt, TEXT("Failed to convert parameter 'getter' to a flag (expected 'None' or 'bool')")))
			{
				return -1;
			}
			if (!PyCoreUtil::ConvertOptionalFunctionFlag(PyFuncSetterObj, FuncFlags, EPyUFunctionDefFlags::Setter, EPyUFunctionDefFlags::None, *ErrorCtxt, TEXT("Failed to convert parameter 'setter' to a flag (expected 'None' or 'bool')")))
			{
				return -1;
			}

			return FPyUFunctionDef::Init(InSelf, PyFuncObj, PyFuncRetTypeObj, PyFuncParamTypesObj, PyMetaObj, FuncFlags);
		}
	};

	PyTypeObject PyType = {
		PyVarObject_HEAD_INIT(nullptr, 0)
		"FunctionDef", /* tp_name */
		sizeof(FPyUFunctionDef), /* tp_basicsize */
	};

	PyType.tp_new = (newfunc)&FFuncs::New;
	PyType.tp_dealloc = (destructor)&FFuncs::Dealloc;
	PyType.tp_init = (initproc)&FFuncs::Init;

	PyType.tp_flags = Py_TPFLAGS_DEFAULT;
	PyType.tp_doc = "Type used to define UFunction fields from Python";

	return PyType;
}


PyTypeObject PyDelegateHandleType = InitializePyWrapperBasicType<FPyDelegateHandle>("_DelegateHandle", "Type for all Unreal exposed FDelegateHandle instances");
PyTypeObject PyTickerDelegateHandleType = InitializePyWrapperBasicType<FPyTickerDelegateHandle>("_TickerDelegateHandle", "Type for all Unreal exposed FTSTicker::FDelegateHandle instances");
PyTypeObject PyScopedSlowTaskType = InitializePyScopedSlowTaskType();
PyTypeObject PyObjectIteratorType = InitializePyObjectIteratorType();
PyTypeObject PyClassIteratorType = InitializePyTypeIteratorType<UClass, FPyClassIterator>("ClassIterator", "Type for iterating Unreal class types");
PyTypeObject PyStructIteratorType = InitializePyTypeIteratorType<UScriptStruct, FPyStructIterator>("StructIterator", "Type for iterating Unreal struct types");
PyTypeObject PyTypeIteratorType = InitializePyTypeIteratorType<UStruct, FPyTypeIterator>("TypeIterator", "Type for iterating Python types");
PyTypeObject PyUValueDefType = InitializePyUValueDefType();
PyTypeObject PyFPropertyDefType = InitializePyFPropertyDefType();
PyTypeObject PyUFunctionDefType = InitializePyUFunctionDefType();


namespace PyCore
{

bool ShouldLog(const FString& InLogMessage)
{
	if (InLogMessage.IsEmpty())
	{
		return false;
	}

	for (const TCHAR LogChar : InLogMessage)
	{
		if (!FChar::IsWhitespace(LogChar))
		{
			return true;
		}
	}

	return false;
}

PyObject* Log(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyObj = nullptr;
	if (PyArg_ParseTuple(InArgs, "O:log", &PyObj))
	{
		const FString LogMessage = PyUtil::PyObjectToUEString(PyObj);
		if (ShouldLog(LogMessage))
		{
			Py_BEGIN_ALLOW_THREADS
			UE_LOGF(LogPython, Log, "%ls", *LogMessage);
			Py_END_ALLOW_THREADS
			GetPythonLogCapture().Broadcast(EPythonLogOutputType::Info, *LogMessage);
		}

		Py_RETURN_NONE;
	}

	return nullptr;
}

PyObject* LogVerbose(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyObj = nullptr;
	if (PyArg_ParseTuple(InArgs, "O:log_verbose", &PyObj))
	{
		// Unlike the other log functions, gate the capture broadcast on the category
		// verbosity too, so suppressed verbose output doesn't still reach Python log
		// capture consumers (and the string conversion is skipped when suppressed).
		if (UE_LOG_ACTIVE(LogPython, Verbose))
		{
			const FString LogMessage = PyUtil::PyObjectToUEString(PyObj);
			if (ShouldLog(LogMessage))
			{
				Py_BEGIN_ALLOW_THREADS
				UE_LOGF(LogPython, Verbose, "%ls", *LogMessage);
				Py_END_ALLOW_THREADS
				GetPythonLogCapture().Broadcast(EPythonLogOutputType::Info, *LogMessage);
			}
		}

		Py_RETURN_NONE;
	}

	return nullptr;
}

PyObject* LogDisplay(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyObj = nullptr;
	if (PyArg_ParseTuple(InArgs, "O:log_display", &PyObj))
	{
		const FString LogMessage = PyUtil::PyObjectToUEString(PyObj);
		if (ShouldLog(LogMessage))
		{
			Py_BEGIN_ALLOW_THREADS
			UE_LOGF(LogPython, Display, "%ls", *LogMessage);
			Py_END_ALLOW_THREADS
			GetPythonLogCapture().Broadcast(EPythonLogOutputType::Info, *LogMessage);
		}

		Py_RETURN_NONE;
	}

	return nullptr;
}

PyObject* LogWarning(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyObj = nullptr;
	if (PyArg_ParseTuple(InArgs, "O:log_warning", &PyObj))
	{
		const FString LogMessage = PyUtil::PyObjectToUEString(PyObj);
		if (ShouldLog(LogMessage))
		{
			Py_BEGIN_ALLOW_THREADS
			UE_LOGF(LogPython, Warning, "%ls", *LogMessage);
			Py_END_ALLOW_THREADS
			GetPythonLogCapture().Broadcast(EPythonLogOutputType::Warning, *LogMessage);
		}

		Py_RETURN_NONE;
	}

	return nullptr;
}

PyObject* LogError(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyObj = nullptr;
	if (PyArg_ParseTuple(InArgs, "O:log_error", &PyObj))
	{
		const FString LogMessage = PyUtil::PyObjectToUEString(PyObj);
		if (ShouldLog(LogMessage))
		{
			Py_BEGIN_ALLOW_THREADS
			UE_LOGF(LogPython, Error, "%ls", *LogMessage);
			Py_END_ALLOW_THREADS
			GetPythonLogCapture().Broadcast(EPythonLogOutputType::Error, *LogMessage);
		}

		Py_RETURN_NONE;
	}

	return nullptr;
}

PyObject* LogFlush(PyObject* InSelf)
{
	if (GLog)
	{
		Py_BEGIN_ALLOW_THREADS
		GLog->Flush();
		Py_END_ALLOW_THREADS
	}

	Py_RETURN_NONE;
}

PyObject* Reload(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyObj = nullptr;
	if (!PyArg_ParseTuple(InArgs, "O:reload", &PyObj))
	{
		return nullptr;
	}
	
	FString ModuleName;
	if (!PyConversion::Nativize(PyObj, ModuleName))
	{
		return nullptr;
	}

	FPythonScriptPlugin* PythonScriptPlugin = FPythonScriptPlugin::Get();
	if (PythonScriptPlugin)
	{
		PythonScriptPlugin->ImportUnrealModule(*ModuleName);
	}

	Py_RETURN_NONE;
}

PyObject* LoadModule(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyObj = nullptr;
	if (!PyArg_ParseTuple(InArgs, "O:load_module", &PyObj))
	{
		return nullptr;
	}

	FString ModuleName;
	if (!PyConversion::Nativize(PyObj, ModuleName))
	{
		return nullptr;
	}

	if (!FModuleManager::Get().ModuleExists(*ModuleName))
	{
		PyUtil::SetPythonError(PyExc_KeyError, TEXT("load_module"), *FString::Printf(TEXT("'%s' isn't a known module name"), *ModuleName));
		return nullptr;
	}

	IModuleInterface* ModulePtr = FModuleManager::Get().LoadModule(*ModuleName);
	if (ModulePtr)
	{
		FPythonScriptPlugin* PythonScriptPlugin = FPythonScriptPlugin::Get();
		if (PythonScriptPlugin)
		{
			PythonScriptPlugin->ImportUnrealModule(*ModuleName);
		}
	}

	Py_RETURN_NONE;
}

PyObject* FindOrLoadObjectImpl(PyObject* InSelf, PyObject* InArgs, PyObject* InKwds, const TCHAR* InFuncName, const TFunctionRef<UObject*(UClass*, UObject*, const TCHAR*)>& InFunc)
{
	PyObject* PyOuterObj = nullptr;
	PyObject* PyNameObj = nullptr;
	PyObject* PyTypeObj = nullptr;
	PyObject* PyFollowRedirectorsObj = nullptr;

	static const char *ArgsKwdList[] = { "outer", "name", "type", "follow_redirectors", nullptr };
	if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, TCHAR_TO_UTF8(*FString::Printf(TEXT("OO|OO:%s"), InFuncName)), (char**)ArgsKwdList, &PyOuterObj, &PyNameObj, &PyTypeObj, &PyFollowRedirectorsObj))
	{
		return nullptr;
	}

	UObject* ObjectOuter = nullptr;
	if (!PyConversion::Nativize(PyOuterObj, ObjectOuter))
	{
		PyUtil::SetPythonError(PyExc_TypeError, InFuncName, *FString::Printf(TEXT("Failed to convert 'outer' (%s) to 'Object'"), *PyUtil::GetFriendlyTypename(PyOuterObj)));
		return nullptr;
	}

	FString ObjectName;
	if (!PyConversion::Nativize(PyNameObj, ObjectName))
	{
		PyUtil::SetPythonError(PyExc_TypeError, InFuncName, *FString::Printf(TEXT("Failed to convert 'name' (%s) to 'String'"), *PyUtil::GetFriendlyTypename(PyNameObj)));
		return nullptr;
	}

	UClass* ObjectType = nullptr;
	if (PyTypeObj && !PyConversion::NativizeClass(PyTypeObj, ObjectType, nullptr))
	{
		PyUtil::SetPythonError(PyExc_TypeError, InFuncName, *FString::Printf(TEXT("Failed to convert 'type' (%s) to 'Class'"), *PyUtil::GetFriendlyTypename(PyTypeObj)));
		return nullptr;
	}
	if (!ObjectType)
	{
		ObjectType = UObject::StaticClass();
	}

	bool bFollowRedirectors = true;
	if (PyFollowRedirectorsObj && !PyConversion::Nativize(PyFollowRedirectorsObj, bFollowRedirectors))
	{
		PyUtil::SetPythonError(PyExc_TypeError, InFuncName, *FString::Printf(TEXT("Failed to convert 'follow_redirectors' (%s) to 'bool'"), *PyUtil::GetFriendlyTypename(PyFollowRedirectorsObj)));
		return nullptr;
	}

	UObject* PotentialObject = InFunc(UObject::StaticClass(), ObjectOuter, *ObjectName);

	// Follow any redirectors
	if (bFollowRedirectors)
	{
		while (UObjectRedirector* Redirector = Cast<UObjectRedirector>(PotentialObject))
		{
			PotentialObject = Redirector->DestinationObject;
		}
	}

	// Make sure the object is of the correct type
	if (PotentialObject && !PotentialObject->IsA(ObjectType))
	{
		PotentialObject = nullptr;
	}

	return PyConversion::Pythonize(PotentialObject);
}

PyObject* NewObject(PyObject* InSelf, PyObject* InArgs, PyObject* InKwds)
{
	UClass* ObjectType = nullptr;
	UObject* ObjectOuter = GetTransientPackage();
	FName ObjectName;
	UClass* ObjectBaseType = nullptr;

	// Parse the args
	{
		PyObject* PyTypeObj = nullptr;
		PyObject* PyOuterObj = nullptr;
		PyObject* PyNameObj = nullptr;
		PyObject* PyBaseTypeObj = nullptr;

		static const char* ArgsKwdList[] = { "type", "outer", "name", "base_type", nullptr };
		if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "O|OOO:new_object", (char**)ArgsKwdList, &PyTypeObj, &PyOuterObj, &PyNameObj, &PyBaseTypeObj))
		{
			return nullptr;
		}

		if (!PyConversion::NativizeClass(PyTypeObj, ObjectType, UObject::StaticClass()))
		{
			PyUtil::SetPythonError(PyExc_TypeError, TEXT("new_object"), *FString::Printf(TEXT("Failed to convert 'type' (%s) to 'Class'"), *PyUtil::GetFriendlyTypename(PyTypeObj)));
			return nullptr;
		}

		// If PyOuterObj is None, Nativize() will convert 'PyOuterObj=None' into 'nullptr'. That will overwrite the desired default value 'transient package'.
		if (PyOuterObj && PyOuterObj != Py_None && !PyConversion::Nativize(PyOuterObj, ObjectOuter))
		{
			PyUtil::SetPythonError(PyExc_TypeError, TEXT("new_object"), *FString::Printf(TEXT("Failed to convert 'outer' (%s) to 'Object'"), *PyUtil::GetFriendlyTypename(PyOuterObj)));
			return nullptr;
		}

		if (PyNameObj && !PyConversion::Nativize(PyNameObj, ObjectName))
		{
			PyUtil::SetPythonError(PyExc_TypeError, TEXT("new_object"), *FString::Printf(TEXT("Failed to convert 'name' (%s) to 'Name'"), *PyUtil::GetFriendlyTypename(PyNameObj)));
			return nullptr;
		}

		if (PyBaseTypeObj && !PyConversion::NativizeClass(PyBaseTypeObj, ObjectBaseType, UObject::StaticClass()))
		{
			PyUtil::SetPythonError(PyExc_TypeError, TEXT("new_object"), *FString::Printf(TEXT("Failed to convert 'base_type' (%s) to 'Class'"), *PyUtil::GetFriendlyTypename(PyBaseTypeObj)));
			return nullptr;
		}
	}

	// Create the instance
	UObject* ObjectInstance = PyUtil::NewObject(ObjectType, ObjectOuter, ObjectName, ObjectBaseType, TEXT("new_object"));
	if (!ObjectInstance)
	{
		// PyUtil::NewObject should have set an error state
		return nullptr;
	}

	return PyConversion::Pythonize(ObjectInstance);
}

PyObject* FindObject(PyObject* InSelf, PyObject* InArgs, PyObject* InKwds)
{
	return FindOrLoadObjectImpl(InSelf, InArgs, InKwds, TEXT("find_object"), [](UClass* ObjectType, UObject* ObjectOuter, const TCHAR* ObjectName)
	{
		UObject* Object = nullptr;
		Py_BEGIN_ALLOW_THREADS
		Object = ::StaticFindObject(ObjectType, ObjectOuter, ObjectName);
		Py_END_ALLOW_THREADS
		return Object;
	});
}

PyObject* LoadObject(PyObject* InSelf, PyObject* InArgs, PyObject* InKwds)
{
	return FindOrLoadObjectImpl(InSelf, InArgs, InKwds, TEXT("load_object"), [](UClass* ObjectType, UObject* ObjectOuter, const TCHAR* ObjectName)
	{
		UObject* Object = nullptr;
		Py_BEGIN_ALLOW_THREADS
		Object = ::StaticLoadObject(ObjectType, ObjectOuter, ObjectName);
		Py_END_ALLOW_THREADS
		return Object;
	});
}

PyObject* LoadClass(PyObject* InSelf, PyObject* InArgs, PyObject* InKwds)
{
	PyObject* PyOuterObj = nullptr;
	PyObject* PyNameObj = nullptr;
	PyObject* PyTypeObj = nullptr;

	static const char *ArgsKwdList[] = { "outer", "name", "type", nullptr };
	if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "OO|O:load_class", (char**)ArgsKwdList, &PyOuterObj, &PyNameObj, &PyTypeObj))
	{
		return nullptr;
	}

	UObject* ObjectOuter = nullptr;
	if (!PyConversion::Nativize(PyOuterObj, ObjectOuter))
	{
		PyUtil::SetPythonError(PyExc_TypeError, TEXT("load_class"), *FString::Printf(TEXT("Failed to convert 'outer' (%s) to 'Object'"), *PyUtil::GetFriendlyTypename(PyOuterObj)));
		return nullptr;
	}

	FString ObjectName;
	if (!PyConversion::Nativize(PyNameObj, ObjectName))
	{
		PyUtil::SetPythonError(PyExc_TypeError, TEXT("load_class"), *FString::Printf(TEXT("Failed to convert 'name' (%s) to 'String'"), *PyUtil::GetFriendlyTypename(PyNameObj)));
		return nullptr;
	}

	UClass* ObjectType = nullptr;
	if (PyTypeObj && !PyConversion::NativizeClass(PyTypeObj, ObjectType, nullptr))
	{
		PyUtil::SetPythonError(PyExc_TypeError, TEXT("load_class"), *FString::Printf(TEXT("Failed to convert 'type' (%s) to 'Class'"), *PyUtil::GetFriendlyTypename(PyTypeObj)));
		return nullptr;
	}
	if (!ObjectType)
	{
		ObjectType = UObject::StaticClass();
	}

	UClass* PotentialClass = nullptr;
	Py_BEGIN_ALLOW_THREADS
	PotentialClass = ::StaticLoadClass(ObjectType, ObjectOuter, *ObjectName);
	Py_END_ALLOW_THREADS
	return PyConversion::PythonizeClass(PotentialClass);
}

PyObject* FindOrLoadAssetImpl(PyObject* InSelf, PyObject* InArgs, PyObject* InKwds, const TCHAR* InFuncName, const TFunctionRef<UObject*(UClass*, UObject*, const TCHAR*)>& InFunc)
{
	PyObject* PyNameObj = nullptr;
	PyObject* PyTypeObj = nullptr;
	PyObject* PyFollowRedirectorsObj = nullptr;

	static const char *ArgsKwdList[] = { "name", "type", "follow_redirectors", nullptr };
	if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, TCHAR_TO_UTF8(*FString::Printf(TEXT("O|OO:%s"), InFuncName)), (char**)ArgsKwdList, &PyNameObj, &PyTypeObj, &PyFollowRedirectorsObj))
	{
		return nullptr;
	}

	FString ObjectName;
	if (!PyConversion::Nativize(PyNameObj, ObjectName))
	{
		PyUtil::SetPythonError(PyExc_TypeError, InFuncName, *FString::Printf(TEXT("Failed to convert 'name' (%s) to 'String'"), *PyUtil::GetFriendlyTypename(PyNameObj)));
		return nullptr;
	}

	UClass* ObjectType = nullptr;
	if (PyTypeObj && !PyConversion::NativizeClass(PyTypeObj, ObjectType, nullptr))
	{
		PyUtil::SetPythonError(PyExc_TypeError, InFuncName, *FString::Printf(TEXT("Failed to convert 'type' (%s) to 'Class'"), *PyUtil::GetFriendlyTypename(PyTypeObj)));
		return nullptr;
	}
	if (!ObjectType)
	{
		ObjectType = UObject::StaticClass();
	}

	bool bFollowRedirectors = true;
	if (PyFollowRedirectorsObj && !PyConversion::Nativize(PyFollowRedirectorsObj, bFollowRedirectors))
	{
		PyUtil::SetPythonError(PyExc_TypeError, InFuncName, *FString::Printf(TEXT("Failed to convert 'follow_redirectors' (%s) to 'bool'"), *PyUtil::GetFriendlyTypename(PyFollowRedirectorsObj)));
		return nullptr;
	}

	UObject* PotentialAsset = InFunc(UObject::StaticClass(), nullptr, *ObjectName);
	
	// If we found a package, try and get the primary asset from it
	if (UPackage* FoundPackage = Cast<UPackage>(PotentialAsset))
	{
		PotentialAsset = InFunc(UObject::StaticClass(), FoundPackage, *FPackageName::GetShortName(FoundPackage));
	}

	// Follow any redirectors
	if (bFollowRedirectors)
	{
		while (UObjectRedirector* Redirector = Cast<UObjectRedirector>(PotentialAsset))
		{
			PotentialAsset = Redirector->DestinationObject;
		}
	}

	// Make sure the object is an asset of the correct type
	if (PotentialAsset && (!PotentialAsset->IsAsset() || !PotentialAsset->IsA(ObjectType)))
	{
		PotentialAsset = nullptr;
	}

	return PyConversion::Pythonize(PotentialAsset);
}

PyObject* FindAsset(PyObject* InSelf, PyObject* InArgs, PyObject* InKwds)
{
	return FindOrLoadAssetImpl(InSelf, InArgs, InKwds, TEXT("find_asset"), [](UClass* ObjectType, UObject* ObjectOuter, const TCHAR* ObjectName)
	{
		UObject* Object = nullptr;
		Py_BEGIN_ALLOW_THREADS
		Object = ::StaticFindObject(ObjectType, ObjectOuter, ObjectName);
		Py_END_ALLOW_THREADS
		return Object;
	});
}

PyObject* LoadAsset(PyObject* InSelf, PyObject* InArgs, PyObject* InKwds)
{
	return FindOrLoadAssetImpl(InSelf, InArgs, InKwds, TEXT("load_asset"), [](UClass* ObjectType, UObject* ObjectOuter, const TCHAR* ObjectName)
	{
		UObject* Object = nullptr;
		Py_BEGIN_ALLOW_THREADS
		Object = ::StaticLoadObject(ObjectType, ObjectOuter, ObjectName);
		Py_END_ALLOW_THREADS
		return Object;
	});
}

PyObject* FindOrLoadPackageImpl(PyObject* InSelf, PyObject* InArgs, const TCHAR* InFuncName, const TFunctionRef<UPackage*(const TCHAR*)>& InFunc)
{
	PyObject* PyNameObj = nullptr;

	if (!PyArg_ParseTuple(InArgs, TCHAR_TO_UTF8(*FString::Printf(TEXT("O:%s"), InFuncName)), &PyNameObj))
	{
		return nullptr;
	}

	FString PackageName;
	if (!PyConversion::Nativize(PyNameObj, PackageName))
	{
		PyUtil::SetPythonError(PyExc_TypeError, InFuncName, *FString::Printf(TEXT("Failed to convert 'name' (%s) to 'String'"), *PyUtil::GetFriendlyTypename(PyNameObj)));
		return nullptr;
	}

	return PyConversion::Pythonize(InFunc(*PackageName));
}

PyObject* FindPackage(PyObject* InSelf, PyObject* InArgs)
{
	return FindOrLoadPackageImpl(InSelf, InArgs, TEXT("find_package"), [](const TCHAR* PackageName)
	{
		UPackage* Package = nullptr;
		Py_BEGIN_ALLOW_THREADS
		Package = ::FindPackage(nullptr, PackageName);
		Py_END_ALLOW_THREADS
		return Package;
	});
}

PyObject* LoadPackage(PyObject* InSelf, PyObject* InArgs)
{
	return FindOrLoadPackageImpl(InSelf, InArgs, TEXT("load_package"), [](const TCHAR* PackageName)
	{
		UPackage* Package = nullptr;
		Py_BEGIN_ALLOW_THREADS
		Package = ::LoadPackage(nullptr, PackageName, LOAD_None);
		Py_END_ALLOW_THREADS
		return Package;
	});
}

PyObject* GetDefaultObject(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyObj = nullptr;
	if (!PyArg_ParseTuple(InArgs, "O:get_default_object", &PyObj))
	{
		return nullptr;
	}

	UClass* Class = nullptr;
	if (!PyConversion::NativizeClass(PyObj, Class, nullptr))
	{
		return nullptr;
	}

	UObject* CDO = Class ? ::GetMutableDefault<UObject>(Class) : nullptr;
	return PyConversion::Pythonize(CDO);
}

PyObject* PurgeObjectReferences(PyObject* InSelf, PyObject* InArgs, PyObject* InKwds)
{
	PyObject* PyObj = nullptr;
	PyObject* PyIncludeInnersObj = nullptr;

	static const char *ArgsKwdList[] = { "obj", "include_inners", nullptr };
	if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "O|O:purge_object_references", (char**)ArgsKwdList, &PyObj, &PyIncludeInnersObj))
	{
		return nullptr;
	}

	UObject* Object = nullptr;
	if (!PyConversion::Nativize(PyObj, Object))
	{
		PyUtil::SetPythonError(PyExc_TypeError, TEXT("purge_object_references"), *FString::Printf(TEXT("Failed to convert 'obj' (%s) to 'Object'"), *PyUtil::GetFriendlyTypename(PyObj)));
		return nullptr;
	}

	bool bIncludeInners = true;
	if (PyIncludeInnersObj && !PyConversion::Nativize(PyIncludeInnersObj, bIncludeInners))
	{
		PyUtil::SetPythonError(PyExc_TypeError, TEXT("purge_object_references"), *FString::Printf(TEXT("Failed to convert 'include_inners' (%s) to 'bool'"), *PyUtil::GetFriendlyTypename(PyIncludeInnersObj)));
		return nullptr;
	}

	FPyReferenceCollector::Get().PurgeUnrealObjectReferences(Object, bIncludeInners);

	Py_RETURN_NONE;
}

PyObject* GenerateClass(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyObj = nullptr;
	PyObject* PyMetaDataObj = nullptr;
	if (!PyArg_ParseTuple(InArgs, "O|O:generate_class", &PyObj, &PyMetaDataObj))
	{
		return nullptr;
	}
	check(PyObj);

	if (!PyType_Check(PyObj))
	{
		PyUtil::SetPythonError(PyExc_TypeError, TEXT("generate_class"), *FString::Printf(TEXT("Parameter must be a 'type' not '%s'"), *PyUtil::GetFriendlyTypename(PyObj)));
		return nullptr;
	}

	PyTypeObject* PyType = (PyTypeObject*)PyObj;
	if (!PyType_IsSubtype(PyType, &PyWrapperObjectType))
	{
		PyUtil::SetPythonError(PyExc_Exception, TEXT("generate_class"), *FString::Printf(TEXT("Type '%s' does not derive from an Unreal class type"), *PyUtil::GetFriendlyTypename(PyType)));
		return nullptr;
	}
	
	// We only need to generate classes for types without meta-data, as any types with meta-data have already been generated
	if (!FPyWrapperObjectMetaData::GetMetaData(PyType))
	{
		if (!PyUtil::IsTypeGenerationAllowed(PyType))
		{
			return nullptr;
		}
		UPythonGeneratedClass* GeneratedClass = UPythonGeneratedClass::GenerateClass(PyType);
		if (!GeneratedClass)
		{
			PyUtil::SetPythonError(PyExc_Exception, TEXT("generate_class"), *FString::Printf(TEXT("Failed to generate an Unreal class for the Python type '%s'"), *PyUtil::GetFriendlyTypename(PyType)));
			return nullptr;
		}

		// Applied after generation rather than inside the builder for two reasons: the class already
		// carries its final name here, so these keys do not depend on metadata surviving the rename
		// the builder performs, and an explicit ToolTip wins over the one derived from the type's
		// doc string instead of being overwritten by it.
		if (PyMetaDataObj && PyMetaDataObj != Py_None)
		{
			PyCoreUtil::ApplyMetaData(PyMetaDataObj, [GeneratedClass](const FString& InMetaDataKey, const FString& InMetaDataValue)
			{
				GeneratedClass->SetMetaData(*InMetaDataKey, *InMetaDataValue);
			});
		}
	}

	Py_RETURN_NONE;
}

PyObject* GenerateStruct(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyObj = nullptr;
	PyObject* PyMetaDataObj = nullptr;
	if (!PyArg_ParseTuple(InArgs, "O|O:generate_struct", &PyObj, &PyMetaDataObj))
	{
		return nullptr;
	}
	check(PyObj);

	if (!PyType_Check(PyObj))
	{
		PyUtil::SetPythonError(PyExc_TypeError, TEXT("generate_struct"), *FString::Printf(TEXT("Parameter must be a 'type' not '%s'"), *PyUtil::GetFriendlyTypename(PyObj)));
		return nullptr;
	}

	PyTypeObject* PyType = (PyTypeObject*)PyObj;
	if (!PyType_IsSubtype(PyType, &PyWrapperStructType))
	{
		PyUtil::SetPythonError(PyExc_Exception, TEXT("generate_struct"), *FString::Printf(TEXT("Type '%s' does not derive from an Unreal struct type"), *PyUtil::GetFriendlyTypename(PyType)));
		return nullptr;
	}

	// We only need to generate structs for types without meta-data, as any types with meta-data have already been generated
	if (!FPyWrapperStructMetaData::GetMetaData(PyType))
	{
		if (!PyUtil::IsTypeGenerationAllowed(PyType))
		{
			return nullptr;
		}
		UPythonGeneratedStruct* GeneratedStruct = UPythonGeneratedStruct::GenerateStruct(PyType);
		if (!GeneratedStruct)
		{
			PyUtil::SetPythonError(PyExc_Exception, TEXT("generate_struct"), *FString::Printf(TEXT("Failed to generate an Unreal struct for the Python type '%s'"), *PyUtil::GetFriendlyTypename(PyType)));
			return nullptr;
		}

		// Applied after generation so the keys land on the struct under its final name, matching
		// how generate_class applies them.
		if (PyMetaDataObj && PyMetaDataObj != Py_None)
		{
			PyCoreUtil::ApplyMetaData(PyMetaDataObj, [GeneratedStruct](const FString& InMetaDataKey, const FString& InMetaDataValue)
			{
				GeneratedStruct->SetMetaData(*InMetaDataKey, *InMetaDataValue);
			});
		}
	}

	Py_RETURN_NONE;
}

PyObject* GenerateEnum(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyObj = nullptr;
	PyObject* PyMetaDataObj = nullptr;
	if (!PyArg_ParseTuple(InArgs, "O|O:generate_enum", &PyObj, &PyMetaDataObj))
	{
		return nullptr;
	}
	check(PyObj);

	if (!PyType_Check(PyObj))
	{
		PyUtil::SetPythonError(PyExc_TypeError, TEXT("generate_enum"), *FString::Printf(TEXT("Parameter must be a 'type' not '%s'"), *PyUtil::GetFriendlyTypename(PyObj)));
		return nullptr;
	}

	PyTypeObject* PyType = (PyTypeObject*)PyObj;
	if (!PyType_IsSubtype(PyType, &PyWrapperEnumType))
	{
		PyUtil::SetPythonError(PyExc_Exception, TEXT("generate_enum"), *FString::Printf(TEXT("Type '%s' does not derive from the Unreal enum type"), *PyUtil::GetFriendlyTypename(PyType)));
		return nullptr;
	}

	// We only need to generate enums for types without meta-data, as any types with meta-data have already been generated
	if (!FPyWrapperEnumMetaData::GetMetaData(PyType))
	{
		if (!PyUtil::IsTypeGenerationAllowed(PyType))
		{
			return nullptr;
		}
		UPythonGeneratedEnum* GeneratedEnum = UPythonGeneratedEnum::GenerateEnum(PyType);
		if (!GeneratedEnum)
		{
			PyUtil::SetPythonError(PyExc_Exception, TEXT("generate_enum"), *FString::Printf(TEXT("Failed to generate an Unreal enum for the Python type '%s'"), *PyUtil::GetFriendlyTypename(PyType)));
			return nullptr;
		}

		// INDEX_NONE targets the enum itself rather than one of its enumerators; per-enumerator
		// meta-data is declared with unreal.uvalue(..., meta={...}) instead.
		if (PyMetaDataObj && PyMetaDataObj != Py_None)
		{
			PyCoreUtil::ApplyMetaData(PyMetaDataObj, [GeneratedEnum](const FString& InMetaDataKey, const FString& InMetaDataValue)
			{
				GeneratedEnum->SetMetaData(*InMetaDataKey, *InMetaDataValue, INDEX_NONE);
			});
		}
	}

	Py_RETURN_NONE;
}

PyObject* FlushGeneratedTypeReinstancing(PyObject* InSelf)
{
	Py_BEGIN_ALLOW_THREADS
	FPyWrapperTypeReinstancer::Get().ProcessPending();
	Py_END_ALLOW_THREADS

	Py_RETURN_NONE;
}

PyObject* CollectGarbage(PyObject* InSelf)
{
	Py_BEGIN_ALLOW_THREADS
	::CollectGarbage(IsRunningCommandlet() ? RF_NoFlags : GARBAGE_COLLECTION_KEEPFLAGS);
	Py_END_ALLOW_THREADS

	Py_RETURN_NONE;
}

PyObject* GenerateStubFile(PyObject* InSelf)
{
	// Goes through the same debounced path as automatic requests, so the type registry is never walked
	// while a module's wrapped types are mid-load or mid-orphan. Forced, so it does not need developer mode.
	FPythonScriptPlugin::Get()->RequestStubCodeGeneration(/*bForce*/true);

	Py_RETURN_NONE;
}

PyObject* IsStubFileCurrent(PyObject* InSelf)
{
	return PyConversion::Pythonize(FPythonScriptPlugin::Get()->IsStubFileCurrent());
}

PyObject* GetTypeFromClass(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyObj = nullptr;
	if (!PyArg_ParseTuple(InArgs, "O:get_type_from_class", &PyObj))
	{
		return nullptr;
	}
	check(PyObj);

	UClass* Class = nullptr;
	if (!PyConversion::NativizeClass(PyObj, Class, nullptr))
	{
		PyUtil::SetPythonError(PyExc_TypeError, TEXT("get_type_from_class"), *FString::Printf(TEXT("Parameter must be a 'Class' not '%s'"), *PyUtil::GetFriendlyTypename(PyObj)));
		return nullptr;
	}

	PyTypeObject* PyType = FPyWrapperTypeRegistry::Get().GetWrappedClassType(Class);
	Py_INCREF(PyType);
	return (PyObject*)PyType;
}

PyObject* GetTypeFromStruct(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyObj = nullptr;
	if (!PyArg_ParseTuple(InArgs, "O:get_type_from_struct", &PyObj))
	{
		return nullptr;
	}
	check(PyObj);

	UScriptStruct* Struct = nullptr;
	if (!PyConversion::NativizeStruct(PyObj, Struct, nullptr))
	{
		PyUtil::SetPythonError(PyExc_TypeError, TEXT("get_type_from_struct"), *FString::Printf(TEXT("Parameter must be a 'Struct' not '%s'"), *PyUtil::GetFriendlyTypename(PyObj)));
		return nullptr;
	}

	PyTypeObject* PyType = FPyWrapperTypeRegistry::Get().GetOrGenerateWrappedStructType(Struct);
	if (!PyType)
	{
		PyUtil::SetPythonError(PyExc_TypeError, TEXT("get_type_from_struct"), *FString::Printf(TEXT("No Python type registered for struct '%s'"), *Struct->GetName()));
		return nullptr;
	}
	Py_INCREF(PyType);
	return (PyObject*)PyType;
}

PyObject* GetTypeFromEnum(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyObj = nullptr;
	if (!PyArg_ParseTuple(InArgs, "O:get_type_from_enum", &PyObj))
	{
		return nullptr;
	}
	check(PyObj);

	UEnum* Enum = nullptr;
	if (!PyConversion::NativizeEnum(PyObj, Enum))
	{
		PyUtil::SetPythonError(PyExc_TypeError, TEXT("get_type_from_enum"), *FString::Printf(TEXT("Parameter must be a 'Enum' not '%s'"), *PyUtil::GetFriendlyTypename(PyObj)));
		return nullptr;
	}

	PyTypeObject* PyType = FPyWrapperTypeRegistry::Get().GetWrappedEnumType(Enum);
	Py_INCREF(PyType);
	return (PyObject*)PyType;
}

PyObject* GetTypeFromProperty(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyOwnerObj = nullptr;
	const char* PropName = nullptr;
	if (!PyArg_ParseTuple(InArgs, "Os:get_type_from_property", &PyOwnerObj, &PropName))
	{
		return nullptr;
	}
	check(PyOwnerObj);
	check(PropName);

	// Accept either a UClass or a UScriptStruct as the owner. Silence both
	// probe conversions (ESetErrorState::No) so the first failed cast doesn't
	// leave a stale Python error visible when the second cast succeeds.
	UStruct* OwnerStruct = nullptr;
	bool bOwnerIsClass = false;
	{
		UClass* OwnerClass = nullptr;
		if (PyConversion::NativizeClass(PyOwnerObj, OwnerClass, nullptr, PyConversion::ESetErrorState::No) && OwnerClass)
		{
			OwnerStruct = OwnerClass;
			bOwnerIsClass = true;
		}
		else
		{
			UScriptStruct* OwnerScriptStruct = nullptr;
			if (!PyConversion::NativizeStruct(PyOwnerObj, OwnerScriptStruct, nullptr, PyConversion::ESetErrorState::No) || !OwnerScriptStruct)
			{
				PyUtil::SetPythonError(PyExc_TypeError, TEXT("get_type_from_property"),
					*FString::Printf(TEXT("First parameter must be a 'Class' or 'Struct', not '%s'"),
						*PyUtil::GetFriendlyTypename(PyOwnerObj)));
				return nullptr;
			}
			OwnerStruct = OwnerScriptStruct;
		}
	}

	// Resolve Pythonized snake_case names to their canonical UE FName via the
	// binding's metadata LUT. ResolvePropertyName returns the input unchanged
	// when no mapping exists, so this single call handles both Pythonized
	// ('on_input_touch_begin') and canonical ('OnInputTouchBegin' / 'Value')
	// inputs without a fallback iterator. See FindEditorPropertyImpl in
	// PyWrapperObject.cpp / PyWrapperStruct.cpp for the same pattern.
	const FName ResolvedName = bOwnerIsClass
		? FPyWrapperObjectMetaData::ResolvePropertyName(
			FPyWrapperTypeRegistry::Get().GetWrappedClassType(static_cast<UClass*>(OwnerStruct)),
			PropName)
		: FPyWrapperStructMetaData::ResolvePropertyName(
			FPyWrapperTypeRegistry::Get().GetWrappedStructType(static_cast<UScriptStruct*>(OwnerStruct)),
			PropName);

	FProperty* Prop = OwnerStruct->FindPropertyByName(ResolvedName);
	if (!Prop)
	{
		PyUtil::SetPythonError(PyExc_AttributeError, TEXT("get_type_from_property"),
			*FString::Printf(TEXT("'%s' has no property '%s'"),
				*OwnerStruct->GetName(), ANSI_TO_TCHAR(PropName)));
		return nullptr;
	}

	return PyGenUtil::GetPythonTypeForProperty(Prop);
}

PyObject* CreateLocalizedText(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyNamespaceObj = nullptr;
	PyObject* PyKeyObj = nullptr;
	PyObject* PySourceObj = nullptr;
	if (!PyArg_ParseTuple(InArgs, "OOO:NSLOCTEXT", &PyNamespaceObj, &PyKeyObj, &PySourceObj))
	{
		return nullptr;
	}

	FString Namespace;
	if (!PyConversion::Nativize(PyNamespaceObj, Namespace))
	{
		return nullptr;
	}

	FString Key;
	if (!PyConversion::Nativize(PyKeyObj, Key))
	{
		return nullptr;
	}

	FString Source;
	if (!PyConversion::Nativize(PySourceObj, Source))
	{
		return nullptr;
	}

	return PyConversion::Pythonize(FText::AsLocalizable_Advanced(Namespace, Key, MoveTemp(Source)));
}

PyObject* CreateLocalizedTextFromStringTable(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyIdObj = nullptr;
	PyObject* PyKeyObj = nullptr;
	if (!PyArg_ParseTuple(InArgs, "OO:LOCTABLE", &PyIdObj, &PyKeyObj))
	{
		return nullptr;
	}

	FName Id;
	if (!PyConversion::Nativize(PyIdObj, Id))
	{
		return nullptr;
	}

	FString Key;
	if (!PyConversion::Nativize(PyKeyObj, Key))
	{
		return nullptr;
	}

	return PyConversion::Pythonize(FText::FromStringTable(Id, Key));
}

PyObject* IsEditor()
{
	return PyConversion::Pythonize(GIsEditor);
}

PyObject* GetInterpreterExecutablePath()
{
	const FString PythonPath = PyUtil::GetInterpreterExecutablePath();
	return PyConversion::Pythonize(PythonPath);
}

PyObject* CreatePythonObjectHandle(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyObj = nullptr;
	if (!PyArg_ParseTuple(InArgs, "O:create_python_object_handle", &PyObj))
	{
		return nullptr;
	}

	UPythonObjectHandle* Handle = UPythonObjectHandle::Create(PyObj);
	return PyConversion::Pythonize(Handle);
}

PyObject* ResolvePythonObjectHandle(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyHandle = nullptr;
	if (!PyArg_ParseTuple(InArgs, "O:resolve_python_object_handle", &PyHandle))
	{
		return nullptr;
	}
	check(PyHandle);

	UPythonObjectHandle* Handle = nullptr;
	if (!PyConversion::Nativize(PyHandle, Handle))
	{
		PyUtil::SetPythonError(PyExc_TypeError, TEXT("resolve_python_object_handle"), *FString::Printf(TEXT("Parameter must be a 'PythonObjectHandle' not '%s'"), *PyUtil::GetFriendlyTypename(PyHandle)));
		return nullptr;
	}
	
	if (Handle)
	{
		PyObject* PyObj = Handle->Resolve();
		Py_INCREF(PyObj);
		return PyObj;
	}

	Py_RETURN_NONE;
}

PyObject* DestroyPythonObjectHandle(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyHandle = nullptr;
	if (!PyArg_ParseTuple(InArgs, "O:destroy_python_object_handle", &PyHandle))
	{
		return nullptr;
	}
	check(PyHandle);

	UPythonObjectHandle* Handle = nullptr;
	if (!PyConversion::Nativize(PyHandle, Handle))
	{
		PyUtil::SetPythonError(PyExc_TypeError, TEXT("destroy_python_object_handle"), *FString::Printf(TEXT("Parameter must be a 'PythonObjectHandle' not '%s'"), *PyUtil::GetFriendlyTypename(PyHandle)));
		return nullptr;
	}

	if (Handle)
	{
		Handle->ReleasePythonResources();
	}

	Py_RETURN_NONE;
}

PyObject* RegisterPythonShutdownCallback(PyObject* InSelf, PyObject* InArgs, PyObject* InKwds)
{
	PyObject* PyObj = nullptr;
	PyObject* PyContentModuleObj = nullptr;
	static const char* ArgsKwdList[] = { "callable", "content_module", nullptr };
	if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "O|O:register_python_shutdown_callback", (char**)ArgsKwdList, &PyObj, &PyContentModuleObj))
	{
		return nullptr;
	}
	check(PyObj);

	FString AdditionalContentModuleName;
	if (PyContentModuleObj && PyContentModuleObj != Py_None)
	{
		if (!PyConversion::Nativize(PyContentModuleObj, AdditionalContentModuleName))
		{
			PyUtil::SetPythonError(PyExc_TypeError, TEXT("register_python_shutdown_callback"), *FString::Printf(TEXT("Failed to convert 'content module' (%s) to 'str'"), *PyUtil::GetFriendlyTypename(PyContentModuleObj)));
			return nullptr;
		}
	}

	FPythonScriptPlugin* PythonPlugin = FPythonScriptPlugin::Get();
	if (PythonPlugin->IsPythonShuttingDown())
	{
		PyUtil::SetPythonError(PyExc_RuntimeError, TEXT("register_python_shutdown_callback"), TEXT("Cannot register a shutdown callback because Python is shutting down."));
		return nullptr;
	}

	const FString ContentModuleName = PyCoreUtil::GetCallingPythonContentModuleName();
	if (AdditionalContentModuleName == ContentModuleName)
	{
		AdditionalContentModuleName.Reset();
	}
	const auto CanRegisterForContentModule = [PythonPlugin](const FString& ContentModuleName)
	{
		if (!ContentModuleName.IsEmpty() && !PyUtil::IsValidPythonContentModuleName(ContentModuleName))
		{
			PyUtil::SetPythonError(PyExc_ValueError, TEXT("register_python_shutdown_callback"), TEXT("Python Content Module names must omit leading/trailing slashes and use forward separators."));
			return false;
		}
		if (!ContentModuleName.IsEmpty() && PythonPlugin->IsPythonContentModuleUnloading(ContentModuleName))
		{
			PyUtil::SetPythonError(PyExc_RuntimeError, TEXT("register_python_shutdown_callback"), *FString::Printf(TEXT("Cannot register a teardown callback for Python Content Module '%s' because it is unloading."), *ContentModuleName));
			return false;
		}
		return true;
	};
	if (!CanRegisterForContentModule(ContentModuleName) || !CanRegisterForContentModule(AdditionalContentModuleName))
	{
		return nullptr;
	}
	if (!ContentModuleName.IsEmpty() || !AdditionalContentModuleName.IsEmpty())
	{
		const FDelegateHandle TeardownCallbackHandle = PyCoreUtil::RegisterContentModuleTeardownCallback(ContentModuleName, AdditionalContentModuleName, PyObj);
		FPyDelegateHandle* PyTeardownCallbackHandle = FPyDelegateHandle::CreateInstance(TeardownCallbackHandle);
		if (!PyTeardownCallbackHandle)
		{
			// Python would have no way to unregister the callback without its handle
			PyCoreUtil::UnregisterContentModuleTeardownCallback(TeardownCallbackHandle);
		}
		return reinterpret_cast<PyObject*>(PyTeardownCallbackHandle);
	}

	FDelegateHandle PythonShutdownDelegateHandle = PythonPlugin->OnPythonShutdown().AddLambda([PyCallable = FPyAutoGILPtr(FPyObjectPtr::NewReference(PyObj))]() mutable
	{
		FPyObjectPtr Result = FPyObjectPtr::StealReference(PyObject_CallObject(PyCallable.Get().GetPtr(), nullptr));
		if (!Result)
		{
			PyUtil::LogPythonError();
		}
	});

	FPyDelegateHandle* PyShutdownDelegateHandle = FPyDelegateHandle::CreateInstance(PythonShutdownDelegateHandle);
	if (!PyShutdownDelegateHandle)
	{
		// Python would have no way to unregister the callback without its handle
		PythonPlugin->OnPythonShutdown().Remove(PythonShutdownDelegateHandle);
	}
	return (PyObject*)PyShutdownDelegateHandle;
}

PyObject* UnregisterPythonShutdownCallback(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyObj = nullptr;
	if (!PyArg_ParseTuple(InArgs, "O:unregister_python_shutdown_callback", &PyObj))
	{
		return nullptr;
	}
	check(PyObj);

	FPyDelegateHandlePtr PythonEventDelegateHandle = FPyDelegateHandlePtr::StealReference(FPyDelegateHandle::CastPyObject(PyObj));
	if (!PythonEventDelegateHandle)
	{
		PyUtil::SetPythonError(PyExc_TypeError, TEXT("unregister_python_shutdown_callback"), *FString::Printf(TEXT("Failed to convert argument '%s' to '_DelegateHandle'"), *PyUtil::GetFriendlyTypename(PyObj)));
		return nullptr;
	}

	if (PythonEventDelegateHandle->Value.IsValid() && !PyCoreUtil::UnregisterContentModuleTeardownCallback(PythonEventDelegateHandle->Value))
	{
		FPythonScriptPlugin::Get()->OnPythonShutdown().Remove(PythonEventDelegateHandle->Value);
	}

	Py_RETURN_NONE;
}

PyObject* GetPythonContentModuleForFile(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyFileObj = nullptr;
	if (!PyArg_ParseTuple(InArgs, "O:get_python_content_module_for_file", &PyFileObj))
	{
		return nullptr;
	}

	FString Filename;
	if (!PyConversion::Nativize(PyFileObj, Filename))
	{
		PyUtil::SetPythonError(PyExc_TypeError, TEXT("get_python_content_module_for_file"), *FString::Printf(TEXT("Failed to convert 'filename' (%s) to 'str'"), *PyUtil::GetFriendlyTypename(PyFileObj)));
		return nullptr;
	}

	if (const FPythonContentModuleInfo* ContentModule = FPythonScriptPlugin::Get()->FindContentModuleForFilename(Filename))
	{
		return PyConversion::Pythonize(ContentModule->Name);
	}
	Py_RETURN_NONE;
}

PyObject* RegisterTickerCallback(PyObject* InSelf, PyObject* InArgs, PyObject* InKwds)
{
	PyObject* PyCallableObj = nullptr;
	PyObject* PyDelayObj = nullptr;

	static const char* ArgsKwdList[] = { "callable", "delay", nullptr };
	if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "O|O:register_ticker_callback", (char**)ArgsKwdList, &PyCallableObj, &PyDelayObj))
	{
		return nullptr;
	}
	check(PyCallableObj);

	float Delay = 0.0f;
	if (PyDelayObj && !PyConversion::Nativize(PyDelayObj, Delay))
	{
		PyUtil::SetPythonError(PyExc_TypeError, TEXT("register_ticker_callback"), *FString::Printf(TEXT("Failed to convert 'delay' (%s) to 'float'"), *PyUtil::GetFriendlyTypename(PyDelayObj)));
		return nullptr;
	}

	return (PyObject*)PyCoreUtil::RegisterTickerCallback(Delay, PyCallableObj);
}

PyObject* UnregisterTickerCallback(PyObject* InSelf, PyObject* InArgs)
{
	// RemoveTicker waits for an executing callback, which may be waiting for this thread to release the GIL.
	if (!IsInGameThread())
	{
		PyUtil::SetPythonError(PyExc_RuntimeError, TEXT("unregister_ticker_callback"), TEXT("Ticker callbacks must be unregistered on the game thread."));
		return nullptr;
	}

	PyObject* PyCallableObj = nullptr;
	if (!PyArg_ParseTuple(InArgs, "O:unregister_ticker_callback", &PyCallableObj))
	{
		return nullptr;
	}
	check(PyCallableObj);

	if (PyCoreUtil::UnregisterTickerCallback(PyCallableObj))
	{
		Py_RETURN_NONE;
	}

	if (!PyCallable_Check(PyCallableObj))
	{
		PyUtil::SetPythonError(PyExc_TypeError, TEXT("unregister_ticker_callback"), *FString::Printf(TEXT("Failed to convert argument '%s' to '_TickerDelegateHandle' or a callable"), *PyUtil::GetFriendlyTypename(PyCallableObj)));
		return nullptr;
	}

	if (!PyCoreUtil::UnregisterTickerCallbacksForCallable(PyCallableObj))
	{
		return nullptr;
	}

	Py_RETURN_NONE;
}

// NOTE: Several functions like 'new_object' are marked as returning 'Any' because the exact return type cannot be deduced from the Class type. We could mark them as returning base 'Object'
//       type, but that would force user to cast down to please type checker while the returned type is already the exact requested type. For example, the instruction
//       'o: PyTestObject = unreal.new_object(unreal.PyTestObject.static_class())' must pass type checker and if new_object() was to return Object, it would not be automatically cast down.
PyMethodDef PyCoreMethods[] = {
	{ "log", PyCFunctionCast(&Log), METH_VARARGS, "log(arg: Any) -> None -- log the given argument as information in the LogPython category" },
	{ "log_verbose", PyCFunctionCast(&LogVerbose), METH_VARARGS, "log_verbose(arg: Any) -> None -- log the given argument as verbose information in the LogPython category" },
	{ "log_display", PyCFunctionCast(&LogDisplay), METH_VARARGS, "log_display(arg: Any) -> None -- similar to log, except it will be displayed in console output" },
	{ "log_warning", PyCFunctionCast(&LogWarning), METH_VARARGS, "log_warning(arg: Any) -> None -- log the given argument as a warning in the LogPython category" },
	{ "log_error", PyCFunctionCast(&LogError), METH_VARARGS, "log_error(arg: Any) -> None -- log the given argument as an error in the LogPython category" },
	{ "log_flush", PyCFunctionCast(&LogFlush), METH_NOARGS, "log_flush() -> None -- flush the log to disk." },
	{ "reload", PyCFunctionCast(&Reload), METH_VARARGS, "reload(module: str) -> None -- reload the given Unreal Python module." },
	{ "load_module", PyCFunctionCast(&LoadModule), METH_VARARGS, "load_module(module: str) -> None -- load the given Unreal module and generate any Python code for its reflected types" },
	{ "new_object", PyCFunctionCast(&NewObject), METH_VARARGS | METH_KEYWORDS, "new_object(type: Union[Class, type], outer: Optional[Object]=None, name: Union[Name, str]=\"\", base_type: Optional[Object]=None) -> Any -- create an Unreal object of the given class (and optional outer and name), optionally validating its type" },
	{ "find_object", PyCFunctionCast(&FindObject), METH_VARARGS | METH_KEYWORDS, "find_object(outer: Optional[Object], name: str, type: Union[Class, type]=Object.static_class(), follow_redirectors: bool=True) -> Any -- find an already loaded Unreal object with the given outer and name, optionally validating its type" },
	{ "load_object", PyCFunctionCast(&LoadObject), METH_VARARGS | METH_KEYWORDS, "load_object(outer: Optional[Object], name: str, type: Union[Class, type]=Object.static_class(), follow_redirectors: bool=True) -> Any -- load an Unreal object with the given outer and name, optionally validating its type" },
	{ "load_class", PyCFunctionCast(&LoadClass), METH_VARARGS | METH_KEYWORDS, "load_class(outer: Optional[Object], name: str, type: Union[Class, type]=Object.static_class()) -> Optional[Class] -- load an Unreal class with the given outer and name, optionally validating its base type" },
	{ "find_asset", PyCFunctionCast(&FindAsset), METH_VARARGS | METH_KEYWORDS, "find_asset(name: str, type: Union[Class, type]=Object.static_class(), follow_redirectors: bool = True) -> Any -- find an already loaded Unreal asset with the given name, optionally validating its type" },
	{ "load_asset", PyCFunctionCast(&LoadAsset), METH_VARARGS | METH_KEYWORDS, "load_asset(name: str, type: Union[Class, type]=Object.static_class(), follow_redirectors: bool = True) -> Any -- load an Unreal asset with the given name, optionally validating its type" },
	{ "find_package", PyCFunctionCast(&FindPackage), METH_VARARGS, "find_package(name: str) -> Optional[Package] -- find an already loaded Unreal package with the given name" },
	{ "load_package", PyCFunctionCast(&LoadPackage), METH_VARARGS, "load_package(name: str) -> Optional[Package] -- load an Unreal package with the given name" },
	{ "get_default_object", PyCFunctionCast(&GetDefaultObject), METH_VARARGS, "get_default_object(type: Union[Class, type]) -> Any -- get the Unreal class default object (CDO) of the given type" },
	{ "purge_object_references", PyCFunctionCast(&PurgeObjectReferences), METH_VARARGS | METH_KEYWORDS, "purge_object_references(obj: Object, include_inners: bool = True) -> None -- purge all references to the given Unreal object from any living Python objects" },
	{ "generate_class", PyCFunctionCast(&GenerateClass), METH_VARARGS, "generate_class(class_type: type, meta: Mapping[str, object] = None) -> None -- generate an Unreal class for the given Python type, optionally applying class meta-data" },
	{ "generate_struct", PyCFunctionCast(&GenerateStruct), METH_VARARGS, "generate_struct(struct_type: type, meta: Mapping[str, object] = None) -> None -- generate an Unreal struct for the given Python type, optionally applying struct meta-data" },
	{ "generate_enum", PyCFunctionCast(&GenerateEnum), METH_VARARGS, "generate_enum(enum_type: type, meta: Mapping[str, object] = None) -> None -- generate an Unreal enum for the given Python type, optionally applying enum meta-data" },
	{ "flush_generated_type_reinstancing", PyCFunctionCast(&FlushGeneratedTypeReinstancing), METH_NOARGS, "flush_generated_type_reinstancing() -> None -- flush any pending reinstancing requests for Python generated types" },
	{ "collect_garbage", PyCFunctionCast(&CollectGarbage), METH_NOARGS, "collect_garbage() -> None -- run Unreal garbage collection" },
	{ "generate_stub_file", PyCFunctionCast(&GenerateStubFile), METH_NOARGS, "generate_stub_file() -> None -- request an on-demand (re)write of the unreal.py API stub to <Project>/Intermediate/PythonStub; returns immediately, before the write happens - poll is_stub_file_current() rather than assuming it is done" },
	{ "is_stub_file_current", PyCFunctionCast(&IsStubFileCurrent), METH_NOARGS, "is_stub_file_current() -> bool -- True if the unreal.py API stub was written during this editor session and no module has loaded or unloaded since; a stub left by an earlier session (possibly an older build) is not current. Blueprint types in the stub are a snapshot from the last write" },
	{ "get_type_from_class", PyCFunctionCast(&GetTypeFromClass), METH_VARARGS, "get_type_from_class(class_: Class) -> type -- get the best matching Python type for the given Unreal class" },
	{ "get_type_from_struct", PyCFunctionCast(&GetTypeFromStruct), METH_VARARGS, "get_type_from_struct(struct: Struct) -> type -- get the best matching Python type for the given Unreal struct" },
	{ "get_type_from_enum", PyCFunctionCast(&GetTypeFromEnum), METH_VARARGS, "get_type_from_enum(enum: Enum) -> type -- get the best matching Python type for the given Unreal enum" },
	{ "get_type_from_property", PyCFunctionCast(&GetTypeFromProperty), METH_VARARGS, "get_type_from_property(owner: Union[Class, Struct, type], name: str) -> type -- get the Python type representing the named property's value type, including nested element/key/value types for container properties (Array, Set, Map) returned as a types.GenericAlias (e.g. list[T], set[T], dict[K, V])" },
	{ "register_python_shutdown_callback", PyCFunctionCast(&RegisterPythonShutdownCallback), METH_VARARGS | METH_KEYWORDS, "register_python_shutdown_callback(callable: Callable[[], None], content_module: Optional[str] = None) -> object -- invoke the callable once when either the registering code's Python Content Module or the optional additional content module unloads, before their resources are purged. Pass a module name such as 'MyPlugin', not the mount path '/MyPlugin'. None or an empty name preserves the registering module. Registrations without either module wait for interpreter shutdown. The registration is consumed before invocation and is not retried on exceptions. Raises ValueError for names with leading/trailing slashes and RuntimeError if either module is unloading or Python is shutting down" },
	{ "unregister_python_shutdown_callback", PyCFunctionCast(&UnregisterPythonShutdownCallback), METH_VARARGS, "unregister_python_shutdown_callback(handle: object) -> None -- unregister the given handle from a previous call to register_python_shutdown_callback"},
	{ "get_python_content_module_for_file", PyCFunctionCast(&GetPythonContentModuleForFile), METH_VARARGS, "get_python_content_module_for_file(filename: str) -> Optional[str] -- get the name of the Python Content Module whose directory contains the absolute filename (for example, a module's __file__), or None. The name has no leading/trailing mount slash. Pass it as content_module to register_python_shutdown_callback to add that module's lifetime" },
	{ "NSLOCTEXT", PyCFunctionCast(&CreateLocalizedText), METH_VARARGS, "NSLOCTEXT(ns: str, key: str, source: str) -> Text -- create a localized Text from the given namespace, key, and source string" },
	{ "LOCTABLE", PyCFunctionCast(&CreateLocalizedTextFromStringTable), METH_VARARGS, "LOCTABLE(id: Union[Name, str], key: str) -> Text -- get a localized Text from the given string table id and key" },
	{ "is_editor", PyCFunctionCast(&IsEditor), METH_NOARGS, "is_editor() -> bool -- tells if the editor is running or not" },
	{ "get_interpreter_executable_path", PyCFunctionCast(&GetInterpreterExecutablePath), METH_NOARGS, "get_interpreter_executable_path() -> str -- get the path to the Python interpreter executable of the Python SDK this plugin was compiled against" },
	{ "create_python_object_handle", PyCFunctionCast(&CreatePythonObjectHandle), METH_VARARGS, "create_python_object_handle(obj: Optional[Any]) -> Optional[PythonObjectHandle] -- create a PythonObjectHandle from the given PyObject" },
	{ "resolve_python_object_handle", PyCFunctionCast(&ResolvePythonObjectHandle), METH_VARARGS, "resolve_python_object_handle(handle: Optional[PythonObjectHandle]) -> Optional[Any] -- resolve a PythonObjectHandle to its PyObject, or None" },
	{ "destroy_python_object_handle", PyCFunctionCast(&DestroyPythonObjectHandle), METH_VARARGS, "destroy_python_object_handle(handle: Optional[PythonObjectHandle]) -- destroy a PythonObjectHandle (clearing its PyObject reference)" },
	{ "register_ticker_callback", PyCFunctionCast(&RegisterTickerCallback), METH_VARARGS | METH_KEYWORDS, "x.register_ticker_callback(callable: Union[Callable[[float], bool], DelegateBase], delay: float=0.0) -> object -- register the given callable (taking a single float and returning a bool where true will continue ticking) as a ticker callback in FTSTicker, to run at most every delay seconds. DO use this for general tick callbacks (rather than the Slate versions)" },
	{ "unregister_ticker_callback", PyCFunctionCast(&UnregisterTickerCallback), METH_VARARGS, "x.unregister_ticker_callback(handle: object) -> None -- unregister the given handle from a previous call to register_ticker_callback, or pass a callable to unregister every registration of a callable equal to it. Must be called on the game thread; raises RuntimeError otherwise." },
	{ nullptr, nullptr, 0, nullptr }
};

void InitializeModule()
{
	GetPythonTypeContainerSingleton().Reset(::NewObject<UPackage>(nullptr, TEXT("/Engine/PythonTypes"), RF_Public | RF_Transient));
	GetPythonTypeContainerSingleton()->SetPackageFlags(PKG_ContainsScript);

	PyGenUtil::FNativePythonModule NativePythonModule;
	NativePythonModule.PyModuleMethods = PyCoreMethods;

	NativePythonModule.PyModule = PyImport_AddModule("_unreal_core");
	PyModule_AddFunctions(NativePythonModule.PyModule, PyCoreMethods);
	PyType_Ready(&PyDelegateHandleType);
	PyType_Ready(&PyTickerDelegateHandleType);

	if (PyType_Ready(&PyScopedSlowTaskType) == 0)
	{
		NativePythonModule.AddType(&PyScopedSlowTaskType);
	}

	if (PyType_Ready(&PyObjectIteratorType) == 0)
	{
		NativePythonModule.AddType(&PyObjectIteratorType);
	}

	if (PyType_Ready(&PyClassIteratorType) == 0)
	{
		NativePythonModule.AddType(&PyClassIteratorType);
	}

	if (PyType_Ready(&PyStructIteratorType) == 0)
	{
		NativePythonModule.AddType(&PyStructIteratorType);
	}

	if (PyType_Ready(&PyTypeIteratorType) == 0)
	{
		NativePythonModule.AddType(&PyTypeIteratorType);
	}

	if (PyType_Ready(&PyUValueDefType) == 0)
	{
		NativePythonModule.AddType(&PyUValueDefType);
	}

	if (PyType_Ready(&PyFPropertyDefType) == 0)
	{
		NativePythonModule.AddType(&PyFPropertyDefType);
	}

	if (PyType_Ready(&PyUFunctionDefType) == 0)
	{
		NativePythonModule.AddType(&PyUFunctionDefType);
	}

	InitializePyWrapperBase(NativePythonModule);
	InitializePyWrapperEnum(NativePythonModule);
	InitializePyWrapperObject(NativePythonModule);
	InitializePyWrapperStruct(NativePythonModule);
	InitializePyWrapperDelegate(NativePythonModule);
	InitializePyWrapperName(NativePythonModule);
	InitializePyWrapperText(NativePythonModule);
	InitializePyWrapperArray(NativePythonModule);
	InitializePyWrapperFixedArray(NativePythonModule);
	InitializePyWrapperSet(NativePythonModule);
	InitializePyWrapperMap(NativePythonModule);
	InitializePyWrapperFieldPath(NativePythonModule);
	InitializePyWrapperMath(NativePythonModule);

	FPyWrapperTypeRegistry::Get().RegisterNativePythonModule(MoveTemp(NativePythonModule));
}

void TeardownPythonContentModule(const FPythonContentModuleInfo& InContentModule)
{
	PyCoreUtil::RunContentModuleTeardownCallbacks(InContentModule.Name);
	PyCoreUtil::RemoveContentModuleTickerCallbacks(InContentModule.Name);
}

void TickTickerCallbacks(float InDeltaTime)
{
	PyCoreUtil::PythonCallbackTicker.Tick(InDeltaTime);
}

void RunRemainingContentModuleTeardownCallbacks()
{
	PyCoreUtil::RunContentModuleTeardownCallbacks(FString());
}

FString GetCallingPythonContentModuleName()
{
	return PyCoreUtil::GetCallingPythonContentModuleName();
}

bool FindTickerCallbacksForModule(PyObject* InPyModuleName, TArray<FDelegateHandle>& OutCallbackIds)
{
	FPyScopedGIL GIL;
	// Snapshot the registry, since reading __module__ can run Python code that may modify it.
	TArray<TPair<FDelegateHandle, FPyObjectPtr>> Candidates;
	Candidates.Reserve(PyCoreUtil::PythonTickerCallbacks.Num());
	for (const PyCoreUtil::FPythonContentModuleTickerCallback& Callback : PyCoreUtil::PythonTickerCallbacks)
	{
		Candidates.Emplace(Callback.CallbackId, Callback.Callable.Get());
	}
	return PyUtil::FindKeysForCallableModule(Candidates, InPyModuleName, OutCallbackIds);
}

int32 UnregisterTickerCallbacks(TConstArrayView<FDelegateHandle> InCallbackIds)
{
	FPyScopedGIL GIL;
	int32 NumUnregistered = 0;
	for (const FDelegateHandle& CallbackId : InCallbackIds)
	{
		// A finalizer run by an earlier removal may already have unregistered this one.
		if (PyCoreUtil::RemoveTickerCallback(CallbackId))
		{
			++NumUnregistered;
		}
	}
	return NumUnregistered;
}

void ShutdownModule()
{
	PyCoreUtil::ClearTickerCallbacks();
	if (GetPythonTypeContainerSingleton().IsValid())
	{
		UObject* PythonTypesPackage = GetPythonTypeContainerSingleton().Get();
		PythonTypesPackage->Rename(TEXT("PythonTypes_Garbage"), nullptr, REN_DoNotDirty | REN_DontCreateRedirectors | REN_NonTransactional);
		// Unroot first: MarkAsGarbage check()s !IsRooted()
		if (PythonTypesPackage->IsRooted())
		{
			PythonTypesPackage->RemoveFromRoot();
		}
		PythonTypesPackage->MarkAsGarbage();
		PythonTypesPackage->ClearFlags(RF_Public | RF_Standalone);
		GetPythonTypeContainerSingleton().Reset();
	}
}

FPythonLogCapture& GetPythonLogCapture()
{
	static FPythonLogCapture PythonLogCapture;
	return PythonLogCapture;
}

}

#endif	// WITH_PYTHON
