// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IncludePython.h"
#include "PyPtr.h"
#include "PyUtil.h"
#include "PyConversion.h"
#include "PyGenUtil.h"
#include "PyWrapperOwnerContext.h"
#include "PyWriteScope.h"
#include "Misc/ScopeExit.h"
#include "ScopedTransaction.h"
#include "Templates/MemoryOps.h"
#include "Templates/UniquePtr.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/PropertyAccessUtil.h"
#include "UObject/UnrealType.h"

#if WITH_PYTHON

/**
 * Traits describing how to edit the elements of a wrapped value (eg, the elements of a container, or the properties of an object), which must be specialized for each kind of element editing.
 * The wrapped type (ContainerType) itself must provide an ElementEditorCount (which its Init must check via PyWrapperElementEditorUtil::ValidateNoElementEditors), and a static ValidateInternalState(InSelf) function.
 * A wrapped type may support more than one kind of element editing (eg, a struct can edit its properties, and an instanced struct can also edit the struct it holds), each with its own traits.
 *
 * Specializations must provide:
 *	typedef FElementKey - how an element is identified, eg, an index or a key (must be default constructible and movable).
 *		Must have a Snapshot member (TPyWrapperElementSnapshot<FElementOnScope>) holding the value of the element when the key was made, which is used to detect the element being changed.
 *	typedef FElementOnScope - the PyUtil helper used to hold the value of a single element.
 *	static constexpr bool bElementIsKey - whether the element is also its key (eg, a set), so the write back must not duplicate another element and must rehash the container.
 *	static constexpr const char* EditArgsFormat and ModifyArgsFormat - the PyArg_ParseTupleAndKeywords formats (including the function name) for 'edit' and 'modify'.
 *	static PyTypeObject* GetEditorType() - the Python type of the element editor.
 *	static PyObject* CopyElement(ContainerType* InInstance, const FElementKey& InKey) - copy the element (which has been validated against the Snapshot of the key) with an owner that validates edits to the copy (returns new reference, will set an error state on failure).
 *	static void* LocateElementPtr(ContainerType* InInstance, const FElementKey& InKey) - locate the element the key refers to, or null if there isn't one (eg, its index is out-of-bounds or its key was removed); the element is validated against the Snapshot of the key separately.
 *	static TUniquePtr<FElementOnScope> MakeElementValue(ContainerType* InInstance, const FElementKey& InKey) - make an empty value of the same type as the element, to hold the value to write back.
 *	static FPyWrapperOwnerContext GetWriteOwnerContext(ContainerType* InInstance, const FElementKey& InKey) - the owner and property that writing back the element edits, used to validate the edit, emit change notifications, and propagate the edit to archetype instances.
 *	static void* GetOwnerValuePtr(ContainerType* InInstance, const FElementKey& InKey) - the value of the property described by GetWriteOwnerContext (eg, the container), which is what's propagated to archetype instances.
 *	static void AddElementNotifyInfo(ContainerType* InInstance, const FElementKey& InKey, FPropertyAccessChangeNotify& InOutChangeNotify) - add any information about the element to the change notification (eg, its index).
 *	static void SetElementInvalidatedError(ContainerType* InInstance, const FElementKey& InKey) - set the error state for the element having been changed or removed.
 *	static int TraverseElementKey(const FElementKey& InKey, visitproc InVisit, void* InArg) - visit the Python objects referenced by the key, including its Snapshot (for tp_traverse).
 *
 * TPyWrapperContainerElementEditorTraits implements the formats, MakeElementValue, GetWriteOwnerContext, GetOwnerValuePtr and AddElementNotifyInfo for containers.
 *
 * Specializations where bElementIsKey is true must also provide:
 *	static bool IsDuplicateElement(ContainerType* InInstance, const FElementKey& InKey, const void* InNewElement) - whether writing the given value would duplicate another element.
 *	static void RehashElements(ContainerType* InInstance, const FElementKey& InOldKey, const void* InNewElement) - rehash the container (if needed) after the given value has been written to the element.
 *
 * Specializations that expose 'edit' and 'modify' must also provide:
 *	static constexpr bool bHasKeyArg - whether 'edit' and 'modify' take an argument used to identify the element (eg, false when there is only one element to edit).
 *	static constexpr const char* KeyArgName - the name of the argument used to identify an element (when bHasKeyArg is true).
 *	static bool ParseElementKey(ContainerType* InInstance, PyObject* InPyKeyObj, FElementKey& OutKey) - parse and validate the given element key, which is null when bHasKeyArg is false (will set an error state on failure).
 *
 * Specializations that expose 'edit_each' must also provide:
 *	static constexpr bool bEditEachYieldsKey - whether 'edit_each' yields a (key, editor) tuple, rather than just the editor.
 *	static constexpr bool bEditEachRequiresStableSize - whether 'edit_each' fails if the container changes size during iteration (as for a Python set or dict), as removing an element may move another such that it would be skipped (eg, TCompactSet).
 *	static PyTypeObject* GetEditIteratorType() - the Python type of the element edit iterator for the container.
 *	static int32 GetMaxIndex(ContainerType* InInstance) - the upper bound of the internal element indices of the container.
 *	static bool IsValidIndex(ContainerType* InInstance, const int32 InIndex) - whether the given internal index refers to an element (for sparse containers).
 *	static bool MakeElementKey(ContainerType* InInstance, const int32 InIndex, FElementKey& OutKey) - make the key for the element at the given valid internal index (will set an error state on failure).
 *	static PyObject* GetElementPyKey(ContainerType* InInstance, const FElementKey& InKey) - a copy of the key to yield with the editor, when bEditEachYieldsKey is true (returns new reference, will set an error state on failure).
 */
template <typename ContainerType>
struct TPyWrapperElementEditorTraits;

namespace PyWrapperElementEditorUtil
{
	/** Validate that a container has no element editors, as they rely on its current property and instance so it must not be re-initialized while they exist (will set an error state on failure) */
	inline bool ValidateNoElementEditors(PyObject* InContainer, const int32 InElementEditorCount)
	{
		if (InElementEditorCount > 0)
		{
			PyUtil::SetPythonError(PyExc_RuntimeError, InContainer, *FString::Printf(TEXT("%s cannot be re-initialized while it has element editors (%d)"), UTF8_TO_TCHAR(Py_TYPE(InContainer)->tp_name), InElementEditorCount));
			return false;
		}

		return true;
	}

	/** Parse the optional 'notify_mode' argument, as set_editor_property does (will set an error state on failure) */
	inline bool ParseNotifyMode(PyObject* InContainer, PyObject* InPyNotifyModeObj, EPropertyAccessChangeNotifyMode& OutNotifyMode)
	{
		static const UEnum* PropertyAccessChangeNotifyModeEnum = FindObjectChecked<UEnum>(nullptr, TEXT("/Script/CoreUObject.EPropertyAccessChangeNotifyMode"));

		if (InPyNotifyModeObj && !PyConversion::NativizeEnumEntry(InPyNotifyModeObj, PropertyAccessChangeNotifyModeEnum, OutNotifyMode))
		{
			PyUtil::SetPythonError(PyExc_TypeError, InContainer, *FString::Printf(TEXT("Failed to convert 'notify_mode' (%s) to 'PropertyAccessChangeNotifyMode'"), *PyUtil::GetFriendlyTypename(InPyNotifyModeObj)));
			return false;
		}

		return true;
	}

