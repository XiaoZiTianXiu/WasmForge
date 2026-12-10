// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IncludePython.h"
#include "PyPtr.h"
#include "CoreMinimal.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/StringView.h"
#include "Delegates/IDelegateInstance.h"
#include "Logging/LogMacros.h"
#include "Misc/CoreMisc.h"
#include "Templates/Requires.h"
#include "UObject/Field.h"
#include "UObject/FieldIterator.h"

#include <type_traits>

DECLARE_LOG_CATEGORY_EXTERN(LogPython, Log, All);

#if WITH_PYTHON

struct FPropertyAccessChangeNotify;
struct FPythonContentModuleInfo;
class FPyWrapperOwnerContext;

/** Cast a function pointer to PyCFunction (via a void* to avoid a compiler warning) */
#define PyCFunctionCast(FUNCPTR) (PyCFunction)(void*)(FUNCPTR)

/** Cast a string literal to a char* (via a void* to avoid a compiler warning) */
#define PyCStrCast(STR) (char*)(void*)(STR)

namespace UE::Python::Private
{

/**
 * Set to true whenever we're running user-defined Python script.
 * This is primarily set for FPythonScriptPlugin::EvalString, but should 
 * also be set whenever calling back into user-defined Python from other
 * places (eg, PythonGeneratedClass functions, delegates, etc).
 */
extern bool GIsRunningUserScript;

/**
 * Keeps the FBlueprintCoreDelegates::OnScriptException handler bound while Python is executing.
 * The outermost live scope binds the handler and unbinds it on destruction, so nothing stays bound
 * between Python executions (a persistent handler would be reached from AutoRTFM transactions, which
 * this uninstrumented module can't support). Bind scopes wrap coarse entry points (tick, exec) and
 * only keep the handler bound; Capture scopes wrap a single function call and record its script
 * errors from both OnScriptException and FScriptExceptionHandler (KismetExecutionMessage), to raise
 * them once the call has returned. Game thread only.
 */
struct FScriptExceptionScope
{
	enum class EMode
	{
		Bind,
		Capture,
	};

	explicit FScriptExceptionScope(EMode InMode);
	~FScriptExceptionScope();

	FScriptExceptionScope(const FScriptExceptionScope&) = delete;
	FScriptExceptionScope& operator=(const FScriptExceptionScope&) = delete;

	EMode Mode;

	/** The scope that was active when this one started, restored on destruction */
	FScriptExceptionScope* Outer = nullptr;

	/** Valid only on the scope that bound the handler (the outermost) */
	FDelegateHandle OnScriptExceptionHandle;

	/**
	 * Capture mode only: raise what the call recorded into Python (warnings, then the error).
	 * Returns false if a Python exception is now set.
	 */
	bool RaiseCaptured(const TCHAR* InErrorCtxt);

	/** Capture mode only: record an error; the first one is the call's cause */
	void RecordError(const FString& InMessage);

	/** Capture mode only: whether an error was recorded, and its message */
	bool bCaught = false;
	FString Message;

	/** Capture mode only: FScriptExceptionHandler warnings, raised after the call (a filter can make them exceptions) */
	TArray<FString> Warnings;

	/** Capture mode only: this call's FScriptExceptionHandler */
	TOptional<FScopedScriptExceptionHandler> ScriptExceptionHandler;

	/**
	 * Capture mode only: FBlueprintCoreDelegates::GetScriptExceptionClaimDepth() when this scope
	 * started; only a claim already active then owns it, so a nested call's own capture (and any
	 * claim it takes) is unaffected.
	 */
	int32 ClaimDepthAtInstall = 0;
};

/** The innermost live FScriptExceptionScope, or null when Python isn't executing (and the handler is unbound) */
extern FScriptExceptionScope* GActiveScriptExceptionScope;

}

namespace PyUtil
{
	/** Compare normalized paths by whole components, case-insensitively. Equal paths also overlap. */
	bool DoPythonContentModulePathsOverlap(FStringView InPathA, FStringView InPathB);

	/** Normalize separators and relative components without losing a UNC prefix. False if relative components cannot collapse. */
	bool NormalizePythonPath(FString& InOutPath);

	/** Module names omit mount-root delimiters; package paths retain them. */
	bool IsValidPythonContentModuleName(const FString& InName);

	/** Names and normalized package/filesystem roots must be exclusive to a content module. */
	bool DoPythonContentModulesConflict(const FPythonContentModuleInfo& InContentModule, const FPythonContentModuleInfo& InOtherContentModule);

	/** Cache the shipped lifecycle helpers after Python script paths are set up, before content can unload. */
	bool InitializeContentLifecycle();

	/** Release cached helpers after content teardown and before finalizing Python. */
	void ShutdownContentLifecycle();

	/**
	 * Blocks imports and new generated types from closing Python roots during object release.
	 * Install after teardown callbacks and keep alive through Python and Unreal garbage collection.
	 * Nested guards are supported; IsActive must be checked before releasing objects.
	 */
	class FScopedModuleImportBlocker
	{
	public:
		explicit FScopedModuleImportBlocker(TConstArrayView<FString> InPaths);
		~FScopedModuleImportBlocker();

