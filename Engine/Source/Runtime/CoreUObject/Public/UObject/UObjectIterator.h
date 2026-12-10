// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	UObjectIterator.h: High level iterators for uobject
=============================================================================*/

#pragma once

#include "CoreMinimal.h"
#include "UObject/GarbageCollectionGlobals.h"
#include "UObject/UObjectHash.h"
#include "UObject/UObjectArray.h"
#include "UObject/ObjectVisibility.h"
#include "UObject/Object.h"
#include "UObject/Class.h"
#include "Misc/UEOps.h"

/**
 * Class for iterating through all objects, including class default objects, unreachable objects...all UObjects
 */
class FRawObjectIterator : public FUObjectArray::TIterator
{
public:
	/**
	 * Constructor
	 * @param	bOnlyGCedObjects	if true, skip all of the permanent objects
	 */
	FRawObjectIterator(bool bOnlyGCedObjects = false) :
		FUObjectArray::TIterator( GUObjectArray, bOnlyGCedObjects )
	{
	}
	/**
	 * Iterator dereference
	 * @return	the object pointer pointed at by the iterator
	 */
	UE_REWRITE FUObjectItem* operator*() const
	{
		// casting UObjectBase to UObject for clients
		return GetObject();
	}
	/**
	 * Iterator dereference
	 * @return	the object pointer pointed at by the iterator
	 */
	UE_REWRITE FUObjectItem* operator->() const
	{
		return GetObject();
	}
};


enum class UE_DEPRECATED(5.8, "EObjectIteratorThreadSafetyOptions should no longer be used. Use EGlobalObjectIteratorFlags instead.") EObjectIteratorThreadSafetyOptions : uint8
{
	None = 0,
	ThreadSafe = 1, // Use only with function local iterators. Persistent iterators may prevent (hang) UObject creation on worker threads otherwise.
	ThreadSafeAdvance = 2 // Can be used for global iterators but locks the global UObjectArray each time the iterator advances to the next object (can be slow but does not result in deadlocks).
};

enum class EObjectIteratorFlags : uint8
{
	None = 0,
	ExactClass = 1 << 0,
	OnlyGCedObjects = 1 << 1,
	IncludeRemote = 1 << 2
};
ENUM_CLASS_FLAGS(EObjectIteratorFlags)


inline EInternalObjectFlags GetObjectIteratorDefaultInternalExclusionFlags(EInternalObjectFlags InternalExclusionFlags, EObjectIteratorFlags IteratorFlags = EObjectIteratorFlags::None)
{
	return InternalExclusionFlags | EInternalObjectFlags::Unreachable | EInternalObjectFlags::AutoRTFMConstructionAborted | EInternalObjectFlags::PendingConstruction | UE::GetAsyncLoadingInternalFlagsExclusion()
#if UE_WITH_REMOTE_OBJECT_HANDLE
		| (EnumHasAnyFlags(IteratorFlags, EObjectIteratorFlags::IncludeRemote) ? EInternalObjectFlags::None : EInternalObjectFlags::Remote)
#endif
		;
}

namespace UE::ObjectIterator::Private
{
	struct FEmptyClassType
	{
	};

	enum EGlobalObjectIteratorFlags : uint8
	{
		None = 0,
		ThreadSafe	= 1 << 0, // Use only with function local iterators. Persistent iterators may prevent (hang) UObject creation on worker threads otherwise.
		ThreadSafeAdvance = 1 << 1, // Can be used for global iterators but locks the global UObjectArray each time the iterator advances to the next object (can be slow but does not result in deadlocks).
		RestrictToClass = 1 << 2 // Restrict iterated objects to objects of a given class (slower since every objects needs to have IsA() called on it)
	};
	ENUM_CLASS_FLAGS(EGlobalObjectIteratorFlags)

	/**
	 * Internal iterator type that iterates the global GUObjectArray used when not filtering iterated objects by class.
	 * Uses less memory (doesn't allocate a local array) but takes more time to iterate smaller subsets of objects.
	 */
	template <EGlobalObjectIteratorFlags IteratorOptions>
	class TGlobalObjectArrayIterator : public FUObjectArray::TIterator
	{
		static_assert((IteratorOptions& (EGlobalObjectIteratorFlags::ThreadSafe | EGlobalObjectIteratorFlags::ThreadSafeAdvance)) != (EGlobalObjectIteratorFlags::ThreadSafe | EGlobalObjectIteratorFlags::ThreadSafeAdvance),
			"EGlobalObjectIteratorFlags::ThreadSafe and EGlobalObjectIteratorFlags::ThreadSafeAdvance are mutually exclusive");

