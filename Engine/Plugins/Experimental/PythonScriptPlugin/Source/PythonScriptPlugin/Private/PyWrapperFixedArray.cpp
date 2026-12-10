// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PyWrapperFixedArray.h"
#include "PyWrapperElementEditor.h"
#include "PyWrapperStruct.h"
#include "PyWrapperTypeRegistry.h"
#include "PyConversion.h"
#include "PyReferenceCollector.h"
#include "PyWriteScope.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/UnrealType.h"
#include "UObject/Package.h"
#include "UObject/PropertyPortFlags.h"

#if WITH_PYTHON

/** Python type for FPyWrapperFixedArrayIterator */
extern PyTypeObject PyWrapperFixedArrayIteratorType;

/** Iterator used with fixed-arrays */
struct FPyWrapperFixedArrayIterator
{
	/** Common Python Object */
	PyObject_HEAD

	/** Instance being iterated over */
	FPyWrapperFixedArray* IterInstance;

	/** Current iteration index */
	int32 IterIndex;

	/** New this iterator instance (called via tp_new for Python, or directly in C++) */
	static FPyWrapperFixedArrayIterator* New(PyTypeObject* InType)
	{
		FPyWrapperFixedArrayIterator* Self = (FPyWrapperFixedArrayIterator*)InType->tp_alloc(InType, 0);
		if (Self)
		{
			Self->IterInstance = nullptr;
			Self->IterIndex = 0;
		}
		return Self;
	}

	/** Free this iterator instance (called via tp_dealloc for Python) */
	static void Free(FPyWrapperFixedArrayIterator* InSelf)
	{
		Deinit(InSelf);
		Py_TYPE(InSelf)->tp_free((PyObject*)InSelf);
	}

	/** Initialize this iterator instance (called via tp_init for Python, or directly in C++) */
	static int Init(FPyWrapperFixedArrayIterator* InSelf, FPyWrapperFixedArray* InInstance)
	{
		Deinit(InSelf);

		Py_INCREF(InInstance);
		InSelf->IterInstance = InInstance;
		InSelf->IterIndex = 0;

		return 0;
	}

	/** Deinitialize this iterator instance (called via Init and Free to restore the instance to its New state) */
	static void Deinit(FPyWrapperFixedArrayIterator* InSelf)
	{
		Py_XDECREF(InSelf->IterInstance);
		InSelf->IterInstance = nullptr;
		InSelf->IterIndex = 0;
	}
	
	/** Called to validate the internal state of this iterator instance prior to operating on it (should be called by all functions that expect to operate on an initialized type; will set an error state on failure) */
	static bool ValidateInternalState(FPyWrapperFixedArrayIterator* InSelf)
	{
		if (!InSelf->IterInstance)
		{
			PyUtil::SetPythonError(PyExc_Exception, Py_TYPE(InSelf), TEXT("Internal Error - IterInstance is null!"));
			return false;
		}

		return true;
	}

	/** Get the iterator */
	static FPyWrapperFixedArrayIterator* GetIter(FPyWrapperFixedArrayIterator* InSelf)
	{
		Py_INCREF(InSelf);
		return InSelf;
	}

	/** Return the current value (if any) and advance the iterator */
	static PyObject* IterNext(FPyWrapperFixedArrayIterator* InSelf)
	{
		if (!ValidateInternalState(InSelf))
		{
			return nullptr;
		}

		if (InSelf->IterIndex < FPyWrapperFixedArray::Len(InSelf->IterInstance))
		{
			return FPyWrapperFixedArray::GetItem(InSelf->IterInstance, InSelf->IterIndex++);
		}

		PyErr_SetObject(PyExc_StopIteration, Py_None);
		return nullptr;
	}
};

/** Python type for FPyWrapperFixedArrayElementEditor */
extern PyTypeObject PyWrapperFixedArrayElementEditorType;

/** Python type for FPyWrapperFixedArrayElementEditIterator */
extern PyTypeObject PyWrapperFixedArrayElementEditIteratorType;

template <>
struct TPyWrapperElementEditorTraits<FPyWrapperFixedArray> : public TPyWrapperIndexedElementEditorTraits<FPyWrapperFixedArray, PyUtil::FFixedArrayElementOnScope, TPyWrapperElementEditorTraits<FPyWrapperFixedArray>>
{
	static PyTypeObject* GetEditorType()
	{
		return &PyWrapperFixedArrayElementEditorType;
	}

	static PyTypeObject* GetEditIteratorType()
	{
		return &PyWrapperFixedArrayElementEditIteratorType;
	}

	static const FProperty* GetContainerProp(FPyWrapperFixedArray* InInstance)
	{
		return InInstance->ArrayProp;
	}

	static int32 GetMaxIndex(FPyWrapperFixedArray* InInstance)
	{
		return InInstance->ArrayProp->ArrayDim;
	}

	static void* GetElementPtr(FPyWrapperFixedArray* InInstance, const int32 InIndex)
	{
		// Not using FPyWrapperFixedArray::GetItemPtr, as it asserts that the fixed-array is valid rather than failing
		if (!InInstance->ArrayProp || !InInstance->ArrayInstance || InIndex < 0 || InIndex >= InInstance->ArrayProp->ArrayDim)
		{
			return nullptr;
		}
		return static_cast<uint8*>(InInstance->ArrayInstance) + (InInstance->ArrayProp->GetElementSize() * InIndex);
	}
};

/** Context manager used to edit a fixed-array element */
typedef TPyWrapperElementEditor<FPyWrapperFixedArray> FPyWrapperFixedArrayElementEditor;

/** Iterator used to edit each fixed-array element */
typedef TPyWrapperElementEditIterator<FPyWrapperFixedArray> FPyWrapperFixedArrayElementEditIterator;

void InitializePyWrapperFixedArray(PyGenUtil::FNativePythonModule& ModuleInfo)
{
	if (PyType_Ready(&PyWrapperFixedArrayType) == 0)
	{
		static FPyWrapperFixedArrayMetaData MetaData;
		FPyWrapperFixedArrayMetaData::SetMetaData(&PyWrapperFixedArrayType, &MetaData);
		ModuleInfo.AddType(&PyWrapperFixedArrayType);
	}

	PyType_Ready(&PyWrapperFixedArrayIteratorType);
	PyType_Ready(&PyWrapperFixedArrayElementEditorType);
	PyType_Ready(&PyWrapperFixedArrayElementEditIteratorType);
}