		FScopedModuleImportBlocker(const FScopedModuleImportBlocker&) = delete;
		FScopedModuleImportBlocker& operator=(const FScopedModuleImportBlocker&) = delete;

		bool IsActive() const
		{
			return Blocker.IsValid();
		}

	private:
		TArray<FString> Paths;
		FPyObjectPtr Blocker;
	};

	/** Reject new generated types originating in guarded roots, setting a Python exception on rejection. Requires the GIL. */
	bool IsTypeGenerationAllowed(PyTypeObject* InPyType);

	/** Types used by various APIs that change between versions */
#if PY_MAJOR_VERSION >= 3 && PY_MINOR_VERSION >= 2
	typedef PyObject FPySliceType;
	typedef Py_hash_t FPyHashType;
	typedef PyObject FPyCodeObjectType;
#else	// PY_MAJOR_VERSION >= 3 && PY_MINOR_VERSION >= 2
	typedef long FPyHashType;
	typedef PySliceObject FPySliceType;
	typedef PyCodeObject FPyCodeObjectType;
#endif	// PY_MAJOR_VERSION >= 3 && PY_MINOR_VERSION >= 2

	/** Character type that this version of Python uses in its API */
	typedef wchar_t FPyApiChar;
	typedef TArray<FPyApiChar> FPyApiBuffer;

	/** Convert a TCHAR to a transient buffer that can be passed to a Python API that doesn't hold the result */
	#define TCHARToPyApiChar(InStr) TCHAR_TO_WCHAR(InStr)

	extern const FName DefaultPythonPropertyName;

	/** Convert a TCHAR to a persistent buffer that can be passed to a Python API that does hold the result (you have to keep the buffer around as long as Python needs it) */
	FPyApiBuffer TCHARToPyApiBuffer(const TCHAR* InStr);

	/** Given a Python object, convert it to a string and extract the string value into an FString */
	FString PyObjectToUEString(PyObject* InPyObj);

	/** Given a Python string/unicode object, extract the string value into an FString */
	FString PyStringToUEString(PyObject* InPyStr);

	/** Given a Python object, convert it to its string representation (repr) and extract the string value into an FString */
	FString PyObjectToUEStringRepr(PyObject* InPyObj);

	/** Given two values, perform a rich-comparison and return the result */
	template <typename T, typename U>
	PyObject* PyRichCmp(const T& InLHS, const U& InRHS, const int InOp)
	{
		const bool bResult = 
			(InOp == Py_EQ && InLHS == InRHS) ||
			(InOp == Py_NE && InLHS != InRHS) ||
			(InOp == Py_LT && InLHS < InRHS)  ||
			(InOp == Py_GT && InLHS > InRHS)  ||
			(InOp == Py_LE && InLHS <= InRHS) ||
			(InOp == Py_GE && InLHS >= InRHS);
		return PyBool_FromLong(bResult);
	}

	/** Stack of context information given when calling PyEval_EvalCode */
	class FEvalStack
	{
	public:
		struct FEvalContext
		{
			const TCHAR* Context = nullptr;
			PyObject* GlobalDict = nullptr;
			PyObject* LocalDict = nullptr;
		};

		static FEvalStack& Get();

		void PushContext(FEvalContext&& Context);
		void PopContext();
		const FEvalContext* GetCurrentContext() const;

	private:
		TArray<FEvalContext> Stack;
	};

	/** Helper to manage a property pointer that may be potentially owned by a wrapper or stack instance */
	template <typename TPropType>
	class TPropOnScope
	{
		static_assert(std::is_base_of_v<FProperty, TPropType>, "TPropType must be a FProperty-based type!");

	public:
		static TPropOnScope OwnedReference(TPropType* InProp)
		{
			return TPropOnScope(InProp, true);
		}

		static TPropOnScope ExternalReference(TPropType* InProp)
		{
			return TPropOnScope(InProp, false);
		}

		TPropOnScope() = default;

		~TPropOnScope()
		{
			Reset();
		}

		TPropOnScope(const TPropOnScope&) = delete;
		TPropOnScope& operator=(const TPropOnScope&) = delete;

		template <
			typename TOtherPropType
			UE_REQUIRES(std::is_convertible_v<TOtherPropType*, TPropType*>)
		>
		TPropOnScope(TPropOnScope<TOtherPropType>&& Other)
		{
			bOwnsProp = Other.OwnsProp();
			Prop = Other.Release();

			Other.Reset();
		}

		template <
			typename TOtherPropType
			UE_REQUIRES(std::is_convertible_v<TOtherPropType*, TPropType*>)
		>
		TPropOnScope& operator=(TPropOnScope<TOtherPropType>&& Other)
		{
			if (this != (void*)&Other)
			{
				Reset();

				bOwnsProp = Other.OwnsProp();
				Prop = Other.Release();

				Other.Reset();
			}
			return *this;
		}

		explicit operator bool() const
		{
			return IsValid();
		}

		bool IsValid() const
		{
			return Prop != nullptr;
		}

		operator TPropType*() const
		{
			return Prop;
		}

		TPropType& operator*() const
		{
			check(Prop);
			return *Prop;
		}

		TPropType* operator->() const
		{
			check(Prop);
			return Prop;
		}