	/** Parse the given element index (taking into account negative indices) and validate that it is within the bounds of a container with the given number of elements (will set an error state on failure) */
	inline bool ParseElementIndex(PyObject* InContainer, const FProperty* InContainerProp, const Py_ssize_t InElementCount, PyObject* InPyIndexObj, int32& OutIndex)
	{
		int32 Index = 0;
		const FPyConversionResult IndexResult = PyConversion::Nativize(InPyIndexObj, Index);
		if (!IndexResult)
		{
			// An out-of-range index has already raised OverflowError
			if (!IndexResult.IsOutOfRange())
			{
				PyUtil::SetPythonError(PyExc_TypeError, InContainer, *FString::Printf(TEXT("Failed to convert 'index' (%s) to 'int32'"), *PyUtil::GetFriendlyTypename(InPyIndexObj)));
			}
			return false;
		}

		const Py_ssize_t ResolvedIndex = PyUtil::ResolveContainerIndexParam((Py_ssize_t)Index, InElementCount);
		if (PyUtil::ValidateContainerIndexParam(ResolvedIndex, InElementCount, InContainerProp, *PyUtil::GetErrorContext(InContainer)) != 0)
		{
			return false;
		}

		OutIndex = (int32)ResolvedIndex;
		return true;
	}

	/** Whether the complete values of the given property are identical (including every element of a fixed-size array property) */
	inline bool IsCompleteValueIdentical(const FProperty* InProp, const void* InValueA, const void* InValueB)
	{
		return PropertyAccessUtil::IsCompletePropertyIdentical(InProp, InValueA, InProp, InValueB);
	}

	/** Export the complete value of the given property as text (including every element of a fixed-size array property) */
	inline FString ExportCompleteValueText(const FProperty* InProp, const void* InValue)
	{
		FString ValueText;
		for (int32 ArrayIndex = 0; ArrayIndex < InProp->ArrayDim; ++ArrayIndex)
		{
			const void* ElementValue = static_cast<const uint8*>(InValue) + (InProp->GetElementSize() * ArrayIndex);
			InProp->ExportText_Direct(ValueText, ElementValue, ElementValue, nullptr, PPF_IncludeTransient);
			ValueText += TEXT('\n');
		}
		return ValueText;
	}
}

/**
 * A copy of the value of a container element, used to detect the element being changed or removed while it's being edited.
 * The copy is made via the PyUtil helper used to hold the value of a single element of the container.
 */
template <typename ElementOnScopeType>
struct TPyWrapperElementSnapshot
{
	/** Native copy of the value */
	TUniquePtr<ElementOnScopeType> Value;

	/** Python copy of the value, which keeps alive any objects referenced by Value */
	FPyObjectPtr PyValue;

	/** Initialize this snapshot from the given element of the given container (will set an error state on failure) */
	template <typename ContainerPropType>
	bool Init(PyObject* InContainer, const ContainerPropType* InContainerProp, const void* InElement)
	{
		return Init(InContainer, MakeUnique<ElementOnScopeType>(InContainerProp), InElement);
	}

	/** Initialize this snapshot from the given element, copied into the given empty value of the same type (will set an error state on failure) */
	bool Init(PyObject* InContainer, TUniquePtr<ElementOnScopeType>&& InNewValue, const void* InElement)
	{
		TUniquePtr<ElementOnScopeType> NewValue = MoveTemp(InNewValue);
		if (!NewValue || !NewValue->IsValid())
		{
			PyUtil::SetPythonError(PyExc_Exception, InContainer, TEXT("Internal Error - Failed to allocate the element snapshot!"));
			return false;
		}
		NewValue->GetProp()->CopyCompleteValue(NewValue->GetValue(), InElement);

		PyObject* PyValueObj = nullptr;
		if (!PyConversion::PythonizeProperty(NewValue->GetProp(), NewValue->GetValue(), PyValueObj))
		{
			PyUtil::SetPythonError(PyExc_TypeError, InContainer, *FString::Printf(TEXT("Failed to convert element property '%s' (%s)"), *NewValue->GetProp()->GetName(), *NewValue->GetProp()->GetClass()->GetName()));
			return false;
		}

		Value = MoveTemp(NewValue);
		PyValue = FPyObjectPtr::StealReference(PyValueObj);
		return true;
	}

	/** Visit the Python objects referenced by this snapshot (for tp_traverse) */
	int Traverse(visitproc InVisit, void* InArg) const
	{
		// Aliases for Py_VISIT
		visitproc visit = InVisit;
		void* arg = InArg;

		Py_VISIT(PyValue.GetPtr());
		return 0;
	}

	/** Whether the given element still matches this snapshot */
	bool Matches(const void* InElement) const
	{
		if (!Value)
		{
			return false;
		}

		const FProperty* ValueProp = Value->GetProp();
		if (PyWrapperElementEditorUtil::IsCompleteValueIdentical(ValueProp, InElement, Value->GetValue()))
		{
			return true;
		}

		// A value that isn't identical to itself (eg, a NaN, including within a struct) can never match via Identical, so compare the exported text of the values instead
		if (!PyWrapperElementEditorUtil::IsCompleteValueIdentical(ValueProp, Value->GetValue(), Value->GetValue()))
		{
			const FString ElementText = PyWrapperElementEditorUtil::ExportCompleteValueText(ValueProp, InElement);
			const FString ValueText = PyWrapperElementEditorUtil::ExportCompleteValueText(ValueProp, Value->GetValue());
			return ElementText.Equals(ValueText, ESearchCase::CaseSensitive);
		}

		return false;
	}
};

/**
 * Base for the traits of containers, which implements the parts of the contract that are the same for every container.
 * The container type must provide an OwnerContext (the property on its owner that writing back an element edits), and the derived traits (DerivedTraitsType) must provide:
 *	static const FProperty* GetContainerProp(ContainerType* InInstance) - the property describing the container (may return a derived property type), which FElementOnScope is constructed from.
 *	static void* GetContainerPtr(ContainerType* InInstance) - the memory of the container (the value described by the property of its OwnerContext, when it's a reference).
 *	static int32 GetElementNotifyIndex(ContainerType* InInstance, const FElementKey& InKey) - the index of the element to use in change notifications.
 */
template <typename ContainerType, typename DerivedTraitsType>
struct TPyWrapperContainerElementEditorTraits
{
	static constexpr bool bHasKeyArg = true;

	static constexpr const char* EditArgsFormat = "O|O:edit";

	static constexpr const char* ModifyArgsFormat = "OO|O:modify";

	// The key type is deduced, as the derived traits (which define it) are incomplete when this base is instantiated
	template <typename ElementKeyType>
	static auto MakeElementValue(ContainerType* InInstance, const ElementKeyType& InKey)
	{
		return MakeUnique<typename DerivedTraitsType::FElementOnScope>(DerivedTraitsType::GetContainerProp(InInstance));
	}

	template <typename ElementKeyType>
	static FPyWrapperOwnerContext GetWriteOwnerContext(ContainerType* InInstance, const ElementKeyType& InKey)
	{
		return InInstance->OwnerContext;
	}

	template <typename ElementKeyType>
	static void* GetOwnerValuePtr(ContainerType* InInstance, const ElementKeyType& InKey)
	{
		return DerivedTraitsType::GetContainerPtr(InInstance);
	}

	template <typename ElementKeyType>
	static void AddElementNotifyInfo(ContainerType* InInstance, const ElementKeyType& InKey, FPropertyAccessChangeNotify& InOutChangeNotify)
	{
		InOutChangeNotify.ElementIndicesMap.Add(DerivedTraitsType::GetContainerProp(InInstance)->GetName(), DerivedTraitsType::GetElementNotifyIndex(InInstance, InKey));
	}
};

/**
 * Base for the traits of containers whose elements are identified by index (eg, arrays and fixed-arrays), which implements everything other than the following.
 * The container type must provide an ArrayInstance, and static Len(InSelf) and GetItem(InSelf, InIndex, bInSetOwner) functions, and the derived traits (DerivedTraitsType) must provide:
 *	static PyTypeObject* GetEditorType() and static PyTypeObject* GetEditIteratorType() - the Python types of the element editor and element edit iterator for the container.
 *	static const FProperty* GetContainerProp(ContainerType* InInstance) - the property describing the container (may return a derived property type).
 *	static int32 GetMaxIndex(ContainerType* InInstance) - the number of elements in the container.
 *	static void* GetElementPtr(ContainerType* InInstance, const int32 InIndex) - the element at the given index, or null if the index is out-of-bounds.
 */
