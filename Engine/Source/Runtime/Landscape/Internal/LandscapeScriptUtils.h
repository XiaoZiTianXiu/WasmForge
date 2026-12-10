// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Concepts/ConvertibleTo.h"
#include "Concepts/UEnum.h"
#include "Containers/StringView.h"
#include "Containers/UnrealString.h"
#include "Math/Color.h"
#include "Math/NumericLimits.h"
#include "Math/Plane.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/CoreMiscDefines.h"
#include "Misc/Optional.h"
#include "Templates/Identity.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include <type_traits>

class FProperty;

/**
 * Helpers for validating the arguments of script-exposed (Python / Blueprint callable) landscape functions.
 * Shared by the landscape engine modules only, hence the Internal folder.
 */
namespace UE::Landscape
{

/**
 * Raises an error in the script that called the current function (a Python RuntimeError, prefixed with the class name).
 * RaiseScriptError is silent without a script frame, so a C++ caller gets the message in the log instead.
 * @param Message The error text shown to the script author, or logged as an error to LogLandscape when there is no script frame.
 */
LANDSCAPE_API void RaiseScriptError(const FString& Message);

/**
 * Raises a script error when an object is not in the editor world, for the script functions that edit a level : Play In Editor and
 * preview worlds are copies whose changes are lost, and editor-only updates (component re-registration, the edit layers merge) don't run in them.
 * @param WorldContextObject The object the script function was called on, or any object that can return its world.
 * @return true when the error was raised, in which case the calling function should return; false when the object is in the editor world
 * and nothing was raised:
 *
 *   if (RaiseIfNotEditorWorld(this))
 *   {
 *       return;
 *   }
 */
LANDSCAPE_API bool RaiseIfNotEditorWorld(const UObject* WorldContextObject);

namespace Private
{
	template<typename T>
	concept CHasContainsNaN = requires(const T& Value)
	{
		{ Value.ContainsNaN() } -> UE::CConvertibleTo<bool>;
	};

	template<typename T>
	concept CHasComponentMin = requires(const T& A, const T& B)
	{
		{ A.ComponentMin(B) == A } -> UE::CConvertibleTo<bool>;
	};

	template<typename T>
	concept CHasLessOrEqual = requires(const T& A, const T& B)
	{
		{ A <= B } -> UE::CConvertibleTo<bool>;
	};

	template<typename T>
	concept CHasToString = requires(const T& Value) { { Value.ToString() } -> UE::CConvertibleTo<FString>; };

	// A plane inherits ContainsNaN() and ComponentMin() from its vector base, and both ignore its W component
	template<typename T>
	concept CIsPlane = std::is_same_v<T, FPlane4f> || std::is_same_v<T, FPlane4d>;

	/**
	 * Tests whether A is less than or equal to B, for every component of a vector type. Neither argument is checked for NaN.
	 * The range tests below are all this one comparison, with the arguments swapped for a minimum.
	 */
	template<typename T>
	bool IsComponentwiseLessOrEqual(const T& A, const T& B)
	{
		if constexpr (CIsPlane<T>)
		{
			return IsComponentwiseLessOrEqual<UE::Math::TVector<decltype(A.W)>>(A, B) && A.W <= B.W;
		}
		else if constexpr (CHasComponentMin<T>)
		{
			// Lowering each component of A to at most B leaves A unchanged when it is already at or below B, which avoids needing a
			// component count per vector type
			return A.ComponentMin(B) == A;
		}
		else if constexpr (CHasLessOrEqual<T>)
		{
			return A <= B;
		}
		else
		{
			static_assert(sizeof(T) == 0, "T has no <= operator or ComponentMin. Use RaiseIfNotFinite(Value, ArgName) instead.");
		}
	}