		TPropType* Get() const
		{
			return Prop;
		}

		bool OwnsProp() const
		{
			return bOwnsProp;
		}

		TPropType* Release()
		{
			TPropType* LocalProp = Prop;
			Prop = nullptr;
			bOwnsProp = false;
			return LocalProp;
		}

		void Reset()
		{
			if (bOwnsProp)
			{
				delete Prop;
			}
			Prop = nullptr;
			bOwnsProp = false;
		}

		void AddReferencedObjects(FReferenceCollector& Collector)
		{
			if (Prop)
			{
				((std::remove_const_t<TPropType>*)Prop)->AddReferencedObjects(Collector);
			}
		}

	private:
		TPropOnScope(TPropType* InProp, const bool InOwnsProp)
			: Prop(InProp)
			, bOwnsProp(InOwnsProp)
		{
		}

		TPropType* Prop = nullptr;
		bool bOwnsProp = false;
	};

	typedef TPropOnScope<FProperty> FPropOnScope;
	typedef TPropOnScope<const FProperty> FConstPropOnScope;
	typedef TPropOnScope<FArrayProperty> FArrayPropOnScope;
	typedef TPropOnScope<const FArrayProperty> FConstArrayPropOnScope;
	typedef TPropOnScope<FSetProperty> FSetPropOnScope;
	typedef TPropOnScope<const FSetProperty> FConstSetPropOnScope;
	typedef TPropOnScope<FMapProperty> FMapPropOnScope;
	typedef TPropOnScope<const FMapProperty> FConstMapPropOnScope;

	/** Helper used to hold the value for a property value on the stack */
	class FPropValueOnScope
	{
	public:
		explicit FPropValueOnScope(FConstPropOnScope&& InProp);
		~FPropValueOnScope();

		bool SetValue(PyObject* InPyObj, const TCHAR* InErrorCtxt);

		bool IsValid() const;

		const FProperty* GetProp() const;

		void* GetValue(const int32 InArrayIndex = 0) const;

	private:
		FConstPropOnScope Prop;
		void* Value = nullptr;
	};

	/** Helper used to hold the value for a single fixed array element on the stack */
	class FFixedArrayElementOnScope : public FPropValueOnScope
	{
	public:
		explicit FFixedArrayElementOnScope(const FProperty* InProp);
	};

	/** Helper used to hold the value for a single array element on the stack */
	class FArrayElementOnScope : public FPropValueOnScope
	{
	public:
		explicit FArrayElementOnScope(const FArrayProperty* InProp);
	};

	/** Helper used to hold the value for a single set element on the stack */
	class FSetElementOnScope : public FPropValueOnScope
	{
	public:
		explicit FSetElementOnScope(const FSetProperty* InProp);
	};

	/** Helper used to hold the value for a single map key on the stack */
	class FMapKeyOnScope : public FPropValueOnScope
	{
	public:
		explicit FMapKeyOnScope(const FMapProperty* InProp);
	};

	/** Helper used to hold the value for a single map value on the stack */
	class FMapValueOnScope : public FPropValueOnScope
	{
	public:
		explicit FMapValueOnScope(const FMapProperty* InProp);
	};

	/** Helper used to hold the stack data for a UFunction call */
	struct FFunctionStackOnScope
	{
	public:
		FFunctionStackOnScope(const UFunction* InFunc, void* InStackMemory)
			: Func(InFunc)
			, StackMemory(InStackMemory)
		{
			for (TFieldIterator<FProperty> PropIt(Func); PropIt; ++PropIt)
			{
				PropIt->InitializeValue_InContainer(StackMemory);
			}
		}

		~FFunctionStackOnScope()
		{
			for (TFieldIterator<FProperty> PropIt(Func); PropIt; ++PropIt)
			{
				PropIt->DestroyValue_InContainer(StackMemory);
			}
		}

		const UFunction* GetFunction() const
		{
			return Func;
		}

		void* GetMemory() const
		{
			return StackMemory;
		}

	private:
		const UFunction* Func = nullptr;
		void* StackMemory = nullptr;
	};
	#define PY_UFUNCTION_STACK(NAME, FUNCTION) \
		PyUtil::FFunctionStackOnScope NAME(FUNCTION, FMemory_Alloca_Aligned(FMath::Max(1, (FUNCTION)->GetStructureSize()), (FUNCTION)->GetMinAlignment()))

	/** Struct containing information needed to construct a property instance */
	struct FPropertyDef
	{
		FPropertyDef()
			: PropertyClass(nullptr)
			, PropertySubType(nullptr)
			, KeyDef()
			, ValueDef()
		{
		}

		explicit FPropertyDef(FFieldClass* InPropertyClass, UObject* InPropertySubType = nullptr, TSharedPtr<FPropertyDef> InKeyDef = nullptr, TSharedPtr<FPropertyDef> InValueDef = nullptr)
			: PropertyClass(InPropertyClass)
			, PropertySubType(InPropertySubType)
			, KeyDef(InKeyDef)
			, ValueDef(InValueDef)
		{
		}

		FPropertyDef(const FProperty* InProperty);