		using Super = FUObjectArray::TIterator;

		UE_REWRITE static constexpr bool IsThreadSafe() { return !!(IteratorOptions & EGlobalObjectIteratorFlags::ThreadSafe); }
		UE_REWRITE static constexpr bool IsThreadSafeAdvance() { return !!(IteratorOptions & EGlobalObjectIteratorFlags::ThreadSafeAdvance); }
		UE_REWRITE static constexpr bool ShouldRestrictToClass() { return !!(IteratorOptions & EGlobalObjectIteratorFlags::RestrictToClass); }

		/** Flags that returned objects must not have */
		EObjectFlags ExclusionFlags;
		/** Internal Flags that returned objects must not have */
		EInternalObjectFlags InternalExclusionFlags;
		/** Class to restrict results to */
		UE_NO_UNIQUE_ADDRESS std::conditional_t<ShouldRestrictToClass(), UClass*, FEmptyClassType> Class;

		bool AdvanceToNextObject()
		{
			bool bResult = false;
			if constexpr (IsThreadSafeAdvance())
			{
				GetIteratedArray().LockInternalArray();
				bResult = Super::Advance();
				GetIteratedArray().UnlockInternalArray();
			}
			else
			{
				bResult = Super::Advance();
			}
			return bResult;
		}

		UE_FORCEINLINE_HINT bool ShouldSkipObject(UObject* Object) const
		{
			if constexpr (ShouldRestrictToClass())
			{
				return Object->HasAnyFlags(ExclusionFlags) || Object->HasAnyInternalFlags(InternalExclusionFlags) || !Object->IsA(Class);
			}
			else
			{
				return Object->HasAnyFlags(ExclusionFlags) || Object->HasAnyInternalFlags(InternalExclusionFlags);
			}
		}

	public:

		/**
		 * Constructor
		 *
		 * @param	InClass						return only object of the class or a subclass
		 * @param	AdditionalExclusionFlags	RF_* flags that should not be included in results
		 * @param	InInternalExclusionFlags	EInternalObjectFlags flagged objects that should not be included in results
		 * @param	Flags						Iterator flags that may affect the subset of iterated objects
		 */
		explicit TGlobalObjectArrayIterator(UClass* InClass, EObjectFlags AdditionalExclusionFlags, EInternalObjectFlags InInternalExclusionFlags, EObjectIteratorFlags Flags)
			: FUObjectArray::TIterator(GUObjectArray, EnumHasAnyFlags(Flags, EObjectIteratorFlags::OnlyGCedObjects))
			, ExclusionFlags(AdditionalExclusionFlags)
			, InternalExclusionFlags(GetObjectIteratorDefaultInternalExclusionFlags(InInternalExclusionFlags, Flags))
		{
			if constexpr (ShouldRestrictToClass())
			{
				Class = InClass;
				check(Class);
			}

			if constexpr (IsThreadSafe())
			{
				GetIteratedArray().LockInternalArray();
			}

			do
			{
				if (!ShouldSkipObject(GetRawObject()))
				{
					break;
				}
			} while (AdvanceToNextObject());
		}

		/**
		 * Constructor
		 *
		 * @param	Begin	The iterator to get the end iterator of.
		 */
		explicit TGlobalObjectArrayIterator(FUObjectArray::TIterator::EEndTagType, const TGlobalObjectArrayIterator& Begin)
			: FUObjectArray::TIterator(FUObjectArray::TIterator::EndTag, Begin)
			, ExclusionFlags(Begin.ExclusionFlags)
			, InternalExclusionFlags(Begin.InternalExclusionFlags)
		{
			if constexpr (ShouldRestrictToClass())
			{
				Class = Begin.Class;
			}
			if constexpr (IsThreadSafe())
			{
				GetIteratedArray().LockInternalArray();
			}
		}

