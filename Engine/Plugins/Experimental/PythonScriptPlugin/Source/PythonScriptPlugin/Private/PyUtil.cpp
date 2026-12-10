// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PyUtil.h"

#include "IPythonScriptPlugin.h"
#include "PyCore.h"
#include "PyConversion.h"
#include "PyGenUtil.h"
#include "PyGIL.h"
#include "PythonAdditionalPaths.h"
#include "PythonScriptPlugin.h"
#include "PythonScriptTypes.h"
#include "PyWriteScope.h"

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
#include "PyWrapperTypeRegistry.h"

#include "Blueprint/BlueprintExceptionInfo.h"
#include "HAL/FileManager.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/DefaultValueHelper.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/PathViews.h"
#include "Misc/ScopeExit.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Subsystems/EngineSubsystem.h"
#include "Templates/Casts.h"
#include "UObject/EnumProperty.h"
#include "UObject/Package.h"
#include "UObject/PropertyOptional.h"
#include "UObject/PropertyPortFlags.h"
#include "UObject/Script.h"
#include "UObject/StructOnScope.h"
#include "UObject/TextProperty.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectThreadContext.h"

#if WITH_EDITOR
#include "EditorSubsystem.h"
#include "PropertyAccessCheck.h"
#include "PyEditor.h"
#endif // WITH_EDITOR

DEFINE_LOG_CATEGORY(LogPython);

#define LOCTEXT_NAMESPACE "Python"

#if WITH_PYTHON

namespace UE::Python::Private
{

bool GIsRunningUserScript = false;

// RaiseScriptError only ever broadcasts and returns; it never fails its own caller. A call whose
// direct target is RaiseScriptError itself must not react to the broadcast it just caused.
UFunction* GetRaiseScriptErrorFunction()
{
	static UFunction* CachedFunction = UKismetSystemLibrary::StaticClass()->FindFunctionByName(
		GET_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, RaiseScriptError));
	return CachedFunction;
}

// Game thread only (FScriptExceptionScope enforces this), so a plain pointer needs no locking.
// Only the innermost scope is ever consulted, so a nested call's broadcast is never mistaken for
// an outer, already-returned-from call's.
FScriptExceptionScope* GActiveScriptExceptionScope = nullptr;

void HandleScriptException(const UObject* ActiveObject, const FFrame& StackFrame, const FBlueprintExceptionInfo& Info)
{
	// A Bind scope shadows any outer capture: its Python execution is independent of the outer call
	FScriptExceptionScope* Scope = GActiveScriptExceptionScope;
	if (!Scope ||
		Scope->Mode != FScriptExceptionScope::EMode::Capture ||
		FBlueprintCoreDelegates::GetScriptExceptionClaimDepth() > Scope->ClaimDepthAtInstall)
	{
		return;
	}

	const TCHAR* TypeName = LexBlueprintExceptionType(Info.GetType());
	if (!TypeName)
	{
		// Debugging-only signal, not a real error.
		return;
	}

	const FText& Description = Info.GetDescription();
	Scope->RecordError(Description.IsEmpty() ? FString(TypeName) : Description.ToString());
}

FScriptExceptionScope::FScriptExceptionScope(EMode InMode)
	: Mode(InMode)
{
	// OnScriptException is only broadcast on the game thread, and isn't safe to bind from elsewhere
	if (!ensure(IsInGameThread()))
	{
		return;
	}

	Outer = GActiveScriptExceptionScope;
	if (!Outer)
	{
		OnScriptExceptionHandle = FBlueprintCoreDelegates::OnScriptException.AddStatic(&HandleScriptException);
	}
	if (Mode == EMode::Capture)
	{
		ClaimDepthAtInstall = FBlueprintCoreDelegates::GetScriptExceptionClaimDepth();
		ScriptExceptionHandler.Emplace([this](ELogVerbosity::Type Verbosity, const TCHAR* ExceptionMessage, const TCHAR* StackMessage)
		{
			if (Verbosity == ELogVerbosity::Error)
			{
				RecordError(ExceptionMessage);
			}
			else if (Verbosity == ELogVerbosity::Warning)
			{
				Warnings.Add(ExceptionMessage);
			}
			else
			{
#if !NO_LOGGING
#if UE59_COMPAT // UE::Logging::DynamicLog is UE6-only (57461579); 5.8's plugin logged this way
				FMsg::Logf_Internal(__FILE__, __LINE__, LogPython.GetCategoryName(), Verbosity, TEXT("%s"), ExceptionMessage);
#else
				UE::Logging::DynamicLog(__FILE__, __LINE__, LogPython, Verbosity, /*ProgramCounter*/ nullptr, "%ls", ExceptionMessage);
#endif
#endif
			}
		});
	}
	GActiveScriptExceptionScope = this;
}

void FScriptExceptionScope::RecordError(const FString& InMessage)
{
	if (!bCaught)
	{
		Message = InMessage;
		bCaught = true;
	}
}

bool FScriptExceptionScope::RaiseCaptured(const TCHAR* InErrorCtxt)
{
	if (!bCaught && Warnings.IsEmpty())
	{
		return true;
	}

	FPyScopedGIL GIL;
	bool bWarningRaised = false;

	// Take the warnings out of the member first: a Python warning hook can re-enter and append to it while we iterate
	const TArray<FString> PendingWarnings = MoveTemp(Warnings);
	Warnings.Reset();
	for (const FString& Warning : PendingWarnings)
	{
		if (PyUtil::SetPythonWarning(PyExc_RuntimeWarning, InErrorCtxt, *Warning) == -1)
		{
			// -1 means the warning became an exception, which is now set
			bWarningRaised = true;
			break;
		}
	}
	if (bCaught)
	{
		// The recorded error is the call's cause, so it wins over a warning that was escalated to an exception.
		// SetPythonError folds any exception already set (that warning) into the new error's message.
		PyUtil::SetPythonError(PyExc_RuntimeError, InErrorCtxt, *Message);
		return false;
	}
	return !bWarningRaised;
}

FScriptExceptionScope::~FScriptExceptionScope()
{
	if (!IsInGameThread())
	{
		return;
	}

	check(GActiveScriptExceptionScope == this);
	GActiveScriptExceptionScope = Outer;
	if (OnScriptExceptionHandle.IsValid())
	{
		FBlueprintCoreDelegates::OnScriptException.Remove(OnScriptExceptionHandle);
	}
}

// Table pointers of one type, kept to restore them if the rebase fails
struct FPyTypeTables
{
	PyTypeObject* PyType = nullptr;
	PyAsyncMethods* AsyncMethods = nullptr;
	PyNumberMethods* NumberMethods = nullptr;
	PySequenceMethods* SequenceMethods = nullptr;
	PyMappingMethods* MappingMethods = nullptr;
};

// Swap the tables InPyType and its static subclasses borrowed from the old base for the new base's
bool RepointBorrowedTables(PyTypeObject* InPyType, PyTypeObject* InOldBasePyType, PyTypeObject* InNewBasePyType, TArray<FPyTypeTables>& OutOldTables)
{
	const FPyTypeTables TypeTables =
		{
			InPyType,
			InPyType->tp_as_async,
			InPyType->tp_as_number,
			InPyType->tp_as_sequence,
			InPyType->tp_as_mapping
		};

	bool bBorrowed = false;
	if (InPyType->tp_as_async == InOldBasePyType->tp_as_async)
	{
		InPyType->tp_as_async = InNewBasePyType->tp_as_async;
		bBorrowed = true;
	}
	if (InPyType->tp_as_number == InOldBasePyType->tp_as_number)
	{
		InPyType->tp_as_number = InNewBasePyType->tp_as_number;
		bBorrowed = true;
	}
	if (InPyType->tp_as_sequence == InOldBasePyType->tp_as_sequence)
	{
		InPyType->tp_as_sequence = InNewBasePyType->tp_as_sequence;
		bBorrowed = true;
	}
	if (InPyType->tp_as_mapping == InOldBasePyType->tp_as_mapping)
	{
		InPyType->tp_as_mapping = InNewBasePyType->tp_as_mapping;
		bBorrowed = true;
	}

	// Subclasses borrow from this type, so if it borrowed nothing from the old base none of them did either
	if (!bBorrowed)
	{
		return true;
	}
	OutOldTables.Add(TypeTables);

	FPyObjectPtr SubPyTypes = FPyObjectPtr::StealReference(PyObject_CallMethod((PyObject*)InPyType, "__subclasses__", nullptr));
	if (!SubPyTypes)
	{
		return false;
	}

	for (Py_ssize_t SubIndex = 0; SubIndex < PyList_GET_SIZE(SubPyTypes.Get()); ++SubIndex)
	{
		PyTypeObject* SubPyType = (PyTypeObject*)PyList_GET_ITEM(SubPyTypes.Get(), SubIndex);

		// Classes declared in Python own their tables, so neither they nor their subclasses share the old base's
		if (!!PyType_HasFeature(SubPyType, Py_TPFLAGS_HEAPTYPE))
		{
			continue;
		}

		if (!RepointBorrowedTables(SubPyType, InOldBasePyType, InNewBasePyType, OutOldTables))
		{
			return false;
		}
	}
	return true;
}

// Put back the table pointers saved by RepointBorrowedTables
void RestoreTables(const TArray<FPyTypeTables>& InOldTables)
{
	for (const FPyTypeTables& TypeTables : InOldTables)
	{
		TypeTables.PyType->tp_as_async = TypeTables.AsyncMethods;
		TypeTables.PyType->tp_as_number = TypeTables.NumberMethods;
		TypeTables.PyType->tp_as_sequence = TypeTables.SequenceMethods;
		TypeTables.PyType->tp_as_mapping = TypeTables.MappingMethods;
	}
}

// Copy of the bases of InPyType with the old base swapped for the new one
FPyObjectPtr GenerateNewBases(PyTypeObject* InPyType, PyTypeObject* InOldBasePyType, PyTypeObject* InNewBasePyType)
{
	const Py_ssize_t NumBases = PyTuple_GET_SIZE(InPyType->tp_bases);
	FPyObjectPtr NewBases = FPyObjectPtr::StealReference(PyTuple_New(NumBases));
	if (!NewBases)
	{
		return NewBases;
	}

	for (Py_ssize_t BaseIndex = 0; BaseIndex < NumBases; ++BaseIndex)
	{
		PyObject* BasePyObj = PyTuple_GET_ITEM(InPyType->tp_bases, BaseIndex);
		if (BasePyObj == (PyObject*)InOldBasePyType)
		{
			BasePyObj = (PyObject*)InNewBasePyType;
		}
		Py_INCREF(BasePyObj);
		PyTuple_SET_ITEM(NewBases.Get(), BaseIndex, BasePyObj);
	}
	return NewBases;
}

// Whether InBasePyType is one of the bases of InPyType
bool HasBase(PyTypeObject* InPyType, PyTypeObject* InBasePyType)
{
	for (Py_ssize_t BaseIndex = 0; BaseIndex < PyTuple_GET_SIZE(InPyType->tp_bases); ++BaseIndex)
	{
		if (PyTuple_GET_ITEM(InPyType->tp_bases, BaseIndex) == (PyObject*)InBasePyType)
		{
			return true;
		}
	}
	return false;
}

// The pending Python error of a failed rebase, or InFallbackError when the setter left none
FString FetchRebaseError(const FString& InFallbackError)
{
	FPyObjectPtr ErrorType;
	FPyObjectPtr ErrorValue;
	FPyObjectPtr ErrorTraceback;
	PyErr_Fetch(&ErrorType.Get(), &ErrorValue.Get(), &ErrorTraceback.Get());
	return ErrorValue ? PyUtil::PyObjectToUEString(ErrorValue) : InFallbackError;
}

// Python declared classes own their base reference and tables, so only the base in __bases__ needs replacing
bool RebaseHeapPythonType(PyTypeObject* InPyType, PyTypeObject* InOldBasePyType, PyTypeObject* InNewBasePyType, FString& OutError)
{
	if (!HasBase(InPyType, InOldBasePyType))
	{
		OutError = TEXT("the old base is not one of its bases");
		return false;
	}

	FPyObjectPtr NewBases = GenerateNewBases(InPyType, InOldBasePyType, InNewBasePyType);
	if (!NewBases)
	{
		PyErr_Clear();
		OutError = TEXT("failed to allocate the new bases");
		return false;
	}

	// The setter keeps our tuple unless a re-entrant mro() replaced it, and CPython picks the primary base from it
	const bool bSetterSucceeded = PyObject_SetAttrString((PyObject*)InPyType, "__bases__", NewBases) == 0;
	const bool bSuccess = bSetterSucceeded && InPyType->tp_bases == NewBases.Get();
	if (!bSuccess)
	{
		OutError = FetchRebaseError(TEXT("the base was changed by another rebase during the call"));
	}
	return bSuccess;
}

// Generated types have a single base, borrow its tables and own no reference to it, so the setter is wrapped for that
bool RebaseStaticPythonType(PyTypeObject* InPyType, PyTypeObject* InNewBasePyType, FString& OutError)
{
	PyTypeObject* OldBasePyType = InPyType->tp_base;

	FPyObjectPtr NewBases = GenerateNewBases(InPyType, OldBasePyType, InNewBasePyType);
	if (!NewBases)
	{
		PyErr_Clear();
		OutError = TEXT("failed to allocate the new bases");
		return false;
	}

	// Borrowed tables must follow the new base, here and in subclasses, as the setter writes through them
	const bool bTablesChange =
		OldBasePyType->tp_as_async != InNewBasePyType->tp_as_async
		|| OldBasePyType->tp_as_number != InNewBasePyType->tp_as_number
		|| OldBasePyType->tp_as_sequence != InNewBasePyType->tp_as_sequence
		|| OldBasePyType->tp_as_mapping != InNewBasePyType->tp_as_mapping;

	TArray<FPyTypeTables> OldTables;
	if (bTablesChange && !RepointBorrowedTables(InPyType, OldBasePyType, InNewBasePyType, OldTables))
	{
		RestoreTables(OldTables);
		OutError = FetchRebaseError(TEXT("failed to repoint the subclasses tables"));
		return false;
	}

	// The setter assumes a heap type, which owns its base reference, so one is faked around the call for this static type
	Py_INCREF(OldBasePyType);

	// Static types are immutable, which the setter refuses
	const bool bWasImmutable = !!PyType_HasFeature(InPyType, Py_TPFLAGS_IMMUTABLETYPE);
	InPyType->tp_flags &= ~Py_TPFLAGS_IMMUTABLETYPE;
	const bool bSetterSucceeded = PyObject_SetAttrString((PyObject*)InPyType, "__bases__", NewBases) == 0;

	// Restore the immutable flag cleared for the __bases__ setter
	if (bWasImmutable)
	{
		InPyType->tp_flags |= Py_TPFLAGS_IMMUTABLETYPE;
	}

	// The setter can fail after already switching the base, so the cleanup follows the base it ended on
	const bool bBaseSwitched = InPyType->tp_base == InNewBasePyType;
	const bool bSuccess = bSetterSucceeded && bBaseSwitched;

	// Drop the extra reference the setter left on the current base, which a static type does not own
	Py_DECREF(InPyType->tp_base);

	if (!bSuccess)
	{
		// Only restore the tables if the base was not switched, so they keep matching it
		if (!bBaseSwitched)
		{
			RestoreTables(OldTables);
		}
		OutError = FetchRebaseError(TEXT("the base was changed by another rebase during the call"));
	}
	return bSuccess;
}

/** Buffer layout of a container element. The element is ItemsPerElement consecutive items of one numeric type. */
struct FBufferElementLayout
{
	const char* Format = nullptr;
	Py_ssize_t ItemSize = 0;
	Py_ssize_t ItemsPerElement = 0;
};

/** @return the Python buffer format character for a numeric property, or null if it isn't numeric */
const char* GetNumericBufferFormat(const FProperty* InProp)
{
	if (InProp->IsA<FDoubleProperty>())
	{
		return "d";
	}
	if (InProp->IsA<FFloatProperty>())
	{
		return "f";
	}
	if (InProp->IsA<FInt8Property>())
	{
		return "b";
	}
	if (const FByteProperty* ByteProp = CastField<FByteProperty>(InProp))
	{
		// Writes through a view bypass the range check that conversion applies to enum values
		return ByteProp->Enum ? nullptr : "B";
	}
	if (InProp->IsA<FInt16Property>())
	{
		return "h";
	}
	if (InProp->IsA<FUInt16Property>())
	{
		return "H";
	}
	if (InProp->IsA<FIntProperty>())
	{
		return "i";
	}
	if (InProp->IsA<FUInt32Property>())
	{
		return "I";
	}
	if (InProp->IsA<FInt64Property>())
	{
		return "q";
	}
	if (InProp->IsA<FUInt64Property>())
	{
		return "Q";
	}
	return nullptr;
}

/**
 * Gets the buffer layout of an element that is a number, or a struct made only of numbers of one type (eg, FVector, FIntPoint, FLinearColor).
 * @return false for any other element
 */