template <typename ContainerType, typename ElementOnScopeType, typename DerivedTraitsType>
struct TPyWrapperIndexedElementEditorTraits : public TPyWrapperContainerElementEditorTraits<ContainerType, DerivedTraitsType>
{
	typedef ElementOnScopeType FElementOnScope;

	/** The index of the element, along with a snapshot of its value, as the container may be modified so that the index no longer refers to the element */
	struct FElementKey
	{
		int32 Index = INDEX_NONE;
		TPyWrapperElementSnapshot<FElementOnScope> Snapshot;
	};

	static constexpr bool bElementIsKey = false;

	static constexpr bool bEditEachYieldsKey = false;

	static constexpr bool bEditEachRequiresStableSize = false;

	static constexpr const char* KeyArgName = "index";

	static bool ParseElementKey(ContainerType* InInstance, PyObject* InPyKeyObj, FElementKey& OutKey)
	{
		const Py_ssize_t ElementCount = ContainerType::Len(InInstance);
		int32 Index = INDEX_NONE;
		return ElementCount >= 0
			&& PyWrapperElementEditorUtil::ParseElementIndex((PyObject*)InInstance, DerivedTraitsType::GetContainerProp(InInstance), ElementCount, InPyKeyObj, Index)
			&& MakeElementKey(InInstance, Index, OutKey);
	}

	static void* GetContainerPtr(ContainerType* InInstance)
	{
		return InInstance->ArrayInstance;
	}

	static PyObject* CopyElement(ContainerType* InInstance, const FElementKey& InKey)
	{
		return ContainerType::GetItem(InInstance, InKey.Index, /*bInSetOwner*/true);
	}

	static bool IsValidIndex(ContainerType* InInstance, const int32 InIndex)
	{
		return true;
	}

	static bool MakeElementKey(ContainerType* InInstance, const int32 InIndex, FElementKey& OutKey)
	{
		OutKey.Index = InIndex;
		return OutKey.Snapshot.Init((PyObject*)InInstance, DerivedTraitsType::GetContainerProp(InInstance), DerivedTraitsType::GetElementPtr(InInstance, InIndex));
	}

	static void* LocateElementPtr(ContainerType* InInstance, const FElementKey& InKey)
	{
		return DerivedTraitsType::GetElementPtr(InInstance, InKey.Index);
	}

	static int32 GetElementNotifyIndex(ContainerType* InInstance, const FElementKey& InKey)
	{
		return InKey.Index;
	}

	static void SetElementInvalidatedError(ContainerType* InInstance, const FElementKey& InKey)
	{
		PyUtil::SetPythonError(PyExc_RuntimeError, InInstance, *FString::Printf(TEXT("Element at index %d was changed or removed since its editor was created; the edit was discarded"), InKey.Index));
	}

	static int TraverseElementKey(const FElementKey& InKey, visitproc InVisit, void* InArg)
	{
		return InKey.Snapshot.Traverse(InVisit, InArg);
	}
};

/**
 * Base for the traits of editing the properties of a wrapped object or struct (via 'edit_property' and 'modify_property'), which implements everything other than the following.
 * The derived traits (DerivedTraitsType) must provide:
 *	static PyTypeObject* GetEditorType() - the Python type of the property editor.
 *	static PyGenUtil::FGeneratedWrappedProperty FindProperty(ContainerType* InInstance, const FName InName) - find the property with the given name, as get_editor_property does (will set an error state on failure).
 *	static const UStruct* GetPropertyOwnerStruct(ContainerType* InInstance, const FProperty* InProp) - the struct that owns the property (eg, the class of the object, or its sparse class data struct).
 *	static void* GetPropertyContainerPtr(ContainerType* InInstance, const FProperty* InProp, const bool bInCreate) - the memory that holds the property (eg, the object, or its sparse class data), creating it if needed when bInCreate is true, or null if there isn't any.
 */
template <typename ContainerType, typename DerivedTraitsType>
struct TPyWrapperPropertyEditorTraits
{
	typedef PyUtil::FPropValueOnScope FElementOnScope;

	/**
	 * The property being edited, along with a snapshot of its value, as the property may be changed while it's being edited.
	 * The property may be freed while its owner struct remains (eg, when a Blueprint is compiled), so it must only be used while its path isn't stale.
	 * The value of the snapshot owns a duplicate of the property, so that it can always be destroyed.
	 * The struct that owns the property is kept alive (and declared before the snapshot, so it outlives it), as the types the property references are kept alive by it.
	 */
	struct FElementKey
	{
		const FProperty* Prop = nullptr;
		TFieldPath<FProperty> PropPath;
		TStrongObjectPtr<UStruct> PropOwnerStruct;
		TPyWrapperElementSnapshot<FElementOnScope> Snapshot;
	};

	static constexpr bool bElementIsKey = false;

	static constexpr bool bHasKeyArg = true;

	static constexpr const char* KeyArgName = "name";

	static constexpr const char* EditArgsFormat = "O|O:edit_property";

	static constexpr const char* ModifyArgsFormat = "OO|O:modify_property";

	static bool ParseElementKey(ContainerType* InInstance, PyObject* InPyKeyObj, FElementKey& OutKey)
	{
		if (!ContainerType::ValidateInternalState(InInstance))
		{
			return false;
		}

		FName Name;
		if (!PyConversion::Nativize(InPyKeyObj, Name))
		{
			PyUtil::SetPythonError(PyExc_TypeError, InInstance, *FString::Printf(TEXT("Failed to convert 'name' (%s) to 'Name'"), *PyUtil::GetFriendlyTypename(InPyKeyObj)));
			return false;
		}

		const PyGenUtil::FGeneratedWrappedProperty WrappedPropDef = DerivedTraitsType::FindProperty(InInstance, Name);
		if (!WrappedPropDef.Prop)
		{
			return false;
		}

		// The property is found on the class or struct of the instance, so always has an owner struct (which its path requires)
		if (!WrappedPropDef.Prop->GetOwnerStruct())
		{
			PyUtil::SetPythonError(PyExc_Exception, InInstance, *FString::Printf(TEXT("Internal Error - Property '%s' has no owner struct!"), *WrappedPropDef.Prop->GetName()));
			return false;
		}

		OutKey.Prop = WrappedPropDef.Prop;
		OutKey.PropPath = TFieldPath<FProperty>(const_cast<FProperty*>(WrappedPropDef.Prop));
		OutKey.PropOwnerStruct.Reset(WrappedPropDef.Prop->GetOwnerStruct());

		// The value is handed to Python as a copy, so it must be readable (as for get_editor_property)
		const FTCHARToUTF8 NameUtf8(*Name.ToString());
		const UStruct* OwnerStruct = DerivedTraitsType::GetPropertyOwnerStruct(InInstance, WrappedPropDef.Prop);
		if (!PyGenUtil::ValidatePropertyDeprecation(OwnerStruct, WrappedPropDef, (const char*)NameUtf8.Get(), *PyUtil::GetErrorContext(InInstance))
			|| !PyUtil::ValidateCanGetPropertyValue(OwnerStruct, WrappedPropDef.Prop, (const char*)NameUtf8.Get(), *PyUtil::GetErrorContext(InInstance)))
		{
			return false;
		}

		// The deprecation warning may run Python code (eg, a warning filter) that changes the instance or rebuilds its type, so the property is validated against the instance again
		if (!ContainerType::ValidateInternalState(InInstance))
		{
			return false;
		}
		OwnerStruct = OutKey.PropPath.IsStale() ? nullptr : DerivedTraitsType::GetPropertyOwnerStruct(InInstance, OutKey.Prop);
		if (!OwnerStruct || !OwnerStruct->IsChildOf(OutKey.PropOwnerStruct.Get()))
		{
			PyUtil::SetPythonError(PyExc_RuntimeError, InInstance, *FString::Printf(TEXT("Property '%s' was changed (or its type was rebuilt) while its editor was being created"), *Name.ToString()));
			return false;
		}

		// Created if needed, as the value will be written back to it (as for set_editor_property)
		void* ContainerPtr = DerivedTraitsType::GetPropertyContainerPtr(InInstance, OutKey.Prop, /*bInCreate*/true);
		if (!ContainerPtr)
		{
			PyUtil::SetPythonError(PyExc_Exception, InInstance, *FString::Printf(TEXT("Failed to get the data that holds property '%s' on '%s'"), *OutKey.Prop->GetName(), *OwnerStruct->GetName()));
			return false;
		}

		FProperty* SnapshotProp = CastFieldChecked<FProperty>(FField::Duplicate(OutKey.Prop, FFieldVariant(), OutKey.Prop->GetFName()));
		return OutKey.Snapshot.Init((PyObject*)InInstance, MakeUnique<FElementOnScope>(PyUtil::FConstPropOnScope::OwnedReference(SnapshotProp)), OutKey.Prop->template ContainerPtrToValuePtr<void>(ContainerPtr));
	}