		/**
		 * Copy Constructor
		 */
		TGlobalObjectArrayIterator(const TGlobalObjectArrayIterator& Other)
			: FUObjectArray::TIterator(Other)
			, ExclusionFlags(Other.ExclusionFlags)
			, InternalExclusionFlags(Other.InternalExclusionFlags)
		{
			if constexpr (ShouldRestrictToClass())
			{
				Class = Other.Class;
			}
			if constexpr (IsThreadSafe())
			{
				GetIteratedArray().LockInternalArray();
			}
		}

		/**
		 * Destructor
		 */
		~TGlobalObjectArrayIterator()
		{
			if constexpr (IsThreadSafe())
			{
				GetIteratedArray().UnlockInternalArray();
			}
		}

		/**
		 * Iterator advance
		 */
		bool AdvanceIterator()
		{
			//@warning: behavior is partially mirrored in UnObjGC.cpp. Make sure to adapt code there as well if you make changes below.
			// verify that the async loading exclusion flag still matches (i.e. we didn't start/stop async loading within the scope of the iterator)
			checkSlow(IsInAsyncLoadingThread() || int32(InternalExclusionFlags & EInternalObjectFlags_AsyncLoading));

			while (AdvanceToNextObject())
			{
				if (!ShouldSkipObject(GetRawObject()))
				{
					return true;
				}
			}
			return false;
		}
	};

	// Declare global object iterator variants here so that we don't have to deal with template parameter bloat where these are used
	using FGlobalObjectArrayIteratorNoClass = TGlobalObjectArrayIterator<EGlobalObjectIteratorFlags::ThreadSafe>;
	using FGlobalObjectArrayIterator = TGlobalObjectArrayIterator<EGlobalObjectIteratorFlags::RestrictToClass>;
	using FGlobalObjectArrayIteratorThreadSafe = TGlobalObjectArrayIterator<EGlobalObjectIteratorFlags::ThreadSafe | EGlobalObjectIteratorFlags::RestrictToClass>;
	using FGlobalObjectArrayIteratorThreadSafeAdvance = TGlobalObjectArrayIterator<EGlobalObjectIteratorFlags::ThreadSafeAdvance | EGlobalObjectIteratorFlags::RestrictToClass>;

	/**
	 * Internal iterator type that first gathers a local subset of UObjects (restricted to a class) using the UObject hash tables and then iterates the local array.
	 * Uses more memory than TGlobalObjectArrayIterator but filtering UObjects by class should be faster than scanning all UObjects. 
	 */
	class FLocalObjectArrayIterator
	{
	public:
		/**
		 * Constructor
		 *
		 * @param	InClass						return only object of the class or a subclass
		 * @param	AdditionalExclusionFlags	RF_* flags that should not be included in results
		 * @param	InInternalExclusionFlags	EInternalObjectFlags flagged objects that should not be included in results
		 * @param	Flags						Iterator flags that may affect the subset of iterated objects
		 */
		explicit FLocalObjectArrayIterator(UClass* InClass, EObjectFlags AdditionalExclusionFlags, EInternalObjectFlags InInternalExclusionFlags, EObjectIteratorFlags Flags)
			: Index(-1)
		{
			GetObjectsOfClass(InClass, ObjectArray, !EnumHasAnyFlags(Flags, EObjectIteratorFlags::ExactClass), AdditionalExclusionFlags, GetObjectIteratorDefaultInternalExclusionFlags(InInternalExclusionFlags, Flags));
			AdvanceIterator();
		}

		/**
		 * Constructor
		 */
		explicit FLocalObjectArrayIterator(FUObjectArray::TIterator::EEndTagType, const FLocalObjectArrayIterator& Begin)
			: Index(Begin.ObjectArray.Num())
		{
		}

		UE_REWRITE bool UEOpEquals(const FLocalObjectArrayIterator& Rhs) const
		{
			return Index == Rhs.Index;
		}

		/**
		 * Dereferences the iterator with an ordinary name for clarity in derived classes
		 *
		 * @return	the UObject at the iterator
		 */
		UE_REWRITE UObject* GetRawObject() const
		{
			return ObjectArray[Index];
		}

		/** Conversion to "bool" returning true if the iterator is valid. */
		UE_REWRITE bool IsValid() const
		{
			return ObjectArray.IsValidIndex(Index);
		}

