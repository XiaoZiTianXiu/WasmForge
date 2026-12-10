// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PyEditor.h"
#include "PyUtil.h"
#include "PyGenUtil.h"
#include "PyConversion.h"
#include "PyWrapperTypeRegistry.h"

#if WITH_EDITOR
#include "Editor.h"
#include "Engine/Engine.h"
#endif	// WITH_EDITOR

#if WITH_PYTHON

#if WITH_EDITOR

FPyScopedEditorTransaction* FPyScopedEditorTransaction::New(PyTypeObject* InType)
{
	FPyScopedEditorTransaction* Self = (FPyScopedEditorTransaction*)InType->tp_alloc(InType, 0);
	if (Self)
	{
		new(&Self->Description) FText();
		Self->PendingTransactionId = INDEX_NONE;
	}
	return Self;
}

void FPyScopedEditorTransaction::Free(FPyScopedEditorTransaction* InSelf)
{
	Deinit(InSelf);

	InSelf->Description.~FText();
	Py_TYPE(InSelf)->tp_free((PyObject*)InSelf);
}

int FPyScopedEditorTransaction::Init(FPyScopedEditorTransaction* InSelf, const FText& InDescription)
{
	Deinit(InSelf);

	InSelf->Description = InDescription;

	return 0;
}

void FPyScopedEditorTransaction::Deinit(FPyScopedEditorTransaction* InSelf)
{
	InSelf->Description = FText();
	InSelf->PendingTransactionId = INDEX_NONE;
}

PyTypeObject InitializePyScopedEditorTransactionType()
{
	struct FFuncs
	{
		static PyObject* New(PyTypeObject* InType, PyObject* InArgs, PyObject* InKwds)
		{
			return (PyObject*)FPyScopedEditorTransaction::New(InType);
		}

		static void Dealloc(FPyScopedEditorTransaction* InSelf)
		{
			FPyScopedEditorTransaction::Free(InSelf);
		}

		static int Init(FPyScopedEditorTransaction* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			PyObject* PyDescObj = nullptr;

			static const char *ArgsKwdList[] = { "desc", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "O:call", (char**)ArgsKwdList, &PyDescObj))
			{
				return -1;
			}

			FText Desc;
			if (!PyConversion::Nativize(PyDescObj, Desc))
			{
				PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert 'desc' (%s) to 'Text'"), *PyUtil::GetFriendlyTypename(PyDescObj)));
				return -1;
			}

			return FPyScopedEditorTransaction::Init(InSelf, Desc);
		}
	};

	struct FMethods
	{
		static PyObject* EnterScope(FPyScopedEditorTransaction* InSelf)
		{
			ensure(InSelf->PendingTransactionId == INDEX_NONE);
			InSelf->PendingTransactionId = GEditor->BeginTransaction(InSelf->Description);

			Py_INCREF(InSelf);
			return (PyObject*)InSelf;
		}

		static PyObject* ExitScope(FPyScopedEditorTransaction* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			if (InSelf->PendingTransactionId != INDEX_NONE)
			{
				GEditor->EndTransaction();
				InSelf->PendingTransactionId = INDEX_NONE;
			}

			Py_RETURN_NONE;
		}

		static PyObject* Cancel(FPyScopedEditorTransaction* InSelf)
		{
			if (InSelf->PendingTransactionId != INDEX_NONE)
			{
				GEditor->CancelTransaction(InSelf->PendingTransactionId);
				InSelf->PendingTransactionId = INDEX_NONE;
			}

			Py_RETURN_NONE;
		}
	};

	static PyMethodDef PyMethods[] = {
		{ "__enter__", PyCFunctionCast(&FMethods::EnterScope), METH_NOARGS, "__enter__(self) -> ScopedEditorTransaction -- begin this transaction" },
		{ "__exit__", PyCFunctionCast(&FMethods::ExitScope), METH_VARARGS | METH_KEYWORDS, "__exit__(self, type: Optional[Type[BaseException]], value: Optional[BaseException], traceback: Optional[TracebackType]) -> bool -- end this transaction" },
		{ "cancel", PyCFunctionCast(&FMethods::Cancel), METH_NOARGS, "cancel(self) -> None -- cancel this transaction" },
		{ nullptr, nullptr, 0, nullptr }
	};

	PyTypeObject PyType = {
		PyVarObject_HEAD_INIT(nullptr, 0)
		"ScopedEditorTransaction", /* tp_name */
		sizeof(FPyScopedEditorTransaction), /* tp_basicsize */
	};

	PyType.tp_new = (newfunc)&FFuncs::New;
	PyType.tp_dealloc = (destructor)&FFuncs::Dealloc;
	PyType.tp_init = (initproc)&FFuncs::Init;

	PyType.tp_methods = PyMethods;

	PyType.tp_flags = Py_TPFLAGS_DEFAULT;
	PyType.tp_doc = "Type used to create and managed a scoped editor transaction in Python";

	return PyType;
}