bool GetBufferElementLayout(const FProperty* InElementProp, FBufferElementLayout& OutLayout)
{
	if (const char* NumericFormat = GetNumericBufferFormat(InElementProp))
	{
		OutLayout = { NumericFormat, InElementProp->GetElementSize(), 1 };
		return true;
	}

	const FStructProperty* StructProp = CastField<FStructProperty>(InElementProp);
	// Non-native structs can be purged and reinstanced while a view of their memory exists
	if (!StructProp || !(StructProp->Struct->StructFlags & STRUCT_Native))
	{
		return false;
	}

	// A view reads and writes the struct as raw memory, bypassing its copy and assignment
	if (!(StructProp->Struct->StructFlags & STRUCT_IsPlainOldData))
	{
		return false;
	}

	constexpr int32 MaxItemsPerElement = 32;
	uint64 CoveredItems = 0;
	const char* Format = nullptr;
	int32 ItemSize = 0;
	int32 ItemCount = 0;
	for (TFieldIterator<FProperty> PropIt(StructProp->Struct); PropIt; ++PropIt)
	{
		const FProperty* Prop = *PropIt;
		const char* PropFormat = GetNumericBufferFormat(Prop);
		if (!PropFormat || (Format && *PropFormat != *Format))
		{
			return false;
		}

		// Only expose items that script can already set through struct initialization parameters
		if (!PyGenUtil::ShouldExportProperty(Prop) || PyGenUtil::IsDeprecatedProperty(Prop))
		{
			return false;
		}
		Format = PropFormat;
		ItemSize = Prop->GetElementSize();

		const int32 Offset = Prop->GetOffset_ForInternal();
		if (Offset % ItemSize != 0)
		{
			return false;
		}

		const int32 FirstItemIndex = Offset / ItemSize;
		const int32 PropItemCount = Prop->GetSize() / ItemSize;
		for (int32 ItemIndex = FirstItemIndex; ItemIndex < FirstItemIndex + PropItemCount; ++ItemIndex)
		{
			if (ItemIndex >= MaxItemsPerElement || (CoveredItems & (1ull << ItemIndex)))
			{
				return false;
			}
			CoveredItems |= 1ull << ItemIndex;
			++ItemCount;
		}
	}

	// Reject structs with memory that isn't exposed as a property
	if (!Format || CoveredItems != (1ull << ItemCount) - 1 || StructProp->Struct->GetStructureSize() != ItemCount * ItemSize)
	{
		return false;
	}

	OutLayout = { Format, ItemSize, ItemCount };
	return true;
}

/** Category of a numeric buffer item, like numpy's dtype.kind. Together with the item size, it identifies the item type. */
enum class ENumericBufferKind : uint8
{
	Signed,
	Unsigned,
	Float,
};

/**
 * Parses a buffer format describing a single numeric item, with an optional byte order prefix.
 * @return false for any other format, including a byte order other than the platform's
 */
bool ParseNumericBufferFormat(const char* InFormat, ENumericBufferKind& OutKind, Py_ssize_t& OutSize)
{
	// A null format means unsigned bytes
	if (!InFormat)
	{
		OutKind = ENumericBufferKind::Unsigned;
		OutSize = 1;
		return true;
	}

	// '@' uses native sizes, while '=' and the platform's explicit byte order use standard sizes
	bool bNativeSizes = true;
	const char Prefix = InFormat[0];
	if (Prefix == '@' || Prefix == '=' || Prefix == (PLATFORM_LITTLE_ENDIAN ? '<' : '>'))
	{
		bNativeSizes = Prefix == '@';
		++InFormat;
	}

	// Accept exactly one format character
	if (InFormat[0] == '\0' || InFormat[1] != '\0')
	{
		return false;
	}

	// Format characters of Python's struct module
	struct FFormatInfo
	{
		char Code;
		ENumericBufferKind Kind;
		Py_ssize_t NativeSize;
		// 0 for formats that are only valid with native sizes
		Py_ssize_t StandardSize;
	};
	static constexpr FFormatInfo Formats[] = {
		{ 'b', ENumericBufferKind::Signed, sizeof(signed char), 1 },
		{ 'B', ENumericBufferKind::Unsigned, sizeof(unsigned char), 1 },
		{ 'h', ENumericBufferKind::Signed, sizeof(short), 2 },
		{ 'H', ENumericBufferKind::Unsigned, sizeof(unsigned short), 2 },
		{ 'i', ENumericBufferKind::Signed, sizeof(int), 4 },
		{ 'I', ENumericBufferKind::Unsigned, sizeof(unsigned int), 4 },
		{ 'l', ENumericBufferKind::Signed, sizeof(long), 4 },
		{ 'L', ENumericBufferKind::Unsigned, sizeof(unsigned long), 4 },
		{ 'q', ENumericBufferKind::Signed, sizeof(long long), 8 },
		{ 'Q', ENumericBufferKind::Unsigned, sizeof(unsigned long long), 8 },
		{ 'n', ENumericBufferKind::Signed, sizeof(Py_ssize_t), 0 },
		{ 'N', ENumericBufferKind::Unsigned, sizeof(size_t), 0 },
		{ 'f', ENumericBufferKind::Float, sizeof(float), 4 },
		{ 'd', ENumericBufferKind::Float, sizeof(double), 8 },
	};

	for (const FFormatInfo& Format : Formats)
	{
		if (Format.Code == InFormat[0])
		{
			OutKind = Format.Kind;
			OutSize = bNativeSizes ? Format.NativeSize : Format.StandardSize;
			return OutSize != 0;
		}
	}
	return false;
}

}

