// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PySlate.h"
#include "PyGIL.h"
#include "PyCore.h"
#include "PyGenUtil.h"
#include "PyConversion.h"
#include "PyUtil.h"
#include "PyWrapperTypeRegistry.h"
#include "PythonScriptPlugin.h"

#include "Templates/SharedPointer.h"
#include "UObject/Package.h"
#include "Framework/Application/SlateApplication.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include "Windows/HideWindowsPlatformTypes.h"
#endif

#if WITH_PYTHON

namespace PySlateUtil
{

enum class ESlateTickPhase : uint8
{
	PreTick,
	PostTick,
};

struct FPythonSlateTickCallback
{
	FString ContentModuleName;
	FDelegateHandle Handle;
	/** Shared with the Slate delegate, which runs whatever callable the slot holds; removing the registration empties the slot, releasing the callable at once. */
	TSharedRef<FPyAutoGILPtr> Callable;
};
TArray<FPythonSlateTickCallback> PythonPreTickCallbacks;
TArray<FPythonSlateTickCallback> PythonPostTickCallbacks;

TArray<FPythonSlateTickCallback>& GetPythonSlateTickCallbacks(const ESlateTickPhase InPhase)
{
	return InPhase == ESlateTickPhase::PreTick ? PythonPreTickCallbacks : PythonPostTickCallbacks;
}

FSlateApplication::FSlateTickEvent* GetSlateTickEvent(const ESlateTickPhase InPhase)
{
	if (!FSlateApplication::IsInitialized())
	{
		return nullptr;
	}
	FSlateApplication& SlateApplication = FSlateApplication::Get();
	return InPhase == ESlateTickPhase::PreTick ? &SlateApplication.OnPreTick() : &SlateApplication.OnPostTick();
}

template <typename PredicateType>
int32 RemoveSlateTickCallbacks(const ESlateTickPhase InPhase, const PredicateType& InPredicate)
{
	FPyScopedGIL GIL;
	TArray<FPythonSlateTickCallback> RemovedCallbacks;
	GetPythonSlateTickCallbacks(InPhase).RemoveAll([&InPredicate, &RemovedCallbacks](FPythonSlateTickCallback& Callback)
	{
		if (InPredicate(Callback))
		{
			RemovedCallbacks.Add(MoveTemp(Callback));
			return true;
		}
		return false;
	});

	FSlateApplication::FSlateTickEvent* SlateTickEvent = GetSlateTickEvent(InPhase);
	TArray<FPyAutoGILPtr> ReleasedCallables;
	ReleasedCallables.Reserve(RemovedCallbacks.Num());
	for (FPythonSlateTickCallback& Callback : RemovedCallbacks)
	{
		ReleasedCallables.Add(MoveTemp(*Callback.Callable));
		if (SlateTickEvent)
		{
			SlateTickEvent->Remove(Callback.Handle);
		}
	}

	// Releasing the callables can run Python finalizers that modify the registry, so they are released only once it is stable.
	return RemovedCallbacks.Num();
}

FPyDelegateHandle* RegisterSlateTickCallback(const ESlateTickPhase InPhase, PyObject* InPyCallable, const TCHAR* InFuncName)
{
	FPythonScriptPlugin* PythonPlugin = FPythonScriptPlugin::Get();
	if (PythonPlugin && PythonPlugin->IsPythonShuttingDown())
	{
		PyUtil::SetPythonError(PyExc_RuntimeError, InFuncName, TEXT("Cannot register a Slate tick callback because Python is shutting down."));
		return nullptr;
	}

	// The registering content module owns the callback, so unloading that content module removes it.
	const FString ContentModuleName = PyCore::GetCallingPythonContentModuleName();
	if (PythonPlugin && !ContentModuleName.IsEmpty() && PythonPlugin->IsPythonContentModuleUnloading(ContentModuleName))
	{
		PyUtil::SetPythonError(PyExc_RuntimeError, InFuncName, *FString::Printf(TEXT("Cannot register a Slate tick callback for Python Content Module '%s' because it is unloading."), *ContentModuleName));
		return nullptr;
	}

	FSlateApplication::FSlateTickEvent* SlateTickEvent = GetSlateTickEvent(InPhase);
	if (!SlateTickEvent)
	{
		return FPyDelegateHandle::CreateInstance(FDelegateHandle());
	}

	TSharedRef<FPyAutoGILPtr> Callable = MakeShared<FPyAutoGILPtr>(FPyObjectPtr::NewReference(InPyCallable));
	const FDelegateHandle TickEventDelegateHandle = SlateTickEvent->AddLambda([Callable](const float InDeltaTime)
	{
		if (!PyUtil::CanTickPython())
		{
			return;
		}

		FPyScopedGIL GIL;
		TGuardValue<bool> IsRunningUserScriptGuard(UE::Python::Private::GIsRunningUserScript, true);

		// The invocation must survive the callback unregistering itself.
		FPyObjectPtr PyCallable = Callable->Get();
		if (!PyCallable)
		{
			return;
		}

		FPyObjectPtr PyArgs = FPyObjectPtr::StealReference(PyTuple_New(1));
		PyTuple_SetItem(PyArgs, 0, PyConversion::Pythonize(InDeltaTime)); // SetItem steals the reference

		FPyObjectPtr Result = FPyObjectPtr::StealReference(PyObject_CallObject(PyCallable.GetPtr(), PyArgs));
		if (!Result)
		{
			PyUtil::LogPythonError();
		}
	});

	if (TickEventDelegateHandle.IsValid())
	{
		GetPythonSlateTickCallbacks(InPhase).Add({ ContentModuleName, TickEventDelegateHandle, MoveTemp(Callable) });
	}

	FPyDelegateHandle* PyTickEventDelegateHandle = FPyDelegateHandle::CreateInstance(TickEventDelegateHandle);
	if (!PyTickEventDelegateHandle && TickEventDelegateHandle.IsValid())
	{
		// Python would have no way to unregister the callback without its handle
		RemoveSlateTickCallbacks(InPhase, [&TickEventDelegateHandle](const FPythonSlateTickCallback& Callback)
		{
			return Callback.Handle == TickEventDelegateHandle;
		});
	}
	return PyTickEventDelegateHandle;
}

/** Unregister by handle, or every registration of a callable equal to the argument. Sets a Python error and returns false on failure. */
bool UnregisterSlateTickCallback(const ESlateTickPhase InPhase, PyObject* InPyHandleOrCallable, const TCHAR* InFuncName)
{
	if (FPyDelegateHandlePtr PyTickEventDelegateHandle = FPyDelegateHandlePtr::StealReference(FPyDelegateHandle::CastPyObject(InPyHandleOrCallable)))
	{
		const FDelegateHandle TickEventDelegateHandle = PyTickEventDelegateHandle->Value;
		if (TickEventDelegateHandle.IsValid())
		{
			RemoveSlateTickCallbacks(InPhase, [&TickEventDelegateHandle](const FPythonSlateTickCallback& Callback)
			{
				return Callback.Handle == TickEventDelegateHandle;
			});
		}
		return true;
	}

	if (!PyCallable_Check(InPyHandleOrCallable))
	{
		PyUtil::SetPythonError(PyExc_TypeError, InFuncName, *FString::Printf(TEXT("Failed to convert argument '%s' to '_DelegateHandle' or a callable"), *PyUtil::GetFriendlyTypename(InPyHandleOrCallable)));
		return false;
	}

	// Snapshot the registry, since comparing runs Python code that may modify it.
	TArray<TPair<FDelegateHandle, FPyObjectPtr>> Candidates;
	for (const FPythonSlateTickCallback& Callback : GetPythonSlateTickCallbacks(InPhase))
	{
		Candidates.Emplace(Callback.Handle, Callback.Callable->Get());
	}
	TArray<FDelegateHandle> MatchingHandles;
	if (!PyUtil::FindKeysForEqualCallable(Candidates, InPyHandleOrCallable, MatchingHandles))
	{
		return false;
	}

	RemoveSlateTickCallbacks(InPhase, [&MatchingHandles](const FPythonSlateTickCallback& Callback)
	{
		return MatchingHandles.Contains(Callback.Handle);
	});
	return true;
}

/** Find the registrations whose callable belongs to the given module. Sets a Python error and returns false if reading a __module__ raised. */
bool FindSlateTickCallbacksForModule(const ESlateTickPhase InPhase, PyObject* InPyModuleName, TArray<FDelegateHandle>& OutHandles)
{
	// Snapshot the registry, since reading __module__ can run Python code that may modify it.
	TArray<TPair<FDelegateHandle, FPyObjectPtr>> Candidates;
	for (const FPythonSlateTickCallback& Callback : GetPythonSlateTickCallbacks(InPhase))
	{
		Candidates.Emplace(Callback.Handle, Callback.Callable->Get());
	}
	return PyUtil::FindKeysForCallableModule(Candidates, InPyModuleName, OutHandles);
}

} // namespace PySlateUtil