	/**
	 * Tests whether a value is free of NaN and infinity.
	 * @tparam T A floating point type, a math type with ContainsNaN() (TVector, TQuat, TRotator, TPlane, ...), FLinearColor, or any other
	 * type, which is always finite.
	 * @param Value The value to test.
	 * @return true when Value is a finite number, or when every component is finite for the math types and FLinearColor. Always true for
	 * integer types.
	 */
	template<typename T>
	bool IsFiniteValue(const T& Value)
	{
		if constexpr (std::is_floating_point_v<T>)
		{
			return FMath::IsFinite(Value);
		}
		else if constexpr (CIsPlane<T>)
		{
			return !Value.ContainsNaN() && FMath::IsFinite(Value.W);
		}
		else if constexpr (CHasContainsNaN<T>)
		{
			// Despite the name, ContainsNaN() on the math types rejects infinities as well
			return !Value.ContainsNaN();
		}
		else if constexpr (std::is_same_v<T, FLinearColor>)
		{
			// FLinearColor has no ContainsNaN()
			return FMath::IsFinite(Value.R) && FMath::IsFinite(Value.G) && FMath::IsFinite(Value.B) && FMath::IsFinite(Value.A);
		}
		else
		{
			return true;
		}
	}

	/**
	 * Tests whether a value is finite and inside an inclusive range. Vector types are compared per component.
	 * @tparam T A type with a <= operator, or a vector type with ComponentMin. Any other type fails to compile.
	 * @param Value The value to test.
	 * @param Min The lowest accepted value, inclusive. For a vector type, the lowest accepted value of each component.
	 * @param Max The highest accepted value, inclusive. For a vector type, the highest accepted value of each component.
	 * @return true when Value is finite and inside [Min, Max], or when every component is for a vector type.
	 */
	template<typename T>
	bool IsValueInRange(const T& Value, const T& Min, const T& Max)
	{
		return IsFiniteValue(Value) && IsComponentwiseLessOrEqual(Min, Value) && IsComponentwiseLessOrEqual(Value, Max);
	}

	/** The ClampMin / ClampMax metadata of a property. A side is unset when the property does not declare it. */
	struct FPropertyClampRange
	{
		TOptional<double> Min;
		TOptional<double> Max;
	};

	/** Always empty in a build without property metadata (!WITH_METADATA). */
	LANDSCAPE_API FPropertyClampRange GetPropertyClampRange(const FProperty& Property);

	/** Asserts when OwnerStruct has no property named PropertyName. */
	LANDSCAPE_API const FProperty& FindPropertyChecked(const UStruct* OwnerStruct, FName PropertyName);

	/** Asserts when OwnerStruct has no property stored at Offset, which is the case for a member that is not a UPROPERTY. */
	LANDSCAPE_API const FProperty& FindPropertyByOffsetChecked(const UStruct* OwnerStruct, int32 Offset);

	/**
	 * Finds the reflected property of a UPROPERTY member from a pointer to that member. A member pointer carries no name, so the
	 * property is matched on where the member sits in the class.
	 */
	template<typename ClassType, typename MemberType>
		requires std::is_base_of_v<UObject, ClassType> && std::is_object_v<MemberType>
	const FProperty& FindPropertyChecked(MemberType ClassType::* Member)
	{
		const ClassType* DefaultObject = GetDefault<ClassType>();
		const int32 Offset = static_cast<int32>(
			reinterpret_cast<const uint8*>(&(DefaultObject->*Member)) - reinterpret_cast<const uint8*>(DefaultObject));
		return FindPropertyByOffsetChecked(ClassType::StaticClass(), Offset);
	}