		/**
		 * Iterator advance with ordinary name for clarity in subclasses
		 * @return	true if the iterator points to a valid object, false if iteration is complete
		 */
		bool AdvanceIterator()
		{
			while (++Index < ObjectArray.Num())
			{
				if (GetRawObject())
				{
					return true;
				}
			}
			return false;
		}

	protected:
		/** Results from the GetObjectsOfClass query */
		TArray<UObject*> ObjectArray;
		/** index of the current element in the object array */
		int32 Index;
	};

} // namespace UE::ObjectIterator::Private

#ifdef __clang__
	// Disable clang warnings about returns_nonnull only being applicable to raw pointers
#define UE_TOBJECTITERATOR_FUNCTION_NON_NULL_RETURN_START _Pragma("clang diagnostic push") _Pragma("clang diagnostic ignored \"-Wignored-attributes\"") FUNCTION_NON_NULL_RETURN_START _Pragma("clang diagnostic pop")
#define UE_TOBJECTITERATOR_FUNCTION_NON_NULL_RETURN_END   _Pragma("clang diagnostic push") _Pragma("clang diagnostic ignored \"-Wignored-attributes\"") FUNCTION_NON_NULL_RETURN_END   _Pragma("clang diagnostic pop")
#else
#define UE_TOBJECTITERATOR_FUNCTION_NON_NULL_RETURN_START FUNCTION_NON_NULL_RETURN_START
#define UE_TOBJECTITERATOR_FUNCTION_NON_NULL_RETURN_END   FUNCTION_NON_NULL_RETURN_END
#endif

/**
 * Class for iterating through all objects, including class default objects.
 * Note that when Playing In Editor, this will find objects in the
 * editor as well as the PIE world, in an indeterminate order.
 * IteratorType	template specifies the underlying iterator type.
 */
template <typename IteratorType, typename T = UObject, typename ReturnType = UObject*>
class TObjectIteratorBase
{
	IteratorType UnderlyingIterator;

public:

	/**
	 * Constructor
	 *
	 * @param	InClass						return only object of the class or a subclass
	 * @param	AdditionalExclusionFlags	RF_* flags that should not be included in results
	 * @param	InInternalExclusionFlags	EInternalObjectFlags flagged objects that should not be included in results
	 * @param	Flags						Iterator flags that may affect the subset of iterated objects
	 */
	explicit TObjectIteratorBase(UClass* InClass = T::StaticClass(), EObjectFlags AdditionalExclusionFlags = RF_NoFlags, EInternalObjectFlags InInternalExclusionFlags = EInternalObjectFlags::None, EObjectIteratorFlags Flags = EObjectIteratorFlags::None)
		: UnderlyingIterator(InClass, AdditionalExclusionFlags, InInternalExclusionFlags, Flags)
	{
	}

	/**
	 * Constructor
	 *
	 * @param	InClass						return only object of the class or a subclass
	 * @param	bOnlyGCedObjects			if true, skip all of the permanent objects
	 * @param	AdditionalExclusionFlags	RF_* flags that should not be included in results
	 * @param	InInternalExclusionFlags	EInternalObjectFlags flagged objects that should not be included in results
	 */
	UE_DEPRECATED(5.8, "TObjectIteratorBase with a boolean bOnlyGCedObjects has been deprecated - please use EObjectIteratorFlags enum instead")
	explicit TObjectIteratorBase(UClass* InClass /*= UObject::StaticClass()*/, bool bOnlyGCedObjects /*= false*/, EObjectFlags AdditionalExclusionFlags = RF_NoFlags, EInternalObjectFlags InInternalExclusionFlags = EInternalObjectFlags::None)
		: TObjectIteratorBase(InClass, AdditionalExclusionFlags, InInternalExclusionFlags, (bOnlyGCedObjects ? EObjectIteratorFlags::OnlyGCedObjects : EObjectIteratorFlags::None))
	{
	}

	/**
	 * Constructor
	 *
	 * @param	Begin	The iterator to get the end iterator of.
	 */
	explicit TObjectIteratorBase(FUObjectArray::TIterator::EEndTagType, const TObjectIteratorBase& Begin)
		: UnderlyingIterator(FUObjectArray::TIterator::EndTag, Begin.UnderlyingIterator)
	{
	}