namespace PySlate
{

PyObject* RegisterSlatePreTickCallback(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyObj = nullptr;
	if (!PyArg_ParseTuple(InArgs, "O:register_slate_pre_tick_callback", &PyObj))
	{
		return nullptr;
	}
	check(PyObj);

	return (PyObject*)PySlateUtil::RegisterSlateTickCallback(PySlateUtil::ESlateTickPhase::PreTick, PyObj, TEXT("register_slate_pre_tick_callback"));
}

PyObject* UnregisterSlatePreTickCallback(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyObj = nullptr;
	if (!PyArg_ParseTuple(InArgs, "O:unregister_slate_pre_tick_callback", &PyObj))
	{
		return nullptr;
	}
	check(PyObj);

	if (!PySlateUtil::UnregisterSlateTickCallback(PySlateUtil::ESlateTickPhase::PreTick, PyObj, TEXT("unregister_slate_pre_tick_callback")))
	{
		return nullptr;
	}

	Py_RETURN_NONE;
}

PyObject* RegisterSlatePostTickCallback(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyObj = nullptr;
	if (!PyArg_ParseTuple(InArgs, "O:register_slate_post_tick_callback", &PyObj))
	{
		return nullptr;
	}
	check(PyObj);

	return (PyObject*)PySlateUtil::RegisterSlateTickCallback(PySlateUtil::ESlateTickPhase::PostTick, PyObj, TEXT("register_slate_post_tick_callback"));
}

PyObject* UnregisterSlatePostTickCallback(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyObj = nullptr;
	if (!PyArg_ParseTuple(InArgs, "O:unregister_slate_post_tick_callback", &PyObj))
	{
		return nullptr;
	}
	check(PyObj);

	if (!PySlateUtil::UnregisterSlateTickCallback(PySlateUtil::ESlateTickPhase::PostTick, PyObj, TEXT("unregister_slate_post_tick_callback")))
	{
		return nullptr;
	}

	Py_RETURN_NONE;
}

PyObject* UnregisterTickCallbacksForModule(PyObject* InSelf, PyObject* InArgs)
{
	// Removing a ticker waits for an executing callback, which may be waiting for this thread to release the GIL.
	if (!IsInGameThread())
	{
		PyUtil::SetPythonError(PyExc_RuntimeError, TEXT("unregister_tick_callbacks_for_module"), TEXT("Tick callbacks must be unregistered on the game thread."));
		return nullptr;
	}

	PyObject* PyModuleName = nullptr;
	if (!PyArg_ParseTuple(InArgs, "O:unregister_tick_callbacks_for_module", &PyModuleName))
	{
		return nullptr;
	}
	check(PyModuleName);

	if (!PyUnicode_Check(PyModuleName))
	{
		PyUtil::SetPythonError(PyExc_TypeError, TEXT("unregister_tick_callbacks_for_module"), *FString::Printf(TEXT("Failed to convert argument '%s' to 'str'"), *PyUtil::GetFriendlyTypename(PyModuleName)));
		return nullptr;
	}

	// Find every match before removing any, so a failure leaves all registrations in place.
	TArray<FDelegateHandle> PreTickHandles;
	TArray<FDelegateHandle> PostTickHandles;
	TArray<FDelegateHandle> TickerCallbackIds;
	if (!PySlateUtil::FindSlateTickCallbacksForModule(PySlateUtil::ESlateTickPhase::PreTick, PyModuleName, PreTickHandles)
		|| !PySlateUtil::FindSlateTickCallbacksForModule(PySlateUtil::ESlateTickPhase::PostTick, PyModuleName, PostTickHandles)
		|| !PyCore::FindTickerCallbacksForModule(PyModuleName, TickerCallbackIds))
	{
		return nullptr;
	}

	int32 NumUnregistered = 0;
	NumUnregistered += PySlateUtil::RemoveSlateTickCallbacks(PySlateUtil::ESlateTickPhase::PreTick, [&PreTickHandles](const PySlateUtil::FPythonSlateTickCallback& Callback)
	{
		return PreTickHandles.Contains(Callback.Handle);
	});
	NumUnregistered += PySlateUtil::RemoveSlateTickCallbacks(PySlateUtil::ESlateTickPhase::PostTick, [&PostTickHandles](const PySlateUtil::FPythonSlateTickCallback& Callback)
	{
		return PostTickHandles.Contains(Callback.Handle);
	});
	NumUnregistered += PyCore::UnregisterTickerCallbacks(TickerCallbackIds);
	return PyLong_FromLong(NumUnregistered);
}

PyObject* ParentExternalWindowToSlate(PyObject* InSelf, PyObject* InArgs)
{
	PyObject* PyExternalWindowHandle = nullptr;
	PyObject* PyParentWindowSearchMethod = nullptr;
	if (!PyArg_ParseTuple(InArgs, "O|O:parent_external_window_to_slate", &PyExternalWindowHandle, &PyParentWindowSearchMethod))
	{
		return nullptr;
	}
	check(PyExternalWindowHandle);

	void* ExternalWindowHandle = nullptr;
	if (!PyConversion::Nativize(PyExternalWindowHandle, ExternalWindowHandle))
	{
		PyUtil::SetPythonError(PyExc_TypeError, TEXT("parent_external_window_to_slate"), *FString::Printf(TEXT("Failed to convert argument '%s' to 'void*'"), *PyUtil::GetFriendlyTypename(PyExternalWindowHandle)));
		return nullptr;
	}

	static const UEnum* ParentWindowSearchMethodEnum = StaticEnum<ESlateParentWindowSearchMethod>();
	ESlateParentWindowSearchMethod ParentWindowSearchMethod = ESlateParentWindowSearchMethod::ActiveWindow;
	if (PyParentWindowSearchMethod && !PyConversion::NativizeEnumEntry(PyParentWindowSearchMethod, ParentWindowSearchMethodEnum, ParentWindowSearchMethod))
	{
		PyUtil::SetPythonError(PyExc_TypeError, TEXT("parent_external_window_to_slate"), *FString::Printf(TEXT("Failed to convert argument '%s' to 'SlateParentWindowSearchMethod'"), *PyUtil::GetFriendlyTypename(PyParentWindowSearchMethod)));
		return nullptr;
	}

	if (FSlateApplication::IsInitialized())
	{
		const void* SlateParentWindowHandle = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr, ParentWindowSearchMethod);
		if (SlateParentWindowHandle && ExternalWindowHandle)
		{
#if PLATFORM_WINDOWS
			::SetWindowLongPtr((HWND)ExternalWindowHandle, -8/*GWL_HWNDPARENT*/, (LONG_PTR)SlateParentWindowHandle);
#endif
		}
	}