FPyWrapperFixedArray* FPyWrapperFixedArray::New(PyTypeObject* InType)
{
	FPyWrapperFixedArray* Self = (FPyWrapperFixedArray*)FPyWrapperBase::New(InType);
	if (Self)
	{
		new(&Self->OwnerContext) FPyWrapperOwnerContext();
		new(&Self->ArrayProp) PyUtil::FConstPropOnScope();
		Self->ArrayInstance = nullptr;
		Self->bOwnsArrayInstance = false;
		Self->ElementEditorCount = 0;
		Self->BufferExportCount = 0;
		Self->ConversionCount = 0;
	}
	return Self;
}

void FPyWrapperFixedArray::Free(FPyWrapperFixedArray* InSelf)
{
	Deinit(InSelf);

	InSelf->OwnerContext.~FPyWrapperOwnerContext();
	InSelf->ArrayProp.~TPropOnScope();
	FPyWrapperBase::Free(InSelf);
}

int FPyWrapperFixedArray::Init(FPyWrapperFixedArray* InSelf, const PyUtil::FPropertyDef& InPropDef, const int32 InLen)
{
	if (!PyWrapperElementEditorUtil::ValidateNoElementEditors((PyObject*)InSelf, InSelf->ElementEditorCount) || !ValidateCanReallocate(InSelf))
	{
		return -1;
	}

	// Reject a zero length before the engine asserts during property creation, and before Deinit so a failed
	// reinitialization keeps the existing array
	if (InLen <= 0)
	{
		PyUtil::SetPythonError(PyExc_ValueError, InSelf, *FString::Printf(TEXT("A fixed array needs a length of at least 1, not %d"), InLen));
		return -1;
	}

	Deinit(InSelf);

	const int BaseInit = FPyWrapperBase::Init(InSelf);
	if (BaseInit != 0)
	{
		return BaseInit;
	}

	PyUtil::FConstPropOnScope ArrayProp = PyUtil::FConstPropOnScope::OwnedReference(PyUtil::CreateProperty(InPropDef, InLen));
	if (!ArrayProp)
	{
		PyUtil::SetPythonError(PyExc_Exception, InSelf, TEXT("Array property was null during init"));
		return -1;
	}

	// A property's total size is an int32
	if ((int64)ArrayProp->GetElementSize() * InLen > MAX_int32)
	{
		PyUtil::SetPythonError(PyExc_OverflowError, InSelf, *FString::Printf(TEXT("Fixed array of %d elements is too large"), InLen));
		return -1;
	}

	void* ArrayValue = FMemory::Malloc(ArrayProp->GetSize(), ArrayProp->GetMinAlignment());
	ArrayProp->InitializeValue(ArrayValue);

	InSelf->ArrayProp = MoveTemp(ArrayProp);
	InSelf->ArrayInstance = ArrayValue;
	InSelf->bOwnsArrayInstance = true;

	FPyWrapperFixedArrayFactory::Get().MapInstance(InSelf->ArrayInstance, InSelf);
	return 0;
}

int FPyWrapperFixedArray::Init(FPyWrapperFixedArray* InSelf, const FPyWrapperOwnerContext& InOwnerContext, const FProperty* InProp, void* InValue, const EPyConversionMethod InConversionMethod)
{
	InOwnerContext.AssertValidConversionMethod(InConversionMethod);

	if (!PyWrapperElementEditorUtil::ValidateNoElementEditors((PyObject*)InSelf, InSelf->ElementEditorCount) || !ValidateCanReallocate(InSelf))
	{
		return -1;
	}

	Deinit(InSelf);

	const int BaseInit = FPyWrapperBase::Init(InSelf);
	if (BaseInit != 0)
	{
		return BaseInit;
	}

	check(InProp && InValue);

	PyUtil::FConstPropOnScope PropToUse;
	void* ArrayInstanceToUse = nullptr;
	switch (InConversionMethod)
	{
	case EPyConversionMethod::Copy:
	case EPyConversionMethod::Steal:
		{
			PropToUse = PyUtil::FConstPropOnScope::OwnedReference(PyUtil::CreateProperty(InProp));
			if (!PropToUse)
			{
				PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to create property from '%s' (%s)"), *InProp->GetName(), *InProp->GetClass()->GetName()));
				return -1;
			}

			ArrayInstanceToUse = FMemory::Malloc(PropToUse->GetSize(), PropToUse->GetMinAlignment());
			PropToUse->InitializeValue(ArrayInstanceToUse);
			PropToUse->CopyCompleteValue(ArrayInstanceToUse, InValue);
		}
		break;

	case EPyConversionMethod::Reference:
		{
			PropToUse = PyUtil::FConstPropOnScope::ExternalReference(InProp);
			ArrayInstanceToUse = InValue;
		}
		break;

	default:
		checkf(false, TEXT("Unknown EPyConversionMethod"));
		break;
	}

	check(PropToUse && ArrayInstanceToUse);

	InSelf->OwnerContext = InOwnerContext;
	InSelf->ArrayProp = MoveTemp(PropToUse);
	InSelf->ArrayInstance = ArrayInstanceToUse;
	InSelf->bOwnsArrayInstance = InConversionMethod != EPyConversionMethod::Reference;

	FPyWrapperFixedArrayFactory::Get().MapInstance(InSelf->ArrayInstance, InSelf);
	return 0;
}

void FPyWrapperFixedArray::Deinit(FPyWrapperFixedArray* InSelf)
{
	InvalidateOwnedInstance(InSelf);
	InSelf->OwnerContext.Reset();
}

void FPyWrapperFixedArray::InvalidateOwnedInstance(FPyWrapperFixedArray* InSelf)
{
	if (InSelf->ArrayInstance)
	{
		FPyWrapperFixedArrayFactory::Get().UnmapInstance(InSelf->ArrayInstance, InSelf);
	}

	if (InSelf->bOwnsArrayInstance && InSelf->ArrayInstance)
	{
		// Note: If the wrapper is invalidated while buffer views exist, we intentionally leak the elements to avoid crashing on later view accesses.
		// This can only happen if the element struct is purged or replaced while views exist.
		if (ensureMsgf(InSelf->BufferExportCount == 0, TEXT("Leaking the elements of a fixed array invalidated while %d buffer views exist"), InSelf->BufferExportCount))
		{
			if (InSelf->ArrayProp)
			{
				InSelf->ArrayProp->DestroyValue(InSelf->ArrayInstance);
			}
			FMemory::Free(InSelf->ArrayInstance);
		}
	}
	InSelf->ArrayProp.Reset();
	InSelf->ArrayInstance = nullptr;
	InSelf->bOwnsArrayInstance = false;
}