PyTypeObject PyScopedEditorTransactionType = InitializePyScopedEditorTransactionType();

namespace
{

/** Number of LegacyPropertyAccess scopes the running context is inside. A context variable, as each asyncio task has its own context while all share a thread. */
PyObject* GLegacyPropertyAccessDepthVar = nullptr;

long GetLegacyPropertyAccessDepth()
{
	if (!GLegacyPropertyAccessDepthVar)
	{
		return 0;
	}

	PyObject* PyDepth = nullptr;
	if (PyContextVar_Get(GLegacyPropertyAccessDepthVar, nullptr, &PyDepth) < 0)
	{
		PyErr_Clear();
		return 0;
	}

	const long Depth = PyDepth ? PyLong_AsLong(PyDepth) : 0;
	Py_XDECREF(PyDepth);
	return Depth;
}

/** Enter (positive) or leave (negative) a scope. Returns false, with a Python error set, on failure. */
bool AdjustLegacyPropertyAccessDepth(const long InDelta, const TCHAR* InErrorContext)
{
	if (!GLegacyPropertyAccessDepthVar)
	{
		PyUtil::SetPythonError(PyExc_RuntimeError, InErrorContext, TEXT("LegacyPropertyAccess is not available because the editor Python module is not initialized"));
		return false;
	}

	// Clamped, as an exit from a different context than the entry (eg, across an async generator) must not go negative
	const long NewDepth = FMath::Max(0L, GetLegacyPropertyAccessDepth() + InDelta);

	FPyObjectPtr PyNewDepth = FPyObjectPtr::StealReference(PyLong_FromLong(NewDepth));
	if (!PyNewDepth)
	{
		return false;
	}

	// The depth is adjusted rather than restored from a token, so no per-entry state is kept
	FPyObjectPtr PyToken = FPyObjectPtr::StealReference(PyContextVar_Set(GLegacyPropertyAccessDepthVar, PyNewDepth));
	return PyToken.IsValid();
}

}

PyTypeObject InitializePyLegacyPropertyAccessType()
{
	struct FMethods
	{
		static PyObject* EnterScope(FPyLegacyPropertyAccess* InSelf)
		{
			if (!AdjustLegacyPropertyAccessDepth(1, TEXT("__enter__")))
			{
				return nullptr;
			}

			Py_INCREF(InSelf);
			return (PyObject*)InSelf;
		}

		static PyObject* ExitScope(FPyLegacyPropertyAccess* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			if (!AdjustLegacyPropertyAccessDepth(-1, TEXT("__exit__")))
			{
				return nullptr;
			}

			// Never suppresses the exception that is leaving the scope
			Py_RETURN_NONE;
		}
	};

	static PyMethodDef PyMethods[] = {
		{ "__enter__", PyCFunctionCast(&FMethods::EnterScope), METH_NOARGS, "__enter__(self) -> LegacyPropertyAccess -- enter the scope" },
		{ "__exit__", PyCFunctionCast(&FMethods::ExitScope), METH_VARARGS | METH_KEYWORDS, "__exit__(self, type: Optional[Type[BaseException]], value: Optional[BaseException], traceback: Optional[TracebackType]) -> bool -- leave the scope (never suppresses the exception)" },
		{ nullptr, nullptr, 0, nullptr }
	};

	PyTypeObject PyType = {
		PyVarObject_HEAD_INIT(nullptr, 0)
		"LegacyPropertyAccess", /* tp_name */
		sizeof(FPyLegacyPropertyAccess), /* tp_basicsize */
	};

	PyType.tp_new = &PyType_GenericNew;
	PyType.tp_methods = PyMethods;

	PyType.tp_flags = Py_TPFLAGS_DEFAULT;
	PyType.tp_doc = "Scope that restores the legacy property access that Editor.Scripting.EnforceEditorPropertyAccess replaces: edit gates and reference policies are skipped, and attribute assignment calls setters and sends no change notifications. Applies to the asyncio task or thread that enters it (and tasks created within), so it is safe across an await.";

	return PyType;
}

PyTypeObject PyLegacyPropertyAccessType = InitializePyLegacyPropertyAccessType();