	Py_RETURN_NONE;
}

PyMethodDef PySlateMethods[] = {
	{ "register_slate_pre_tick_callback", PyCFunctionCast(&RegisterSlatePreTickCallback), METH_VARARGS, "x.register_slate_pre_tick_callback(callable: Union[Callable[[float], None], DelegateBase]) -> object -- register the given callable (taking a single float) as a pre-tick callback in Slate, to embed another UI toolkit into Slate's tick loop. The callback is removed when the Python Content Module that registered it unloads. Raises RuntimeError if that content module is unloading or Python is shutting down. DO NOT use for general tick callbacks; see unreal.register_ticker_callback" },
	{ "unregister_slate_pre_tick_callback", PyCFunctionCast(&UnregisterSlatePreTickCallback), METH_VARARGS, "x.unregister_slate_pre_tick_callback(handle: object) -> None -- unregister the given handle from a previous call to register_slate_pre_tick_callback, or pass a callable to unregister every registration of a callable equal to it. Unregistering a handle that is no longer registered does nothing" },
	{ "register_slate_post_tick_callback", PyCFunctionCast(&RegisterSlatePostTickCallback), METH_VARARGS, "x.register_slate_post_tick_callback(callable: Union[Callable[[float], None], DelegateBase]) -> object -- register the given callable (taking a single float) as a post-tick callback in Slate, to embed another UI toolkit into Slate's tick loop. The callback is removed when the Python Content Module that registered it unloads. Raises RuntimeError if that content module is unloading or Python is shutting down. DO NOT use for general tick callbacks; see unreal.register_ticker_callback" },
	{ "unregister_slate_post_tick_callback", PyCFunctionCast(&UnregisterSlatePostTickCallback), METH_VARARGS, "x.unregister_slate_post_tick_callback(handle: object) -> None -- unregister the given handle from a previous call to register_slate_post_tick_callback, or pass a callable to unregister every registration of a callable equal to it. Unregistering a handle that is no longer registered does nothing" },
	{ "unregister_tick_callbacks_for_module", PyCFunctionCast(&UnregisterTickCallbacksForModule), METH_VARARGS, "x.unregister_tick_callbacks_for_module(module_name: str) -> int -- unregister every callback registered with register_slate_pre_tick_callback, register_slate_post_tick_callback or register_ticker_callback whose callable belongs to the given module (its __module__ equals module_name), e.g. to remove callbacks whose handles were lost when that module was reloaded. Code run from the console, startup scripts or remote execution all belongs to '__main__', so unregistering '__main__' removes the callbacks of all of them. Returns the number of callbacks unregistered. Must be called on the game thread; raises RuntimeError otherwise." },
	{ "parent_external_window_to_slate", PyCFunctionCast(&ParentExternalWindowToSlate), METH_VARARGS, "x.parent_external_window_to_slate(external_window_handle: object, parent_search_method: SlateParentWindowSearchMethod = SlateParentWindowSearchMethod.ACTIVE_WINDOW) -> None -- parent the given OS specific external window handle to a suitable Slate window" },
	{ nullptr, nullptr, 0, nullptr }
};