	static PyObject* CopyElement(ContainerType* InInstance, const FElementKey& InKey)
	{
		PyObject* PyValueObj = nullptr;
		if (!PyConversion::PythonizeProperty(InKey.Prop, LocateElementPtr(InInstance, InKey), PyValueObj, EPyConversionMethod::Copy, (PyObject*)InInstance))
		{
			PyUtil::SetPythonError(PyExc_TypeError, InInstance, *FString::Printf(TEXT("Failed to convert property '%s' (%s)"), *InKey.Prop->GetName(), *InKey.Prop->GetClass()->GetName()));
			return nullptr;
		}
		return PyValueObj;
	}

	static void* LocateElementPtr(ContainerType* InInstance, const FElementKey& InKey)
	{
		// A property that was freed (eg, as its type was rebuilt in-place) can't be used, and a property whose type was rebuilt no longer belongs to the type of the instance
		if (InKey.PropPath.IsStale())
		{
			return nullptr;
		}
		const UStruct* OwnerStruct = DerivedTraitsType::GetPropertyOwnerStruct(InInstance, InKey.Prop);
		if (!OwnerStruct || !OwnerStruct->IsChildOf(InKey.PropOwnerStruct.Get()))
		{
			return nullptr;
		}

		void* ContainerPtr = DerivedTraitsType::GetPropertyContainerPtr(InInstance, InKey.Prop, /*bInCreate*/false);
		return ContainerPtr ? InKey.Prop->template ContainerPtrToValuePtr<void>(ContainerPtr) : nullptr;
	}

	static TUniquePtr<FElementOnScope> MakeElementValue(ContainerType* InInstance, const FElementKey& InKey)
	{
		// Uses the duplicate property owned by the snapshot, which remains valid even if the property was freed
		return MakeUnique<FElementOnScope>(PyUtil::FConstPropOnScope::ExternalReference(InKey.Snapshot.Value->GetProp()));
	}

	static FPyWrapperOwnerContext GetWriteOwnerContext(ContainerType* InInstance, const FElementKey& InKey)
	{
		// A property that was freed has no owner context to check the write against, and the write will fail as its element can't be located
		return InKey.PropPath.IsStale() ? FPyWrapperOwnerContext() : FPyWrapperOwnerContext((PyObject*)InInstance, InKey.Prop);
	}

	static void* GetOwnerValuePtr(ContainerType* InInstance, const FElementKey& InKey)
	{
		return LocateElementPtr(InInstance, InKey);
	}

	static void AddElementNotifyInfo(ContainerType* InInstance, const FElementKey& InKey, FPropertyAccessChangeNotify& InOutChangeNotify)
	{
	}

	static void SetElementInvalidatedError(ContainerType* InInstance, const FElementKey& InKey)
	{
		PyUtil::SetPythonError(PyExc_RuntimeError, InInstance, *FString::Printf(TEXT("Property '%s' was changed (or its type was rebuilt) since its editor was created; the edit was discarded"), *InKey.Snapshot.Value->GetProp()->GetName()));
	}

	static int TraverseElementKey(const FElementKey& InKey, visitproc InVisit, void* InArg)
	{
		return InKey.Snapshot.Traverse(InVisit, InArg);
	}
};

/**
 * Context manager used to edit an element of a wrapped value (eg, a container element, or an object property).
 * The element is copied on enter and written back on exit, as holding a reference into the storage could be invalidated (eg, by a container being resized).
 * Entering returns the editor itself, whose 'value' attribute holds the copy; assigning to 'value' replaces what's written back, which allows editing elements whose Python value is immutable.
 * An editor can only be used once, and releases the wrapped value on exit so that it doesn't prevent it being re-initialized.
 */
template <typename ContainerType, typename TraitsType = TPyWrapperElementEditorTraits<ContainerType>>
struct TPyWrapperElementEditor
{
	typedef TraitsType FTraits;

	/** Common Python Object */
	PyObject_HEAD

	/** Instance whose element is being edited */
	ContainerType* EditInstance;

	/** Key of the element being edited */
	typename FTraits::FElementKey EditKey;

	/** Copy of the element made on enter, whose owner is reset on exit (only set between enter and exit) */
	PyObject* EditCopy;

	/** Value to write back on exit, which is EditCopy unless the 'value' attribute is assigned (only set between enter and exit) */
	PyObject* EditValue;

	/** How writing back the element emits change notifications for the owner */
	EPropertyAccessChangeNotifyMode NotifyMode;

	/** Whether the edited copy is being written back, during which the editor must not be entered again as that would change the key being written back */
	bool bIsWritingBack;

	/** Whether this editor has been exited, after which it has released the container and can't be entered again */
	bool bIsFinished;

	/** New this editor instance (called directly in C++) */
	static TPyWrapperElementEditor* New(PyTypeObject* InType)
	{
		TPyWrapperElementEditor* Self = (TPyWrapperElementEditor*)InType->tp_alloc(InType, 0);
		if (Self)
		{
			Self->EditInstance = nullptr;
			new(&Self->EditKey) typename FTraits::FElementKey();
			Self->EditCopy = nullptr;
			Self->EditValue = nullptr;
			Self->NotifyMode = EPropertyAccessChangeNotifyMode::Default;
			Self->bIsWritingBack = false;
			Self->bIsFinished = false;
		}
		return Self;
	}

	/** Free this editor instance (called via tp_dealloc for Python) */
	static void Free(TPyWrapperElementEditor* InSelf)
	{
		PyObject_GC_UnTrack(InSelf);
		Deinit(InSelf);
		DestructItem(&InSelf->EditKey);
		Py_TYPE(InSelf)->tp_free((PyObject*)InSelf);
	}

	/** Visit the Python objects referenced by this editor (called via tp_traverse for Python) */
	static int Traverse(TPyWrapperElementEditor* InSelf, visitproc InVisit, void* InArg)
	{
		// Aliases for Py_VISIT
		visitproc visit = InVisit;
		void* arg = InArg;

		Py_VISIT(InSelf->EditInstance);
		Py_VISIT(InSelf->EditCopy);
		Py_VISIT(InSelf->EditValue);
		return FTraits::TraverseElementKey(InSelf->EditKey, InVisit, InArg);
	}

	/** Clear the Python objects referenced by this editor to break a reference cycle (called via tp_clear for Python) */
	static int Clear(TPyWrapperElementEditor* InSelf)
	{
		Deinit(InSelf);
		return 0;
	}