namespace PyUtil
{

bool IsValidPythonContentModuleName(const FString& InName)
{
	return !InName.IsEmpty() && !InName.StartsWith(TEXT("/")) && !InName.EndsWith(TEXT("/")) && !InName.Contains(TEXT("\\"));
}

bool NormalizePythonPath(FString& InOutPath)
{
	FPaths::NormalizeFilename(InOutPath);
	const bool bIsNetworkPath = InOutPath.StartsWith(TEXT("//"));
	FPaths::RemoveDuplicateSlashes(InOutPath);
	if (bIsNetworkPath)
	{
		InOutPath.InsertAt(0, TEXT('/'));
	}
	return FPaths::CollapseRelativeDirectories(InOutPath);
}

bool DoPythonContentModulePathsOverlap(FStringView InPathA, FStringView InPathB)
{
	return FPathViews::IsParentPathOf(InPathA, InPathB) || FPathViews::IsParentPathOf(InPathB, InPathA);
}

bool DoPythonContentModulesConflict(const FPythonContentModuleInfo& InContentModule, const FPythonContentModuleInfo& InOtherContentModule)
{
	return InOtherContentModule.Name.Equals(InContentModule.Name, ESearchCase::IgnoreCase)
		|| DoPythonContentModulePathsOverlap(InOtherContentModule.PackageRoot, InContentModule.PackageRoot)
		|| DoPythonContentModulePathsOverlap(InOtherContentModule.PythonPath, InContentModule.PythonPath);
}

const FName DefaultPythonPropertyName = "TransientPythonProperty";

FPyApiBuffer TCHARToPyApiBuffer(const TCHAR* InStr)
{
	auto PyCharToPyBuffer = [](const FPyApiChar* InPyChar)
	{
		int32 PyCharLen = 0;
		while (InPyChar[PyCharLen++] != 0) {} // Count includes the null terminator

		FPyApiBuffer PyBuffer;
		PyBuffer.Append(InPyChar, PyCharLen);
		return PyBuffer;
	};

	return PyCharToPyBuffer(TCHARToPyApiChar(InStr));
}

FString PyObjectToUEString(PyObject* InPyObj)
{
	if (PyUnicode_Check(InPyObj))
	{
		return PyStringToUEString(InPyObj);
	}

	if (FPyObjectPtr PyStrObj = FPyObjectPtr::StealReference(PyObject_Str(InPyObj)))
	{
		return PyStringToUEString(PyStrObj);
	}

	return FString();
}

FString PyStringToUEString(PyObject* InPyStr)
{
	FString Str;
	PyConversion::Nativize(InPyStr, Str, PyConversion::ESetErrorState::No);
	return Str;
}

FString PyObjectToUEStringRepr(PyObject* InPyObj)
{
	FPyObjectPtr PyReprObj = FPyObjectPtr::StealReference(PyObject_Repr(InPyObj));
	if (PyReprObj)
	{
		return PyStringToUEString(PyReprObj);
	}
	return PyObjectToUEString(InPyObj);
}

FEvalStack& FEvalStack::Get()
{
	static FEvalStack Instance;
	return Instance;
}

void FEvalStack::PushContext(FEvalContext&& Context)
{
	Stack.Push(MoveTemp(Context));
}

void FEvalStack::PopContext()
{
	Stack.Pop();
}

const FEvalStack::FEvalContext* FEvalStack::GetCurrentContext() const
{
	return Stack.Num() > 0
		? &Stack.Top()
		: nullptr;
}

FPropValueOnScope::FPropValueOnScope(FConstPropOnScope&& InProp)
	: Prop(MoveTemp(InProp))
{
	check(Prop);

	Value = FMemory::Malloc(Prop->GetSize(), Prop->GetMinAlignment());
	Prop->InitializeValue(Value);
}

FPropValueOnScope::~FPropValueOnScope()
{
	if (Value)
	{
		Prop->DestroyValue(Value);
		FMemory::Free(Value);
	}
}

bool FPropValueOnScope::SetValue(PyObject* InPyObj, const TCHAR* InErrorCtxt)
{
	check(IsValid());

	if (PyConversion::NativizeProperty(InPyObj, Prop, Value))
	{
		return true;
	}

	PyUtil::SetPythonError(PyExc_TypeError, InErrorCtxt, *FString::Printf(TEXT("Failed to convert '%s' to '%s' (%s)"), *PyUtil::GetFriendlyTypename(InPyObj), *Prop->GetName(), *Prop->GetClass()->GetName()));
	return false;
}

bool FPropValueOnScope::IsValid() const
{
	return Prop && Value;
}

const FProperty* FPropValueOnScope::GetProp() const
{
	return Prop;
}

void* FPropValueOnScope::GetValue(const int32 InArrayIndex) const
{
	check(InArrayIndex >= 0 && InArrayIndex < Prop->ArrayDim);
	return ((uint8*)Value) + (Prop->GetElementSize() * InArrayIndex);
}

FFixedArrayElementOnScope::FFixedArrayElementOnScope(const FProperty* InProp)
	: FPropValueOnScope(FConstPropOnScope::OwnedReference(PyUtil::CreateProperty(InProp))) // We have to create a new temporary property with an ArrayDim of 1
{
}

FArrayElementOnScope::FArrayElementOnScope(const FArrayProperty* InProp)
	: FPropValueOnScope(FConstPropOnScope::ExternalReference(InProp->Inner))
{
}

FSetElementOnScope::FSetElementOnScope(const FSetProperty* InProp)
	: FPropValueOnScope(FConstPropOnScope::ExternalReference(InProp->ElementProp))
{
}

FMapKeyOnScope::FMapKeyOnScope(const FMapProperty* InProp)
	: FPropValueOnScope(FConstPropOnScope::ExternalReference(InProp->KeyProp))
{
}

FMapValueOnScope::FMapValueOnScope(const FMapProperty* InProp)
	: FPropValueOnScope(FConstPropOnScope::ExternalReference(InProp->ValueProp))
{
}

FPropertyDef::FPropertyDef(const FProperty* InProperty)
	: PropertyClass(InProperty->GetClass())
	, PropertySubType(nullptr)
	, KeyDef()
	, ValueDef()
{
	if (const FObjectPropertyBase* ObjectProp = CastField<FObjectPropertyBase>(InProperty))
	{
		// The class is null when its asset was force-deleted or failed to load
		PropertySubType = ObjectProp->PropertyClass ? ObjectProp->PropertyClass.Get() : UObject::StaticClass();
	}

	if (const FClassProperty* ClassProp = CastField<FClassProperty>(InProperty))
	{
		PropertySubType = ClassProp->MetaClass;
	}

	if (const FSoftClassProperty* ClassProp = CastField<FSoftClassProperty>(InProperty))
	{
		PropertySubType = ClassProp->MetaClass;
	}

	if (const FStructProperty* StructProp = CastField<FStructProperty>(InProperty))
	{
		PropertySubType = StructProp->Struct;
	}

	if (const FEnumProperty* EnumProp = CastField<FEnumProperty>(InProperty))
	{
		PropertySubType = EnumProp->GetEnum();
	}

	if (const FDelegateProperty* DelegateProp = CastField<FDelegateProperty>(InProperty))
	{
		PropertySubType = DelegateProp->SignatureFunction;
	}

	if (const FMulticastDelegateProperty* DelegateProp = CastField<FMulticastDelegateProperty>(InProperty))
	{
		PropertySubType = DelegateProp->SignatureFunction;
	}

	if (const FByteProperty* ByteProp = CastField<FByteProperty>(InProperty))
	{
		PropertySubType = ByteProp->Enum;
	}

	if (const FArrayProperty* ArrayProp = CastField<FArrayProperty>(InProperty))
	{
		ValueDef = MakeShared<FPropertyDef>(ArrayProp->Inner);
	}

	if (const FSetProperty* SetProp = CastField<FSetProperty>(InProperty))
	{
		ValueDef = MakeShared<FPropertyDef>(SetProp->ElementProp);
	}

	if (const FMapProperty* MapProp = CastField<FMapProperty>(InProperty))
	{
		KeyDef = MakeShared<FPropertyDef>(MapProp->KeyProp);
		ValueDef = MakeShared<FPropertyDef>(MapProp->ValueProp);
	}

	if (const FOptionalProperty* OptionalProp = CastField<FOptionalProperty>(InProperty))
	{
		ValueDef = MakeShared<FPropertyDef>(OptionalProp->GetValueProperty());
	}
}

bool CalculatePropertyDef(PyTypeObject* InPyType, FPropertyDef& OutPropertyDef)
{
	// It is a common error for a user to pass the container type directly
	// rather than an instance of it that defines the sub-types
	// eg) To pass "unreal.Map" rather than "unreal.Map(int, str)"
	// This tests for that case and emits a suitable error
	{
		if (PyType_IsSubtype(InPyType, &PyWrapperArrayType))
		{
			SetPythonError(PyExc_TypeError, InPyType, TEXT("Cannot create a property definition from 'Array' directly! It must be an instance specifying the element type, eg) 'Array(int)'."));
			return false;
		}

		if (PyType_IsSubtype(InPyType, &PyWrapperSetType))
		{
			SetPythonError(PyExc_TypeError, InPyType, TEXT("Cannot create a property definition from 'Set' directly! It must be an instance specifying the element type, eg) 'Set(int)'."));
			return false;
		}

		if (PyType_IsSubtype(InPyType, &PyWrapperMapType))
		{
			SetPythonError(PyExc_TypeError, InPyType, TEXT("Cannot create a property definition from 'Map' directly! It must be an instance specifying the key and value types, eg) 'Map(int, str)'."));
			return false;
		}
	}

	if (PyType_IsSubtype(InPyType, &PyWrapperObjectType))
	{
		OutPropertyDef.PropertyClass = FObjectProperty::StaticClass();
		OutPropertyDef.PropertySubType = (UObject*)FPyWrapperObjectMetaData::GetClass(InPyType);
		return true;
	}

	if (PyType_IsSubtype(InPyType, &PyWrapperStructType))
	{
		OutPropertyDef.PropertyClass = FStructProperty::StaticClass();
		OutPropertyDef.PropertySubType = (UObject*)FPyWrapperStructMetaData::GetStruct(InPyType);
		return true;
	}

	if (PyType_IsSubtype(InPyType, &PyWrapperEnumType))
	{
		UEnum* EnumType = FPyWrapperEnumMetaData::GetEnum(InPyType);
		if (EnumType && EnumType->GetCppForm() == UEnum::ECppForm::EnumClass)
		{
			OutPropertyDef.PropertyClass = FEnumProperty::StaticClass();
		}
		else
		{
			OutPropertyDef.PropertyClass = FByteProperty::StaticClass();
		}
		OutPropertyDef.PropertySubType = (UObject*)EnumType;
		return true;
	}

	if (PyType_IsSubtype(InPyType, &PyWrapperDelegateType))
	{
		OutPropertyDef.PropertyClass = FDelegateProperty::StaticClass();
		OutPropertyDef.PropertySubType = ConstCast(FPyWrapperDelegateMetaData::GetDelegateSignature(InPyType).Func);
		return true;
	}

	if (PyType_IsSubtype(InPyType, &PyWrapperMulticastDelegateType))
	{
		OutPropertyDef.PropertyClass = FMulticastDelegateProperty::StaticClass();
		OutPropertyDef.PropertySubType = ConstCast(FPyWrapperMulticastDelegateMetaData::GetDelegateSignature(InPyType).Func);
		return true;
	}

	if (PyType_IsSubtype(InPyType, &PyWrapperNameType))
	{
		OutPropertyDef.PropertyClass = FNameProperty::StaticClass();
		return true;
	}

	if (PyType_IsSubtype(InPyType, &PyWrapperTextType))
	{
		OutPropertyDef.PropertyClass = FTextProperty::StaticClass();
		return true;
	}

	if (PyType_IsSubtype(InPyType, &PyWrapperFieldPathType))
	{
		OutPropertyDef.PropertyClass = FFieldPathProperty::StaticClass();
		return true;
	}

	if (PyType_IsSubtype(InPyType, &PyUnicode_Type))
	{
		OutPropertyDef.PropertyClass = FStrProperty::StaticClass();
		return true;
	}

	if (PyType_IsSubtype(InPyType, &PyBool_Type))
	{
		OutPropertyDef.PropertyClass = FBoolProperty::StaticClass();
		return true;
	}

	if (PyType_IsSubtype(InPyType, &PyLong_Type))
	{
		OutPropertyDef.PropertyClass = FIntProperty::StaticClass();
		return true;
	}

	if (PyType_IsSubtype(InPyType, &PyFloat_Type))
	{
		OutPropertyDef.PropertyClass = FFloatProperty::StaticClass();
		return true;
	}

	return false;
}

bool CalculatePropertyDef(PyObject* InPyObj, FPropertyDef& OutPropertyDef)
{
	if (!InPyObj)
	{
		return false;
	}

	// unreal.uproperty(Type, meta=...) carries meta-data alongside its wrapped type, including
	// when it's the non-None side of an Optional (T, None) tuple below. Resolve through to the
	// wrapped type here so callers don't have to choose between meta-data and Optional.
	//
	// The wrapped type must be concrete, not another def: PropType is null until __init__ runs
	// (see FPyFPropertyDef::New), and allowing it to reference a def (including itself, via a
	// second __init__ call from Python) would let a def cycle recurse forever.
	if (PyObject_TypeCheck(InPyObj, &PyFPropertyDefType))
	{
		PyObject* PropType = ((FPyFPropertyDef*)InPyObj)->PropType;
		if (!PropType || PyObject_TypeCheck(PropType, &PyFPropertyDefType))
		{
			return false;
		}
		return CalculatePropertyDef(PropType, OutPropertyDef);
	}

	if (PyObject_TypeCheck(InPyObj, &PyWrapperArrayType))
	{
		FPyWrapperArray* PyArray = (FPyWrapperArray*)InPyObj;
		OutPropertyDef.PropertyClass = PyArray->ArrayProp->GetClass();
		OutPropertyDef.ValueDef = MakeShared<FPropertyDef>(PyArray->ArrayProp->Inner);
		return true;
	}

	if (PyObject_TypeCheck(InPyObj, &PyWrapperSetType))
	{
		FPyWrapperSet* PySet = (FPyWrapperSet*)InPyObj;
		OutPropertyDef.PropertyClass = PySet->SetProp->GetClass();
		OutPropertyDef.ValueDef = MakeShared<FPropertyDef>(PySet->SetProp->ElementProp);
		return true;
	}

	if (PyObject_TypeCheck(InPyObj, &PyWrapperMapType))
	{
		FPyWrapperMap* PyMap = (FPyWrapperMap*)InPyObj;
		OutPropertyDef.PropertyClass = PyMap->MapProp->GetClass();
		OutPropertyDef.KeyDef = MakeShared<FPropertyDef>(PyMap->MapProp->KeyProp);
		OutPropertyDef.ValueDef = MakeShared<FPropertyDef>(PyMap->MapProp->ValueProp);
		return true;
	}

	if (PyObject* PyValueObj = nullptr;
		IsOptionalPropertyDef(InPyObj, &PyValueObj))
	{
		FPropertyDef ValuePropertyDef;
		if (CalculatePropertyDef(PyValueObj, ValuePropertyDef))
		{
			OutPropertyDef.PropertyClass = FOptionalProperty::StaticClass();
			OutPropertyDef.ValueDef = MakeShared<FPropertyDef>(MoveTemp(ValuePropertyDef));
			return true;
		}
	}

	return CalculatePropertyDef(PyType_Check(InPyObj) ? (PyTypeObject*)InPyObj : Py_TYPE(InPyObj), OutPropertyDef);
}

bool IsOptionalPropertyDef(PyObject* InPyObj, PyObject** OutPyValueObj)
{
	if (OutPyValueObj)
	{
		*OutPyValueObj = nullptr;
	}

	// A tuple of two values, where one is None, is considered an optional property
	if (PyTuple_Check(InPyObj) && PyTuple_GET_SIZE(InPyObj) == 2)
	{
		PyObject* PyValueObj = nullptr;
		int32 NoneCount = 0;

		if (PyObject* PotentialPyValueObj = PyTuple_GET_ITEM(InPyObj, 0);
			PotentialPyValueObj != Py_None)
		{
			PyValueObj = PotentialPyValueObj;
		}
		else
		{
			++NoneCount;
		}

		if (PyObject* PotentialPyValueObj = PyTuple_GET_ITEM(InPyObj, 1);
			PotentialPyValueObj != Py_None)
		{
			PyValueObj = PotentialPyValueObj;
		}
		else
		{
			++NoneCount;
		}

		if (PyValueObj && NoneCount == 1)
		{
			if (OutPyValueObj)
			{
				*OutPyValueObj = PyValueObj;
			}
			return true;
		}
	}

	return false;
}

FProperty* CreateProperty(const FPropertyDef& InPropertyDef, const int32 InArrayDim, FFieldVariant InOuter, const FName InName)
{
	check(InArrayDim > 0);
	FProperty* Prop = CastFieldChecked<FProperty>(InPropertyDef.PropertyClass->Construct(InOuter, InName));
	if (Prop)
	{
		Prop->ArrayDim = InArrayDim;

		if (FObjectPropertyBase* ObjectProp = CastField<FObjectPropertyBase>(Prop))
		{
			UClass* ClassType = CastChecked<UClass>(InPropertyDef.PropertySubType);
			ObjectProp->SetPropertyClass(ClassType);
		}

		if (FClassProperty* ClassProp = CastField<FClassProperty>(Prop))
		{
			UClass* ClassType = CastChecked<UClass>(InPropertyDef.PropertySubType);
			ClassProp->SetPropertyClass(UClass::StaticClass());
			ClassProp->SetMetaClass(ClassType);
		}

		if (FSoftClassProperty* ClassProp = CastField<FSoftClassProperty>(Prop))
		{
			UClass* ClassType = CastChecked<UClass>(InPropertyDef.PropertySubType);
			ClassProp->SetPropertyClass(UClass::StaticClass());
			ClassProp->SetMetaClass(ClassType);
		}

		if (FStructProperty* StructProp = CastField<FStructProperty>(Prop))
		{
			UScriptStruct* StructType = CastChecked<UScriptStruct>(InPropertyDef.PropertySubType);
			StructProp->Struct = StructType;
		}

		if (FEnumProperty* EnumProp = CastField<FEnumProperty>(Prop))
		{
			UEnum* EnumType = CastChecked<UEnum>(InPropertyDef.PropertySubType);
			EnumProp->SetEnum(EnumType);
			EnumProp->AddCppProperty(new FByteProperty(EnumProp, TEXT("UnderlyingType")));
		}

		if (FDelegateProperty* DelegateProp = CastField<FDelegateProperty>(Prop))
		{
			UFunction* DelegateSignature = CastChecked<UFunction>(InPropertyDef.PropertySubType);
			DelegateProp->SignatureFunction = DelegateSignature;
		}

		if (FMulticastDelegateProperty* DelegateProp = CastField<FMulticastDelegateProperty>(Prop))
		{
			UFunction* DelegateSignature = CastChecked<UFunction>(InPropertyDef.PropertySubType);
			DelegateProp->SignatureFunction = DelegateSignature;
		}

		if (FByteProperty * ByteProp = CastField<FByteProperty>(Prop))
		{
			UEnum* EnumType = Cast<UEnum>(InPropertyDef.PropertySubType); // Not CastChecked as this may be an actual number rather than an enum
			ByteProp->Enum = EnumType;
		}

		if (FBoolProperty* BoolProp = CastField<FBoolProperty>(Prop))
		{
			BoolProp->SetBoolSize(sizeof(bool), true);
		}

		if (FArrayProperty* ArrayProp = CastField<FArrayProperty>(Prop))
		{
			ArrayProp->Inner = CreateProperty(*InPropertyDef.ValueDef, 1, ArrayProp);
		}

		if (FSetProperty* SetProp = CastField<FSetProperty>(Prop))
		{
			SetProp->ElementProp = CreateProperty(*InPropertyDef.ValueDef, 1, SetProp);
		}

		if (FMapProperty* MapProp = CastField<FMapProperty>(Prop))
		{
			MapProp->KeyProp = CreateProperty(*InPropertyDef.KeyDef, 1, MapProp);
			MapProp->ValueProp = CreateProperty(*InPropertyDef.ValueDef, 1, MapProp);
		}

		if (FOptionalProperty* OptionalProp = CastField<FOptionalProperty>(Prop))
		{
			OptionalProp->SetValueProperty(CreateProperty(*InPropertyDef.ValueDef, 1, OptionalProp));
		}

		// Need to manually call Link to fix-up some data (such as the C++ property flags) that are only set during Link
		{
			FArchive Ar;
			Prop->LinkWithoutChangingOffset(Ar);
		}
	}

	return Prop;
}

FProperty* CreateProperty(PyTypeObject* InPyType, const int32 InArrayDim, FFieldVariant InOuter, const FName InName)
{
	FPropertyDef PropertyDef;
	return CalculatePropertyDef(InPyType, PropertyDef) ? CreateProperty(PropertyDef, InArrayDim, InOuter, InName) : nullptr;
}

FProperty* CreateProperty(PyObject* InPyObj, const int32 InArrayDim, FFieldVariant InOuter, const FName InName)
{
	FPropertyDef PropertyDef;
	return CalculatePropertyDef(InPyObj, PropertyDef) ? CreateProperty(PropertyDef, InArrayDim, InOuter, InName) : nullptr;
}

bool IsInputParameter(const FProperty* InParam)
{
	const bool bIsParam = InParam->HasAnyPropertyFlags(CPF_Parm);
	const bool bIsReturnParam = InParam->HasAnyPropertyFlags(CPF_ReturnParm);
	const bool bIsReferenceParam = InParam->HasAnyPropertyFlags(CPF_ReferenceParm);
	const bool bIsOutParam = InParam->HasAnyPropertyFlags(CPF_OutParm) && !InParam->HasAnyPropertyFlags(CPF_ConstParm);
	return bIsParam && !bIsReturnParam && (!bIsOutParam || bIsReferenceParam);
}

bool IsOutputParameter(const FProperty* InParam)
{
	const bool bIsParam = InParam->HasAnyPropertyFlags(CPF_Parm);
	const bool bIsReturnParam = InParam->HasAnyPropertyFlags(CPF_ReturnParm);
	const bool bIsOutParam = InParam->HasAnyPropertyFlags(CPF_OutParm) && !InParam->HasAnyPropertyFlags(CPF_ConstParm);
	return bIsParam && !bIsReturnParam && bIsOutParam;
}

void ImportDefaultValue(const FProperty* InProp, void* InPropValue, const FString& InDefaultValue)
{
	PropertyAccessUtil::ImportDefaultPropertyValue(InProp, InPropValue, InDefaultValue);
}

bool InvokeFunctionCall(UObject* InObj, const UFunction* InFunc, void* InBaseParamsAddr, const TCHAR* InErrorCtxt)
{
	// FEditorScriptExecutionGuard isn't thread-safe and most function calls might also not be thread-safe.
	// Python editor code that creates threads and interact with the Unreal API will always hit this case
	// Instead of crashing, raise a Python Exception to alert the user
	if (!IsInGameThread())
	{
		FPyScopedGIL GIL;
		SetPythonError(PyExc_RuntimeError, InErrorCtxt, TEXT("Attempted to access Unreal API from outside the main game thread."));
		return false;
	}

	// A method stored before its object's class was reparented must not run on an object that no longer has it
	const UClass* FuncOwnerClass = InFunc->GetOwnerClass();
	if (FuncOwnerClass && !InObj->IsA(FuncOwnerClass) &&
		!(FuncOwnerClass->HasAnyClassFlags(CLASS_Interface) && InObj->GetClass()->ImplementsInterface(FuncOwnerClass)))
	{
		FPyScopedGIL GIL;
		SetPythonError(PyExc_RuntimeError, InErrorCtxt, *FString::Printf(TEXT("Function '%s' was invalidated by its object no longer being a '%s'. You must refresh this reference from its original source before using it"), *InFunc->GetName(), *FuncOwnerClass->GetName()));
		return false;
	}

#if UE59_COMPAT
	// UE59 (5.9-first, UE-401296): without an editor (an uncooked -game run), functions of editor-only modules
	// dereference GEditor and crash; raise a Python error naming the function instead.
	if (!GIsEditor && InFunc->GetOutermost()->HasAnyPackageFlags(PKG_EditorOnly))
	{
		FPyScopedGIL GIL;
		SetPythonError(PyExc_RuntimeError, InErrorCtxt, *FString::Printf(TEXT("'%s.%s' is editor-only and cannot run without the editor (this is a -game run)"),
			*GetNameSafe(FuncOwnerClass), *InFunc->GetName()));
		return false;
	}
#endif

	// Script errors are recorded during the call and raised only once it returns, so Python that the
	// call re-enters doesn't see a pending error. A call to RaiseScriptError itself gets no scope, so
	// any outer capture stays active.
	TOptional<UE::Python::Private::FScriptExceptionScope> ScriptExceptionScope;
	if (InFunc != UE::Python::Private::GetRaiseScriptErrorFunction())
	{
		ScriptExceptionScope.Emplace(UE::Python::Private::FScriptExceptionScope::EMode::Capture);
	}

	// Call an interface event through the object's own function of that name, as Execute_ does. Running the
	// interface's function directly would run its C++ thunk on an object that only implements it in script.
	const UFunction* FuncToCall = InFunc;
	if (FuncOwnerClass && FuncOwnerClass->HasAnyClassFlags(CLASS_Interface))
	{
		if (const UFunction* ObjectFunc = InObj->FindFunction(InFunc->GetFName()))
		{
			FuncToCall = ObjectFunc;
		}
	}

	FEditorScriptExecutionGuard ScriptGuard(EEditorScriptExecutionGuardCallspacePolicy::AllowNetCallspace);
	Py_BEGIN_ALLOW_THREADS
	InObj->ProcessEvent((UFunction*)FuncToCall, InBaseParamsAddr);
	Py_END_ALLOW_THREADS

	return !ScriptExceptionScope.IsSet() || ScriptExceptionScope->RaiseCaptured(InErrorCtxt);
}

bool InspectFunctionArgs(PyObject* InFunc, TArray<FString>& OutArgNames, TArray<FPyObjectPtr>* OutArgDefaults)
{
	if (!PyFunction_Check(InFunc) && !PyMethod_Check(InFunc))
	{
		return false;
	}

	FPyObjectPtr PyInspectModule = FPyObjectPtr::StealReference(PyImport_ImportModule("inspect"));
	if (PyInspectModule)
	{
		PyObject* PyInspectDict = PyModule_GetDict(PyInspectModule);
		PyObject* PyGetArgSpecFunc = PyDict_GetItemString(PyInspectDict, "getfullargspec");
		if (PyGetArgSpecFunc)
		{
			FPyObjectPtr PyGetArgSpecResult = FPyObjectPtr::StealReference(PyObject_CallFunctionObjArgs(PyGetArgSpecFunc, InFunc, nullptr));
			if (PyGetArgSpecResult)
			{
				PyObject* PyFuncArgNames = PyTuple_GetItem(PyGetArgSpecResult, 0);
				const int32 NumArgNames = (PyFuncArgNames && PyFuncArgNames != Py_None) ? PySequence_Size(PyFuncArgNames) : 0;

				PyObject* PyFuncArgDefaults = PyTuple_GetItem(PyGetArgSpecResult, 3);
				const int32 NumArgDefaults = (PyFuncArgDefaults && PyFuncArgDefaults != Py_None) ? PySequence_Size(PyFuncArgDefaults) : 0;

				OutArgNames.Reset(NumArgNames);
				if (OutArgDefaults)
				{
					OutArgDefaults->Reset(NumArgNames);
				}

				// Get the names
				for (int32 ArgNameIndex = 0; ArgNameIndex < NumArgNames; ++ArgNameIndex)
				{
					FPyObjectPtr PyArgName = FPyObjectPtr::StealReference(PySequence_GetItem(PyFuncArgNames, ArgNameIndex));
					OutArgNames.Emplace(PyObjectToUEString(PyArgName));
				}

				// Get the defaults (padding the start of the array with empty strings)
				if (OutArgDefaults)
				{
					OutArgDefaults->AddDefaulted(NumArgNames - NumArgDefaults);
					for (int32 ArgDefaultIndex = 0; ArgDefaultIndex < NumArgDefaults; ++ArgDefaultIndex)
					{
						OutArgDefaults->Emplace(FPyObjectPtr::StealReference(PySequence_GetItem(PyFuncArgDefaults, ArgDefaultIndex)));
					}
				}

				check(!OutArgDefaults || OutArgNames.Num() == OutArgDefaults->Num());
				return true;
			}
		}
	}

	return false;
}

int ValidateContainerTypeParam(PyObject* InPyObj, FPropertyDef& OutPropDef, const char* InPythonArgName, const TCHAR* InErrorCtxt)
{
	if (PyObject_TypeCheck(InPyObj, &PyWrapperArrayType) ||
		PyObject_TypeCheck(InPyObj, &PyWrapperSetType) ||
		PyObject_TypeCheck(InPyObj, &PyWrapperMapType)
		)
	{
		SetPythonError(PyExc_TypeError, InErrorCtxt, *FString::Printf(TEXT("'%s' (%s) cannot be a container element type (directly nested containers are not supported - consider using an intermediary struct instead)"), UTF8_TO_TCHAR(InPythonArgName), *GetFriendlyTypename(InPyObj)));
		return -1;
	}

	if (PyType_Check(InPyObj) != 1)
	{
		SetPythonError(PyExc_TypeError, InErrorCtxt, *FString::Printf(TEXT("'%s' (%s) must be a type"), UTF8_TO_TCHAR(InPythonArgName), *GetFriendlyTypename(InPyObj)));
		return -1;
	}

	if (!CalculatePropertyDef((PyTypeObject*)InPyObj, OutPropDef))
	{
		SetPythonError(PyExc_TypeError, InErrorCtxt, *FString::Printf(TEXT("Failed to convert '%s' (%s) to a 'Property' class"), UTF8_TO_TCHAR(InPythonArgName), *GetFriendlyTypename(InPyObj)));
		return -1;
	}

	if (OutPropDef.KeyDef.IsValid() || OutPropDef.ValueDef.IsValid())
	{
		SetPythonError(PyExc_TypeError, InErrorCtxt, *FString::Printf(TEXT("'%s' (%s) cannot be a container element type"), UTF8_TO_TCHAR(InPythonArgName), *GetFriendlyTypename(InPyObj)));
		return -1;
	}

	if (OutPropDef.PropertyClass->HasAnyClassFlags(CLASS_Abstract))
	{
		SetPythonError(PyExc_TypeError, InErrorCtxt, *FString::Printf(TEXT("'%s' (%s) converted to '%s' which is an abstract 'Property' class"), UTF8_TO_TCHAR(InPythonArgName), *GetFriendlyTypename(InPyObj), *OutPropDef.PropertyClass->GetName()));
		return -1;
	}

	return 0;
}

int ValidateContainerLenParam(PyObject* InPyObj, int32 &OutLen, const char* InPythonArgName, const TCHAR* InErrorCtxt)
{
	const FPyConversionResult ConversionResult = PyConversion::Nativize(InPyObj, OutLen);
	if (!ConversionResult)
	{
		// An out-of-range length has already raised OverflowError
		if (!ConversionResult.IsOutOfRange())
		{
			SetPythonError(PyExc_TypeError, InErrorCtxt, *FString::Printf(TEXT("Failed to convert '%s' (%s) to 'int32'"), UTF8_TO_TCHAR(InPythonArgName), *GetFriendlyTypename(InPyObj)));
		}
		return -1;
	}

	if (OutLen < 0)
	{
		SetPythonError(PyExc_Exception, InErrorCtxt, *FString::Printf(TEXT("'%s' must be positive"), UTF8_TO_TCHAR(InPythonArgName)));
		return -1;
	}

	return 0;
}

int ValidateContainerLen(const int64 InLen, const TCHAR* InErrorCtxt)
{
	if (InLen < 0 || InLen > MAX_int32)
	{
		SetPythonError(PyExc_OverflowError, InErrorCtxt, *FString::Printf(TEXT("Length %lld is out-of-range for an Unreal container, which is int32 sized"), (long long)InLen));
		return -1;
	}

	return 0;
}

int ValidateContainerIndexParam(const Py_ssize_t InIndex, const Py_ssize_t InLen, const FProperty* InProp, const TCHAR* InErrorCtxt)
{
	if (InIndex < 0 || InIndex >= InLen)
	{
		SetPythonError(PyExc_IndexError, InErrorCtxt, *FString::Printf(TEXT("Index %zd is out-of-bounds (len: %zd) for property '%s' (%s)"), InIndex, InLen, *InProp->GetName(), *InProp->GetClass()->GetName()));
		return -1;
	}

	return 0;
}

Py_ssize_t ResolveContainerIndexParam(const Py_ssize_t InIndex, const Py_ssize_t InLen)
{
	return InIndex < 0 ? InIndex + InLen : InIndex;
}

int FillContainerBufferView(PyObject* InExporter, const FProperty* InElementProp, void* InData, const int32 InElementCount, const bool bInReadOnly, Py_buffer* OutView, const int InFlags)
{
	OutView->obj = nullptr;

	UE::Python::Private::FBufferElementLayout Layout;
	if (!UE::Python::Private::GetBufferElementLayout(InElementProp, Layout))
	{
		SetPythonError(PyExc_BufferError, InExporter, *FString::Printf(TEXT("Element property '%s' (%s) is not numeric, or a struct of numeric items, so cannot provide a buffer view"), *InElementProp->GetName(), *InElementProp->GetClass()->GetName()));
		return -1;
	}

	const int32 NumDims = Layout.ItemsPerElement > 1 ? 2 : 1;

	// Rows of struct items are only Fortran-contiguous when there are fewer than two of them
	if ((InFlags & PyBUF_F_CONTIGUOUS) == PyBUF_F_CONTIGUOUS && Layout.ItemsPerElement > 1 && InElementCount > 1)
	{
		SetPythonError(PyExc_BufferError, InExporter, TEXT("Can only provide a C-contiguous buffer view"));
		return -1;
	}

	// Shape followed by strides, freed by ReleaseContainerBufferView
	Py_ssize_t* ShapeAndStrides = (Py_ssize_t*)FMemory::Malloc(2 * NumDims * sizeof(Py_ssize_t));
	Py_ssize_t* Shape = ShapeAndStrides;
	Py_ssize_t* Strides = ShapeAndStrides + NumDims;
	Shape[0] = InElementCount;
	Strides[NumDims - 1] = Layout.ItemSize;
	if (NumDims == 2)
	{
		Shape[1] = Layout.ItemsPerElement;
		Strides[0] = Layout.ItemsPerElement * Layout.ItemSize;
	}

	// Point empty views at valid memory, as an empty container may have no allocation
	static uint64 EmptyBufferData = 0;

	Py_INCREF(InExporter);
	OutView->obj = InExporter;
	OutView->buf = InElementCount > 0 ? InData : (void*)&EmptyBufferData;
	OutView->len = InElementCount * Layout.ItemsPerElement * Layout.ItemSize;
	OutView->readonly = bInReadOnly ? 1 : 0;
	OutView->itemsize = Layout.ItemSize;
	OutView->format = (InFlags & PyBUF_FORMAT) ? const_cast<char*>(Layout.Format) : nullptr;
	OutView->ndim = (InFlags & PyBUF_ND) ? NumDims : 1;
	OutView->shape = (InFlags & PyBUF_ND) ? Shape : nullptr;
	OutView->strides = ((InFlags & PyBUF_STRIDES) == PyBUF_STRIDES) ? Strides : nullptr;
	OutView->suboffsets = nullptr;
	OutView->internal = ShapeAndStrides;
	return 0;
}

void ReleaseContainerBufferView(Py_buffer* InView)
{
	FMemory::Free(InView->internal);
}

int CopyMatchingBufferToContainer(PyObject* InPyObject, const FPropertyDef& InElementDef, TFunctionRef<bool(int32 InElementCount, TConstArrayView64<uint8> InElementData)> InCopyToContainer, const TCHAR* InErrorCtxt)
{
	if (!PyObject_CheckBuffer(InPyObject))
	{
		return 0;
	}

	// Only copy an unreal type's buffer if it's a known container with the same element type. Structs with the same layout aren't interchangeable (eg, FRotator and FVector).
	if (PyObject_TypeCheck(InPyObject, &PyWrapperBaseType))
	{
		const FProperty* SourceElementProp = nullptr;
		if (PyObject_TypeCheck(InPyObject, &PyWrapperArrayType))
		{
			const FArrayProperty* SourceArrayProp = ((FPyWrapperArray*)InPyObject)->ArrayProp;
			SourceElementProp = SourceArrayProp ? SourceArrayProp->Inner : nullptr;
		}
		else if (PyObject_TypeCheck(InPyObject, &PyWrapperFixedArrayType))
		{
			SourceElementProp = ((FPyWrapperFixedArray*)InPyObject)->ArrayProp;
		}

		if (!SourceElementProp || FPropertyDef(SourceElementProp) != InElementDef)
		{
			return 0;
		}
	}

	FPropOnScope ElementProp = FPropOnScope::OwnedReference(CreateProperty(InElementDef));
	UE::Python::Private::FBufferElementLayout Layout;
	if (!ElementProp || !UE::Python::Private::GetBufferElementLayout(ElementProp, Layout))
	{
		return 0;
	}

	Py_buffer View;
	if (PyObject_GetBuffer(InPyObject, &View, PyBUF_RECORDS_RO) != 0)
	{
		return ClearFailedCastError() ? 0 : -1;
	}
	ON_SCOPE_EXIT
	{
		PyBuffer_Release(&View);
	};

	const bool bShapeMatches = Layout.ItemsPerElement == 1 ? View.ndim == 1 : (View.ndim == 2 && View.shape[1] == Layout.ItemsPerElement);
	UE::Python::Private::ENumericBufferKind SourceKind = UE::Python::Private::ENumericBufferKind::Signed;
	UE::Python::Private::ENumericBufferKind ElementKind = UE::Python::Private::ENumericBufferKind::Signed;
	Py_ssize_t SourceSize = 0;
	Py_ssize_t ElementSize = 0;
	if (!bShapeMatches
		|| !UE::Python::Private::ParseNumericBufferFormat(View.format, SourceKind, SourceSize)
		|| !UE::Python::Private::ParseNumericBufferFormat(Layout.Format, ElementKind, ElementSize)
		|| SourceKind != ElementKind || SourceSize != ElementSize || View.itemsize != ElementSize
		|| !PyBuffer_IsContiguous(&View, 'C'))
	{
		return 0;
	}

	const Py_ssize_t ElementCount = View.shape[0];
	if (ValidateContainerLen(ElementCount, InErrorCtxt) != 0)
	{
		return -1;
	}

	if (View.len != ElementCount * Layout.ItemsPerElement * Layout.ItemSize)
	{
		return 0;
	}

	return InCopyToContainer((int32)ElementCount, TConstArrayView64<uint8>((const uint8*)View.buf, View.len)) ? 1 : -1;
}

UObject* NewObject(UClass* InObjClass, UObject* InObjectOuter, const FName InObjectName, UClass* InBaseClass, const TCHAR* InErrorCtxt)
{
	if (InObjClass)
	{
		if (InObjClass->IsChildOf<UBlueprintFunctionLibrary>())
		{
			// Starting with UE 5.5, generates a warning/deprecation message.
			SetPythonWarning(PyExc_DeprecationWarning, InErrorCtxt, *FString::Printf(TEXT("Creating an instance of a BlueprintFunctionLibrary has been deprecated since UE 5.5 and will be removed in the future. Call its classmethods directly on the class, eg, 'unreal.%s.foo()'."), *PyGenUtil::GetClassPythonName(InObjClass)));

			// For UE 5.7 or later, generate an hard error.
			//SetPythonError(PyExc_Exception, InErrorCtxt, *FString::Printf(TEXT("Cannot create an instance of a BlueprintFunctionLibrary. Call its classmethods directly on the class, eg, 'unreal.%s.foo()'."), *PyGenUtil::GetClassPythonName(InObjClass)));
			//return nullptr;
		}
		else if (InObjClass->IsChildOf<UEngineSubsystem>())
		{
			// Starting with UE 5.2, generates a warning/deprecation message.
			SetPythonWarning(PyExc_DeprecationWarning, InErrorCtxt, *FString::Printf(TEXT("Creating an instance of an Engine subsystem has been deprecated since UE 5.2 and will be removed in the future. Use 'unreal.get_engine_subsystem(unreal.%s)' to get the subsystem instance."), *PyGenUtil::GetClassPythonName(InObjClass)));

			// For UE 5.3 or later, generate an hard error.
			//SetPythonError(PyExc_Exception, InErrorCtxt, *FString::Printf(TEXT("Cannot create an instance of an Engine subsystem. Use 'unreal.get_engine_subsystem(unreal.%s)' to get the subsystem instance."), *PyGenUtil::GetClassPythonName(InObjClass)));
			//return nullptr;
		}
#if WITH_EDITOR
		else if (InObjClass->IsChildOf<UEditorSubsystem>())
		{
			// Starting with UE 5.2, generates a warning/deprecation message.
			SetPythonWarning(PyExc_DeprecationWarning, InErrorCtxt, *FString::Printf(TEXT("Creating an instance of an Editor subsystem has been deprecated since UE 5.2 and will be removed in the future. Use 'unreal.get_editor_subsystem(unreal.%s)' to get the subsystem instance."), *PyGenUtil::GetClassPythonName(InObjClass)));

			// For UE 5.3 or later, generate an hard error.
			//SetPythonError(PyExc_Exception, InErrorCtxt, *FString::Printf(TEXT("Cannot create an instance of an Editor subsystem. Use 'unreal.get_editor_subsystem(unreal.%s)' to get the subsystem instance."), *PyGenUtil::GetClassPythonName(InObjClass)));
			//return nullptr;
		}
#endif

		if (InObjClass == UPackage::StaticClass())
		{
			if (InObjectName.IsNone())
			{
				SetPythonError(PyExc_Exception, InErrorCtxt, TEXT("Name cannot be 'None' when creating a 'Package'"));
				return nullptr;
			}
		}
		else if (!InObjectOuter)
		{
			SetPythonError(PyExc_Exception, InErrorCtxt, *FString::Printf(TEXT("Outer cannot be null when creating a '%s'"), *InObjClass->GetName()));
			return nullptr;
		}

		if (InObjectOuter && !InObjectOuter->IsA(InObjClass->ClassWithin))
		{
			SetPythonError(PyExc_TypeError, InErrorCtxt, *FString::Printf(TEXT("Outer '%s' was of type '%s' but must be of type '%s'"), *InObjectOuter->GetPathName(), *InObjectOuter->GetClass()->GetName(), *InObjClass->ClassWithin->GetName()));
			return nullptr;
		}

		if (InBaseClass && !InObjClass->IsChildOf(InBaseClass))
		{
			SetPythonError(PyExc_TypeError, InErrorCtxt, *FString::Printf(TEXT("Class was of type '%s' but must be of type '%s'"), *InObjClass->GetName(), *InBaseClass->GetName()));
			return nullptr;
		}

		if (InObjClass->HasAnyClassFlags(CLASS_Abstract))
		{
			SetPythonError(PyExc_Exception, InErrorCtxt, *FString::Printf(TEXT("Class '%s' is abstract"), *InObjClass->GetName()));
			return nullptr;
		}

		UObject* ObjectInstance = ::NewObject<UObject>(InObjectOuter, InObjClass, InObjectName, RF_Transactional);
		if (!ObjectInstance)
		{
			SetPythonError(PyExc_Exception, InErrorCtxt, TEXT("NewObject returned a null instance"));
			return nullptr;
		}

		return ObjectInstance;
	}
	else
	{
		SetPythonError(PyExc_Exception, InErrorCtxt, TEXT("Class is null"));
		return nullptr;
	}
}

UObject* GetOwnerObject(PyObject* InPyObj)
{
	FPyWrapperOwnerContext OwnerContext = FPyWrapperOwnerContext(InPyObj);
	while (OwnerContext.HasOwner())
	{
		PyObject* PyObj = OwnerContext.GetOwnerObject();

		if (PyObject_TypeCheck(PyObj, &PyWrapperObjectType))
		{
			// Found an object, this is the end of the chain
			return ((FPyWrapperObject*)PyObj)->ObjectInstance;
		}

		if (PyObject_TypeCheck(PyObj, &PyWrapperStructType))
		{
			// Found a struct, recurse up the chain
			OwnerContext = ((FPyWrapperStruct*)PyObj)->OwnerContext;
			continue;
		}

		// Found a container (the owner of a copy of one of its elements), recurse up the chain
		if (PyObject_TypeCheck(PyObj, &PyWrapperArrayType))
		{
			OwnerContext = ((FPyWrapperArray*)PyObj)->OwnerContext;
			continue;
		}
		if (PyObject_TypeCheck(PyObj, &PyWrapperFixedArrayType))
		{
			OwnerContext = ((FPyWrapperFixedArray*)PyObj)->OwnerContext;
			continue;
		}
		if (PyObject_TypeCheck(PyObj, &PyWrapperSetType))
		{
			OwnerContext = ((FPyWrapperSet*)PyObj)->OwnerContext;
			continue;
		}
		if (PyObject_TypeCheck(PyObj, &PyWrapperMapType))
		{
			OwnerContext = ((FPyWrapperMap*)PyObj)->OwnerContext;
			continue;
		}

		// Unknown object type - just bail
		break;
	}

	return nullptr;
}

/** Get the owner context of the given wrapped value (a struct, container or delegate), or null if it isn't one, along with whether it's a copy (it owns its memory) and the memory it wraps */
static FPyWrapperOwnerContext* GetWrappedValueOwnerContext(PyObject* InPyObj, bool& bOutIsCopy, const void** OutValueMemory = nullptr)
{
	if (OutValueMemory)
	{
		*OutValueMemory = nullptr;
	}

	if (PyObject_TypeCheck(InPyObj, &PyWrapperStructType))
	{
		FPyWrapperStruct* PyStruct = (FPyWrapperStruct*)InPyObj;
		bOutIsCopy = PyStruct->bOwnsStructInstance;

		if (OutValueMemory)
		{
			*OutValueMemory = PyStruct->StructInstance;
		}
		return &PyStruct->OwnerContext;
	}
	if (PyObject_TypeCheck(InPyObj, &PyWrapperArrayType))
	{
		FPyWrapperArray* PyArray = (FPyWrapperArray*)InPyObj;
		bOutIsCopy = PyArray->bOwnsArrayInstance;

		if (OutValueMemory)
		{
			*OutValueMemory = PyArray->ArrayInstance;
		}
		return &PyArray->OwnerContext;
	}
	if (PyObject_TypeCheck(InPyObj, &PyWrapperFixedArrayType))
	{
		FPyWrapperFixedArray* PyFixedArray = (FPyWrapperFixedArray*)InPyObj;
		bOutIsCopy = PyFixedArray->bOwnsArrayInstance;

		if (OutValueMemory)
		{
			*OutValueMemory = PyFixedArray->ArrayInstance;
		}
		return &PyFixedArray->OwnerContext;
	}
	if (PyObject_TypeCheck(InPyObj, &PyWrapperSetType))
	{
		FPyWrapperSet* PySet = (FPyWrapperSet*)InPyObj;
		bOutIsCopy = PySet->bOwnsSetInstance;

		if (OutValueMemory)
		{
			*OutValueMemory = PySet->SetInstance;
		}
		return &PySet->OwnerContext;
	}
	if (PyObject_TypeCheck(InPyObj, &PyWrapperMapType))
	{
		FPyWrapperMap* PyMap = (FPyWrapperMap*)InPyObj;
		bOutIsCopy = PyMap->bOwnsMapInstance;

		if (OutValueMemory)
		{
			*OutValueMemory = PyMap->MapInstance;
		}
		return &PyMap->OwnerContext;
	}
	if (PyObject_TypeCheck(InPyObj, &PyWrapperDelegateType))
	{
		// Delegate copies are held in the internal instance
		FPyWrapperDelegate* PyDelegate = (FPyWrapperDelegate*)InPyObj;
		bOutIsCopy = PyDelegate->DelegateInstance == &PyDelegate->InternalDelegateInstance;

		if (OutValueMemory)
		{
			*OutValueMemory = PyDelegate->DelegateInstance;
		}
		return &PyDelegate->OwnerContext;
	}
	if (PyObject_TypeCheck(InPyObj, &PyWrapperMulticastDelegateType))
	{
		FPyWrapperMulticastDelegateBase* PyDelegate = reinterpret_cast<FPyWrapperMulticastDelegateBase*>(InPyObj);
		bOutIsCopy = FPyWrapperMulticastDelegateBase::IsOwned(PyDelegate);
		if (OutValueMemory && !bOutIsCopy)
		{
			if (PyObject_TypeCheck(InPyObj, &PyWrapperSparseMulticastDelegateType))
			{
				const FPyWrapperSparseMulticastDelegate::FSparseDelegateReference* Reference = static_cast<FPyWrapperSparseMulticastDelegate*>(PyDelegate)->Storage.TryGet<FPyWrapperSparseMulticastDelegate::FSparseDelegateReference>();
				*OutValueMemory = Reference ? Reference->Address : nullptr;
			}
			else
			{
				*OutValueMemory = static_cast<FPyWrapperMulticastDelegate*>(PyDelegate)->DelegateInstance;
			}
		}
		return &PyDelegate->OwnerContext;
	}

	bOutIsCopy = false;
	return nullptr;
}

void ResetCopyOwner(PyObject* InPyObj)
{
	bool bIsCopy = false;
	FPyWrapperOwnerContext* OwnerContext = GetWrappedValueOwnerContext(InPyObj, bIsCopy);
	if (OwnerContext && bIsCopy)
	{
		OwnerContext->Reset();
	}
}

void SetCopyOwner(PyObject* InPyObj, const FPyWrapperOwnerContext& InOwnerContext)
{
	bool bIsCopy = false;
	FPyWrapperOwnerContext* OwnerContext = GetWrappedValueOwnerContext(InPyObj, bIsCopy);
	if (OwnerContext && bIsCopy)
	{
		*OwnerContext = InOwnerContext;
	}
}

bool IsWrappedCopy(PyObject* InPyObj)
{
	bool bIsCopy = false;
	return GetWrappedValueOwnerContext(InPyObj, bIsCopy) && bIsCopy;
}

bool IsWrappedValueMemoryValid(PyObject* InPyObj)
{
	for (PyObject* PyObj = InPyObj; PyObj;)
	{
		if (PyObject_TypeCheck(PyObj, &PyWrapperObjectType))
		{
			// GC clears the instance of a wrapped object once it's destroyed
			return ((FPyWrapperObject*)PyObj)->ObjectInstance != nullptr;
		}

		bool bIsCopy = false;
		const void* ValueMemory = nullptr;
		const FPyWrapperOwnerContext* OwnerContext = GetWrappedValueOwnerContext(PyObj, bIsCopy, &ValueMemory);
		if (!OwnerContext || bIsCopy)
		{
			break;
		}

		PyObject* OwnerPyObj = OwnerContext->GetOwnerObject();
		if (OwnerPyObj && ValueMemory && PyObject_TypeCheck(OwnerPyObj, &PyWrapperObjectType))
		{
			// Reinstancing repoints the owner wrapper to the new instance, while a reference into the old instance keeps its address
			const UObject* OwnerObject = ((FPyWrapperObject*)OwnerPyObj)->ObjectInstance;
			if (!OwnerObject)
			{
				return false;
			}

			const auto IsWithin = [ValueMemory](const void* InStart, const int32 InSize)
			{
				return InStart && ValueMemory >= InStart && ValueMemory < static_cast<const uint8*>(InStart) + InSize;
			};

			if (IsWithin(OwnerObject, OwnerObject->GetClass()->GetStructureSize()))
			{
				return true;
			}

			// Sparse class data is allocated separately from the object
			UClass* OwnerClass = OwnerObject->GetClass();
			const UScriptStruct* SparseDataStruct = OwnerClass->GetSparseClassDataStruct();
			return SparseDataStruct && IsWithin(OwnerClass->GetSparseClassData(EGetSparseClassDataMethod::ReturnIfNull), SparseDataStruct->GetStructureSize());
		}
		PyObj = OwnerPyObj;
	}

	return true;
}

namespace
{

// Raise "Property 'X' for attribute 'Y' on 'Z' <Reason>".
void SetPropertyAccessError(const UStruct* InStruct, const FProperty* InProp, const char* InAttributeName, const TCHAR* InErrorCtxt, const TCHAR* InReason)
{
	SetPythonError(PyExc_Exception, InErrorCtxt, *FString::Printf(TEXT("Property '%s' for attribute '%s' on '%s' %s"), *InProp->GetName(), UTF8_TO_TCHAR(InAttributeName), *InStruct->GetName(), InReason));
}

} // namespace

bool ShouldEnforceEditorPropertyAccess()
{
#if WITH_EDITOR
	// The CVar goes first, so the Python context is only consulted when enforcing
	return UE::PropertyEditor::ShouldEnforceEditorPropertyAccess() && !PyEditor::IsLegacyPropertyAccessActive();
#else
	return false;
#endif // WITH_EDITOR
}

bool ValidateCanGetPropertyValue(const UStruct* InStruct, const FProperty* InProp, const char* InAttributeName, const TCHAR* InErrorCtxt)
{
	// Signal failure with a reason from SetPropertyAccessError.
	auto Fail = [InProp, InAttributeName, InStruct, InErrorCtxt](const TCHAR* Reason) -> bool
	{
		SetPropertyAccessError(InStruct, InProp, InAttributeName, InErrorCtxt, Reason);
		return false;
	};

	// The property flags would reject a property exposed only by Python meta-data as protected
	const bool bPythonMetaDataOnly = PyGenUtil::IsPythonMetaDataOnlyProperty(InProp);

#if WITH_EDITOR
	if (ShouldEnforceEditorPropertyAccess())
	{
		const UE::PropertyEditor::FPropertyAccessResult AccessCheck =
			UE::PropertyEditor::CheckCanGetProperty(InStruct, InProp, bPythonMetaDataOnly);
		if (!AccessCheck.IsAllowed())
		{
			using UE::PropertyEditor::EPropertyAccessDenial;
			switch (AccessCheck.Denial)
			{
			case EPropertyAccessDenial::AccessProtected:
				return Fail(TEXT("is protected and cannot be read"));
			case EPropertyAccessDenial::PermissionListFiltered:
				return Fail(TEXT("is not permitted by the active property allow-list"));
			default:
				return Fail(TEXT("cannot be read"));
			}
		}
	}
	else
#endif // WITH_EDITOR
	{
		const EPropertyAccessResultFlags AccessResult = bPythonMetaDataOnly ? EPropertyAccessResultFlags::Success : PropertyAccessUtil::CanGetPropertyValue(InProp);
		if (EnumHasAnyFlags(AccessResult, EPropertyAccessResultFlags::PermissionDenied))
		{
			if (EnumHasAnyFlags(AccessResult, EPropertyAccessResultFlags::AccessProtected))
			{
				return Fail(TEXT("is protected and cannot be read"));
			}
			return Fail(TEXT("cannot be read"));
		}
	}

	return true;
}

PyObject* GetPropertyValue(const UStruct* InStruct, const void* InStructData, const FProperty* InProp, const char *InAttributeName, PyObject* InOwnerPyObject, const TCHAR* InErrorCtxt)
{
	if (InStruct && InProp && ensureAlways(InStructData))
	{
		if (!ValidateCanGetPropertyValue(InStruct, InProp, InAttributeName, InErrorCtxt))
		{
			return nullptr;
		}

		PyObject* PyPropObj = nullptr;
		if (!PyConversion::PythonizeProperty_InContainer(InProp, InStructData, 0, PyPropObj, EPyConversionMethod::Reference, InOwnerPyObject))
		{
			SetPythonError(PyExc_TypeError, InErrorCtxt, *FString::Printf(TEXT("Failed to convert property '%s' (%s) for attribute '%s' on '%s'"), *InProp->GetName(), *InProp->GetClass()->GetName(), UTF8_TO_TCHAR(InAttributeName), *InStruct->GetName()));
			return nullptr;
		}
		return PyPropObj;
	}

	Py_RETURN_NONE;
}

int SetPropertyValue(const UStruct* InStruct, void* InStructData, PyObject* InValue, const FProperty* InProp, const char *InAttributeName, const FPropertyAccessChangeNotify* InChangeNotify, const uint64 InReadOnlyFlags, const bool InOwnerIsTemplate, const TCHAR* InErrorCtxt, const TConstArrayView<void*>& InArchetypeInstStructData, const UObject* InOwnerObject, const EPropertyWriteKind InWriteKind)
{
	if (!InValue)
	{
		SetPythonError(PyExc_TypeError, InErrorCtxt, *FString::Printf(TEXT("Cannot delete attribute '%s' from '%s'"), UTF8_TO_TCHAR(InAttributeName), (InStruct ? *InStruct->GetName() : TEXT(""))));
		return -1;
	}

	if (InStruct && InProp && ensureAlways(InStructData))
	{
		// Signal failure with a reason from SetPropertyAccessError.
		auto Fail = [InProp, InAttributeName, InStruct, InErrorCtxt](const TCHAR* Reason) -> int
		{
			SetPropertyAccessError(InStruct, InProp, InAttributeName, InErrorCtxt, Reason);
			return -1;
		};

		// Decides whether the write is allowed, and checks the references the conversion below stores.
		FWriteScope WriteScope(InStruct, InStructData, InProp, InOwnerObject, InReadOnlyFlags, InOwnerIsTemplate, InWriteKind);
		if (WriteScope.IsDenied())
		{
			return Fail(*WriteScope.GetDenial());
		}

		const FPyConversionResult ConversionResult = PyConversion::NativizeProperty_InContainer(InValue, InProp, InStructData, 0, InArchetypeInstStructData, InChangeNotify);
		if (!ConversionResult)
		{
			// A denied reference write is the cause of the failure, so report that rather than a type error
			if (WriteScope.IsDenied())
			{
				return Fail(*WriteScope.GetDenial());
			}

			// An out-of-range value has already raised OverflowError
			if (!ConversionResult.IsOutOfRange())
			{
				SetPythonError(PyExc_TypeError, InErrorCtxt, *FString::Printf(TEXT("Failed to convert type '%s' to property '%s' (%s) for attribute '%s' on '%s'"), *GetFriendlyTypename(InValue), *InProp->GetName(), *InProp->GetClass()->GetName(), UTF8_TO_TCHAR(InAttributeName), *InStruct->GetName()));
			}
			return -1;
		}
	}

	return 0;
}

bool ValidateCanSetPropertyValue(const UStruct* InStruct, void* InStructData, const FProperty* InProp, const char *InAttributeName, const uint64 InReadOnlyFlags, const bool InOwnerIsTemplate, const TCHAR* InErrorCtxt, const UObject* InOwnerObject, const EPropertyWriteKind InWriteKind)
{
	const FWriteScope WriteScope(InStruct, InStructData, InProp, InOwnerObject, InReadOnlyFlags, InOwnerIsTemplate, InWriteKind);
	if (WriteScope.IsDenied())
	{
		SetPropertyAccessError(InStruct, InProp, InAttributeName, InErrorCtxt, *WriteScope.GetDenial());
		return false;
	}

	return true;
}

const UStruct* GetObjectPropertyOwnerStruct(const UObject* InObject, const FProperty* InProp)
{
	// If the owner class isn't set then this property is from the sparse class data
	UClass* Class = InObject->GetClass();
	return InProp->GetOwnerClass() ? (const UStruct*)Class : Class->GetSparseClassDataStruct();
}

void* GetObjectPropertyContainer(UObject* InObject, const FProperty* InProp, const bool bInCreate)
{
	// If the owner class isn't set then this property is from the sparse class data
	if (InProp->GetOwnerClass())
	{
		return InObject;
	}

	UClass* Class = InObject->GetClass();
	return bInCreate ? Class->GetOrCreateSparseClassData() : const_cast<void*>(Class->GetSparseClassData(EGetSparseClassDataMethod::ReturnIfNull));
}

bool ResolveOwnerPropertyContainer(const FPyWrapperOwnerContext& InOwnerContext, const UStruct*& OutOwnerStruct, void*& OutOwnerData)
{
	OutOwnerStruct = nullptr;
	OutOwnerData = nullptr;

	PyObject* OwnerPyObj = InOwnerContext.GetOwnerObject();
	const FProperty* OwnerProp = InOwnerContext.GetOwnerProperty();
	if (!OwnerPyObj || !OwnerProp)
	{
		return false;
	}

	if (PyObject_TypeCheck(OwnerPyObj, &PyWrapperObjectType))
	{
		UObject* OwnerObjectInstance = ((FPyWrapperObject*)OwnerPyObj)->ObjectInstance;
		if (!OwnerObjectInstance)
		{
			return false;
		}

		// The sparse class data isn't created if it doesn't exist, as a property within it can't be being edited if it doesn't exist (it is created when read)
		OutOwnerStruct = GetObjectPropertyOwnerStruct(OwnerObjectInstance, OwnerProp);
		OutOwnerData = GetObjectPropertyContainer(OwnerObjectInstance, OwnerProp, /*bInCreate*/false);
	}
	else if (PyObject_TypeCheck(OwnerPyObj, &PyWrapperStructType))
	{
		FPyWrapperStruct* OwnerStruct = (FPyWrapperStruct*)OwnerPyObj;
		OutOwnerStruct = OwnerStruct->ScriptStruct;
		OutOwnerData = OwnerStruct->StructInstance;
	}

	if (!OutOwnerStruct || !OutOwnerData)
	{
		OutOwnerStruct = nullptr;
		OutOwnerData = nullptr;
		return false;
	}
	return true;
}

bool ValidateCanEditOwnerProperty(const FPyWrapperOwnerContext& InOwnerContext, const TCHAR* InErrorCtxt)
{
	const UStruct* OwnerStruct = nullptr;
	void* OwnerStructData = nullptr;
	if (!ResolveOwnerPropertyContainer(InOwnerContext, OwnerStruct, OwnerStructData))
	{
		return true;
	}

	// The template state is resolved from the object that owns the property, which for a struct is the object that owns the struct (if any), matching FPyWrapperStruct::SetPropertyValue
	const UObject* OwnerObject = GetOwnerObject(InOwnerContext.GetOwnerObject());
	const bool bOwnerIsTemplate = OwnerObject && PropertyAccessUtil::IsObjectTemplate(OwnerObject);

	const FProperty* OwnerProp = InOwnerContext.GetOwnerProperty();
	const FString OwnerPropPythonName = PyGenUtil::GetPropertyPythonName(OwnerProp);
	return ValidateCanSetPropertyValue(OwnerStruct, OwnerStructData, OwnerProp, TCHAR_TO_UTF8(*OwnerPropPythonName), PropertyAccessUtil::EditorReadOnlyFlags, bOwnerIsTemplate, InErrorCtxt, OwnerObject);
}

void GetArchetypeInstancesInheritingOwnerPropertyValue(const FPyWrapperOwnerContext& InOwnerContext, const void* InOwnerValue, TArray<void*>& OutArchetypeInstValues)
{
	OutArchetypeInstValues.Reset();

	// Only properties directly on an object are propagated, as for set_editor_property (FPyWrapperStruct::SetPropertyValue doesn't propagate)
	PyObject* OwnerPyObj = InOwnerContext.GetOwnerObject();
	const FProperty* OwnerProp = InOwnerContext.GetOwnerProperty();
	if (!OwnerPyObj || !OwnerProp || !PyObject_TypeCheck(OwnerPyObj, &PyWrapperObjectType))
	{
		return;
	}

	UObject* OwnerObjectInstance = ((FPyWrapperObject*)OwnerPyObj)->ObjectInstance;
	if (!OwnerObjectInstance || !PropertyAccessUtil::IsObjectTemplate(OwnerObjectInstance))
	{
		return;
	}

	const void* OwnerContainerData = GetObjectPropertyContainer(OwnerObjectInstance, OwnerProp, /*bInCreate*/false);

	// A value that doesn't belong to the owner (eg, sparse class data read from the archetype as the class doesn't have its own yet) must not be propagated from
	if (!OwnerContainerData || OwnerProp->ContainerPtrToValuePtr<void>(OwnerContainerData) != InOwnerValue)
	{
		return;
	}

	TArray<void*> ArchetypeInstContainers;
	PropertyAccessUtil::GetArchetypeInstancesInheritingPropertyValue_AsContainerData(OwnerProp, OwnerObjectInstance, ArchetypeInstContainers);

	OutArchetypeInstValues.Reserve(ArchetypeInstContainers.Num());
	for (void* ArchetypeInstContainer : ArchetypeInstContainers)
	{
		OutArchetypeInstValues.Add(OwnerProp->ContainerPtrToValuePtr<void>(ArchetypeInstContainer));
	}
}

/** True if the type's own dict has the given key */
static bool TypeDictHasKey(PyTypeObject* InType, const char* InKey)
{
#if PY_VERSION_HEX >= 0x030C0000
	// Since Python 3.12, static builtin types (list, dict, ...) have no tp_dict; their dict is only reachable through PyType_GetDict
	FPyObjectPtr TypeDict = FPyObjectPtr::StealReference(PyType_GetDict(InType));
	return TypeDict && PyDict_GetItemString(TypeDict, InKey);
#else
	return InType->tp_dict && PyDict_GetItemString(InType->tp_dict, InKey);
#endif
}

bool HasLength(PyObject* InObj)
{
	return HasLength(Py_TYPE(InObj));
}

bool HasLength(PyTypeObject* InType)
{
	return TypeDictHasKey(InType, "__len__");
}

bool IsMappingType(PyObject* InObj)
{
	return HasLength(InObj) && IsMappingType(Py_TYPE(InObj));
}

bool IsMappingType(PyTypeObject* InType)
{
	// We use the existing of a "keys" function here as:
	//   1) PyMapping_Check isn't accurate as sequence types use some mapping functions to enable slicing.
	//   2) PySequence_Check excludes sets as they don't provide random element access.
	// This will detect 'dict' and 'TMap' (FPyWrapperMap) as they both implement a "keys" function, which no sequence type does.
	return TypeDictHasKey(InType, "keys");
}

void FOnDiskModules::AddModules(const TCHAR* InPath)
{
	IFileManager& FileManager = IFileManager::Get();
	FileManager.IterateDirectory(InPath, [this, &FileManager](const TCHAR* FilenameOrDirectory, bool bIsDirectory)
	{
		FString FullPath = FPaths::ConvertRelativePathToFull(FilenameOrDirectory);

		bool bPassedWildcard = true;
		if (!ModuleNameWildcard.IsEmpty())
		{
			// TODO: Would be nice to use FPathsView and FStringView here, but FStringView doesn't implement MatchesWildcard (though the implementation could easily be ported)
			const FString CleanName = FPaths::GetCleanFilename(FullPath);
			bPassedWildcard = CleanName.MatchesWildcard(ModuleNameWildcard, ESearchCase::CaseSensitive);
		}

		if (bPassedWildcard)
		{
			if (bIsDirectory)
			{
				FullPath /= TEXT("__init__.py");
				if (FileManager.FileExists(*FullPath))
				{
					CachedModules.Add(MoveTemp(FullPath));
				}
			}
			else if (FPathViews::GetExtension(FullPath) == TEXT("py"))
			{
				CachedModules.Add(MoveTemp(FullPath));
			}
		}

		return true;
	});
}

void FOnDiskModules::RemoveModules(const TCHAR* InPath)
{
	for (auto It = CachedModules.CreateIterator(); It; ++It)
	{
		if (It->StartsWith(InPath))
		{
			It.RemoveCurrent();
		}
	}
}

bool FOnDiskModules::HasModule(const TCHAR* InModuleName, FString* OutResolvedFile) const
{
	const FString ModuleSingleFile = FString::Printf(TEXT("/%s.py"), InModuleName);
	const FString ModuleFolderName = FString::Printf(TEXT("/%s/__init__.py"), InModuleName);

	for (const FString& CachedModule : CachedModules)
	{
		if (CachedModule.EndsWith(ModuleSingleFile, ESearchCase::CaseSensitive) || CachedModule.EndsWith(ModuleFolderName, ESearchCase::CaseSensitive))
		{
			if (OutResolvedFile)
			{
				*OutResolvedFile = CachedModule;
			}

			return true;
		}
	}

	return false;
}

FOnDiskModules& GetOnDiskUnrealModulesCache()
{
	static FOnDiskModules OnDiskUnrealModules(TEXT("unreal_*"));
	return OnDiskUnrealModules;
}

bool IsModuleAvailableForImport(const TCHAR* InModuleName, const FOnDiskModules* InOnDiskModules, FString* OutResolvedFile)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(PyUtil::IsModuleAvailableForImport)