bool FPyWrapperFixedArray::ValidateInternalState(FPyWrapperFixedArray* InSelf)
{
	if (!InSelf->ArrayProp)
	{
		PyUtil::SetPythonError(PyExc_Exception, Py_TYPE(InSelf), TEXT("Internal Error - ArrayProp is null!"));
		return false;
	}

	if (!InSelf->ArrayInstance)
	{
		PyUtil::SetPythonError(PyExc_Exception, Py_TYPE(InSelf), TEXT("Internal Error - ArrayInstance is null!"));
		return false;
	}

	if (!PyUtil::IsWrappedValueMemoryValid((PyObject*)InSelf))
	{
		PyUtil::SetPythonError(PyExc_Exception, Py_TYPE(InSelf), TEXT("Fixed array is no longer valid as the object that owns it has been destroyed"));
		return false;
	}

	return true;
}

bool FPyWrapperFixedArray::ValidateCanReallocate(FPyWrapperFixedArray* InSelf)
{
	if (InSelf->ConversionCount > 0)
	{
		PyUtil::SetPythonError(PyExc_RuntimeError, InSelf, TEXT("Fixed array cannot be re-initialized while a value is being converted for it"));
		return false;
	}

	if (InSelf->BufferExportCount > 0)
	{
		PyUtil::SetPythonError(PyExc_BufferError, InSelf, *FString::Printf(TEXT("Fixed array cannot be re-initialized while %d buffer views (eg, numpy arrays from numpy.asarray) refer to its memory; delete those views, or use numpy.array(x) to work on a copy"), InSelf->BufferExportCount));
		return false;
	}

	return true;
}

FPyWrapperFixedArray* FPyWrapperFixedArray::CastPyObject(PyObject* InPyObject, FPyConversionResult* OutCastResult)
{
	SetOptionalPyConversionResult(FPyConversionResult::Failure(), OutCastResult);

	if (PyObject_TypeCheck(InPyObject, &PyWrapperFixedArrayType))
	{
		if (!ValidateInternalState((FPyWrapperFixedArray*)InPyObject))
		{
			return nullptr;
		}

		SetOptionalPyConversionResult(FPyConversionResult::Success(), OutCastResult);

		Py_INCREF(InPyObject);
		return (FPyWrapperFixedArray*)InPyObject;
	}

	return nullptr;
}

FPyWrapperFixedArray* FPyWrapperFixedArray::CastPyObject(PyObject* InPyObject, PyTypeObject* InType, const PyUtil::FPropertyDef& InPropDef, FPyConversionResult* OutCastResult)
{
	SetOptionalPyConversionResult(FPyConversionResult::Failure(), OutCastResult);

	if (PyObject_TypeCheck(InPyObject, InType) && (InType == &PyWrapperFixedArrayType || PyObject_TypeCheck(InPyObject, &PyWrapperFixedArrayType)))
	{
		FPyWrapperFixedArray* Self = (FPyWrapperFixedArray*)InPyObject;
		if (!ValidateInternalState(Self))
		{
			return nullptr;
		}

		const PyUtil::FPropertyDef SelfPropDef = Self->ArrayProp.Get();
		if (SelfPropDef == InPropDef)
		{
			SetOptionalPyConversionResult(FPyConversionResult::Success(), OutCastResult);

			Py_INCREF(Self);
			return Self;
		}

		FPyWrapperFixedArrayPtr NewArray = FPyWrapperFixedArrayPtr::StealReference(FPyWrapperFixedArray::New(InType));
		if (FPyWrapperFixedArray::Init(NewArray, InPropDef, Self->ArrayProp->ArrayDim) != 0)
		{
			return nullptr;
		}

		// Attempt to convert the entries in the array to the native format of the new array
		FString ExportedEntry;
		for (int32 ArrIndex = 0; ArrIndex < NewArray->ArrayProp->ArrayDim; ++ArrIndex)
		{
			ExportedEntry.Reset();
			if (!Self->ArrayProp->ExportText_Direct(ExportedEntry, GetItemPtr(Self, ArrIndex), GetItemPtr(Self, ArrIndex), nullptr, PPF_None))
			{
				PyUtil::SetPythonError(PyExc_Exception, Self, *FString::Printf(TEXT("Failed to export text for property '%s' (%s) at index %d"), *Self->ArrayProp->GetName(), *Self->ArrayProp->GetClass()->GetName(), ArrIndex));
				return nullptr;
			}

			if (!NewArray->ArrayProp->ImportText_Direct(*ExportedEntry, GetItemPtr(NewArray, ArrIndex), nullptr, PPF_None))
			{
				PyUtil::SetPythonError(PyExc_Exception, Self, *FString::Printf(TEXT("Failed to import text '%s' for property '%s' (%s) at index %d"), *ExportedEntry, *NewArray->ArrayProp->GetName(), *NewArray->ArrayProp->GetClass()->GetName(), ArrIndex));
				return nullptr;
			}
		}

		SetOptionalPyConversionResult(FPyConversionResult::SuccessWithCoercion(), OutCastResult);
		return NewArray.Release();
	}

	// Attempt a direct copy from a buffer (eg, a numpy array) whose items match the element layout
	{
		FPyWrapperFixedArrayPtr NewArray;
		const int CopyResult = PyUtil::CopyMatchingBufferToContainer(InPyObject, InPropDef, [InType, &InPropDef, &NewArray](const int32 InElementCount, TConstArrayView64<uint8> InElementData) -> bool
		{
			if (InElementCount == 0)
			{
				PyUtil::SetPythonError(PyExc_ValueError, InType, TEXT("Cannot create a fixed array from an empty buffer"));
				return false;
			}

			NewArray = FPyWrapperFixedArrayPtr::StealReference(FPyWrapperFixedArray::New(InType));
			if (FPyWrapperFixedArray::Init(NewArray, InPropDef, InElementCount) != 0)
			{
				return false;
			}

			FMemory::Memcpy(NewArray->ArrayInstance, InElementData.GetData(), InElementData.Num());
			return true;
		}, *PyUtil::GetErrorContext(InType));

		if (CopyResult < 0)
		{
			return nullptr;
		}
		if (CopyResult > 0)
		{
			SetOptionalPyConversionResult(FPyConversionResult::SuccessWithCoercion(), OutCastResult);
			return NewArray.Release();
		}
	}

	// Attempt conversion from any iterable sequence type that has a defined length
	if (!PyUtil::IsMappingType(InPyObject))
	{
		const Py_ssize_t SequenceLen = PyObject_Length(InPyObject);
		if (SequenceLen != -1)
		{
			if (PyUtil::ValidateContainerLen(SequenceLen, *PyUtil::GetErrorContext(InType)) != 0)
			{
				return nullptr;
			}

			FPyObjectPtr PyObjIter = FPyObjectPtr::StealReference(PyObject_GetIter(InPyObject));
			if (PyObjIter)
			{
				FPyWrapperFixedArrayPtr NewArray = FPyWrapperFixedArrayPtr::StealReference(FPyWrapperFixedArray::New(InType));
				if (FPyWrapperFixedArray::Init(NewArray, InPropDef, SequenceLen) != 0)
				{
					return nullptr;
				}

				for (Py_ssize_t SequenceIndex = 0; SequenceIndex < SequenceLen; ++SequenceIndex)
				{
					FPyObjectPtr SequenceItem = FPyObjectPtr::StealReference(PyIter_Next(PyObjIter));
					if (!SequenceItem)
					{
						return nullptr;
					}

					if (!PyConversion::NativizeProperty_Direct(SequenceItem, NewArray->ArrayProp, GetItemPtr(NewArray, SequenceIndex)))
					{
						return nullptr;
					}
				}

				SetOptionalPyConversionResult(FPyConversionResult::SuccessWithCoercion(), OutCastResult);
				return NewArray.Release();
			}
		}
	}

	return nullptr;
}