	/** Initialize this editor instance (called directly in C++, the key must have already been made via FTraits::ParseElementKey or FTraits::MakeElementKey) */
	static int Init(TPyWrapperElementEditor* InSelf, ContainerType* InInstance, typename FTraits::FElementKey&& InKey, const EPropertyAccessChangeNotifyMode InNotifyMode)
	{
		Deinit(InSelf);

		Py_INCREF(InInstance);
		InSelf->EditInstance = InInstance;
		++InSelf->EditInstance->ElementEditorCount;
		InSelf->EditKey = MoveTemp(InKey);
		InSelf->NotifyMode = InNotifyMode;

		return 0;
	}

	/** Deinitialize this editor instance (called via Init and Free to restore the instance to its New state) */
	static void Deinit(TPyWrapperElementEditor* InSelf)
	{
		// The editor may be freed while entered (eg, if '__enter__' was called directly), and the copy must still stop being validated against the owner of the container
		if (InSelf->EditCopy)
		{
			PyUtil::ResetCopyOwner(InSelf->EditCopy);
		}
		Py_XDECREF(InSelf->EditCopy);
		InSelf->EditCopy = nullptr;
		Py_XDECREF(InSelf->EditValue);
		InSelf->EditValue = nullptr;
		ReleaseInstance(InSelf);
		InSelf->NotifyMode = EPropertyAccessChangeNotifyMode::Default;
		InSelf->bIsWritingBack = false;
		InSelf->bIsFinished = false;
	}

	/** Called to validate the internal state of this editor instance prior to operating on it (should be called by all functions that expect to operate on an initialized type; will set an error state on failure) */
	static bool ValidateInternalState(TPyWrapperElementEditor* InSelf)
	{
		if (!InSelf->EditInstance)
		{
			PyUtil::SetPythonError(PyExc_Exception, Py_TYPE(InSelf), TEXT("Internal Error - EditInstance is null!"));
			return false;
		}

		return ContainerType::ValidateInternalState(InSelf->EditInstance);
	}

	/** Copy the element being edited (equivalent to '__enter__' in Python, returns new reference to this editor) */
	static PyObject* Enter(TPyWrapperElementEditor* InSelf)
	{
		if (InSelf->EditCopy || InSelf->bIsWritingBack || InSelf->bIsFinished)
		{
			PyUtil::SetPythonError(PyExc_RuntimeError, InSelf, TEXT("Element editor has already been entered (and can only be entered once)"));
			return nullptr;
		}

		if (!ValidateInternalState(InSelf))
		{
			return nullptr;
		}

		if (!FindElementPtr(InSelf->EditInstance, InSelf->EditKey))
		{
			FTraits::SetElementInvalidatedError(InSelf->EditInstance, InSelf->EditKey);
			return nullptr;
		}

		InSelf->EditCopy = FTraits::CopyElement(InSelf->EditInstance, InSelf->EditKey);
		if (!InSelf->EditCopy)
		{
			return nullptr;
		}

		Py_INCREF(InSelf->EditCopy);
		InSelf->EditValue = InSelf->EditCopy;

		Py_INCREF(InSelf);
		return (PyObject*)InSelf;
	}

	/** Get the value being edited (equivalent to getting the 'value' attribute in Python, returns new reference) */
	static PyObject* GetValue(TPyWrapperElementEditor* InSelf)
	{
		if (!ValidateEntered(InSelf))
		{
			return nullptr;
		}

		Py_INCREF(InSelf->EditValue);
		return InSelf->EditValue;
	}

	/** Set the value to write back (equivalent to setting the 'value' attribute in Python) */
	static int SetValue(TPyWrapperElementEditor* InSelf, PyObject* InValue)
	{
		if (!InValue)
		{
			PyUtil::SetPythonError(PyExc_TypeError, InSelf, TEXT("Cannot delete the value of an element editor"));
			return -1;
		}

		if (!ValidateEntered(InSelf))
		{
			return -1;
		}

		// The old value is released after the new value is assigned, as releasing it may run Python code that accesses this editor
		PyObject* OldValue = InSelf->EditValue;
		Py_INCREF(InValue);
		InSelf->EditValue = InValue;
		Py_DECREF(OldValue);
		return 0;
	}

	/** Write the value back to the container, unless the 'with' block raised an exception (equivalent to '__exit__' in Python) */
	static int Exit(TPyWrapperElementEditor* InSelf, PyObject* InExceptionType)
	{
		if (!ValidateEntered(InSelf) || !ValidateInternalState(InSelf))
		{
			return -1;
		}

		FPyObjectPtr Copy = FPyObjectPtr::StealReference(InSelf->EditCopy);
		InSelf->EditCopy = nullptr;
		FPyObjectPtr Value = FPyObjectPtr::StealReference(InSelf->EditValue);
		InSelf->EditValue = nullptr;

		// Runs after the copy's owner is reset, as the copy may refer to the container via its owner
		ON_SCOPE_EXIT
		{
			ReleaseInstance(InSelf);
			InSelf->bIsFinished = true;
		};

		ON_SCOPE_EXIT
		{
			PyUtil::ResetCopyOwner(Copy);
		};

		if (InExceptionType != Py_None)
		{
			return 0;
		}

		InSelf->bIsWritingBack = true;
		ON_SCOPE_EXIT
		{
			InSelf->bIsWritingBack = false;
		};

		return WriteBackElement(InSelf->EditInstance, InSelf->EditKey, Value, InSelf->NotifyMode);
	}

	/** Implementation of 'edit' for the container (returns new reference) */
	static PyObject* Edit(ContainerType* InSelf, PyObject* InArgs, PyObject* InKwds)
	{
		PyObject* PyKeyObj = nullptr;
		PyObject* PyNotifyModeObj = nullptr;

		if constexpr (FTraits::bHasKeyArg)
		{
			static const char *ArgsKwdList[] = { FTraits::KeyArgName, "notify_mode", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, FTraits::EditArgsFormat, (char**)ArgsKwdList, &PyKeyObj, &PyNotifyModeObj))
			{
				return nullptr;
			}
		}
		else
		{
			static const char *ArgsKwdList[] = { "notify_mode", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, FTraits::EditArgsFormat, (char**)ArgsKwdList, &PyNotifyModeObj))
			{
				return nullptr;
			}
		}

		return (PyObject*)CreateEditor(InSelf, PyKeyObj, PyNotifyModeObj);
	}

	/** Implementation of 'modify' for the container (returns new reference) */
	static PyObject* Modify(ContainerType* InSelf, PyObject* InArgs, PyObject* InKwds)
	{
		PyObject* PyKeyObj = nullptr;
		PyObject* PyFuncObj = nullptr;
		PyObject* PyNotifyModeObj = nullptr;

		if constexpr (FTraits::bHasKeyArg)
		{
			static const char *ArgsKwdList[] = { FTraits::KeyArgName, "func", "notify_mode", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, FTraits::ModifyArgsFormat, (char**)ArgsKwdList, &PyKeyObj, &PyFuncObj, &PyNotifyModeObj))
			{
				return nullptr;
			}
		}
		else
		{
			static const char *ArgsKwdList[] = { "func", "notify_mode", nullptr };
			if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, FTraits::ModifyArgsFormat, (char**)ArgsKwdList, &PyFuncObj, &PyNotifyModeObj))
			{
				return nullptr;
			}
		}

		if (!PyCallable_Check(PyFuncObj))
		{
			PyUtil::SetPythonError(PyExc_TypeError, InSelf, *FString::Printf(TEXT("'func' (%s) must be callable"), *PyUtil::GetFriendlyTypename(PyFuncObj)));
			return nullptr;
		}

		typedef TPyPtr<TPyWrapperElementEditor> FEditorPtr;
		FEditorPtr Editor = FEditorPtr::StealReference(CreateEditor(InSelf, PyKeyObj, PyNotifyModeObj));
		if (!Editor)
		{
			return nullptr;
		}

		FPyObjectPtr EnteredEditor = FPyObjectPtr::StealReference(Enter(Editor));
		if (!EnteredEditor)
		{
			return nullptr;
		}

		FPyObjectPtr FuncResult = FPyObjectPtr::StealReference(PyObject_CallFunctionObjArgs(PyFuncObj, EnteredEditor.Get(), nullptr));

		// The callback may have exited the editor itself, in which case the error it raised must not be replaced by the error from exiting it again
		if (!FuncResult && !Editor->EditCopy)
		{
			return nullptr;
		}

		// Exiting with the error raised by the callback discards the edit (preserving the error), as a 'with' block would
		if (Exit(Editor, FuncResult ? Py_None : PyErr_Occurred()) != 0 || !FuncResult)
		{
			return nullptr;
		}

		Py_RETURN_NONE;
	}

	/** Create an editor for the element with the given key, which must have already been made via FTraits::ParseElementKey or FTraits::MakeElementKey (returns new reference) */
	static TPyWrapperElementEditor* CreateEditor(ContainerType* InInstance, typename FTraits::FElementKey&& InKey, const EPropertyAccessChangeNotifyMode InNotifyMode)
	{
		typedef TPyPtr<TPyWrapperElementEditor> FEditorPtr;
		FEditorPtr NewEditor = FEditorPtr::StealReference(New(FTraits::GetEditorType()));
		if (!NewEditor || Init(NewEditor, InInstance, MoveTemp(InKey), InNotifyMode) != 0)
		{
			return nullptr;
		}

		return NewEditor.Release();
	}