	// Check the sys.modules table first since it avoids hitting the filesystem
	if (PyObject* PyModulesDict = PySys_GetObject(PyCStrCast("modules")))
	{
		if (PyObject* PyModuleValue = PyDict_GetItemString(PyModulesDict, TCHAR_TO_UTF8(InModuleName)))
		{
			if (OutResolvedFile)
			{
				PyObject* PyModuleDict = PyModule_GetDict(PyModuleValue);
				if (PyObject* PyModuleFile = PyDict_GetItemString(PyModuleDict, "__file__"))
				{
					*OutResolvedFile = PyObjectToUEString(PyModuleFile);
				}
			}

			return true;
		}
	}

	// Use the on-disk modules cache, if available, to avoid hitting the filesystem
	if (InOnDiskModules)
	{
		return InOnDiskModules->HasModule(InModuleName, OutResolvedFile);
	}

	// Check the sys.path list looking for bla.py or bla/__init__.py
	if (PyObject* PyPathList = PySys_GetObject(PyCStrCast("path")))
	{
		const FString ModuleSingleFile = FString::Printf(TEXT("%s.py"), InModuleName);
		const FString ModuleFolderName = FString::Printf(TEXT("%s/__init__.py"), InModuleName);

		const Py_ssize_t PathListSize = PyList_Size(PyPathList);
		for (Py_ssize_t PathListIndex = 0; PathListIndex < PathListSize; ++PathListIndex)
		{
			PyObject* PyPathItem = PyList_GetItem(PyPathList, PathListIndex);
			if (PyPathItem)
			{
				const FString CurPath = PyObjectToUEString(PyPathItem);

				if (FPaths::FileExists(CurPath / ModuleSingleFile))
				{
					if (OutResolvedFile)
					{
						*OutResolvedFile = CurPath / ModuleSingleFile;
					}

					return true;
				}

				if (FPaths::FileExists(CurPath / ModuleFolderName))
				{
					if (OutResolvedFile)
					{
						*OutResolvedFile = CurPath / ModuleFolderName;
					}

					return true;
				}
			}
		}
	}