	/**
	 * Iterator advance
	 */
	UE_REWRITE void operator++()
	{
		UnderlyingIterator.AdvanceIterator();
	}
	/**
	 * Iterator dereference
	 * @return	the object pointer pointed at by the iterator
	 */
	template <typename U = T>
	UE_TOBJECTITERATOR_FUNCTION_NON_NULL_RETURN_START
	UE_REWRITE ReturnType operator*() const
	UE_TOBJECTITERATOR_FUNCTION_NON_NULL_RETURN_END
	{
		// casting UObjectBase to ReturnType for clients
		return ReturnType((U*)UnderlyingIterator.GetRawObject());
	}

	/**
	 * Iterator dereference
	 * @return	the object pointer pointed at by the iterator
	 */
	template<typename U = T>
	UE_TOBJECTITERATOR_FUNCTION_NON_NULL_RETURN_START
	UE_REWRITE ReturnType operator->() const requires UE::CSameAs<ReturnType, U*>
	UE_TOBJECTITERATOR_FUNCTION_NON_NULL_RETURN_END
	{
		return ReturnType((U*)UnderlyingIterator.GetRawObject());
	}

	/** Conversion to "bool" returning true if the iterator is valid. */
	UE_REWRITE explicit operator bool() const
	{
		return UnderlyingIterator.IsValid();
	}

	UE_REWRITE bool UEOpEquals(const TObjectIteratorBase& Rhs) const
	{
		return UnderlyingIterator == Rhs.UnderlyingIterator;
	}
};

/**
 * Class for iterating through all objects, including class default objects.
 * Note that when Playing In Editor, this will find objects in the
 * editor as well as the PIE world, in an indeterminate order.
 * This iterator does not lock the gloabl FUObjectArray when iterating over it which may result in race conditions.
 */
using FUnsafeObjectIterator = TObjectIteratorBase<UE::ObjectIterator::Private::FGlobalObjectArrayIterator>;

/**
 * Class for iterating through all objects, including class default objects.
 * Note that when Playing In Editor, this will find objects in the
 * editor as well as the PIE world, in an indeterminate order.
 * Locks the global FUObjectArray when iterating over it.
 * Should only be used with function local iterator instances.
 */
using FThreadSafeObjectIterator = TObjectIteratorBase<UE::ObjectIterator::Private::FGlobalObjectArrayIteratorThreadSafe>;

/**
 * Class for iterating through all objects, including class default objects.
 * Note that when Playing In Editor, this will find objects in the
 * editor as well as the PIE world, in an indeterminate order.
 * Locks the global FUObjectArray when advancing to the next object.
 * Should only be used with persistent iterator instances that exist for more than a frame.
 */
using FPersistentThreadSafeObjectIterator = TObjectIteratorBase<UE::ObjectIterator::Private::FGlobalObjectArrayIteratorThreadSafeAdvance>;

/**
 * Class for iterating through all objects which inherit from a
 * specified base class.  Does not include any class default objects.
 * Note that when Playing In Editor, this will find objects in the
 * editor as well as the PIE world, in an indeterminate order.
 * Internally TObjectIterator uses two distinct iterator types based on the type of UObjects being iterated:
 *   When T = UObject, TGlobalObjectArray (FGlobalObjectArrayIteratorNoClass) is used internally since we don't need to filter by class
 *   Otherwise FLocalObjectArrayIterator is used which uses the UObject hash tables to quickly limit the iterated UObject subset but allocates a local array with the iterated subset
 */
template<typename T, typename ReturnType = T*> 
class TObjectIterator : public TObjectIteratorBase<std::conditional_t<std::is_same_v<const T, const UObject>, UE::ObjectIterator::Private::FGlobalObjectArrayIteratorNoClass, UE::ObjectIterator::Private::FLocalObjectArrayIterator>, T, ReturnType>
{
public:
	
	using Super = TObjectIteratorBase<std::conditional_t<std::is_same_v<const T, const UObject>, UE::ObjectIterator::Private::FGlobalObjectArrayIteratorNoClass, UE::ObjectIterator::Private::FLocalObjectArrayIterator>, T, ReturnType>;