		FORCEINLINE bool operator==(const FPropertyDef& Other) const
		{
			return PropertyClass == Other.PropertyClass
				&& PropertySubType == Other.PropertySubType
				&& (KeyDef.IsValid() == Other.KeyDef.IsValid() || *KeyDef == *Other.KeyDef)
				&& (ValueDef.IsValid() == Other.ValueDef.IsValid() || *ValueDef == *Other.ValueDef);
		}

		FORCEINLINE bool operator!=(const FPropertyDef& Other) const
		{
			return !(*this == Other);
		}

		/** Class of the property to create */
		FFieldClass* PropertyClass;

		/** Sub-type of the property (the class for object properties, the struct for struct properties, the enum for enum properties, the function for delegate properties) */
		UObject* PropertySubType;

		/** Key definition of this property (for map properties) */
		TSharedPtr<FPropertyDef> KeyDef;

		/** Value definition of this property (for array, set, map, and optional properties) */
		TSharedPtr<FPropertyDef> ValueDef;
	};

	/** Given a Python type, work out what kind of property we would need to create to hold this data */
	bool CalculatePropertyDef(PyTypeObject* InPyType, FPropertyDef& OutPropertyDef);

	/** Given a Python instance, work out what kind of property we would need to create to hold this data */
	bool CalculatePropertyDef(PyObject* InPyObj, FPropertyDef& OutPropertyDef);

	/** Given a Python instance, work out whether this will produce an Optional property def, and if so (and requested), get the value that the Optional type will hold */
	bool IsOptionalPropertyDef(PyObject* InPyObj, PyObject** OutPyValueObj = nullptr);

	/** Given a property definition, create a property instance */
	FProperty* CreateProperty(const FPropertyDef& InPropertyDef, const int32 InArrayDim = 1, FFieldVariant InOuter = nullptr, const FName InName = DefaultPythonPropertyName);

	/** Given a Python type, create a compatible property instance */
	FProperty* CreateProperty(PyTypeObject* InPyType, const int32 InArrayDim = 1, FFieldVariant InOuter = nullptr, const FName InName = DefaultPythonPropertyName);

	/** Given a Python instance, create a compatible property instance */
	FProperty* CreateProperty(PyObject* InPyObj, const int32 InArrayDim = 1, FFieldVariant InOuter = nullptr, const FName InName = DefaultPythonPropertyName);

	/** Check to see if the given property is an input parameter for a function */
	bool IsInputParameter(const FProperty* InParam);

	/** Check to see if the given property is an output parameter for a function */
	bool IsOutputParameter(const FProperty* InParam);

	/** Import a UHT default value on the given property */
	void ImportDefaultValue(const FProperty* InProp, void* InPropValue, const FString& InDefaultValue);

	/** Invoke a function call. Returns false if a Python exception was raised */
	bool InvokeFunctionCall(UObject* InObj, const UFunction* InFunc, void* InBaseParamsAddr, const TCHAR* InErrorCtxt);

	/** Given a Python function, get the names of the arguments along with their default values */
	bool InspectFunctionArgs(PyObject* InFunc, TArray<FString>& OutArgNames, TArray<FPyObjectPtr>* OutArgDefaults = nullptr);

	/** Validate that the given Python object is valid for a 'type' parameter used by containers */
	int ValidateContainerTypeParam(PyObject* InPyObj, FPropertyDef& OutPropDef, const char* InPythonArgName, const TCHAR* InErrorCtxt);

	/** Validate that the given Python object is valid for the 'len' parameter used by containers (a length outside of the int32 range raises OverflowError) */
	int ValidateContainerLenParam(PyObject* InPyObj, int32 &OutLen, const char* InPythonArgName, const TCHAR* InErrorCtxt);

	/** Validate that the given length (eg, of the result of an operation) can be held by a container, which is int32 sized (a length outside of the int32 range raises OverflowError) */
	int ValidateContainerLen(const int64 InLen, const TCHAR* InErrorCtxt);

	/** Validate that the given index is valid for the container length */
	int ValidateContainerIndexParam(const Py_ssize_t InIndex, const Py_ssize_t InLen, const FProperty* InProp, const TCHAR* InErrorCtxt);

	/** Resolve a container index (taking into account negative indices) */
	Py_ssize_t ResolveContainerIndexParam(const Py_ssize_t InIndex, const Py_ssize_t InLen);

	/**
	 * Fill a C-contiguous buffer view (eg, for memoryview or numpy) of InElementCount consecutive elements of InElementProp starting at InData, for a container's bf_getbuffer.
	 * Only numeric elements and native plain-old-data structs of numeric items can be viewed. The view holds a reference to InExporter. Release it with ReleaseContainerBufferView.
	 * @return 0 on success, or -1 with a BufferError set if the elements can't be viewed or the requested view can't be provided
	 */
	int FillContainerBufferView(PyObject* InExporter, const FProperty* InElementProp, void* InData, const int32 InElementCount, const bool bInReadOnly, Py_buffer* OutView, const int InFlags);

	/** Release a buffer view filled by FillContainerBufferView (for a container's bf_releasebuffer) */
	void ReleaseContainerBufferView(Py_buffer* InView);