	return false;
}

bool IsModuleImported(const TCHAR* InModuleName, PyObject** OutPyModule)
{
	if (PyObject* PyModulesDict = PySys_GetObject(PyCStrCast("modules")))
	{
		if (PyObject* PyModuleValue = PyDict_GetItemString(PyModulesDict, TCHAR_TO_UTF8(InModuleName)))
		{
			if (OutPyModule)
			{
				*OutPyModule = PyModuleValue;
			}

			return true;
		}
	}

	return false;
}

FString GetInterpreterExecutablePath(bool* OutIsEnginePython)
{
	// Build the full Python directory (UE_PYTHON_DIR may be relative to UE engine directory for portability)
	FString PythonPath = UTF8_TO_TCHAR(UE_PYTHON_DIR);
	
	if (OutIsEnginePython)
	{
		*OutIsEnginePython = PythonPath.Contains(TEXT("{ENGINE_DIR}"), ESearchCase::CaseSensitive);
	}
	PythonPath.ReplaceInline(TEXT("{ENGINE_DIR}"), *FPaths::EngineDir(), ESearchCase::CaseSensitive);

	FPaths::NormalizeDirectoryName(PythonPath);
	FPaths::RemoveDuplicateSlashes(PythonPath);

#if PLATFORM_WINDOWS
	PythonPath /= TEXT("python.exe");
#elif PLATFORM_MAC || PLATFORM_LINUX
	PythonPath /= TEXT("bin/python3");
#else
	static_assert(false, "Python not supported on this platform!");
#endif

	PythonPath = FPaths::ConvertRelativePathToFull(PythonPath);

	return PythonPath;
}