void* FPyWrapperFixedArray::GetItemPtr(FPyWrapperFixedArray* InSelf, Py_ssize_t InIndex)
{
	check(ValidateInternalState(InSelf));
	check(InIndex >= 0 && InIndex < InSelf->ArrayProp->ArrayDim);

	// This doesn't use ContainerPtrToValuePtr as the ArrayInstance has already been adjusted to 
	// point to the first element in the array and we just need to adjust it for the element size
	return static_cast<uint8*>(InSelf->ArrayInstance) + (InSelf->ArrayProp->GetElementSize() * InIndex);
}

Py_ssize_t FPyWrapperFixedArray::Len(FPyWrapperFixedArray* InSelf)
{
	if (!ValidateInternalState(InSelf))
	{
		return -1;
	}

	return InSelf->ArrayProp->ArrayDim;
}

PyObject* FPyWrapperFixedArray::GetItem(FPyWrapperFixedArray* InSelf, Py_ssize_t InIndex, const bool bInSetOwner)
{
	if (!ValidateInternalState(InSelf))
	{
		return nullptr;
	}

	const Py_ssize_t ResolvedIndex = PyUtil::ResolveContainerIndexParam(InIndex, InSelf->ArrayProp->ArrayDim);
	if (PyUtil::ValidateContainerIndexParam(ResolvedIndex, InSelf->ArrayProp->ArrayDim, InSelf->ArrayProp, *PyUtil::GetErrorContext(InSelf)) != 0)
	{
		return nullptr;
	}

	PyObject* PyItemObj = nullptr;
	if (!PyConversion::PythonizeProperty_Direct(InSelf->ArrayProp, GetItemPtr(InSelf, ResolvedIndex), PyItemObj, EPyConversionMethod::Copy, bInSetOwner ? (PyObject*)InSelf : nullptr))
	{
		PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert property '%s' (%s) at index %zd"), *InSelf->ArrayProp->GetName(), *InSelf->ArrayProp->GetClass()->GetName(), ResolvedIndex));
		return nullptr;
	}
	if (!bInSetOwner)
	{
		FPyWrapperStruct::MarkCopySource(PyItemObj, EPyWrapperStructCopySource::ContainerElement);
	}
	return PyItemObj;
}

int FPyWrapperFixedArray::SetItem(FPyWrapperFixedArray* InSelf, Py_ssize_t InIndex, PyObject* InValue)
{
	if (!ValidateInternalState(InSelf))
	{
		return -1;
	}

	PYUTIL_BEGIN_CONTAINER_WRITE(WriteScope, InSelf, PyUtil::FWriteScope::EContainerWrite::Store, -1)

	const Py_ssize_t ResolvedIndex = PyUtil::ResolveContainerIndexParam(InIndex, InSelf->ArrayProp->ArrayDim);
	const int ValidateIndexResult = PyUtil::ValidateContainerIndexParam(ResolvedIndex, InSelf->ArrayProp->ArrayDim, InSelf->ArrayProp, *PyUtil::GetErrorContext(InSelf));
	if (ValidateIndexResult != 0)
	{
		return ValidateIndexResult;
	}

	// Keep the conversion's script from freeing the element by re-initializing the fixed array
	TScopeCounter<int32> ConversionScope(InSelf->ConversionCount);
	if (!PyConversion::NativizeProperty_Direct(InValue, InSelf->ArrayProp, GetItemPtr(InSelf, ResolvedIndex)))
	{
		PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Failed to convert property '%s' (%s) at index %zd"), *InSelf->ArrayProp->GetName(), *InSelf->ArrayProp->GetClass()->GetName(), ResolvedIndex));
		WriteScope.RaiseIfDenied(InSelf);
		return -1;
	}

	return 0;
}

int FPyWrapperFixedArray::Contains(FPyWrapperFixedArray* InSelf, PyObject* InValue)
{
	if (!ValidateInternalState(InSelf))
	{
		return -1;
	}

	TScopeCounter<int32> ConversionScope(InSelf->ConversionCount);
	PyUtil::FFixedArrayElementOnScope ContainerEntryValue(InSelf->ArrayProp);
	if (!ContainerEntryValue.IsValid())
	{
		return -1;
	}

	if (!ContainerEntryValue.SetValue(InValue, *PyUtil::GetErrorContext(InSelf)))
	{
		return -1;
	}

	for (int32 ArrIndex = 0; ArrIndex < InSelf->ArrayProp->ArrayDim; ++ArrIndex)
	{
		if (ContainerEntryValue.GetProp()->Identical(GetItemPtr(InSelf, ArrIndex), ContainerEntryValue.GetValue()))
		{
			return 1;
		}
	}

	return 0;
}