	/**
	 * Copy a buffer (eg, a numpy array) into a new container when its items exactly match the layout of InElementDef elements.
	 * The buffer must be C-contiguous, with shape (N) for elements of one item, or (N, items per element) for structs of several.
	 * InCopyToContainer creates a container of N elements and copies the buffer's data into it, or returns false with an error set.
	 * @return 1 if copied, 0 if the object isn't a matching buffer and should be converted element by element, or -1 with an error set
	 */
	int CopyMatchingBufferToContainer(PyObject* InPyObject, const FPropertyDef& InElementDef, TFunctionRef<bool(int32 InElementCount, TConstArrayView64<uint8> InElementData)> InCopyToContainer, const TCHAR* InErrorCtxt);

	/**
	 * A NewObject wrapper for Python which catches some internal check conditions and raises them as Python exceptions instead.
	 *
	 * @param InObjClass The class type to create an instance of.
	 * @param InOuter The outer object that should host the new instance.
	 * @param InName The name that should be given to the new instance (will generate a unique name if None).
	 * @param InBaseClass The base class type required for InObjClass (ignored if null).
	 */
	UObject* NewObject(UClass* InObjClass, UObject* InOuter, const FName InName, UClass* InBaseClass, const TCHAR* InErrorCtxt);

	/**
	 * Given a Python object, try and get the owner Unreal object for the instance.
	 * For wrapped objects this is the wrapped instance, for wrapped structs and containers it will attempt to walk through the owner chain to find a wrapped object.
	 * @return The owner Unreal object, or null.
	 */
	UObject* GetOwnerObject(PyObject* InPyObj);

	/**
	 * Given a Python object, reset its owner if it's a wrapped copy, so that it's no longer validated against (or keeps alive) its owner.
	 * Does nothing for wrapped references, as they rely on their owner to keep the memory they reference alive.
	 */
	void ResetCopyOwner(PyObject* InPyObj);

	/** Given a Python object, set its owner if it's a wrapped copy (eg, so that edits to the copy are validated against the owner of the value it was copied from) */
	void SetCopyOwner(PyObject* InPyObj, const FPyWrapperOwnerContext& InOwnerContext);

	/** Whether the given Python object is a wrapped copy (a struct, container or delegate that owns its memory, rather than referencing memory belonging to its owner) */
	bool IsWrappedCopy(PyObject* InPyObj);

	/**
	 * Whether the memory referenced by the given Python object is still valid to access.
	 * A wrapped reference's owner chain only keeps the owner wrappers alive, so once the Unreal object at the root of the chain is destroyed or replaced by reinstancing, the memory it referenced is freed.
	 */
	bool IsWrappedValueMemoryValid(PyObject* InPyObj);

	/**
	 * Whether the property editor's edit gates apply to the running Python code: the Editor.Scripting.EnforceEditorPropertyAccess
	 * CVar, unless the running context is inside an unreal.LegacyPropertyAccess scope. Must be called with the GIL held.
	 */
	bool ShouldEnforceEditorPropertyAccess();

	/**
	 * Validate that the given property can be read from the given struct, using the same gate as GetPropertyValue but without getting the value (will set an error state on failure).
	 */
	bool ValidateCanGetPropertyValue(const UStruct* InStruct, const FProperty* InProp, const char* InAttributeName, const TCHAR* InErrorCtxt);

	/** Get the current value of the given property from the given struct */
	PyObject* GetPropertyValue(const UStruct* InStruct, const void* InStructData, const FProperty* InProp, const char *InAttributeName, PyObject* InOwnerPyObject, const TCHAR* InErrorCtxt);

	/** What a property write is doing, which decides whether the editor property-access gate applies to it. */
	enum class EPropertyWriteKind : uint8
	{
		/** Changing a value that already exists. Subject to the editor property-access gate. */
		Edit,
		/** Populating a value that is being built, which no editor UI has ever shown. Property flags only. */
		Construct,
	};

	/**
	 * Set the current value of the given property from the given struct.
	 * @param InOwnerObject The object that owns the property, or null for struct data that has no owner.
	 *        Supplies the owning instance to the editor property-access gate. Deliberately has no default:
	 *        omitting an available owner silently weakens that gate.
	 * @param InWriteKind Whether this write edits an existing value or populates one under construction.
	 */
	int SetPropertyValue(const UStruct* InStruct, void* InStructData, PyObject* InValue, const FProperty* InProp, const char *InAttributeName, const FPropertyAccessChangeNotify* InChangeNotify, const uint64 InReadOnlyFlags, const bool InOwnerIsTemplate, const TCHAR* InErrorCtxt, const TConstArrayView<void*>& InArchetypeInstStructData, const UObject* InOwnerObject, const EPropertyWriteKind InWriteKind = EPropertyWriteKind::Edit);

	/**
	 * Validate that the given property can be set on the given struct, using the same gate as SetPropertyValue but without setting a value (will set an error state on failure).
	 * Parameters are as for SetPropertyValue.
	 */
	bool ValidateCanSetPropertyValue(const UStruct* InStruct, void* InStructData, const FProperty* InProp, const char *InAttributeName, const uint64 InReadOnlyFlags, const bool InOwnerIsTemplate, const TCHAR* InErrorCtxt, const UObject* InOwnerObject, const EPropertyWriteKind InWriteKind = EPropertyWriteKind::Edit);