FString GetArchString()
{
#if PLATFORM_CPU_ARM_FAMILY
	return TEXT("Arm64");
#else
	return TEXT("X64");
#endif //PLATFORM_CPU_ARM_FAMILY
}

const TArray<FString>& GetSitePackageSubdirs()
{
	// Compiled modules are built for one Python version, so a plugin can ship them per version under Lib/<major.minor>/
	// (e.g. Lib/3.13/Win64/X64/site-packages). The versioned folders come first so they win on sys.path; the unversioned
	// folders after them are the fallback for everything that isn't version-specific.
	const static FString PythonVersionDir = FString::Printf(TEXT("%d.%d"), PY_MAJOR_VERSION, PY_MINOR_VERSION);
	const static TArray<FString> CheckSitePackageDirs = {
		FPaths::Combine(TEXT("Lib"), PythonVersionDir, FPlatformMisc::GetUBTPlatform(), PyUtil::GetArchString(), TEXT("site-packages")),
		FPaths::Combine(TEXT("Lib"), PythonVersionDir, FPlatformMisc::GetUBTPlatform(), TEXT("site-packages")),
		FPaths::Combine(TEXT("Lib"), FPlatformMisc::GetUBTPlatform(), PyUtil::GetArchString(), TEXT("site-packages")),
		FPaths::Combine(TEXT("Lib"), FPlatformMisc::GetUBTPlatform(), TEXT("site-packages")),
		FPaths::Combine(TEXT("Lib"), TEXT("site-packages")),
	};
	return CheckSitePackageDirs;
}
	

void AddSitePackagesPath(const FString& InPath)
{
	if (!IFileManager::Get().DirectoryExists(*InPath))
	{
		return;
	}
	
#if PY_MAJOR_VERSION >= 3 && PY_MINOR_VERSION >= 13
	// We can safely call site.addsitedir on Python 3.13 as it is now decoded first with utf-8 https://docs.python.org/3/library/site.html
	if (FPyObjectPtr PySiteModule = FPyObjectPtr::StealReference(PyImport_ImportModule("site")))
	{
		PyObject* PySiteDict = PyModule_GetDict(PySiteModule);
		if (PyObject* PyAddSiteDirFunc = PyDict_GetItemString(PySiteDict, "addsitedir"))
		{
			FPyObjectPtr PyPath;
			if (PyConversion::Pythonize(InPath, PyPath.Get(), PyConversion::ESetErrorState::No))
			{
				FPyObjectPtr PyAddSiteDirResult = FPyObjectPtr::StealReference(PyObject_CallFunctionObjArgs(PyAddSiteDirFunc, PyPath.Get(), nullptr));
				
				if (!PyAddSiteDirResult)
				{
					PyUtil::LogPythonError(); // Ensure the error is logged and cleared
				}
			}
		}
	}
#else
	// Before Python 3.13, we cannot call site.addsitedir directly as it uses a TextIOWrapper with a default "locale" encoding to read .pth files 
	// (which is inconsistent depending on the platform) while we need the .pth to be consistently read as utf-8.
	// As a workaround, we temporarily redefine TextIOWrapper to force a utf-8 encoding
	FString PyCommandStr = FString::Printf(TEXT(
	"import io\n"
	"import site\n"
	
	"old_TextIOWrapper = io.TextIOWrapper\n" // Save the existing io.TextIOWrapper implementation
	"def TextIOWrapper_utf8(buffer, encoding = None):\n"
	"    return old_TextIOWrapper(buffer, encoding='utf-8')\n" // Create a new io.TextIOWrapper forcing the encoding to be utf-8
	
	"io.TextIOWrapper = TextIOWrapper_utf8\n" // Redefine io.TextIOWrapper
	
	"try:\n"
	"    site.addsitedir(r\"%s\")\n" // sets the sitedir
	"finally:\n"
	"    io.TextIOWrapper = old_TextIOWrapper\n" // Reset io.TextIOWrapper to the original implementation
	), *InPath);
	
	ensure(IPythonScriptPlugin::Get()->ExecPythonCommand(*PyCommandStr));
#endif
}

bool AddSystemPath(const FString& InPath)
{
	if (!IFileManager::Get().DirectoryExists(*InPath))
	{
		return false;
	}

	if (PyObject* PyPathList = PySys_GetObject(PyCStrCast("path")))
	{
		FPyObjectPtr PyPath;
		if (PyConversion::Pythonize(InPath, PyPath.Get(), PyConversion::ESetErrorState::No))
		{
			if (PySequence_Contains(PyPathList, PyPath) != 1)
			{
				return PyList_Append(PyPathList, PyPath) == 0;
			}
		}
	}

	return false;
}

bool RemoveSystemPath(const FString& InPath)
{
	if (PyObject* PyPathList = PySys_GetObject(PyCStrCast("path")))
	{
		FPyObjectPtr PyPath;
		if (PyConversion::Pythonize(InPath, PyPath.Get(), PyConversion::ESetErrorState::No))
		{
			if (PySequence_Contains(PyPathList, PyPath) == 1)
			{
				return PySequence_DelItem(PyPathList, PySequence_Index(PyPathList, PyPath)) == 0;
			}
		}
	}

	return false;
}

TArray<FString> GetSystemPaths()
{
	TArray<FString> Paths;

	if (PyObject* PyPathList = PySys_GetObject(PyCStrCast("path")))
	{
		const Py_ssize_t PyPathLen = PyList_Size(PyPathList);
		for (Py_ssize_t PyPathIndex = 0; PyPathIndex < PyPathLen; ++PyPathIndex)
		{
			PyObject* PyPathItem = PyList_GetItem(PyPathList, PyPathIndex);
			Paths.Add(PyObjectToUEString(PyPathItem));
		}
	}

	return Paths;
}

static TArray<FString> ModulePathsBeingPurged;
static FPyObjectPtr BlockImportsCallable;
static FPyObjectPtr PurgeModulesCallable;

bool InitializeContentLifecycle()
{
	{
		FPyScopedGIL GIL;
		if (BlockImportsCallable && PurgeModulesCallable)
		{
			return true;
		}

		FPyObjectPtr Module = FPyObjectPtr::StealReference(PyImport_ImportModule("_unreal_content_lifecycle"));
		if (!Module)
		{
			LogPythonError();
			return false;
		}

		FPyObjectPtr BlockImports = FPyObjectPtr::StealReference(PyObject_GetAttrString(Module, "_ue_block_imports"));
		if (!BlockImports)
		{
			LogPythonError();
			return false;
		}
		FPyObjectPtr PurgeModules = FPyObjectPtr::StealReference(PyObject_GetAttrString(Module, "_ue_purge_modules"));
		if (!PurgeModules)
		{
			LogPythonError();
			return false;
		}
		if (!PyCallable_Check(BlockImports) || !PyCallable_Check(PurgeModules))
		{
			PyErr_SetString(PyExc_TypeError, "Python content lifecycle helpers must be callable");
			LogPythonError();
			return false;
		}

		// Strong function references also retain their globals if sys.modules loses the helper module.
		BlockImportsCallable = MoveTemp(BlockImports);
		PurgeModulesCallable = MoveTemp(PurgeModules);
	}
	return true;
}

void ShutdownContentLifecycle()
{
	FPyScopedGIL GIL;
	BlockImportsCallable.Reset();
	PurgeModulesCallable.Reset();
}

FScopedModuleImportBlocker::FScopedModuleImportBlocker(TConstArrayView<FString> InPaths)
{
	{
		FPyScopedGIL GIL;
		if (!BlockImportsCallable)
		{
			return;
		}
		FPyObjectPtr PythonPaths = FPyObjectPtr::StealReference(PyList_New(0));
		if (!PythonPaths)
		{
			LogPythonError();
			return;
		}
		for (const FString& Path : InPaths)
		{
			FPyObjectPtr PythonPath = FPyObjectPtr::StealReference(PyConversion::Pythonize(Path));
			if (!PythonPath || PyList_Append(PythonPaths, PythonPath) != 0)
			{
				LogPythonError();
				return;
			}
		}
		Blocker = FPyObjectPtr::StealReference(PyObject_CallFunctionObjArgs(BlockImportsCallable.Get(), PythonPaths.Get(), nullptr));
		if (!Blocker)
		{
			LogPythonError();
			return;
		}
		Paths.Append(InPaths.GetData(), InPaths.Num());
		ModulePathsBeingPurged.Append(Paths);
	}
}

FScopedModuleImportBlocker::~FScopedModuleImportBlocker()
{
	{
		FPyScopedGIL GIL;
		if (Blocker)
		{
			FPyObjectPtr Result = FPyObjectPtr::StealReference(PyObject_CallMethod(Blocker, "close", nullptr));
			if (!Result)
			{
				LogPythonError();
			}
			Blocker.Reset();
			for (const FString& Path : Paths)
			{
				ModulePathsBeingPurged.RemoveSingle(Path);
			}
		}
	}
}