FPyWrapperFixedArray* FPyWrapperFixedArray::Concat(FPyWrapperFixedArray* InSelf, PyObject* InOther)
{
	if (!ValidateInternalState(InSelf))
	{
		return nullptr;
	}

	const PyUtil::FPropertyDef SelfPropDef = InSelf->ArrayProp.Get();
	TScopeCounter<int32> ConversionScope(InSelf->ConversionCount);
	FPyWrapperFixedArrayPtr Other = FPyWrapperFixedArrayPtr::StealReference(FPyWrapperFixedArray::CastPyObject(InOther, &PyWrapperFixedArrayType, SelfPropDef));
	if (!Other)
	{
		PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Cannot concatenate types '%s' and '%s' together"), *PyUtil::GetFriendlyTypename(InSelf), *PyUtil::GetFriendlyTypename(InOther)));
		return nullptr;
	}

	const int32 NewArrayLen = InSelf->ArrayProp->ArrayDim + Other->ArrayProp->ArrayDim;
	FPyWrapperFixedArrayPtr NewArray = FPyWrapperFixedArrayPtr::StealReference(FPyWrapperFixedArray::New(Py_TYPE(InSelf)));
	if (FPyWrapperFixedArray::Init(NewArray, SelfPropDef, NewArrayLen) != 0)
	{
		return nullptr;
	}

	int32 NewArrayIndex = 0;
	for (int32 ArrIndex = 0; ArrIndex < InSelf->ArrayProp->ArrayDim; ++ArrIndex, ++NewArrayIndex)
	{
		InSelf->ArrayProp->CopySingleValue(GetItemPtr(NewArray, NewArrayIndex), GetItemPtr(InSelf, ArrIndex));
	}
	for (int32 ArrIndex = 0; ArrIndex < Other->ArrayProp->ArrayDim; ++ArrIndex, ++NewArrayIndex)
	{
		Other->ArrayProp->CopySingleValue(GetItemPtr(NewArray, NewArrayIndex), GetItemPtr(Other, ArrIndex));
	}
	return NewArray.Release();
}

FPyWrapperFixedArray* FPyWrapperFixedArray::Repeat(FPyWrapperFixedArray* InSelf, Py_ssize_t InMultiplier)
{
	if (!ValidateInternalState(InSelf))
	{
		return nullptr;
	}

	if (InMultiplier <= 0)
	{
		PyUtil::SetPythonError(PyExc_Exception, InSelf, TEXT("Multiplier must be greater than zero"));
		return nullptr;
	}

	const PyUtil::FPropertyDef SelfPropDef = InSelf->ArrayProp.Get();
	// The multiplier is clamped so that the multiplication can't overflow, as any larger multiplier is also out-of-range
	const int64 NewArrayLen = (int64)InSelf->ArrayProp->ArrayDim * FMath::Min((int64)InMultiplier, (int64)MAX_int32 + 1);
	if (PyUtil::ValidateContainerLen(NewArrayLen, *PyUtil::GetErrorContext(InSelf)) != 0)
	{
		return nullptr;
	}

	FPyWrapperFixedArrayPtr NewArray = FPyWrapperFixedArrayPtr::StealReference(FPyWrapperFixedArray::New(Py_TYPE(InSelf)));
	if (FPyWrapperFixedArray::Init(NewArray, SelfPropDef, (int32)NewArrayLen) != 0)
	{
		return nullptr;
	}

	for (int32 NewArrayIndex = 0; NewArrayIndex < (int32)NewArrayLen; ++NewArrayIndex)
	{
		InSelf->ArrayProp->CopySingleValue(GetItemPtr(NewArray, NewArrayIndex), GetItemPtr(InSelf, NewArrayIndex % InSelf->ArrayProp->ArrayDim));
	}
	return NewArray.Release();
}