	/**
	 * Constructor
	 *
	 * @param	AdditionalExclusionFlags	RF_* flags that should not be included in results
	 * @param	InInternalExclusionFlags	EInternalObjectFlags flagged objects that should not be included in results
	 * @param	Flags						Iterator flags that may affect the subset of iterated objects
	 */
	explicit TObjectIterator(EObjectFlags AdditionalExclusionFlags = RF_ClassDefaultObject, EInternalObjectFlags InInternalExclusionFlags = EInternalObjectFlags::None, EObjectIteratorFlags Flags = EObjectIteratorFlags::None)
		: Super(T::StaticClass(), AdditionalExclusionFlags, InInternalExclusionFlags, Flags)
	{
	}

	/**
	 * Constructor
	 *
	 * @param	Flags						Iterator flags that may affect the subset of iterated objects
	 */
	explicit TObjectIterator(EObjectIteratorFlags Flags)
		: Super(T::StaticClass(), RF_ClassDefaultObject, EInternalObjectFlags::None, Flags)
	{
	}

	/**
	 * Constructor
	 *
	 * @param	Begin	The iterator to get the end iterator of.
	 */
	explicit TObjectIterator(FUObjectArray::TIterator::EEndTagType, const TObjectIterator& Begin)
		: Super(FUObjectArray::TIterator::EndTag, Begin)
	{
	}

	/**
	 * Constructor
	 *
	 * @param	bOnlyGCedObjects			if true, skip all of the permanent objects
	 */
	UE_DEPRECATED(5.8, "TObjectIterator with a boolean bOnlyGCedObjects has been deprecated - please use EObjectIteratorFlags enum instead")
	explicit TObjectIterator(bool bOnlyGCedObjects) requires std::is_same_v<const T, const UObject>
		: Super(T::StaticClass(), RF_ClassDefaultObject, EInternalObjectFlags::None, bOnlyGCedObjects ? EObjectIteratorFlags::OnlyGCedObjects : EObjectIteratorFlags::None)
	{
	}

	UE_DEPRECATED(5.8, "TObjectIterator with a boolean bIncludeDerivedClasses has been deprecated - please use EObjectIteratorFlags enum instead")
	explicit TObjectIterator(EObjectFlags AdditionalExclusionFlags, bool bIncludeDerivedClasses, EInternalObjectFlags InInternalExclusionFlags = EInternalObjectFlags::None)
		: Super(T::StaticClass(), AdditionalExclusionFlags, InInternalExclusionFlags, bIncludeDerivedClasses ? EObjectIteratorFlags::None : EObjectIteratorFlags::ExactClass)
	{
	}
};

template <typename T>
struct TObjectRange
{
	explicit TObjectRange(EObjectFlags AdditionalExclusionFlags = RF_ClassDefaultObject, EInternalObjectFlags InInternalExclusionFlags = EInternalObjectFlags::None, EObjectIteratorFlags Flags = EObjectIteratorFlags::None)
		: Begin(AdditionalExclusionFlags, InInternalExclusionFlags, Flags)
	{
	}

	explicit TObjectRange(EObjectIteratorFlags Flags)
		: Begin(RF_ClassDefaultObject, EInternalObjectFlags::None, Flags)
	{
	}

	UE_DEPRECATED(5.8, "TObjectRange with a boolean bIncludeDerivedClasses has been deprecated - please use EObjectIteratorFlags enum instead")
	explicit TObjectRange(EObjectFlags AdditionalExclusionFlags, bool bIncludeDerivedClasses, EInternalObjectFlags InInternalExclusionFlags = EInternalObjectFlags::None)
		: Begin(AdditionalExclusionFlags, InInternalExclusionFlags, bIncludeDerivedClasses ? EObjectIteratorFlags::None : EObjectIteratorFlags::ExactClass)
	{
	}

	UE_DEPRECATED(5.8, "TObjectRange with a boolean bOnlyGCedObjects has been deprecated - please use EObjectIteratorFlags enum instead")
	explicit TObjectRange(bool bOnlyGCedObjects) requires std::is_same_v<const T, const UObject>
		: Begin(RF_ClassDefaultObject, EInternalObjectFlags::None, (bOnlyGCedObjects ? EObjectIteratorFlags::OnlyGCedObjects : EObjectIteratorFlags::None))
	{
	}

	friend TObjectIterator<T> begin(const TObjectRange& Range) { return Range.Begin; }
	friend TObjectIterator<T> end  (const TObjectRange& Range) { return TObjectIterator<T>(FUObjectArray::TIterator::EndTag, Range.Begin); }

	TObjectIterator<T> Begin;
};