private:
	/** Find the element the key refers to, or null if it was changed or removed (ie, it can no longer be located, or no longer matches the Snapshot of the key) */
	static void* FindElementPtr(ContainerType* InInstance, const typename FTraits::FElementKey& InKey)
	{
		void* ElementPtr = FTraits::LocateElementPtr(InInstance, InKey);
		return ElementPtr && InKey.Snapshot.Matches(ElementPtr) ? ElementPtr : nullptr;
	}

	/** Release the key and the container */
	static void ReleaseInstance(TPyWrapperElementEditor* InSelf)
	{
		// The key must be released before the container, as it may borrow the properties of a container that this editor holds the last reference to
		// It's destroyed (rather than assigned) so that its members are released in reverse order, as later members may rely on earlier ones
		DestructItem(&InSelf->EditKey);
		new(&InSelf->EditKey) typename FTraits::FElementKey();
		if (InSelf->EditInstance)
		{
			--InSelf->EditInstance->ElementEditorCount;
		}
		Py_XDECREF(InSelf->EditInstance);
		InSelf->EditInstance = nullptr;
	}

	/** Validate that this editor has been entered (will set an error state on failure) */
	static bool ValidateEntered(TPyWrapperElementEditor* InSelf)
	{
		if (!InSelf->EditCopy)
		{
			PyUtil::SetPythonError(PyExc_RuntimeError, InSelf, TEXT("Element editor has not been entered"));
			return false;
		}

		return true;
	}

	/** Create an editor for the element with the given key, from the arguments to 'edit' or 'modify' (returns new reference) */
	static TPyWrapperElementEditor* CreateEditor(ContainerType* InInstance, PyObject* InPyKeyObj, PyObject* InPyNotifyModeObj)
	{
		typename FTraits::FElementKey EditKey;
		EPropertyAccessChangeNotifyMode EditNotifyMode = EPropertyAccessChangeNotifyMode::Default;
		if (!PyWrapperElementEditorUtil::ParseNotifyMode((PyObject*)InInstance, InPyNotifyModeObj, EditNotifyMode) || !FTraits::ParseElementKey(InInstance, InPyKeyObj, EditKey))
		{
			return nullptr;
		}

		return CreateEditor(InInstance, MoveTemp(EditKey), EditNotifyMode);
	}

	/**
	 * Write the given value back to the element that was copied (optionally emitting change notifications for the owner), provided the wrapped value hasn't changed such that the key no longer refers to it.
	 * If the owner is a template, the change is also propagated to archetype instances whose value is identical to its value (as for set_editor_property).
	 */
	static int WriteBackElement(ContainerType* InInstance, const typename FTraits::FElementKey& InKey, PyObject* InValue, const EPropertyAccessChangeNotifyMode InNotifyMode)
	{
		// Convert into a temporary rather than directly into the element, as the change notifications may run code that modifies the wrapped value
		TUniquePtr<typename FTraits::FElementOnScope> NewElementValuePtr = FTraits::MakeElementValue(InInstance, InKey);
		if (!NewElementValuePtr || !NewElementValuePtr->IsValid())
		{
			PyUtil::SetPythonError(PyExc_Exception, InInstance, TEXT("Internal Error - Failed to allocate the value to write back!"));
			return -1;
		}
		typename FTraits::FElementOnScope& NewElementValue = *NewElementValuePtr;
		const FPyWrapperOwnerContext WriteOwnerContext = FTraits::GetWriteOwnerContext(InInstance, InKey);
		{
			// Checks the references the value stores as for any other write to the property being written (the property itself is validated below)
			// Only open for the conversion, as the change notifications later on must not be checked against this write
			PyUtil::FWriteScope WriteScope(WriteOwnerContext, PyUtil::FWriteScope::EContainerWrite::Store);
			if (!NewElementValue.SetValue(InValue, *PyUtil::GetErrorContext(InInstance)))
			{
				WriteScope.RaiseIfDenied(InInstance);
				return -1;
			}
		}
		const FProperty* ElementProp = NewElementValue.GetProp();

		const void* ElementPtr = FindElementPtr(InInstance, InKey);
		if (!ElementPtr)
		{
			FTraits::SetElementInvalidatedError(InInstance, InKey);
			return -1;
		}

		if (IsDuplicateElement(InInstance, InKey, NewElementValue.GetValue()))
		{
			SetDuplicateElementError(InInstance);
			return -1;
		}

		// Writing back the element edits the property described by the write owner context, so must be permitted in the same way as set_editor_property
		if (!PyUtil::ValidateCanEditOwnerProperty(WriteOwnerContext, *PyUtil::GetErrorContext(InInstance)))
		{
			return -1;
		}

		// Writing back to a copy (eg, the value of another editor) must not notify the owner of the copy; that happens when the copy itself is written back
		const EPropertyAccessChangeNotifyMode WriteNotifyMode = PyUtil::IsWrappedCopy((PyObject*)InInstance) ? EPropertyAccessChangeNotifyMode::Never : InNotifyMode;
		TUniquePtr<FPropertyAccessChangeNotify> ChangeNotify = WriteOwnerContext.BuildChangeNotify(WriteNotifyMode);
		if (ChangeNotify)
		{
			ChangeNotify->ChangeType = EPropertyChangeType::ValueSet;
			FTraits::AddElementNotifyInfo(InInstance, InKey, *ChangeNotify);
		}

		// Not recomputed after the pre-change notification, as the post-change notification must match it (as for EmitPropertyChangeNotifications)
		// A notification handler that changes the element is still detected, as FindElementPtr validates the element against the snapshot of the key before it's written
		const bool bIdenticalValue = PyWrapperElementEditorUtil::IsCompleteValueIdentical(ElementProp, ElementPtr, NewElementValue.GetValue());

		enum class EWriteResult : uint8
		{
			Written,
			Skipped,
			ElementInvalidated,
			ElementDuplicated,
		};

#if WITH_EDITOR
		// Undoable when it notifies the owner, as the pre-change notification modifies the owner (adding it to the transaction)
		// A transaction that records no changes (eg, as the value was identical) is discarded when it ends
		const FProperty* WriteOwnerProp = WriteOwnerContext.GetOwnerProperty();
		const bool bShouldTransact = ChangeNotify && WriteOwnerProp;
		FScopedTransaction Transaction(bShouldTransact ? FText::Format(NSLOCTEXT("PythonScriptPlugin", "EditPropertyTransaction", "Edit '{0}'"), WriteOwnerProp->GetDisplayNameText()) : FText::GetEmpty(), bShouldTransact);
#endif	// WITH_EDITOR

		// The GIL is only released for the notifications, as the container must only be accessed with it held since other Python threads may also access the container
		Py_BEGIN_ALLOW_THREADS
		PropertyAccessUtil::EmitPreChangeNotify(ChangeNotify.Get(), bIdenticalValue);
		Py_END_ALLOW_THREADS

		EWriteResult WriteResult = EWriteResult::Skipped;
		if (!bIdenticalValue)
		{
			// The pre-change notification may run code that modifies the container, so the element must be found (and validated) again before writing
			void* ElementPtrToWrite = FindElementPtr(InInstance, InKey);
			if (!ElementPtrToWrite)
			{
				WriteResult = EWriteResult::ElementInvalidated;
			}
			else if (IsDuplicateElement(InInstance, InKey, NewElementValue.GetValue()))
			{
				WriteResult = EWriteResult::ElementDuplicated;
			}
			else
			{
				// Gathered after the pre-change notification, as inheriting the value is decided by comparing against the value before it's written
				void* OwnerValuePtr = FTraits::GetOwnerValuePtr(InInstance, InKey);
				TArray<void*> ArchetypeInstValuePtrs;
				PyUtil::GetArchetypeInstancesInheritingOwnerPropertyValue(WriteOwnerContext, OwnerValuePtr, ArchetypeInstValuePtrs);

				ElementProp->CopyCompleteValue(ElementPtrToWrite, NewElementValue.GetValue());
				WriteResult = EWriteResult::Written;
				if constexpr (FTraits::bElementIsKey)
				{
					FTraits::RehashElements(InInstance, InKey, NewElementValue.GetValue());
				}

				// Each inheriting value was identical to this value before the write, so copying the whole value is equivalent to writing the element
				// It avoids locating the element in each value, as sets and maps are identical regardless of their order, so the element may have a different index
				for (void* ArchetypeInstValuePtr : ArchetypeInstValuePtrs)
				{
					WriteOwnerContext.GetOwnerProperty()->CopyCompleteValue(ArchetypeInstValuePtr, OwnerValuePtr);
				}
			}
		}

		// Always emitted so that it pairs with the pre-change notification, even if the write was skipped
		Py_BEGIN_ALLOW_THREADS
		PropertyAccessUtil::EmitPostChangeNotify(ChangeNotify.Get(), bIdenticalValue);
		Py_END_ALLOW_THREADS

		switch (WriteResult)
		{
		case EWriteResult::ElementInvalidated:
			FTraits::SetElementInvalidatedError(InInstance, InKey);
			return -1;

		case EWriteResult::ElementDuplicated:
			SetDuplicateElementError(InInstance);
			return -1;

		default:
			return 0;
		}
	}

	/** Whether writing the given value would duplicate another element */
	static bool IsDuplicateElement(ContainerType* InInstance, const typename FTraits::FElementKey& InKey, const void* InNewElement)
	{
		if constexpr (FTraits::bElementIsKey)
		{
			return FTraits::IsDuplicateElement(InInstance, InKey, InNewElement);
		}
		else
		{
			return false;
		}
	}

	/** Set the error state for IsDuplicateElement returning true */
	static void SetDuplicateElementError(ContainerType* InInstance)
	{
		PyUtil::SetPythonError(PyExc_RuntimeError, InInstance, *FString::Printf(TEXT("%s already contains the edited value; the edit was discarded"), UTF8_TO_TCHAR(Py_TYPE(InInstance)->tp_name)));
	}
};