bool IsTypeGenerationAllowed(PyTypeObject* InPyType)
{
	if (ModulePathsBeingPurged.IsEmpty())
	{
		return true;
	}
	const auto IsBlockedFilename = [](PyObject* Filename)
	{
		if (!Filename || !PyUnicode_Check(Filename))
		{
			return false;
		}
		const FString Path = PyObjectToUEString(Filename);
		return ModulePathsBeingPurged.ContainsByPredicate([&Path](const FString& Root)
		{
			return FPaths::IsUnderDirectory(Path, Root);
		});
	};
	const auto IsBlockedGlobals = [&IsBlockedFilename](PyObject* Globals)
	{
		if (IsBlockedFilename(PyDict_GetItemString(Globals, "__file__")))
		{
			return true;
		}

		PyObject* Spec = PyDict_GetItemString(Globals, "__spec__");
		if (Spec && Spec != Py_None)
		{
			FPyObjectPtr Origin = FPyObjectPtr::StealReference(PyObject_GetAttrString(Spec, "origin"));
			if (Origin)
			{
				return IsBlockedFilename(Origin);
			}
			PyErr_Clear();
		}
		return false;
	};
	bool bBlocked = false;
	FPyObjectPtr ModuleName = FPyObjectPtr::StealReference(PyObject_GetAttrString(reinterpret_cast<PyObject*>(InPyType), "__module__"));
	if (ModuleName)
	{
		PyObject* Module = PyDict_GetItem(PyImport_GetModuleDict(), ModuleName);
		if (Module && PyModule_Check(Module))
		{
			bBlocked = IsBlockedGlobals(PyModule_GetDict(Module));
		}
	}
	else
	{
		PyErr_Clear();
	}
	FPyObjectPtr Frame = FPyObjectPtr::StealReference(reinterpret_cast<PyObject*>(PyThreadState_GetFrame(PyThreadState_Get())));
	while (Frame && !bBlocked)
	{
		PyFrameObject* PythonFrame = reinterpret_cast<PyFrameObject*>(Frame.Get());
		FPyObjectPtr Code = FPyObjectPtr::StealReference(reinterpret_cast<PyObject*>(PyFrame_GetCode(PythonFrame)));
		PyObject* Filename = reinterpret_cast<PyCodeObject*>(Code.Get())->co_filename;
		bBlocked = IsBlockedFilename(Filename);
		if (!bBlocked && PyObjectToUEString(Filename).StartsWith(TEXT("<")))
		{
			FPyObjectPtr Globals = FPyObjectPtr::StealReference(PyFrame_GetGlobals(PythonFrame));
			bBlocked = IsBlockedGlobals(Globals);
		}
		Frame = FPyObjectPtr::StealReference(reinterpret_cast<PyObject*>(PyFrame_GetBack(PythonFrame)));
	}
	if (bBlocked)
	{
		SetPythonError(PyExc_RuntimeError, InPyType, TEXT("Cannot generate an Unreal type while its Python content module is unloading"));
	}
	return !bBlocked;
}

bool PurgeImportedModulesUnderPaths(
	TConstArrayView<FString> InPaths,
	TConstArrayView<PyObject*> InNamespacesToScrub,
	TArray<FPurgedModulesUnderPath>& OutResults,
	TConstArrayView<FPurgedModulesUnderPath> InPreviousResults)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(PyUtil::PurgeImportedModulesUnderPaths)

	FScopedModuleImportBlocker ImportBlocker(InPaths);
	if (!ImportBlocker.IsActive())
	{
		return false;
	}

	FPyObjectPtr PyPaths = FPyObjectPtr::StealReference(PyList_New(0));
	if (!PyPaths)
	{
		LogPythonError();
		return false;
	}
	for (const FString& Path : InPaths)
	{
		FPyObjectPtr PyPath;
		if (!PyConversion::Pythonize(Path, PyPath.Get(), PyConversion::ESetErrorState::Yes))
		{
			LogPythonError();
			return false;
		}
		if (PyList_Append(PyPaths, PyPath) != 0)
		{
			LogPythonError();
			return false;
		}
	}

	FPyObjectPtr PyNamespaces = FPyObjectPtr::StealReference(PyList_New(0));
	if (!PyNamespaces)
	{
		LogPythonError();
		return false;
	}
	for (PyObject* PyNamespace : InNamespacesToScrub)
	{
		if (PyNamespace && PyDict_Check(PyNamespace))
		{
			if (PyList_Append(PyNamespaces, PyNamespace) != 0)
			{
				LogPythonError();
				return false;
			}
		}
	}

	check(InPreviousResults.IsEmpty() || InPreviousResults.Num() == InPaths.Num());
	FPyObjectPtr PyPreviouslyPurged = FPyObjectPtr::StealReference(PyList_New(0));
	if (!PyPreviouslyPurged)
	{
		LogPythonError();
		return false;
	}
	for (const FPurgedModulesUnderPath& PreviousResult : InPreviousResults)
	{
		FPyObjectPtr PyNames = FPyObjectPtr::StealReference(PyList_New(0));
		if (!PyNames)
		{
			LogPythonError();
			return false;
		}
		for (const FString& Name : PreviousResult.PurgedModules)
		{
			FPyObjectPtr PyName;
			if (!PyConversion::Pythonize(Name, PyName.Get(), PyConversion::ESetErrorState::Yes))
			{
				LogPythonError();
				return false;
			}
			if (PyList_Append(PyNames, PyName) != 0)
			{
				LogPythonError();
				return false;
			}
		}
		if (PyList_Append(PyPreviouslyPurged, PyNames) != 0)
		{
			LogPythonError();
			return false;
		}
	}
	FPyObjectPtr PyResults = FPyObjectPtr::StealReference(PyObject_CallFunctionObjArgs(PurgeModulesCallable.Get(), PyPaths.Get(), PyNamespaces.Get(), PyPreviouslyPurged.Get(), nullptr));
	if (!PyResults)
	{
		LogPythonError();
		return false;
	}

	const auto InvalidResult = []()
	{
		PyErr_SetString(PyExc_TypeError, "Unexpected result from Python content module purge helper");
		LogPythonError();
		return false;
	};
	if (!PyList_Check(PyResults.Get()) || PyList_Size(PyResults.Get()) != InPaths.Num())
	{
		return InvalidResult();
	}

	const auto AppendStrings = [](PyObject* InPyList, TArray<FString>& OutStrings)
	{
		if (!PyList_Check(InPyList))
		{
			return false;
		}
		const Py_ssize_t PyListLen = PyList_Size(InPyList);
		for (Py_ssize_t PyListIndex = 0; PyListIndex < PyListLen; ++PyListIndex)
		{
			PyObject* PyString = PyList_GetItem(InPyList, PyListIndex);
			if (!PyUnicode_Check(PyString))
			{
				return false;
			}
			OutStrings.Add(PyObjectToUEString(PyString));
		}
		return true;
	};
	TArray<FPurgedModulesUnderPath> Results;
	Results.SetNum(InPaths.Num());
	for (int32 PathIndex = 0; PathIndex < InPaths.Num(); ++PathIndex)
	{
		PyObject* PyResult = PyList_GetItem(PyResults, PathIndex);
		if (!PyTuple_Check(PyResult) || PyTuple_Size(PyResult) != 2)
		{
			return InvalidResult();
		}
		if (!AppendStrings(PyTuple_GetItem(PyResult, 0), Results[PathIndex].PurgedModules))
		{
			return InvalidResult();
		}
		PyObject* PyLeakedModules = PyTuple_GetItem(PyResult, 1);
		if (!PyList_Check(PyLeakedModules))
		{
			return InvalidResult();
		}
		const Py_ssize_t LeakedModuleCount = PyList_Size(PyLeakedModules);
		for (Py_ssize_t LeakedModuleIndex = 0; LeakedModuleIndex < LeakedModuleCount; ++LeakedModuleIndex)
		{
			PyObject* PyLeakedModule = PyList_GetItem(PyLeakedModules, LeakedModuleIndex);
			if (!PyTuple_Check(PyLeakedModule) || PyTuple_Size(PyLeakedModule) != 3
				|| !PyUnicode_Check(PyTuple_GetItem(PyLeakedModule, 0))
				|| !PyUnicode_Check(PyTuple_GetItem(PyLeakedModule, 1))
				|| !PyBool_Check(PyTuple_GetItem(PyLeakedModule, 2)))
			{
				return InvalidResult();
			}
			FLeakedPythonModule& LeakedModule = Results[PathIndex].LeakedModules.AddDefaulted_GetRef();
			LeakedModule.Name = PyObjectToUEString(PyTuple_GetItem(PyLeakedModule, 0));
			LeakedModule.ReferrerSummary = PyObjectToUEString(PyTuple_GetItem(PyLeakedModule, 1));
			LeakedModule.bStillReferenced = PyTuple_GetItem(PyLeakedModule, 2) == Py_True;
		}
	}
	if (PyErr_Occurred())
	{
		LogPythonError();
		return false;
	}
	OutResults = MoveTemp(Results);
	return true;
}

FString GetDocString(PyObject* InPyObj)
{
	FString DocString;
	if (FPyObjectPtr DocStringObj = FPyObjectPtr::StealReference(PyObject_GetAttrString(InPyObj, "__doc__")))
	{
		DocString = PyStringToUEString(DocStringObj);
	}
	return DocString;
}

FString GetFriendlyStructValue(const UScriptStruct* InStruct, const void* InStructValue, const uint32 InPortFlags)
{
	FString FriendlyStructValue;

	if (PyTypeObject* PyStructType = FPyWrapperTypeRegistry::Get().GetWrappedStructType(InStruct))
	{
		FriendlyStructValue += TEXT('{');

		FPyWrapperStructMetaData* StructMetaData = FPyWrapperStructMetaData::GetMetaData(PyStructType);

		bool bFirst = true;
		for (const PyGenUtil::FGeneratedWrappedMethodParameter& InitParam : StructMetaData->InitParams)
		{
			if (!bFirst)
			{
				FriendlyStructValue += TEXT(", ");
			}
			bFirst = false;

			FriendlyStructValue += UTF8_TO_TCHAR(InitParam.ParamName.GetData());
			FriendlyStructValue += TEXT(": ");

			FriendlyStructValue += GetFriendlyPropertyValue(InitParam.ParamProp, InitParam.ParamProp->ContainerPtrToValuePtr<void>(InStructValue), InPortFlags | PPF_Delimited);
		}

		FriendlyStructValue += TEXT('}');
	}
	else
	{
		check(InStruct);
		InStruct->ExportText(FriendlyStructValue, InStructValue, InStructValue, nullptr, InPortFlags, nullptr);
	}

	return FriendlyStructValue;
}

FString GetFriendlyPropertyValue(const FProperty* InProp, const void* InPropValue, const uint32 InPortFlags)
{
	if (auto* CastProp = CastField<FStructProperty>(InProp))
	{
		return GetFriendlyStructValue(CastProp->Struct, InPropValue, InPortFlags);
	}
	
	FString FriendlyPropertyValue;
	InProp->ExportTextItem_Direct(FriendlyPropertyValue, InPropValue, InPropValue, nullptr, InPortFlags, nullptr);
	return FriendlyPropertyValue;
}

bool RebasePythonType(PyTypeObject* InPyType, PyTypeObject* InNewBasePyType, FString& OutError, PyTypeObject* InOldBasePyType)
{
	FPyScopedGIL GIL;

	PyTypeObject* OldBasePyType = InOldBasePyType ? InOldBasePyType : InPyType->tp_base;
	if (OldBasePyType == InNewBasePyType)
	{
		return true;
	}

	if (!!PyType_HasFeature(InPyType, Py_TPFLAGS_HEAPTYPE))
	{
		return UE::Python::Private::RebaseHeapPythonType(InPyType, OldBasePyType, InNewBasePyType, OutError);
	}

	// A generated type only has its primary base
	if (!ensureMsgf(OldBasePyType == InPyType->tp_base, TEXT("'%s' is a generated type and only its primary base can be replaced"), *GetFriendlyTypename(InPyType)))
	{
		OutError = TEXT("a generated type can only replace its primary base");
		return false;
	}
	return UE::Python::Private::RebaseStaticPythonType(InPyType, InNewBasePyType, OutError);
}

void RebasePythonSubclasses(PyTypeObject* InOldBasePyType, PyTypeObject* InNewBasePyType)
{
	FPyScopedGIL GIL;

	// A copy of the direct subclasses, as each rebase removes one from the old base
	FPyObjectPtr SubPyTypes = FPyObjectPtr::StealReference(PyObject_CallMethod((PyObject*)InOldBasePyType, "__subclasses__", nullptr));
	if (!SubPyTypes)
	{
		LogPythonError();
		return;
	}

	for (Py_ssize_t SubIndex = 0; SubIndex < PyList_GET_SIZE(SubPyTypes.Get()); ++SubIndex)
	{
		PyTypeObject* SubPyType = (PyTypeObject*)PyList_GET_ITEM(SubPyTypes.Get(), SubIndex);

		// Only classes declared in Python, generated ones are rebased by their own regeneration
		if (!PyType_HasFeature(SubPyType, Py_TPFLAGS_HEAPTYPE))
		{
			continue;
		}

		// The old base can be any of its bases, not only the primary one
		FString RebaseError;
		if (!RebasePythonType(SubPyType, InNewBasePyType, RebaseError, InOldBasePyType))
		{
			const FString SubPyTypeName = GetFriendlyTypename(SubPyType);
			UE_LOGF(LogPython, Warning,
				"Could not rebase Python type '%ls' onto '%ls' after its parent type was replaced (%ls). "
				"Define '%ls' again in Python to bring it back in sync.",
				*SubPyTypeName, *GetFriendlyTypename(InNewBasePyType), *RebaseError, *SubPyTypeName);
		}
	}
}

FString GetFriendlyTypename(PyTypeObject* InPyType)
{
	return UTF8_TO_TCHAR(InPyType->tp_name);
}

FString GetFriendlyTypename(PyObject* InPyObj)
{
	if (PyObject_TypeCheck(InPyObj, &PyWrapperArrayType))
	{
		FPyWrapperArray* PyArray = (FPyWrapperArray*)InPyObj;
		const FString PropTypeName = PyArray->ArrayProp->Inner ? PyArray->ArrayProp->Inner->GetClass()->GetName() : FString();
		return FString::Printf(TEXT("%s (%s)"), UTF8_TO_TCHAR(Py_TYPE(InPyObj)->tp_name), *PropTypeName);
	}

	if (PyObject_TypeCheck(InPyObj, &PyWrapperFixedArrayType))
	{
		FPyWrapperFixedArray* PyFixedArray = (FPyWrapperFixedArray*)InPyObj;
		const FString PropTypeName = PyFixedArray->ArrayProp ? PyFixedArray->ArrayProp->GetClass()->GetName() : FString();
		return FString::Printf(TEXT("%s (%s)"), UTF8_TO_TCHAR(Py_TYPE(InPyObj)->tp_name), *PropTypeName);
	}

	if (PyObject_TypeCheck(InPyObj, &PyWrapperSetType))
	{
		FPyWrapperSet* PySet = (FPyWrapperSet*)InPyObj;
		const FString PropTypeName = PySet->SetProp ? PySet->SetProp->ElementProp->GetClass()->GetName() : FString();
		return FString::Printf(TEXT("%s (%s)"), UTF8_TO_TCHAR(Py_TYPE(InPyObj)->tp_name), *PropTypeName);
	}

	if (PyObject_TypeCheck(InPyObj, &PyWrapperMapType))
	{
		FPyWrapperMap* PyMap = (FPyWrapperMap*)InPyObj;
		const FString PropKeyName = PyMap->MapProp ? PyMap->MapProp->KeyProp->GetClass()->GetName() : FString();
		const FString PropTypeName = PyMap->MapProp ? PyMap->MapProp->ValueProp->GetClass()->GetName() : FString();
		return FString::Printf(TEXT("%s (%s, %s)"), UTF8_TO_TCHAR(Py_TYPE(InPyObj)->tp_name), *PropKeyName, *PropTypeName);
	}

	return GetFriendlyTypename(PyType_Check(InPyObj) ? (PyTypeObject*)InPyObj : Py_TYPE(InPyObj));
}

FString GetCleanTypename(PyTypeObject* InPyType)
{
	FString Typename = UTF8_TO_TCHAR(InPyType->tp_name);

	int32 LastDotIndex = INDEX_NONE;
	if (Typename.FindLastChar(TEXT('.'), LastDotIndex))
	{
		Typename.RemoveAt(0, LastDotIndex + 1, EAllowShrinking::No);
	}

	return Typename;
}

FString GetCleanTypename(PyObject* InPyObj)
{
	return GetCleanTypename(PyType_Check(InPyObj) ? (PyTypeObject*)InPyObj : Py_TYPE(InPyObj));
}