	/**
	 * Get the struct that holds the given property of the given object.
	 * This is the class of the object, or the sparse class data struct of its class if the property is from the sparse class data.
	 */
	const UStruct* GetObjectPropertyOwnerStruct(const UObject* InObject, const FProperty* InProp);

	/**
	 * Get the memory that holds the given property of the given object.
	 * This is the object, or the sparse class data of its class if the property is from the sparse class data (which is only created if bInCreate is true).
	 * @return null if the property is from the sparse class data and it doesn't exist (and wasn't created).
	 */
	void* GetObjectPropertyContainer(UObject* InObject, const FProperty* InProp, const bool bInCreate);

	/**
	 * Resolve the struct and memory that hold the property described by the given owner context, when its owner is a wrapped object or struct.
	 * For an object, a property from the sparse class data of its class is held by the sparse class data (which is never created by this).
	 * @return false if the owner isn't a wrapped object or struct, or the memory that would hold the property doesn't exist.
	 */
	bool ResolveOwnerPropertyContainer(const FPyWrapperOwnerContext& InOwnerContext, const UStruct*& OutOwnerStruct, void*& OutOwnerData);

	/**
	 * Validate that the property described by the given owner context can be edited on its owner, as if it were being set via set_editor_property (will set an error state on failure).
	 * Contexts without an owner property, or whose owner isn't a wrapped object or struct, are always valid.
	 */
	bool ValidateCanEditOwnerProperty(const FPyWrapperOwnerContext& InOwnerContext, const TCHAR* InErrorCtxt);

	/**
	 * Get the values of the property described by the given owner context on the archetype instances (including subclass CDOs) that inherit its value from the owner, when the owner is a wrapped template object.
	 * Like set_editor_property, an instance only inherits the value if its complete value is identical to the value on the owner (and on every archetype in between), so this must be called before the value on the owner is changed.
	 * @param InOwnerValue The value of the property on the owner, which is used to validate that it's the value described by the owner context (nothing is returned if it's not).
	 */
	void GetArchetypeInstancesInheritingOwnerPropertyValue(const FPyWrapperOwnerContext& InOwnerContext, const void* InOwnerValue, TArray<void*>& OutArchetypeInstValues);

	/**
	 * Check to see if the given object implements a length function.
	 * The length function isn't called, so PyObject_Length may still fail (and set an error) for an object that has one.
	 * @return true if it does, false otherwise.
	 */
	bool HasLength(PyObject* InObj);

	/**
	 * Check to see if the given type implements a length function.
	 * @return true if it does, false otherwise.
	 */
	bool HasLength(PyTypeObject* InType);

	/**
	 * Check to see if the given object looks like a mapping type (implements a "keys" function).
	 * @return true if it does, false otherwise.
	 */
	bool IsMappingType(PyObject* InObj);

	/**
	 * Check to see if the given type looks like a mapping type (implements a "keys" function).
	 * @return true if it does, false otherwise.
	 */
	bool IsMappingType(PyTypeObject* InType);

	/**
	 * Cache of on-disk Python modules to optimize repeated IsModuleAvailableForImport queries.
	 * @note This cache does not automatically watch or update itself from file-system changes after the initial scan!
	 */
	class FOnDiskModules
	{
	public:
		FOnDiskModules() = default;

		explicit FOnDiskModules(FString InModuleNameWildcard)
			: ModuleNameWildcard(MoveTemp(InModuleNameWildcard))
		{
		}

		/**
		 * Add any module files found under the given path.
		 * @note Function is non-recursive, and will find both "{Module}.py" and "{Module}/__init__.py" module layouts.
		 */
		void AddModules(const TCHAR* InPath);

		/**
		 * Remove any module files found under the given path.
		 */
		void RemoveModules(const TCHAR* InPath);

		/**
		 * Check to see whether the given module is known to the cache, optionally returning the actual module file location if it is.
		 * @note Will look for both "{Module}.py" and "{Module}/__init__.py" module layouts.
		 */
		bool HasModule(const TCHAR* InModuleName, FString* OutResolvedFile = nullptr) const;

	private:
		FString ModuleNameWildcard;

		TSet<FString> CachedModules;
	};

	/**
	 * Get the cache of on-disk Unreal Python modules ("unreal_*" wildcard).
	 */
	FOnDiskModules& GetOnDiskUnrealModulesCache();

	/**
	 * Test to see whether the given module is available for import (is in the sys.modules table (which includes built-in modules), or is in any known sys.path path).
	 * @note This function can't handle dot separated names.
	 */
	bool IsModuleAvailableForImport(const TCHAR* InModuleName, const FOnDiskModules* InOnDiskModules = nullptr, FString* OutResolvedFile = nullptr);

	/**
	 * Test to see whether the given module is available for import (is in the sys.modules table).
	 * @note This function can't handle dot separated names.
	 */
	bool IsModuleImported(const TCHAR* InModuleName, PyObject** OutPyModule = nullptr);

	/**
	 * Get the path to the Python interpreter executable of the Python SDK this plugin was compiled against.
	 */
	FString GetInterpreterExecutablePath(bool* OutIsEnginePython = nullptr);

	/**
	 * Get the arch-specific path component for potential lib site-packages differences (currently X64/Arm) 
	 */
	FString GetArchString();