/**
 * Iterator used to edit each element of a container, which yields an element editor for each element (or a (key, editor) tuple, if FTraits::bEditEachYieldsKey is true).
 * Each editor holds a snapshot of its element from when it was yielded (to detect the element being changed before the edit), but only copies its element for editing when entered.
 */
template <typename ContainerType>
struct TPyWrapperElementEditIterator
{
	typedef TPyWrapperElementEditorTraits<ContainerType> FTraits;
	typedef TPyWrapperElementEditor<ContainerType> FEditorType;

	/** Common Python Object */
	PyObject_HEAD

	/** Instance being iterated over */
	ContainerType* IterInstance;

	/** Internal index to search for the next element from */
	int32 IterIndex;

	/** Number of elements in the instance when iteration started (when FTraits::bEditEachRequiresStableSize is true, as iteration fails if that changes) */
	Py_ssize_t IterNum;

	/** How the yielded editors emit change notifications for the owner of the container */
	EPropertyAccessChangeNotifyMode NotifyMode;

	/** New this iterator instance (called directly in C++) */
	static TPyWrapperElementEditIterator* New(PyTypeObject* InType)
	{
		TPyWrapperElementEditIterator* Self = (TPyWrapperElementEditIterator*)InType->tp_alloc(InType, 0);
		if (Self)
		{
			Self->IterInstance = nullptr;
			Self->IterIndex = 0;
			Self->IterNum = 0;
			Self->NotifyMode = EPropertyAccessChangeNotifyMode::Default;
		}
		return Self;
	}

	/** Free this iterator instance (called via tp_dealloc for Python) */
	static void Free(TPyWrapperElementEditIterator* InSelf)
	{
		Deinit(InSelf);
		Py_TYPE(InSelf)->tp_free((PyObject*)InSelf);
	}

	/** Initialize this iterator instance (called directly in C++) */
	static int Init(TPyWrapperElementEditIterator* InSelf, ContainerType* InInstance, const EPropertyAccessChangeNotifyMode InNotifyMode)
	{
		Deinit(InSelf);

		Py_INCREF(InInstance);
		InSelf->IterInstance = InInstance;
		InSelf->IterIndex = 0;
		InSelf->IterNum = ContainerType::Len(InInstance);
		InSelf->NotifyMode = InNotifyMode;

		return 0;
	}

	/** Deinitialize this iterator instance (called via Init and Free to restore the instance to its New state) */
	static void Deinit(TPyWrapperElementEditIterator* InSelf)
	{
		Py_XDECREF(InSelf->IterInstance);
		InSelf->IterInstance = nullptr;
		InSelf->IterIndex = 0;
		InSelf->IterNum = 0;
		InSelf->NotifyMode = EPropertyAccessChangeNotifyMode::Default;
	}

	/** Called to validate the internal state of this iterator instance prior to operating on it (should be called by all functions that expect to operate on an initialized type; will set an error state on failure) */
	static bool ValidateInternalState(TPyWrapperElementEditIterator* InSelf)
	{
		if (!InSelf->IterInstance)
		{
			PyUtil::SetPythonError(PyExc_Exception, Py_TYPE(InSelf), TEXT("Internal Error - IterInstance is null!"));
			return false;
		}

		return ContainerType::ValidateInternalState(InSelf->IterInstance);
	}

	/** Get the iterator */
	static PyObject* GetIter(TPyWrapperElementEditIterator* InSelf)
	{
		Py_INCREF(InSelf);
		return (PyObject*)InSelf;
	}