void GetGeneratedTypeOuterAndName(PyTypeObject* InPyType, UObject*& OutOuter, FString& OutName)
{
	OutOuter = GetPythonTypeContainer();
	OutName = GetCleanTypename(InPyType);

	FString TypeFilename;

	// Favor "inspect.getfile" if possible, as this will return the correct information for files executed via an import
	if (FPyObjectPtr PyInspectModule = FPyObjectPtr::StealReference(PyImport_ImportModule("inspect")))
	{
		PyObject* PyInspectDict = PyModule_GetDict(PyInspectModule);
		if (PyObject* PyGetFileFunc = PyDict_GetItemString(PyInspectDict, "getfile"))
		{
			if (FPyObjectPtr PyGetFileResult = FPyObjectPtr::StealReference(PyObject_CallFunctionObjArgs(PyGetFileFunc, InPyType, nullptr)))
			{
				TypeFilename = PyObjectToUEString(PyGetFileResult);
			}
			else
			{
				// Clear any exception information if getfile failed
				PyErr_Clear();
			}
		}
	}

	// If "inspect.getfile" failed then try and access the current "__file__", as that will work for files being directly executed (ie, not an import)
	if (TypeFilename.IsEmpty())
	{
		// Note: This doesn't use PyEval_GetGlobals() as that will return the result for the current "frame", which may be from an intermediate file (eg, unreal_core.py due to the unreal.uthing() decorator)
		if (const FEvalStack::FEvalContext* CurrentContext = FEvalStack::Get().GetCurrentContext())
		{
			if (PyObject* PyGlobalsFile = PyDict_GetItemString(CurrentContext->GlobalDict, "__file__"))
			{
				TypeFilename = PyObjectToUEString(PyGlobalsFile);
			}
		}
	}

	// Normalize the found path for consistency (as the absolute path may vary)
	FString TypePackageName;
	if (!TypeFilename.IsEmpty())
	{
		FPaths::NormalizeFilename(TypeFilename);
		// An unmapped absolute filename can come back as a "package name" that is just the filename without its extension (a drive colon rejects it on Windows, but nothing does on other platforms), so require that the result is under a mounted root
		if (!FPackageName::TryConvertFilenameToLongPackageName(TypeFilename, TypePackageName) || FPackageName::GetPackageMountPoint(TypePackageName).IsNone())
		{
			TypePackageName.Reset();
			if (!FPythonAdditionalPaths::Get().TryConvertFilenameToAdditionalPathMountPoint(TypeFilename, TypePackageName))
			{
				if (FPaths::IsUnderDirectory(TypeFilename, FPaths::EngineDir()))
				{
					FPaths::MakePathRelativeTo(TypeFilename, *FPaths::EngineDir());
					TypePackageName = FPaths::Combine(TEXTVIEW("/Engine"), TypeFilename);
				}
				else if (FPaths::IsUnderDirectory(TypeFilename, FPaths::ProjectDir()))
				{
					FPaths::MakePathRelativeTo(TypeFilename, *FPaths::ProjectDir());
					TypePackageName = FPaths::Combine(TEXTVIEW("/Game"), TypeFilename);
				}
			}
		}
	}

	if (TypePackageName.IsEmpty() && !TypeFilename.IsEmpty())
	{
		// Unmapped files still need distinct names when they share a content module's cleanup root.
		TypeFilename.ToLowerInline();
		OutName += TStringBuilder<12>().Appendf(TEXT("_0x%08X"), FCrc::StrCrc32(*TypeFilename));
	}

	if (TypePackageName.IsEmpty())
	{
		// A file that resolves to no mount (or no file at all) declared while a content module's start-up script runs still
		// belongs to that content module, and is placed under it so that unloading the content module purges it
		if (const FPythonContentModuleInfo* ActiveContentModule = FPythonScriptPlugin::Get()->GetActiveContentModule())
		{
			TypePackageName = ActiveContentModule->PackageRoot / TEXT("_UnresolvedTypes") / OutName;
		}
	}

	if (!TypePackageName.IsEmpty())
	{
		// Remove any remaining extension and add the "_PY" suffix
		TypePackageName = FPaths::ChangeExtension(TypePackageName, TEXT(""));
		TypePackageName += TEXTVIEW("_PY");

		// This filename resolved into a stable package path, so put the generated type in that package
		UPackage* TypePackage = FindObject<UPackage>(nullptr, *TypePackageName);
		if (!TypePackage)
		{
			TypePackage = NewObject<UPackage>(nullptr, *TypePackageName, RF_Public | RF_Transient);
			TypePackage->SetPackageFlags(PKG_ContainsScript);
		}
		OutOuter = TypePackage;
	}
}

FString GetGeneratedTypeDisplayName(PyTypeObject* InPyType)
{
	FString CleanName = GetCleanTypename(InPyType);
	return FName::NameToDisplayString(CleanName, /*bIsBool*/false);
}

FString GetErrorContext(PyTypeObject* InPyType)
{
	return UTF8_TO_TCHAR(InPyType->tp_name);
}

FString GetErrorContext(PyObject* InPyObj)
{
	return GetErrorContext(PyType_Check(InPyObj) ? (PyTypeObject*)InPyObj : Py_TYPE(InPyObj));
}

void SetPythonError(PyObject* InException, PyTypeObject* InErrorContext, const TCHAR* InErrorMsg)
{
	return SetPythonError(InException, *GetErrorContext(InErrorContext), InErrorMsg);
}

void SetPythonError(PyObject* InException, PyObject* InErrorContext, const TCHAR* InErrorMsg)
{
	return SetPythonError(InException, *GetErrorContext(InErrorContext), InErrorMsg);
}

void SetPythonError(PyObject* InException, const TCHAR* InErrorContext, const TCHAR* InErrorMsg)
{
	// Extract any inner exception so we can combine it with the current exception
	FString InnerException;
	{
		FPyObjectPtr PyExceptionType;
		FPyObjectPtr PyExceptionValue;
		FPyObjectPtr PyExceptionTraceback;
		PyErr_Fetch(&PyExceptionType.Get(), &PyExceptionValue.Get(), &PyExceptionTraceback.Get());
		PyErr_NormalizeException(&PyExceptionType.Get(), &PyExceptionValue.Get(), &PyExceptionTraceback.Get());

		if (PyExceptionValue)
		{
			if (PyExceptionType)
			{
				FPyObjectPtr PyExceptionTypeName = FPyObjectPtr::StealReference(PyObject_GetAttrString(PyExceptionType, "__name__"));
				InnerException = FString::Printf(TEXT("%s: %s"), PyExceptionTypeName ? *PyObjectToUEString(PyExceptionTypeName) : *PyObjectToUEString(PyExceptionType), *PyObjectToUEString(PyExceptionValue));
			}
			else
			{
				InnerException = PyObjectToUEString(PyExceptionValue);
			}
		}
	}

	FString FinalException = FString::Printf(TEXT("%s: %s"), InErrorContext, InErrorMsg);
	if (!InnerException.IsEmpty())
	{
		TArray<FString> InnerExceptionLines;
		InnerException.ParseIntoArrayLines(InnerExceptionLines);

		for (const FString& InnerExceptionLine : InnerExceptionLines)
		{
			FinalException += TEXT("\n  ");
			FinalException += InnerExceptionLine;
		}
	}

	PyErr_SetString(InException, TCHAR_TO_UTF8(*FinalException));
}

bool ClearFailedCastError()
{
	if (PyErr_Occurred() && (!PyErr_ExceptionMatches(PyExc_Exception) || PyErr_ExceptionMatches(PyExc_MemoryError)))
	{
		return false;
	}

	PyErr_Clear();
	return true;
}

int SetPythonWarning(PyObject* InException, PyTypeObject* InErrorContext, const TCHAR* InErrorMsg)
{
	return SetPythonWarning(InException, *GetErrorContext(InErrorContext), InErrorMsg);
}

int SetPythonWarning(PyObject* InException, PyObject* InErrorContext, const TCHAR* InErrorMsg)
{
	return SetPythonWarning(InException, *GetErrorContext(InErrorContext), InErrorMsg);
}

int SetPythonWarning(PyObject* InException, const TCHAR* InErrorContext, const TCHAR* InErrorMsg)
{
	const FString FinalException = FString::Printf(TEXT("%s: %s"), InErrorContext, InErrorMsg);
	return PyErr_WarnEx(InException, TCHAR_TO_UTF8(*FinalException), 1);
}

bool EnableDeveloperWarnings()
{
	FPyObjectPtr PyWarningsModule = FPyObjectPtr::StealReference(PyImport_ImportModule("warnings"));
	if (PyWarningsModule)
	{
		PyObject* PyWarningsDict = PyModule_GetDict(PyWarningsModule);

		PyObject* PySimpleFilterFunc = PyDict_GetItemString(PyWarningsDict, "simplefilter");
		if (PySimpleFilterFunc)
		{
			FPyObjectPtr PySimpleFilterResult = FPyObjectPtr::StealReference(PyObject_CallFunction(PySimpleFilterFunc, PyCStrCast("s"), "default"));
			if (PySimpleFilterResult)
			{
				return true;
			}
		}
	}

	return false;
}

bool FetchPythonError(FString& OutError)
{
	OutError.Reset();

	// This doesn't just call PyErr_Print as it also needs to work before stderr redirection has been set-up in Python
	FPyObjectPtr PyExceptionType;
	FPyObjectPtr PyExceptionValue;
	FPyObjectPtr PyExceptionTraceback;
	PyErr_Fetch(&PyExceptionType.Get(), &PyExceptionValue.Get(), &PyExceptionTraceback.Get());
	PyErr_NormalizeException(&PyExceptionType.Get(), &PyExceptionValue.Get(), &PyExceptionTraceback.Get());

	if (!PyExceptionType)
	{
		// No exception is pending, so nothing more to do!
		return false;
	}

	if (PyExceptionType == PyExc_SystemExit && PyExceptionValue)
	{
		auto IsZeroExitCode = [](PyObject* PyCodeObj)
		{
			if (!PyCodeObj || PyCodeObj == Py_None)
			{
				// None implies a zero error code
				return true;
			}

			int32 ExitCode = 0;
			if (PyConversion::Nativize(PyCodeObj, ExitCode, PyConversion::ESetErrorState::No))
			{
				return ExitCode == 0;
			}

			return false;
		};

		PySystemExitObject* PySysExit = (PySystemExitObject*)PyExceptionValue.Get();
		if (IsZeroExitCode(PySysExit->code))
		{
			// Trap and discard SystemExit with an exit code of zero, as it is designed to make the interpreter process exit (which doesn't make sense for an embedded interpreter)
			// If someone wants to actually exit the editor itself, then there is another Unreal API function to let them do that
			PyErr_Clear();
			return false;
		}
	}

	if (PyExceptionTraceback)
	{
		FPyObjectPtr PyTracebackModule = FPyObjectPtr::StealReference(PyImport_ImportModule("traceback"));
		if (PyTracebackModule)
		{
			PyObject* PyTracebackDict = PyModule_GetDict(PyTracebackModule);
			PyObject* PyFormatExceptionFunc = PyDict_GetItemString(PyTracebackDict, "format_exception");
			if (PyFormatExceptionFunc)
			{
				FPyObjectPtr PyFormatExceptionResult = FPyObjectPtr::StealReference(PyObject_CallFunctionObjArgs(PyFormatExceptionFunc, PyExceptionType.Get(), PyExceptionValue.Get(), PyExceptionTraceback.Get(), nullptr));
				if (PyFormatExceptionResult)
				{
					if (PyList_Check(PyFormatExceptionResult))
					{
						const Py_ssize_t FormatExceptionResultSize = PyList_Size(PyFormatExceptionResult);
						for (Py_ssize_t FormatExceptionResultIndex = 0; FormatExceptionResultIndex < FormatExceptionResultSize; ++FormatExceptionResultIndex)
						{
							PyObject* PyFormatExceptionResultItem = PyList_GetItem(PyFormatExceptionResult, FormatExceptionResultIndex);
							if (PyFormatExceptionResultItem)
							{
								if (FormatExceptionResultIndex > 0)
								{
									OutError += '\n';
								}
								OutError += PyObjectToUEString(PyFormatExceptionResultItem);
							}
						}
					}
					else
					{
						OutError += PyObjectToUEString(PyFormatExceptionResult);
					}
				}
			}
		}
	}

	if (OutError.IsEmpty() && PyExceptionValue)
	{
		if (PyExceptionType && PyType_Check(PyExceptionType))
		{
			FPyObjectPtr PyExceptionTypeName = FPyObjectPtr::StealReference(PyObject_GetAttrString(PyExceptionType, "__name__"));
			OutError = FString::Printf(TEXT("%s: %s"), PyExceptionTypeName ? *PyObjectToUEString(PyExceptionTypeName) : *PyObjectToUEString(PyExceptionType), *PyObjectToUEString(PyExceptionValue));

			// Syntax errors require special handling to get the extended error information out of them (their str() only returns the error message and not the context info)
			if (PyObject_TypeCheck(PyExceptionValue, (PyTypeObject*)PyExc_SyntaxError))
			{
				FPyObjectPtr PySyntaxErrorText = FPyObjectPtr::StealReference(PyObject_GetAttrString(PyExceptionValue, "text"));
				FPyObjectPtr PySyntaxErrorOffset = FPyObjectPtr::StealReference(PyObject_GetAttrString(PyExceptionValue, "offset"));
				if (PySyntaxErrorText && PySyntaxErrorOffset)
				{
					OutError += TEXT("\n  ");
					OutError += PyObjectToUEString(PySyntaxErrorText);

					int32 OffsetInt = 0;
					PyConversion::Nativize(PySyntaxErrorOffset, OffsetInt, PyConversion::ESetErrorState::No);
					if (OffsetInt > 0)
					{
						OutError += TEXT("\n  ");
						for (int32 OffsetIndex = 1; OffsetIndex < OffsetInt; ++OffsetIndex)
						{
							OutError += TEXT(" ");
						}
						OutError += TEXT("^");
					}
				}
			}
		}
		else
		{
			OutError = PyObjectToUEString(PyExceptionValue);
		}
	}

	if (OutError.IsEmpty())
	{
		OutError = PyObjectToUEString(PyExceptionType);
	}

	if (OutError.IsEmpty())
	{
		OutError = TEXT("<unknown exception>");
	}

	PyErr_Clear();

	// Raise the excepthook if it was changed.
	{
		PyObject* PyDefaultExceptHook = PySys_GetObject(PyCStrCast("__excepthook__"));
		PyObject* PyCurrentExceptHook = PySys_GetObject(PyCStrCast("excepthook"));
		if (PyCurrentExceptHook && PyDefaultExceptHook && PyCurrentExceptHook != PyDefaultExceptHook)
		{
			FPyObjectPtr PyExceptHookResult = FPyObjectPtr::StealReference(
				PyObject_CallFunctionObjArgs(
					PyCurrentExceptHook,
					PyExceptionType.Get(),
					PyExceptionValue ? PyExceptionValue.Get() : Py_None,
					PyExceptionTraceback ? PyExceptionTraceback.Get() : Py_None,
					nullptr));
		}
	}

	check(!OutError.IsEmpty());
	return true;
}

bool LogPythonError(FString* OutError, const bool bInteractive)
{
	FString LocalErrorStr;
	FString& ErrorStr = OutError ? *OutError : LocalErrorStr;
	const bool bFetchedError = FetchPythonError(ErrorStr);

	if (bFetchedError)
	{
		// Log the error
		{
			TArray<FString> ErrorLines;
			ErrorStr.ParseIntoArrayLines(ErrorLines);

			for (const FString& ErrorLine : ErrorLines)
			{
				UE_LOGF(LogPython, Error, "%ls", *ErrorLine);
			}
		}

		// Also display the error if this was an interactive request
		if (bInteractive)
		{
			FMessageDialog::Open(EAppMsgType::Ok, FText::AsCultureInvariant(ErrorStr), LOCTEXT("PythonErrorTitle", "Python Error"));
		}
	}

	return bFetchedError;
}

bool ReThrowPythonError(FString* OutError)
{
	FString LocalErrorStr;
	FString& ErrorStr = OutError ? *OutError : LocalErrorStr;
	const bool bFetchedError = FetchPythonError(ErrorStr);

	if (bFetchedError)
	{
		FFrame::KismetExecutionMessage(*ErrorStr, ELogVerbosity::Error);
	}

	return bFetchedError;
}

void CollectGarbage(int32 Generations)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(PyUtil::CollectGarbage);
	if (Generations == 2)
	{
		// The C API hardcodes Generations == 2 
		PyGC_Collect();
	}
	else
	{
		// The Python API allows Generations to be overridden
		if (FPyObjectPtr PyGCModule = FPyObjectPtr::StealReference(PyImport_ImportModule("gc")))
		{
			PyObject* PyGCDict = PyModule_GetDict(PyGCModule);

			if (PyObject* PyCollectFunc = PyDict_GetItemString(PyGCDict, "collect"))
			{
				FPyObjectPtr PyCollectResult = FPyObjectPtr::StealReference(PyObject_CallFunction(PyCollectFunc, PyCStrCast("i"), Generations));
				// PyCollectResult is unused, but the FPyObjectPtr handles its ref-count
			}
		}
	}
}

bool CanTickPython()
{
	// Do not tick into Python while Python is already running on the stack
	// Doing so could cause re-entrancy issues and confuse exception handling
	if (UE::Python::Private::GIsRunningUserScript)
	{
		return false;
	}

	// Do not tick into Python when it may not be safe to call back into C++
	// Note: IsInAsyncLoadingThread() also includes running loader tasks on the GT, where calling back into Python may trigger a recursive load request
	if (UE::IsSavingPackage() || IsGarbageCollecting() || FUObjectThreadContext::Get().IsRoutingPostLoad || IsInAsyncLoadingThread())
	{
		return false;
	}

	return true;
}

bool FindKeysForCallableModule(TConstArrayView<TPair<FDelegateHandle, FPyObjectPtr>> InCandidates, PyObject* InPyModuleName, TArray<FDelegateHandle>& OutMatchingKeys)
{
	OutMatchingKeys.Reset();
	for (const TPair<FDelegateHandle, FPyObjectPtr>& Candidate : InCandidates)
	{
		FPyObjectPtr PyCallableModuleName = FPyObjectPtr::StealReference(PyObject_GetAttrString(Candidate.Value.GetPtr(), "__module__"));
		if (!PyCallableModuleName)
		{
			if (!PyErr_ExceptionMatches(PyExc_AttributeError))
			{
				return false;
			}
			PyErr_Clear();
			continue;
		}
		if (!PyUnicode_Check(PyCallableModuleName))
		{
			continue;
		}

		const int32 CompareResult = PyObject_RichCompareBool(PyCallableModuleName, InPyModuleName, Py_EQ);
		if (CompareResult < 0)
		{
			return false;
		}
		if (CompareResult > 0)
		{
			OutMatchingKeys.Add(Candidate.Key);
		}
	}
	return true;
}

bool FindKeysForEqualCallable(TConstArrayView<TPair<FDelegateHandle, FPyObjectPtr>> InCandidates, PyObject* InPyCallable, TArray<FDelegateHandle>& OutMatchingKeys)
{
	OutMatchingKeys.Reset();
	for (const TPair<FDelegateHandle, FPyObjectPtr>& Candidate : InCandidates)
	{
		const int32 CompareResult = PyObject_RichCompareBool(Candidate.Value.GetPtr(), InPyCallable, Py_EQ);
		if (CompareResult < 0)
		{
			return false;
		}
		if (CompareResult > 0)
		{
			OutMatchingKeys.Add(Candidate.Key);
		}
	}
	return true;
}

}

#endif	// WITH_PYTHON

#undef LOCTEXT_NAMESPACE