PyTypeObject InitializePyWrapperFixedArrayType()
{
	struct FFuncs
	{
		static PyObject* New(PyTypeObject* InType, PyObject* InArgs, PyObject* InKwds)
		{
			return (PyObject*)FPyWrapperFixedArray::New(InType);
		}

		static void Dealloc(FPyWrapperFixedArray* InSelf)
		{
			FPyWrapperFixedArray::Free(InSelf);
		}

		static int Init(FPyWrapperFixedArray* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			PyObject* PyTypeObj = nullptr;
			PyObject* PyLenObj = nullptr;

			static const char *ArgsKwdList[] = { "type", "len", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "OO:call", (char**)ArgsKwdList, &PyTypeObj, &PyLenObj))
			{
				return -1;
			}

			PyUtil::FPropertyDef ArrayPropDef;
			const int ValidateTypeResult = PyUtil::ValidateContainerTypeParam(PyTypeObj, ArrayPropDef, "type", *PyUtil::GetErrorContext(Py_TYPE(InSelf)));
			if (ValidateTypeResult != 0)
			{
				return ValidateTypeResult;
			}

			int32 ArrayLen = 0;
			const int ValidateLenResult = PyUtil::ValidateContainerLenParam(PyLenObj, ArrayLen, "len", *PyUtil::GetErrorContext(Py_TYPE(InSelf)));
			if (ValidateLenResult != 0)
			{
				return ValidateLenResult;
			}

			return FPyWrapperFixedArray::Init(InSelf, ArrayPropDef, ArrayLen);
		}

		static PyObject* Str(FPyWrapperFixedArray* InSelf)
		{
			if (!FPyWrapperFixedArray::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			FString ExportedArray;
			for (int32 ArrayIndex = 0; ArrayIndex < InSelf->ArrayProp->ArrayDim; ++ArrayIndex)
			{
				if (ArrayIndex > 0)
				{
					ExportedArray += TEXT(", ");
				}
				ExportedArray += PyUtil::GetFriendlyPropertyValue(InSelf->ArrayProp, FPyWrapperFixedArray::GetItemPtr(InSelf, ArrayIndex), PPF_Delimited | PPF_IncludeTransient);
			}
			return PyUnicode_FromFormat("[%s]", TCHAR_TO_UTF8(*ExportedArray));
		}

		static PyObject* RichCmp(FPyWrapperFixedArray* InSelf, PyObject* InOther, int InOp)
		{
			if (!FPyWrapperFixedArray::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			const PyUtil::FPropertyDef SelfPropDef = InSelf->ArrayProp.Get();
			TScopeCounter<int32> ConversionScope(InSelf->ConversionCount);
			FPyWrapperFixedArrayPtr Other = FPyWrapperFixedArrayPtr::StealReference(FPyWrapperFixedArray::CastPyObject(InOther, &PyWrapperFixedArrayType, SelfPropDef));
			if (!Other)
			{
				// The failed cast may have set an error state, which must be cleared as returning NotImplemented is not an error (unless the error must propagate regardless)
				if (!PyUtil::ClearFailedCastError())
				{
					return nullptr;
				}
				Py_INCREF(Py_NotImplemented);
				return Py_NotImplemented;
			}

			if (InOp != Py_EQ && InOp != Py_NE)
			{
				PyUtil::SetPythonError(PyExc_TypeError, InSelf, TEXT("Only == and != comparison is supported"));
				return nullptr;
			}

			bool bIsIdentical = InSelf->ArrayProp->ArrayDim == Other->ArrayProp->ArrayDim;
			for (int32 ArrayIndex = 0; bIsIdentical && ArrayIndex < InSelf->ArrayProp->ArrayDim; ++ArrayIndex)
			{
				bIsIdentical &= InSelf->ArrayProp->Identical_InContainer(InSelf->ArrayInstance, Other->ArrayInstance, ArrayIndex, PPF_None);
			}

			return PyBool_FromLong(InOp == Py_EQ ? bIsIdentical : !bIsIdentical);
		}

		static PyUtil::FPyHashType Hash(FPyWrapperFixedArray* InSelf)
		{
			if (!FPyWrapperFixedArray::ValidateInternalState(InSelf))
			{
				return -1;
			}

			if (InSelf->ArrayProp->HasAnyPropertyFlags(CPF_HasGetValueTypeHash))
			{
				uint32 ArrayHash = 0;
				for (int32 ArrayIndex = 0; ArrayIndex < InSelf->ArrayProp->ArrayDim; ++ArrayIndex)
				{
					ArrayHash = HashCombine(ArrayHash, InSelf->ArrayProp->GetValueTypeHash(FPyWrapperFixedArray::GetItemPtr(InSelf, ArrayIndex)));
				}
				return (PyUtil::FPyHashType)(ArrayHash != -1 ? ArrayHash : 0);
			}

			PyUtil::SetPythonError(PyExc_Exception, InSelf, TEXT("Type cannot be hashed"));
			return -1;
		}

		static PyObject* GetIter(FPyWrapperFixedArray* InSelf)
		{
			typedef TPyPtr<FPyWrapperFixedArrayIterator> FPyWrapperFixedArrayIteratorPtr;

			if (!FPyWrapperFixedArray::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			FPyWrapperFixedArrayIteratorPtr NewIter = FPyWrapperFixedArrayIteratorPtr::StealReference(FPyWrapperFixedArrayIterator::New(&PyWrapperFixedArrayIteratorType));
			if (FPyWrapperFixedArrayIterator::Init(NewIter, InSelf) != 0)
			{
				return nullptr;
			}

			return (PyObject*)NewIter.Release();
		}
	};

	struct FSequenceFuncs
	{
		static Py_ssize_t Len(FPyWrapperFixedArray* InSelf)
		{
			return FPyWrapperFixedArray::Len(InSelf);
		}

		static PyObject* GetItem(FPyWrapperFixedArray* InSelf, Py_ssize_t InIndex)
		{
			return FPyWrapperFixedArray::GetItem(InSelf, InIndex);
		}

		static int SetItem(FPyWrapperFixedArray* InSelf, Py_ssize_t InIndex, PyObject* InValue)
		{
			return FPyWrapperFixedArray::SetItem(InSelf, InIndex, InValue);
		}

		static int Contains(FPyWrapperFixedArray* InSelf, PyObject* InValue)
		{
			return FPyWrapperFixedArray::Contains(InSelf, InValue);
		}

		static PyObject* Concat(FPyWrapperFixedArray* InSelf, PyObject* InOther)
		{
			return (PyObject*)FPyWrapperFixedArray::Concat(InSelf, InOther);
		}

		static PyObject* Repeat(FPyWrapperFixedArray* InSelf, Py_ssize_t InMultiplier)
		{
			return (PyObject*)FPyWrapperFixedArray::Repeat(InSelf, InMultiplier);
		}

		static PyObject* GetSlice(FPyWrapperFixedArray* InSelf, Py_ssize_t InSliceStart, Py_ssize_t InSliceStop)
		{
			if (!FPyWrapperFixedArray::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			const Py_ssize_t ResolvedSliceStart = PyUtil::ResolveContainerIndexParam(InSliceStart, InSelf->ArrayProp->ArrayDim);
			const Py_ssize_t ResolvedSliceStop = PyUtil::ResolveContainerIndexParam(InSliceStop, InSelf->ArrayProp->ArrayDim);
			const Py_ssize_t SliceLen = ResolvedSliceStop - ResolvedSliceStart;
			if (SliceLen <= 0)
			{
				PyUtil::SetPythonError(PyExc_Exception, InSelf, TEXT("Slice length must be greater than zero"));
				return nullptr;
			}

			const PyUtil::FPropertyDef SelfPropDef = InSelf->ArrayProp.Get();
			FPyWrapperFixedArrayPtr NewArray = FPyWrapperFixedArrayPtr::StealReference(FPyWrapperFixedArray::New(Py_TYPE(InSelf)));
			if (FPyWrapperFixedArray::Init(NewArray, SelfPropDef, SliceLen) != 0)
			{
				return nullptr;
			}

			for (Py_ssize_t ArrIndex = ResolvedSliceStart; ArrIndex < ResolvedSliceStop; ++ArrIndex)
			{
				InSelf->ArrayProp->CopySingleValue(FPyWrapperFixedArray::GetItemPtr(NewArray, ArrIndex - ResolvedSliceStart), FPyWrapperFixedArray::GetItemPtr(InSelf, ArrIndex));
			}
			return (PyObject*)NewArray.Release();
		}
	};

	struct FMappingFuncs
	{
		static PyObject* GetItem(FPyWrapperFixedArray* InSelf, PyObject* InIndexer)
		{
			if (!FPyWrapperFixedArray::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			// Array types support numeric and slice based indexing
			int32 Index = 0;
			const FPyConversionResult IndexResult = PyConversion::Nativize(InIndexer, Index, PyConversion::ESetErrorState::No);
			if (IndexResult.IsOutOfRange())
			{
				PyUtil::SetPythonError(PyExc_OverflowError, InSelf, *FString::Printf(TEXT("Indexer '%s' is out of range for 'int32'"), *PyUtil::GetFriendlyTypename(InIndexer)));
				return nullptr;
			}
			if (IndexResult)
			{
				return FPyWrapperFixedArray::GetItem(InSelf, (Py_ssize_t)Index);
			}

			if (PySlice_Check(InIndexer))
			{
				Py_ssize_t SliceStart = 0;
				Py_ssize_t SliceStop = 0;
				Py_ssize_t SliceStep = 0;
				Py_ssize_t SliceLen = 0;
				if (PySlice_GetIndicesEx((PyUtil::FPySliceType*)InIndexer, FPyWrapperFixedArray::Len(InSelf), &SliceStart, &SliceStop, &SliceStep, &SliceLen) != 0)
				{
					return nullptr;
				}
				if (SliceStep == 1)
				{
					return FSequenceFuncs::GetSlice(InSelf, SliceStart, SliceStop);
				}
				else
				{
					PyUtil::SetPythonError(PyExc_Exception, InSelf, TEXT("Slice step must be 1"));
					return nullptr;
				}
			}

			PyUtil::SetPythonError(PyExc_Exception, InSelf, *FString::Printf(TEXT("Indexer '%s' was invalid for '%s' (%s)"), *PyUtil::GetFriendlyTypename(InIndexer), *InSelf->ArrayProp->GetName(), *InSelf->ArrayProp->GetClass()->GetName()));
			return nullptr;
		}
	};

	struct FBufferFuncs
	{
		static int GetBuffer(FPyWrapperFixedArray* InSelf, Py_buffer* OutView, int InFlags)
		{
			OutView->obj = nullptr;

			if (!FPyWrapperFixedArray::ValidateInternalState(InSelf))
			{
				return -1;
			}

			// The owner can be destroyed while a view of its memory exists
			if (!InSelf->bOwnsArrayInstance)
			{
				PyUtil::SetPythonError(PyExc_BufferError, InSelf, TEXT("Fixed array references memory owned by another object, so cannot provide a buffer view (use copy() first)"));
				return -1;
			}

			// Writes through a view bypass the edit checks made against the owner
			const bool bReadOnly = InSelf->OwnerContext.HasOwner();
			if (bReadOnly && (InFlags & PyBUF_WRITABLE))
			{
				PyUtil::SetPythonError(PyExc_BufferError, InSelf, TEXT("Fixed array has an owner that validates edits, so can only provide a read-only buffer view"));
				return -1;
			}

			if (PyUtil::FillContainerBufferView((PyObject*)InSelf, InSelf->ArrayProp, InSelf->ArrayInstance, InSelf->ArrayProp->ArrayDim, bReadOnly, OutView, InFlags) != 0)
			{
				return -1;
			}

			++InSelf->BufferExportCount;
			return 0;
		}

		static void ReleaseBuffer(FPyWrapperFixedArray* InSelf, Py_buffer* InView)
		{
			PyUtil::ReleaseContainerBufferView(InView);
			--InSelf->BufferExportCount;
		}
	};

	struct FMethods
	{
		// This is for type hinting, to make the class appears as a generic (https://peps.python.org/pep-0560/) and support hinting like 'a: unreal.FixedArray[int] = unreal.FixedArray(int)'
		static PyObject* GetClassItem(PyObject* Type, PyObject* Item)
		{
			Py_INCREF(Type);
			return Type;
		}

		static PyObject* Cast(PyTypeObject* InType, PyObject* InArgs, PyObject* InKwds)
		{
			PyObject* PyTypeObj = nullptr;
			PyObject* PyObj = nullptr;

			static const char *ArgsKwdList[] = { "type", "obj", nullptr };
			if (PyArg_ParseTupleAndKeywords(InArgs, InKwds, "OO:call", (char**)ArgsKwdList, &PyTypeObj, &PyObj))
			{
				PyUtil::FPropertyDef ArrayPropDef;
				if (PyUtil::ValidateContainerTypeParam(PyTypeObj, ArrayPropDef, "type", *PyUtil::GetErrorContext(InType)) != 0)
				{
					return nullptr;
				}

				PyObject* PyCastResult = (PyObject*)FPyWrapperFixedArray::CastPyObject(PyObj, InType, ArrayPropDef);
				if (!PyCastResult)
				{
					PyUtil::SetPythonError(PyExc_TypeError, InType, *FString::Printf(TEXT("Cannot cast type '%s' to '%s'"), *PyUtil::GetFriendlyTypename(PyObj), *PyUtil::GetFriendlyTypename(InType)));
				}
				return PyCastResult;
			}

			return nullptr;
		}

		static PyObject* Copy(FPyWrapperFixedArray* InSelf)
		{
			if (!FPyWrapperFixedArray::ValidateInternalState(InSelf))
			{
				return nullptr;
			}

			return (PyObject*)FPyWrapperFixedArrayFactory::Get().CreateInstance(InSelf->ArrayInstance, InSelf->ArrayProp, FPyWrapperOwnerContext(), EPyConversionMethod::Copy);
		}
	};

	// NOTE: _ElemType = typing.TypeVar('_ElemType') and TYpe is defined in the typing Python module.
	static PyMethodDef PyMethods[] = {
		{ "__class_getitem__", PyCFunctionCast(FMethods::GetClassItem), METH_O|METH_CLASS, "__class_getitem__(cls, item: _ElemType) -- implemented for type hinting purpose only" },
		{ "cast", PyCFunctionCast(&FMethods::Cast), METH_VARARGS | METH_KEYWORDS | METH_CLASS, "cast(cls, type: Type[_ElemType], obj: object) -> FixedArray[_ElemType] -- cast the given object to this Unreal fixed-array type" },
		{ "__copy__", PyCFunctionCast(&FMethods::Copy), METH_NOARGS, "__copy__(self) -> FixedArray[_ElemType] -- copy this Unreal fixed-array" },
		{ "copy", PyCFunctionCast(&FMethods::Copy), METH_NOARGS, "copy(self) -> FixedArray[_ElemType] -- copy this Unreal fixed-array" },
		{ "edit", PyCFunctionCast(&FPyWrapperFixedArrayElementEditor::Edit), METH_VARARGS | METH_KEYWORDS, "edit(self, index: int, notify_mode: PropertyAccessChangeNotifyMode = PropertyAccessChangeNotifyMode.DEFAULT) -> ContextManager[Any] -- get a context manager that binds an editor for the value at the given index in this Unreal fixed-array, whose 'value' attribute is a copy that's written back when the 'with' block exits without raising, emitting change notifications for the owner of this Unreal fixed-array according to notify_mode (by default, only if the value changed) (edits to a struct copy are validated against the owner of this Unreal fixed-array; raises RuntimeError and discards the edit if the value was changed since the editor was created)" },
		{ "edit_each", PyCFunctionCast(&FPyWrapperFixedArrayElementEditIterator::EditEach), METH_VARARGS | METH_KEYWORDS, "edit_each(self, notify_mode: PropertyAccessChangeNotifyMode = PropertyAccessChangeNotifyMode.DEFAULT) -> Iterator[ContextManager[Any]] -- get an iterator that yields a context manager for each value in this Unreal fixed-array, which binds an editor whose 'value' attribute is a copy of the value (made when the editor is entered) that's written back when the 'with' block exits without raising, emitting change notifications for the owner of this Unreal fixed-array according to notify_mode (by default, only if the value changed) (edits to a struct copy are validated against the owner of this Unreal fixed-array; raises RuntimeError and discards the edit if the value was changed since the editor was created)" },
		{ "modify", PyCFunctionCast(&FPyWrapperFixedArrayElementEditor::Modify), METH_VARARGS | METH_KEYWORDS, "modify(self, index: int, func: Callable[[Any], None], notify_mode: PropertyAccessChangeNotifyMode = PropertyAccessChangeNotifyMode.DEFAULT) -> None -- call func with an editor whose 'value' attribute is a copy of the value at the given index in this Unreal fixed-array, and write it back if func doesn't raise, emitting change notifications for the owner of this Unreal fixed-array according to notify_mode (by default, only if the value changed) (edits to a struct copy are validated against the owner of this Unreal fixed-array; raises RuntimeError and discards the edit if the value was changed since the editor was created)" },
		{ nullptr, nullptr, 0, nullptr }
	};

	PyTypeObject PyType = {
		PyVarObject_HEAD_INIT(nullptr, 0)
		"FixedArray", /* tp_name */
		sizeof(FPyWrapperFixedArray), /* tp_basicsize */
	};

	PyType.tp_base = &PyWrapperBaseType;
	PyType.tp_new = (newfunc)&FFuncs::New;
	PyType.tp_dealloc = (destructor)&FFuncs::Dealloc;
	PyType.tp_init = (initproc)&FFuncs::Init;
	PyType.tp_str = (reprfunc)&FFuncs::Str;
	PyType.tp_richcompare = (richcmpfunc)&FFuncs::RichCmp;
	PyType.tp_hash = (hashfunc)&FFuncs::Hash;
	PyType.tp_iter = (getiterfunc)&FFuncs::GetIter;

	PyType.tp_methods = PyMethods;

	PyType.tp_flags = Py_TPFLAGS_DEFAULT;
	PyType.tp_doc = "Type for all Unreal exposed fixed-array instances. memoryview(x) and numpy.asarray(x) give zero-copy views of fixed-arrays of numbers or numeric structs (eg, Vector). "
		"A fixed-array obtained from a property must be copied (x.copy()) before it can be viewed.";

	static PySequenceMethods PySequence;
	PySequence.sq_length = (lenfunc)&FSequenceFuncs::Len;
	PySequence.sq_item = (ssizeargfunc)&FSequenceFuncs::GetItem;
	PySequence.sq_ass_item = (ssizeobjargproc)&FSequenceFuncs::SetItem;
	PySequence.sq_contains = (objobjproc)&FSequenceFuncs::Contains;
	PySequence.sq_concat = (binaryfunc)&FSequenceFuncs::Concat;
	PySequence.sq_repeat = (ssizeargfunc)&FSequenceFuncs::Repeat;

	static PyMappingMethods PyMapping;
	PyMapping.mp_subscript = (binaryfunc)&FMappingFuncs::GetItem;

	static PyBufferProcs PyBuffer;
	PyBuffer.bf_getbuffer = (getbufferproc)&FBufferFuncs::GetBuffer;
	PyBuffer.bf_releasebuffer = (releasebufferproc)&FBufferFuncs::ReleaseBuffer;

	PyType.tp_as_sequence = &PySequence;
	PyType.tp_as_mapping = &PyMapping;
	PyType.tp_as_buffer = &PyBuffer;

	return PyType;
}

PyTypeObject InitializePyWrapperFixedArrayIteratorType()
{
	struct FFuncs
	{
		static PyObject* New(PyTypeObject* InType, PyObject* InArgs, PyObject* InKwds)
		{
			return (PyObject*)FPyWrapperFixedArrayIterator::New(InType);
		}

		static void Dealloc(FPyWrapperFixedArrayIterator* InSelf)
		{
			FPyWrapperFixedArrayIterator::Free(InSelf);
		}

		static int Init(FPyWrapperFixedArrayIterator* InSelf, PyObject* InArgs, PyObject* InKwds)
		{
			PyObject* PyObj = nullptr;
			if (!PyArg_ParseTuple(InArgs, "O:call", &PyObj))
			{
				return -1;
			}

			if (!PyObject_TypeCheck(PyObj, &PyWrapperFixedArrayType))
			{
				PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("Cannot initialize '%s' with an instance of '%s'"), *PyUtil::GetFriendlyTypename(InSelf), *PyUtil::GetFriendlyTypename(PyObj)));
				return -1;
			}

			return FPyWrapperFixedArrayIterator::Init(InSelf, (FPyWrapperFixedArray*)PyObj);
		}

		static FPyWrapperFixedArrayIterator* GetIter(FPyWrapperFixedArrayIterator* InSelf)
		{
			return FPyWrapperFixedArrayIterator::GetIter(InSelf);
		}

		static PyObject* IterNext(FPyWrapperFixedArrayIterator* InSelf)
		{
			return FPyWrapperFixedArrayIterator::IterNext(InSelf);
		}
	};

	PyTypeObject PyType = {
		PyVarObject_HEAD_INIT(nullptr, 0)
		"FixedArrayIterator", /* tp_name */
		sizeof(FPyWrapperFixedArrayIterator), /* tp_basicsize */
	};

	PyType.tp_new = (newfunc)&FFuncs::New;
	PyType.tp_dealloc = (destructor)&FFuncs::Dealloc;
	PyType.tp_init = (initproc)&FFuncs::Init;
	PyType.tp_iter = (getiterfunc)&FFuncs::GetIter;
	PyType.tp_iternext = (iternextfunc)&FFuncs::IterNext;

	PyType.tp_flags = Py_TPFLAGS_DEFAULT;
	PyType.tp_doc = "Type for all Unreal exposed fixed-array iterators";

	return PyType;
}

PyTypeObject PyWrapperFixedArrayType = InitializePyWrapperFixedArrayType();
PyTypeObject PyWrapperFixedArrayIteratorType = InitializePyWrapperFixedArrayIteratorType();
PyTypeObject PyWrapperFixedArrayElementEditorType = InitializePyWrapperElementEditorType<FPyWrapperFixedArray>("FixedArrayElementEditor", "Type for all Unreal exposed fixed-array element editors");
PyTypeObject PyWrapperFixedArrayElementEditIteratorType = InitializePyWrapperElementEditIteratorType<FPyWrapperFixedArray>("FixedArrayElementEditIterator", "Type for all Unreal exposed fixed-array element edit iterators");

void FPyWrapperFixedArrayMetaData::AddInstanceReferencedObjects(FPyWrapperBase* Instance, FReferenceCollector& Collector)
{
	FPyWrapperFixedArray* Self = static_cast<FPyWrapperFixedArray*>(Instance);
	if (Self->ArrayProp && Self->ArrayInstance && Self->bOwnsArrayInstance)
	{
		// If the struct is being purged then the elements can't outlive it, so destroy them (while the struct is still valid) and invalidate this wrapper
		if (FPyReferenceCollector::DoesPropertyReferencePurgedStruct(Collector, Self->ArrayProp))
		{
			FPyWrapperFixedArray::InvalidateOwnedInstance(Self);
			return;
		}

		Self->ArrayProp.AddReferencedObjects(Collector);
		FPyReferenceCollector::AddReferencedObjectsFromProperty(Collector, Self->ArrayProp, Self->ArrayInstance);
	}
}

#endif	// WITH_PYTHON