void InitializeModule()
{
	PyGenUtil::FNativePythonModule NativePythonModule;
	NativePythonModule.PyModuleMethods = PySlateMethods;

	NativePythonModule.PyModule = PyImport_AddModule("_unreal_slate");
	PyModule_AddFunctions(NativePythonModule.PyModule, PySlateMethods);

	FPyWrapperTypeRegistry::Get().RegisterNativePythonModule(MoveTemp(NativePythonModule));
}

void TeardownPythonContentModule(const FPythonContentModuleInfo& InContentModule)
{
	for (const PySlateUtil::ESlateTickPhase Phase : { PySlateUtil::ESlateTickPhase::PreTick, PySlateUtil::ESlateTickPhase::PostTick })
	{
		PySlateUtil::RemoveSlateTickCallbacks(Phase, [&InContentModule](const PySlateUtil::FPythonSlateTickCallback& Callback)
		{
			return Callback.ContentModuleName == InContentModule.Name;
		});
	}
}

void ShutdownModule()
{
	// We need to remove any lingering Python Slate callbacks, as they will crash if called after the interpreter has shutdown
	for (const PySlateUtil::ESlateTickPhase Phase : { PySlateUtil::ESlateTickPhase::PreTick, PySlateUtil::ESlateTickPhase::PostTick })
	{
		PySlateUtil::RemoveSlateTickCallbacks(Phase, [](const PySlateUtil::FPythonSlateTickCallback&)
		{
			return true;
		});
	}
}

}

#endif	// WITH_PYTHON