namespace PyEditor
{

bool IsLegacyPropertyAccessActive()
{
	return GetLegacyPropertyAccessDepth() > 0;
}

static PyObject* GetEngineSubsystem(FPyScopedEditorTransaction* InSelf, PyObject* InArgs)
{
	PyObject* PyObj = nullptr;
	if (!PyArg_ParseTuple(InArgs, "O:get_engine_subsystem", &PyObj))
	{
		return nullptr;
	}
	check(PyObj);

	UClass* Class = nullptr;
	if (!PyConversion::NativizeClass(PyObj, Class, UEngineSubsystem::StaticClass()))
	{
		PyUtil::SetPythonError(PyExc_TypeError, TEXT("get_engine_subsystem"), *FString::Printf(TEXT("Parameter must be a 'Class' not '%s'"), *PyUtil::GetFriendlyTypename(PyObj)));
		return nullptr;
	}

	// Engine subsystems exist without the editor too (e.g. -game), so ask the engine, which the editor engine also is
	if (GEngine)
	{
		if (USubsystem* Subsystem = GEngine->GetEngineSubsystemBase(Class))
		{
			return PyConversion::Pythonize(Subsystem);
		}
	}

	Py_RETURN_NONE;
}

static PyObject* GetEditorSubsystem(FPyScopedEditorTransaction* InSelf, PyObject* InArgs)
{
	PyObject* PyObj = nullptr;
	if (!PyArg_ParseTuple(InArgs, "O:get_editor_subsystem", &PyObj))
	{
		return nullptr;
	}
	check(PyObj);

	UClass* Class = nullptr;
	if (!PyConversion::NativizeClass(PyObj, Class, UEditorSubsystem::StaticClass()))
	{
		PyUtil::SetPythonError(PyExc_TypeError, TEXT("get_editor_subsystem"), *FString::Printf(TEXT("Parameter must be a 'Class' not '%s'"), *PyUtil::GetFriendlyTypename(PyObj)));
		return nullptr;
	}

	if (GEditor)
	{
		if (USubsystem* Subsystem = GEditor->GetEditorSubsystemBase(Class))
		{
			return PyConversion::Pythonize(Subsystem);
		}
	}

#if UE59_COMPAT
	// UE59 (5.9-first, UE-403151): still None (5.8's result), but say why instead of failing later on a None.
	// Editor subsystems are created when the editor starts; one whose module loads later (StaticMeshEditor under
	// -run=pythonscript) or any of them without an editor (-game) has no instance.
	if (!Class->HasAnyClassFlags(CLASS_Abstract))
	{
		const FString Reason = GEditor
			? FString::Printf(TEXT("'%s' has no instance: its module loaded after the editor subsystems were created (typical under -run=pythonscript). Run the script with 'UnrealEditor-Cmd <project> -ExecutePythonScript=<script> -unattended -nullrhi' instead, where the full editor starts first."), *Class->GetName())
			: FString::Printf(TEXT("'%s' has no instance: there is no editor (GEditor is null, e.g. under -game)."), *Class->GetName());
		if (PyErr_WarnEx(PyExc_RuntimeWarning, TCHAR_TO_UTF8(*Reason), 1) < 0)
		{
			return nullptr;
		}
	}
#endif

	Py_RETURN_NONE;
}

PyMethodDef PyEditorMethods[] = {
	{ "get_engine_subsystem", PyCFunctionCast(&PyEditor::GetEngineSubsystem), METH_VARARGS, "get_engine_subsystem(subsystem : Union[Class, type[_EngineSubsystemTypeVar]]) -> Optional[_EngineSubsystemTypeVar] -- returns the requested Engine subsystem or None" },
	{ "get_editor_subsystem", PyCFunctionCast(&PyEditor::GetEditorSubsystem), METH_VARARGS, "get_editor_subsystem(subsystem : Union[Class, type[_EditorSubsystemTypeVar]]) -> Optional[_EditorSubsystemTypeVar] -- returns the requested Editor subsystem or None" },
	{ nullptr, nullptr, 0, nullptr }
};

void InitializeModule()
{
	PyGenUtil::FNativePythonModule NativePythonModule;
	NativePythonModule.PyModuleMethods = PyEditorMethods;

	NativePythonModule.PyModule = PyImport_AddModule("_unreal_editor");
	PyModule_AddFunctions(NativePythonModule.PyModule, PyEditorMethods);

	if (PyType_Ready(&PyScopedEditorTransactionType) == 0)
	{
		NativePythonModule.AddType(&PyScopedEditorTransactionType);
	}

	if (PyType_Ready(&PyLegacyPropertyAccessType) == 0)
	{
		NativePythonModule.AddType(&PyLegacyPropertyAccessType);
	}

	{
		FPyObjectPtr PyDefaultDepth = FPyObjectPtr::StealReference(PyLong_FromLong(0));
		GLegacyPropertyAccessDepthVar = PyContextVar_New("unreal_legacy_property_access_depth", PyDefaultDepth);
		if (!GLegacyPropertyAccessDepthVar)
		{
			PyUtil::LogPythonError();
		}
	}

	FPyWrapperTypeRegistry::Get().RegisterNativePythonModule(MoveTemp(NativePythonModule));
}

void ShutdownModule()
{
	// Not released: the interpreter that owns it is finalized next
	GLegacyPropertyAccessDepthVar = nullptr;
}

}

#endif	// WITH_EDITOR

#endif	// WITH_PYTHON