	/** Return an editor for the next element (if any) and advance the iterator */
	static PyObject* IterNext(TPyWrapperElementEditIterator* InSelf)
	{
		if (!ValidateInternalState(InSelf))
		{
			return nullptr;
		}

		if constexpr (FTraits::bEditEachRequiresStableSize)
		{
			if (ContainerType::Len(InSelf->IterInstance) != InSelf->IterNum)
			{
				PyUtil::SetPythonError(PyExc_RuntimeError, InSelf, *FString::Printf(TEXT("%s changed size during iteration"), *PyUtil::GetFriendlyTypename(InSelf->IterInstance)));
				return nullptr;
			}
		}

		// The next element is found lazily, as the container may have been modified while editing the previous element
		const int32 MaxIndex = FTraits::GetMaxIndex(InSelf->IterInstance);
		while (InSelf->IterIndex < MaxIndex && !FTraits::IsValidIndex(InSelf->IterInstance, InSelf->IterIndex))
		{
			++InSelf->IterIndex;
		}

		if (InSelf->IterIndex >= MaxIndex)
		{
			PyErr_SetObject(PyExc_StopIteration, Py_None);
			return nullptr;
		}

		typename FTraits::FElementKey ElementKey;
		if (!FTraits::MakeElementKey(InSelf->IterInstance, InSelf->IterIndex++, ElementKey))
		{
			return nullptr;
		}

		FPyObjectPtr PyKey;
		if constexpr (FTraits::bEditEachYieldsKey)
		{
			// A copy, as the key used by the editor must not be changed by the caller
			PyKey = FPyObjectPtr::StealReference(FTraits::GetElementPyKey(InSelf->IterInstance, ElementKey));
			if (!PyKey)
			{
				return nullptr;
			}
		}

		typedef TPyPtr<FEditorType> FEditorPtr;
		FEditorPtr NewEditor = FEditorPtr::StealReference(FEditorType::CreateEditor(InSelf->IterInstance, MoveTemp(ElementKey), InSelf->NotifyMode));
		if (!NewEditor)
		{
			return nullptr;
		}

		if constexpr (FTraits::bEditEachYieldsKey)
		{
			return PyTuple_Pack(2, PyKey.Get(), (PyObject*)NewEditor.GetPtr());
		}
		else
		{
			return (PyObject*)NewEditor.Release();
		}
	}

	/** Implementation of 'edit_each' for the container (returns new reference) */
	static PyObject* EditEach(ContainerType* InSelf, PyObject* InArgs, PyObject* InKwds)
	{
		PyObject* PyNotifyModeObj = nullptr;

		static const char *ArgsKwdList[] = { "notify_mode", nullptr };
		if (!PyArg_ParseTupleAndKeywords(InArgs, InKwds, "|O:edit_each", (char**)ArgsKwdList, &PyNotifyModeObj))
		{
			return nullptr;
		}

		EPropertyAccessChangeNotifyMode EditNotifyMode = EPropertyAccessChangeNotifyMode::Default;
		if (!PyWrapperElementEditorUtil::ParseNotifyMode((PyObject*)InSelf, PyNotifyModeObj, EditNotifyMode) || !ContainerType::ValidateInternalState(InSelf))
		{
			return nullptr;
		}

		typedef TPyPtr<TPyWrapperElementEditIterator> FIteratorPtr;
		FIteratorPtr NewIterator = FIteratorPtr::StealReference(New(FTraits::GetEditIteratorType()));
		if (!NewIterator || Init(NewIterator, InSelf, EditNotifyMode) != 0)
		{
			return nullptr;
		}

		return (PyObject*)NewIterator.Release();
	}
};

/** Initialize the Python type for the element editor of the given wrapped type (and traits) */
template <typename ContainerType, typename TraitsType = TPyWrapperElementEditorTraits<ContainerType>>
PyTypeObject InitializePyWrapperElementEditorType(const char* InTypeName, const char* InTypeDoc)
{
	typedef TPyWrapperElementEditor<ContainerType, TraitsType> FEditorType;

	struct FFuncs
	{
		static void Dealloc(FEditorType* InSelf)
		{
			FEditorType::Free(InSelf);
		}

		static int Traverse(FEditorType* InSelf, visitproc InVisit, void* InArg)
		{
			return FEditorType::Traverse(InSelf, InVisit, InArg);
		}

		static int Clear(FEditorType* InSelf)
		{
			return FEditorType::Clear(InSelf);
		}
	};

	struct FMethods
	{
		static PyObject* Enter(FEditorType* InSelf)
		{
			return FEditorType::Enter(InSelf);
		}

		static PyObject* Exit(FEditorType* InSelf, PyObject* InArgs)
		{
			PyObject* PyExceptionTypeObj = nullptr;
			PyObject* PyExceptionValueObj = nullptr;
			PyObject* PyTracebackObj = nullptr;
			if (!PyArg_ParseTuple(InArgs, "OOO:__exit__", &PyExceptionTypeObj, &PyExceptionValueObj, &PyTracebackObj))
			{
				return nullptr;
			}

			if (FEditorType::Exit(InSelf, PyExceptionTypeObj) != 0)
			{
				return nullptr;
			}

			// Never suppress an exception raised within the 'with' block
			Py_RETURN_FALSE;
		}
	};

	struct FGetSets
	{
		static PyObject* GetValue(FEditorType* InSelf, void* InClosure)
		{
			return FEditorType::GetValue(InSelf);
		}

		static int SetValue(FEditorType* InSelf, PyObject* InValue, void* InClosure)
		{
			return FEditorType::SetValue(InSelf, InValue);
		}
	};

	static PyMethodDef PyMethods[] = {
		{ "__enter__", PyCFunctionCast(&FMethods::Enter), METH_NOARGS, "__enter__(self) -> Any -- copy the value being edited, returning this editor" },
		{ "__exit__", PyCFunctionCast(&FMethods::Exit), METH_VARARGS, "__exit__(self, exc_type, exc_value, traceback) -> bool -- write the value back, unless an exception was raised" },
		{ nullptr, nullptr, 0, nullptr }
	};

	static PyGetSetDef PyGetSets[] = {
		{ PyCStrCast("value"), (getter)&FGetSets::GetValue, (setter)&FGetSets::SetValue, PyCStrCast("the value being edited (a copy), which is written back on exit; edit it in place, or assign a new value (eg, for immutable types)"), nullptr },
		{ nullptr, nullptr, nullptr, nullptr, nullptr }
	};

	PyTypeObject PyType = {
		PyVarObject_HEAD_INIT(nullptr, 0)
		InTypeName, /* tp_name */
		sizeof(FEditorType), /* tp_basicsize */
	};

	// No tp_new, as instances may only be created via the 'edit' or 'edit_each' methods of the container
	PyType.tp_dealloc = (destructor)&FFuncs::Dealloc;
	PyType.tp_traverse = (traverseproc)&FFuncs::Traverse;
	PyType.tp_clear = (inquiry)&FFuncs::Clear;

	PyType.tp_methods = PyMethods;
	PyType.tp_getset = PyGetSets;

	// Supports cyclic GC, as the value can be any Python object (including one that refers back to the editor)
	PyType.tp_flags = Py_TPFLAGS_DEFAULT | Py_TPFLAGS_HAVE_GC;
	PyType.tp_doc = InTypeDoc;

	return PyType;
}

/** Initialize the Python type for the element edit iterator of the given container type */
template <typename ContainerType>
PyTypeObject InitializePyWrapperElementEditIteratorType(const char* InTypeName, const char* InTypeDoc)
{
	typedef TPyWrapperElementEditIterator<ContainerType> FIteratorType;

	struct FFuncs
	{
		static void Dealloc(FIteratorType* InSelf)
		{
			FIteratorType::Free(InSelf);
		}

		static PyObject* GetIter(FIteratorType* InSelf)
		{
			return FIteratorType::GetIter(InSelf);
		}

		static PyObject* IterNext(FIteratorType* InSelf)
		{
			return FIteratorType::IterNext(InSelf);
		}
	};

	PyTypeObject PyType = {
		PyVarObject_HEAD_INIT(nullptr, 0)
		InTypeName, /* tp_name */
		sizeof(FIteratorType), /* tp_basicsize */
	};

	// No tp_new, as instances may only be created via the 'edit_each' method of the container
	PyType.tp_dealloc = (destructor)&FFuncs::Dealloc;
	PyType.tp_iter = (getiterfunc)&FFuncs::GetIter;
	PyType.tp_iternext = (iternextfunc)&FFuncs::IterNext;

	PyType.tp_flags = Py_TPFLAGS_DEFAULT;
	PyType.tp_doc = InTypeDoc;

	return PyType;
}

#endif	// WITH_PYTHON