	/** Raises the script error of the RaiseIfNull overloads, which only differ in how they test their argument. */
	inline void RaiseNullArgumentError(FStringView ArgName)
	{
		RaiseScriptError(FString::Printf(TEXT("[InvalidArgument:Arg] (%.*s) Value: None is not allowed"), ArgName.Len(), ArgName.GetData()));
	}
}

/**
 * Formats a script argument for an error message.
 * @tparam T A type with a ToString() member (math types), an enum, or one LexToSanitizedString accepts (scalars).
 * @param Value The argument value to format.
 * @return The result of Value.ToString() when the type has one; the entry name for a UENUM and the underlying integer for any other
 * enum; of LexToSanitizedString(Value) otherwise.
 */
template<typename T>
FString ArgValueToString(const T& Value)
{
	if constexpr (Private::CHasToString<T>)
	{
		return Value.ToString();
	}
	else if constexpr (UE::CUEnum<T>)
	{
		return StaticEnum<T>()->GetNameStringByValue(static_cast<int64>(Value));
	}
	else if constexpr (std::is_enum_v<T>)
	{
		return LexToSanitizedString(static_cast<int64>(Value));
	}
	else
	{
		return LexToSanitizedString(Value);
	}
}

/**
 * Raises a script error naming the argument when a script argument is not finite.
 * Use this for types where a range is not meaningful (TQuat, TRotator, ...).
 * @tparam T Any type IsFiniteValue and ArgValueToString accept.
 * @param Value The argument value the script passed.
 * @param ArgName The C++ parameter name, reported as written: each scripting environment shows it under a different name.
 * @return true when the error was raised, in which case the calling function should return without using Value; false when Value is
 * finite and nothing was raised:
 *
 *   if (RaiseIfNotFinite(InRotation, TEXTVIEW("InRotation")))
 *   {
 *       return;
 *   }
 */
template<typename T>
bool RaiseIfNotFinite(const T& Value, FStringView ArgName)
{
	if (!Private::IsFiniteValue(Value))
	{
		RaiseScriptError(FString::Printf(TEXT("[InvalidArgument:Arg] (%.*s) Value: %s is not finite"),
			ArgName.Len(), ArgName.GetData(),
			*ArgValueToString(Value)));
		return true;
	}

	return false;
}

/**
 * Raises a script error naming the argument when a script argument is not finite or is outside [Min, Max] (per component for vector
 * types). A non-finite value raises the RaiseIfNotFinite error only.
 * @tparam T Any type IsValueInRange and ArgValueToString accept. Deduced from Value alone.
 * @param Value The argument value the script passed.
 * @param Min The lowest accepted value, inclusive, converted to T. For a vector type, the lowest accepted value of each component.
 * @param Max The highest accepted value, inclusive, converted to T. For a vector type, the highest accepted value of each component.
 * @param ArgName The C++ parameter name, reported as written: each scripting environment shows it under a different name.
 * @return true when an error was raised, in which case the calling function should return without using Value; false when Value is
 * finite and in range and nothing was raised.
 */
template<typename T>
bool RaiseIfNotInRange(const T& Value, const TIdentity_T<T>& Min, const TIdentity_T<T>& Max, FStringView ArgName)
{
	if (RaiseIfNotFinite(Value, ArgName))
	{
		return true;
	}

	if (!Private::IsValueInRange(Value, Min, Max))
	{
		RaiseScriptError(FString::Printf(TEXT("[InvalidArgument:Arg] (%.*s) Value: %s, valid range: [%s, %s]"),
			ArgName.Len(), ArgName.GetData(),
			*ArgValueToString(Value),
			*ArgValueToString(Min),
			*ArgValueToString(Max)));
		return true;
	}

	return false;
}

/**
 * Raises a script error naming the argument when a script argument is not finite or is below a minimum (in any component for vector
 * types). A non-finite value raises the RaiseIfNotFinite error only.
 * @tparam T Any type IsValueInRange and ArgValueToString accept. Deduced from Value alone.
 * @param Value The argument value the script passed.
 * @param Min The lowest accepted value, inclusive, converted to T. For a vector type, the lowest accepted value of each component.
 * @param ArgName The C++ parameter name, reported as written: each scripting environment shows it under a different name.
 * @return true when an error was raised, in which case the calling function should return without using Value; false when Value is
 * finite and at least Min and nothing was raised.
 */
template<typename T>
bool RaiseIfLessThan(const T& Value, const TIdentity_T<T>& Min, FStringView ArgName)
{
	if (RaiseIfNotFinite(Value, ArgName))
	{
		return true;
	}

	if (!Private::IsComponentwiseLessOrEqual(Min, Value))
	{
		RaiseScriptError(FString::Printf(TEXT("[InvalidArgument:Arg] (%.*s) Value: %s, minimum: %s"),
			ArgName.Len(), ArgName.GetData(),
			*ArgValueToString(Value),
			*ArgValueToString(Min)));
		return true;
	}

	return false;
}

/**
 * Raises a script error naming the argument when a script argument is not finite or is above a maximum (in any component for vector
 * types). A non-finite value raises the RaiseIfNotFinite error only.
 * @tparam T Any type IsValueInRange and ArgValueToString accept. Deduced from Value alone.
 * @param Value The argument value the script passed.
 * @param Max The highest accepted value, inclusive, converted to T. For a vector type, the highest accepted value of each component.
 * @param ArgName The C++ parameter name, reported as written: each scripting environment shows it under a different name.
 * @return true when an error was raised, in which case the calling function should return without using Value; false when Value is
 * finite and at most Max and nothing was raised.
 */
template<typename T>
bool RaiseIfGreaterThan(const T& Value, const TIdentity_T<T>& Max, FStringView ArgName)
{
	if (RaiseIfNotFinite(Value, ArgName))
	{
		return true;
	}

	if (!Private::IsComponentwiseLessOrEqual(Value, Max))
	{
		RaiseScriptError(FString::Printf(TEXT("[InvalidArgument:Arg] (%.*s) Value: %s, maximum: %s"),
			ArgName.Len(), ArgName.GetData(),
			*ArgValueToString(Value),
			*ArgValueToString(Max)));
		return true;
	}

	return false;
}

/**
 * Raises a script error naming the argument when a script argument is equal to a value that is not accepted.
 * Use this to reject a sentinel (an enum's Invalid entry, INDEX_NONE, ...).
 * @tparam T Any type with operator== that ArgValueToString accepts. Deduced from Value alone.
 * @param Value The argument value the script passed.
 * @param Other The value that is not accepted, converted to T.
 * @param ArgName The C++ parameter name, reported as written: each scripting environment shows it under a different name.
 * @return true when the error was raised, in which case the calling function should return without using Value; false when Value
 * differs from Other and nothing was raised.
 */
template<typename T>
bool RaiseIfEqual(const T& Value, const TIdentity_T<T>& Other, FStringView ArgName)
{
	if (Value == Other)
	{
		RaiseScriptError(FString::Printf(TEXT("[InvalidArgument:Arg] (%.*s) Value: %s is not allowed"),
			ArgName.Len(), ArgName.GetData(),
			*ArgValueToString(Value)));
		return true;
	}

	return false;
}

/**
 * Raises a script error naming the argument when a script argument is not equal to the one value that is accepted.
 * @tparam T Any type with operator== that ArgValueToString accepts. Deduced from Value alone.
 * @param Value The argument value the script passed.
 * @param Other The only accepted value, converted to T.
 * @param ArgName The C++ parameter name, reported as written: each scripting environment shows it under a different name.
 * @return true when the error was raised, in which case the calling function should return without using Value; false when Value
 * equals Other and nothing was raised.
 */
template<typename T>
bool RaiseIfNotEqual(const T& Value, const TIdentity_T<T>& Other, FStringView ArgName)
{
	if (!(Value == Other))
	{
		RaiseScriptError(FString::Printf(TEXT("[InvalidArgument:Arg] (%.*s) Value: %s, expected: %s"),
			ArgName.Len(), ArgName.GetData(),
			*ArgValueToString(Value),
			*ArgValueToString(Other)));
		return true;
	}

	return false;
}

/**
 * Raises a script error naming the argument when a script argument is a null pointer (None in Python).
 * Only tests for null: an object that was destroyed but not yet garbage collected is still accepted through a raw pointer.
 * @tparam T The type pointed to. Deduced from Value.
 * @param Value The pointer the script passed.
 * @param ArgName The C++ parameter name, reported as written: each scripting environment shows it under a different name.
 * @return true when the error was raised, in which case the calling function should return without using Value; false when Value
 * is not null and nothing was raised:
 *
 *   if (RaiseIfNull(InEditLayer, TEXTVIEW("InEditLayer")))
 *   {
 *       return;
 *   }
 */
template<typename T>
bool RaiseIfNull(const T* Value, FStringView ArgName)
{
	if (Value == nullptr)
	{
		Private::RaiseNullArgumentError(ArgName);
		return true;
	}

	return false;
}

/**
 * Overload for a TObjectPtr, which is tested without being resolved.
 * @tparam T The type pointed to. Deduced from Value.
 */
template<typename T>
bool RaiseIfNull(const TObjectPtr<T>& Value, FStringView ArgName)
{
	if (!Value)
	{
		Private::RaiseNullArgumentError(ArgName);
		return true;
	}

	return false;
}

/**
 * Overload for a TWeakObjectPtr. Also raises when the object it pointed to was destroyed, since the pointer then resolves to null.
 * @tparam T The type pointed to. Deduced from Value.
 */
template<typename T>
bool RaiseIfNull(const TWeakObjectPtr<T>& Value, FStringView ArgName)
{
	if (!Value.IsValid())
	{
		Private::RaiseNullArgumentError(ArgName);
		return true;
	}

	return false;
}

/**
 * Raises a script error naming the argument when a script argument is not finite or is outside the ClampMin / ClampMax metadata of the
 * property it is about to be written to, so a script is held to the limits the details panel enforces. A property with neither
 * metadata accepts any finite value.
 * The metadata only exists in editor builds: elsewhere only the finite check applies.
 * @tparam T An arithmetic type. Deduced from Value.
 * @param Property The property whose ClampMin / ClampMax metadata bounds the value.
 * @param Value The argument value the script passed.
 * @param ArgName The C++ parameter name, reported as written: each scripting environment shows it under a different name.
 * @return true when an error was raised, in which case the calling function should return without using Value; false when the
 * property accepts Value and nothing was raised.
 */
template<typename T>
	requires std::is_arithmetic_v<T>
bool RaiseIfNotInPropertyRange(const FProperty& Property, const T& Value, FStringView ArgName)
{
	if (RaiseIfNotFinite(Value, ArgName))
	{
		return true;
	}

	// Narrowed to T before comparing, as the details panel does: the float 0.01f is below the double 0.01 the metadata parses to
	const Private::FPropertyClampRange ClampRange = Private::GetPropertyClampRange(Property);
	const T Min = ClampRange.Min.IsSet() ? static_cast<T>(ClampRange.Min.GetValue()) : TNumericLimits<T>::Lowest();
	const T Max = ClampRange.Max.IsSet() ? static_cast<T>(ClampRange.Max.GetValue()) : TNumericLimits<T>::Max();
	if (Private::IsValueInRange(Value, Min, Max))
	{
		return false;
	}

	FString Expected;
	if (ClampRange.Min.IsSet() && ClampRange.Max.IsSet())
	{
		Expected = FString::Printf(TEXT("valid range: [%s, %s]"), *ArgValueToString(Min), *ArgValueToString(Max));
	}
	else if (ClampRange.Min.IsSet())
	{
		Expected = FString::Printf(TEXT("minimum: %s"), *ArgValueToString(Min));
	}
	else
	{
		Expected = FString::Printf(TEXT("maximum: %s"), *ArgValueToString(Max));
	}

	RaiseScriptError(FString::Printf(TEXT("[InvalidArgument:Arg] (%.*s) Value: %s, %s"),
		ArgName.Len(), ArgName.GetData(),
		*ArgValueToString(Value),
		*Expected));
	return true;
}

/**
 * Overload that looks the property up by name. Asserts when OwnerStruct has no such property.
 *
 *   if (RaiseIfNotInPropertyRange(StaticClass(), GET_MEMBER_NAME_CHECKED(ThisClass, MyProperty), InMyProperty, TEXTVIEW("InMyProperty")))
 *   {
 *       return;
 *   }
 *
 * @param OwnerStruct The class or struct that declares the property.
 * @param PropertyName The name of the property whose ClampMin / ClampMax metadata bounds the value.
 */
template<typename T>
	requires std::is_arithmetic_v<T>
bool RaiseIfNotInPropertyRange(const UStruct* OwnerStruct, FName PropertyName, const T& Value, FStringView ArgName)
{
	return RaiseIfNotInPropertyRange(Private::FindPropertyChecked(OwnerStruct, PropertyName), Value, ArgName);
}

/**
 * Overload that takes the property as a pointer to the UPROPERTY member of a UObject class, so a renamed or removed member fails to
 * compile. Asserts when the member is not a UPROPERTY. A bitfield member cannot be named this way.
 *
 *   if (RaiseIfNotInPropertyRange<&ThisClass::MyProperty>(InMyProperty, TEXTVIEW("InMyProperty")))
 *   {
 *       return;
 *   }
 *
 * @tparam Member Pointer to the member whose ClampMin / ClampMax metadata bounds the value.
 */
template<auto Member, typename T>
	requires std::is_member_object_pointer_v<decltype(Member)> && std::is_arithmetic_v<T>
bool RaiseIfNotInPropertyRange(const T& Value, FStringView ArgName)
{
	return RaiseIfNotInPropertyRange(Private::FindPropertyChecked(Member), Value, ArgName);
}

} // namespace UE::Landscape