	/**
	 * Get static list of site-package subdirs to check
	 */
	const TArray<FString>& GetSitePackageSubdirs();

	/**
	 * Register the given path as a known site-packages path (@see site.addsitedir in Python).
	 */
	void AddSitePackagesPath(const FString& InPath);

	/**
	 * Ensure that the given path is on the sys.path list.
	 * @return True if the path was added, or false if it was invalid or already existed in sys.path.
	 */
	bool AddSystemPath(const FString& InPath);

	/**
	 * Remove the given path from the sys.path list.
	 * @return True if the path was removed, or false if it didn't exist in sys.path.
	 */
	bool RemoveSystemPath(const FString& InPath);

	/**
	 * Get the current sys.path list.
	 */
	TArray<FString> GetSystemPaths();

	/** A module that survived initial collection or was inserted into sys.modules during purge, even if cleanup later released it. */
	struct FLeakedPythonModule
	{
		/** The module's sys.modules key; it may still be present if reinsertion exhausted the cleanup retry limit. */
		FString Name;

		/**
		 * For an initial survivor, bounded descriptions of direct GC-visible Python referrers before automatic cleanup.
		 * For a reinserted module, a status message reporting removal from sys.modules or exhaustion of the cleanup retry limit.
		 * This is not an exhaustive native reference chain.
		 */
		FString ReferrerSummary;

		/** Whether the module remains alive after cleanup, including replacements still in sys.modules at the retry limit. */
		bool bStillReferenced = true;
	};

	/** The outcome of PurgeImportedModulesUnderPaths for one of the directories it was given. */
	struct FPurgedModulesUnderPath
	{
		/** Names of the modules removed from sys.modules. */
		TArray<FString> PurgedModules;

		/** Initial collection survivors and reinserted modules, with diagnostics retained even when cleanup released them. */
		TArray<FLeakedPythonModule> LeakedModules;
	};

	/**
	 * Remove modules whose files, or all namespace-package search locations, live under the given directories.
	 * Clear parent-package bindings, invalidate import caches, and collect Python garbage.
	 * One pass for all the directories: a shared sys.modules walk and collection, and a module from one directory that
	 * is only still referenced by a module from another is not reported as leaked. A module under two of the
	 * directories is attributed to the deepest.
	 * For leaked modules, remove direct bindings in __main__ script globals (including private copies) and the
	 * supplied namespaces, then collect again. Keep the original leak diagnostics so callers can report script errors.
	 * Modules inserted into sys.modules during purge are removed in bounded retries. Their diagnostics report cleanup
	 * status instead of referrers, including replacements still present when the retry limit is reached.
	 * Non-weakrefable import proxies are removed and scrubbed without making lifetime claims in LeakedModules.
	 * References in other objects or native code are not forcibly removed.
	 * @param InPaths				Absolute directories the modules were imported from.
	 * @param InNamespacesToScrub	Dicts (eg, the console globals that start-up scripts import into) whose bindings to the removed modules are deleted too.
	 * @param OutResults			One entry per element of InPaths, in the same order.
	 * @param InPreviousResults    Optional results for the same paths, retaining name ownership across native garbage collection.
	 * @return False if the purge could not complete. Modules already removed are not restored; OutResults is unchanged on failure.
	 */
	bool PurgeImportedModulesUnderPaths(
		TConstArrayView<FString> InPaths,
		TConstArrayView<PyObject*> InNamespacesToScrub,
		TArray<FPurgedModulesUnderPath>& OutResults,
		TConstArrayView<FPurgedModulesUnderPath> InPreviousResults = {});

	/**
	 * Get the doc string of the given object (if any).
	 */
	FString GetDocString(PyObject* InPyObj);

	/**
	 * Get the friendly value of the given struct that can be used when stringifying struct values for Python.
	 */
	FString GetFriendlyStructValue(const UScriptStruct* InStruct, const void* InStructValue, const uint32 InPortFlags);

	/**
	 * Get the friendly value of the given property that can be used when stringifying property values for Python.
	 */
	FString GetFriendlyPropertyValue(const FProperty* InProp, const void* InPropValue, const uint32 InPropPortFlags);

	/**
	 * Reparent the given wrapped type onto the new base type.
	 * Replacing InOldBasePyType (its primary base when null, only Python declared classes can replace another base).
	 * On failure OutError says why.
	 */
	bool RebasePythonType(PyTypeObject* InPyType, PyTypeObject* InNewBasePyType, FString& OutError, PyTypeObject* InOldBasePyType = nullptr);

	/**
	 * Rebase every Python declared subclass of the given type onto the new base type.
	 */
	void RebasePythonSubclasses(PyTypeObject* InOldBasePyType, PyTypeObject* InNewBasePyType);

	/**
	 * Get the friendly typename of the given object that can be used in error reporting.
	 */
	FString GetFriendlyTypename(PyTypeObject* InPyType);

	/**
	 * Get the friendly typename of the given object that can be used in error reporting.
	 * @note Passing a PyTypeObject returns the name of that object, rather than 'type'.
	 */
	FString GetFriendlyTypename(PyObject* InPyObj);

	template <typename T>
	FString GetFriendlyTypename(T* InPyObj)
	{
		return GetFriendlyTypename((PyObject*)InPyObj);
	}

	/**
	 * Get the clean type name for the given Python type (strip any module information).
	 */
	FString GetCleanTypename(PyTypeObject* InPyType);

	/**
	 * Get the clean type name for the given Python object (strip any module information).
	 * @note Passing a PyTypeObject returns the name of that object, rather than 'type'.
	 */
	FString GetCleanTypename(PyObject* InPyObj);

	template <typename T>
	FString GetCleanTypename(T* InPyObj)
	{
		return GetCleanTypename((PyObject*)InPyObj);
	}

	/**
	 * Get the generated type outer and name to use for the given Python type.
	 * @note This should only be called when immediately processing the generation request 
	 *       from Python, as it relies on getting information from the Python exec stack.
	 */
	void GetGeneratedTypeOuterAndName(PyTypeObject* InPyType, UObject*& OutOuter, FString& OutName);

	/**
	 * Get the generated display name to use for the given Python type.
	 */
	FString GetGeneratedTypeDisplayName(PyTypeObject* InPyType);

	/**
	 * Get the error context string of the given object.
	 */
	FString GetErrorContext(PyTypeObject* InPyType);
	FString GetErrorContext(PyObject* InPyObj);

	template <typename T>
	FString GetErrorContext(T* InPyObj)
	{
		return GetErrorContext((PyObject*)InPyObj);
	}

	/** Set the pending Python error, nesting any other pending error within this one */
	void SetPythonError(PyObject* InException, PyTypeObject* InErrorContext, const TCHAR* InErrorMsg);
	void SetPythonError(PyObject* InException, PyObject* InErrorContext, const TCHAR* InErrorMsg);
	void SetPythonError(PyObject* InException, const TCHAR* InErrorContext, const TCHAR* InErrorMsg);

	template <typename T>
	void SetPythonError(PyObject* InException, T* InErrorContext, const TCHAR* InErrorMsg)
	{
		return SetPythonError(InException, (PyObject*)InErrorContext, InErrorMsg);
	}

	/**
	 * Clear any pending Python error set by a failed cast, so that the cast can be treated as not applicable (eg, to return NotImplemented from a comparison).
	 * Errors that aren't an Exception (eg, KeyboardInterrupt or SystemExit), and MemoryError, are left pending as they must propagate.
	 * @return true if there is no longer a pending error, or false if the pending error must propagate.
	 */
	bool ClearFailedCastError();

	/** Set a Python warning (see PyErr_WarnEx for the return value meaning) */
	int SetPythonWarning(PyObject* InException, PyTypeObject* InErrorContext, const TCHAR* InErrorMsg);
	int SetPythonWarning(PyObject* InException, PyObject* InErrorContext, const TCHAR* InErrorMsg);
	int SetPythonWarning(PyObject* InException, const TCHAR* InErrorContext, const TCHAR* InErrorMsg);

	template <typename T>
	int SetPythonWarning(PyObject* InException, T* InErrorContext, const TCHAR* InErrorMsg)
	{
		return SetPythonWarning(InException, (PyObject*)InErrorContext, InErrorMsg);
	}

	/** Enable developer warnings (eg, deprecation warnings) */
	bool EnableDeveloperWarnings();

	/**
	 * Log and clear any pending Python error, optionally retrieving the error text that was logged.
	 * @return True if Python was in an error state, false otherwise.
	 */
	bool LogPythonError(FString* OutError = nullptr, const bool bInteractive = false);

	/**
	 * Re-throw and clear any pending Python error via FFrame::KismetExecutionMessage, optionally retrieving the error text that was thrown.
	 * @return True if Python was in an error state, false otherwise.
	 */
	bool ReThrowPythonError(FString* OutError = nullptr);

	/**
	 * Run the Python garbage collector to clean-up objects that have internal reference cycles that can be broken.
	 * @see https://github.com/python/cpython/blob/main/InternalDocs/garbage_collector.md#optimization-generations
	 */
	void CollectGarbage(int32 Generations = 2);

	/** Return true if it's currently considered safe to invoke Python from tick handlers */
	bool CanTickPython();

	/**
	 * Find the keys whose callable belongs to the given module, i.e. whose __module__ equals the module name; callables without a __module__ never match.
	 * Reading __module__ can run Python code that may modify the registry the candidates came from, so pass a snapshot of it.
	 * @return False, with a Python error set, if reading a __module__ raised anything other than AttributeError.
	 */
	bool FindKeysForCallableModule(TConstArrayView<TPair<FDelegateHandle, FPyObjectPtr>> InCandidates, PyObject* InPyModuleName, TArray<FDelegateHandle>& OutMatchingKeys);

	/**
	 * Find the keys whose callable compares equal to the given one.
	 * Comparing runs Python code (__eq__) that may modify the registry the candidates came from, so pass a snapshot of it.
	 * @return False, with a Python error set, if a comparison raised.
	 */
	bool FindKeysForEqualCallable(TConstArrayView<TPair<FDelegateHandle, FPyObjectPtr>> InCandidates, PyObject* InPyCallable, TArray<FDelegateHandle>& OutMatchingKeys);
}

#endif	// WITH_PYTHON
