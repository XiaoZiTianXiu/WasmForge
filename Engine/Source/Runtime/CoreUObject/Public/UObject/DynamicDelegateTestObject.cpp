// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_TESTS

#include "DynamicDelegateTestObject.h"

#include "Concepts/DynamicDelegate.h"
#include "Concepts/DynamicMulticastDelegate.h"
#include "Containers/AnsiString.h"
#include "Tests/TestHarnessAdapter.h"

// Set by the name of the function to say which one was called.
FAnsiString GCalledFunctionName;

// Holds a static pair of In and Out values of a given type of expected arguments to a test function.
template <typename Type>
struct TInOutArgPair;

template <> struct TInOutArgPair<int16>                                      { inline static int16                                      In = 5;                                   inline static int16                                      Out = 97;                                    };
template <> struct TInOutArgPair<uint8>                                      { inline static uint8                                      In = 42;                                  inline static uint8                                      Out = 255;                                   };
template <> struct TInOutArgPair<int64>                                      { inline static int64                                      In = 123456789012345LL;                   inline static int64                                      Out = 987654321098765LL;                     };
template <> struct TInOutArgPair<bool>                                       { inline static bool                                       In = true;                                inline static bool                                       Out = false;                                 };
template <> struct TInOutArgPair<float>                                      { inline static float                                      In = 3.14f;                               inline static float                                      Out = 9.81f;                                 };
template <> struct TInOutArgPair<double>                                     { inline static double                                     In = 2.718281828;                         inline static double                                     Out = 1.41421356;                            };
template <> struct TInOutArgPair<FString>                                    { inline static FString                                    In = "Hello";                             inline static FString                                    Out = "Goodbye";                             };
template <> struct TInOutArgPair<FName>                                      { inline static FName                                      In = "Package";                           inline static FName                                      Out = "Object";                              };
template <> struct TInOutArgPair<FText>                                      { inline static FText                                      In = FText::FromString(TEXT("TestText")); inline static FText                                      Out = FText::FromString(TEXT("OutputText")); };
template <> struct TInOutArgPair<FVector>                                    { inline static FVector                                    In = FVector(1.0, 2.0, 3.0);              inline static FVector                                    Out = FVector(4.0, 5.0, 6.0);                };
template <> struct TInOutArgPair<FTestPayloadStruct>                         { inline static FTestPayloadStruct                         In = { 1, 2, 3 };                         inline static FTestPayloadStruct                         Out = { 10, 20, 30 };                        };
template <> struct TInOutArgPair<ETestScopedEnum>                            { inline static ETestScopedEnum                            In = ETestScopedEnum::Value2;             inline static ETestScopedEnum                            Out = ETestScopedEnum::Value1;               };
template <> struct TInOutArgPair<ETestUnscopedEnum::Type>                    { inline static ETestUnscopedEnum::Type                    In = ETestUnscopedEnum::E2;               inline static ETestUnscopedEnum::Type                    Out = ETestUnscopedEnum::E1;                 };
template <> struct TInOutArgPair<TArray<int32>>                              { inline static TArray<int32>                              In = { 10, 20, 30 };                      inline static TArray<int32>                              Out = { 40, 50, 60 };                        };
template <> struct TInOutArgPair<TSet<int32>>                                { inline static TSet<int32>                                In = { 1, 2, 3 };                         inline static TSet<int32>                                Out = { 4, 5, 6 };                           };
template <> struct TInOutArgPair<TOptional<int32>>                           { inline static TOptional<int32>                           In = 42;                                  inline static TOptional<int32>                           Out = 99;                                    };
template <> struct TInOutArgPair<UObject*>                                   { inline static UObject*                                   In = nullptr;                             inline static UObject*                                   Out = nullptr;                               };
template <> struct TInOutArgPair<const UDynamicDelegateTestObject*>          { inline static const UDynamicDelegateTestObject*          In = nullptr;                             inline static const UDynamicDelegateTestObject*          Out = nullptr;                               };
template <> struct TInOutArgPair<TWeakObjectPtr<UDynamicDelegateTestObject>> { inline static TWeakObjectPtr<UDynamicDelegateTestObject> In = nullptr;                             inline static TWeakObjectPtr<UDynamicDelegateTestObject> Out = nullptr;                               };
template <> struct TInOutArgPair<TSoftClassPtr<UObject>>                     { inline static TSoftClassPtr<UObject>                     In = {};                                  inline static TSoftClassPtr<UObject>                     Out = {};                                    };

UDynamicDelegateTestObject::UDynamicDelegateTestObject()
{
}

// Helper function to wrap the syntactic comparison differences of different property types.
template <typename LhsType, typename RhsType>
static bool TestValuesEqual(const LhsType& Lhs, const RhsType& Rhs)
{
	if constexpr (!std::is_same_v<LhsType, RhsType>)
	{
		return Lhs == Rhs;
	}
	else if constexpr (std::is_same_v<LhsType, FText>)
	{
		return Lhs.EqualTo(Rhs);
	}
	else if constexpr (TIsTSet_V<LhsType>)
	{
		if (Lhs.Num() != Rhs.Num())
		{
			return false;
		}
		for (const typename LhsType::ElementType& Val : Lhs)
		{
			if (!Rhs.Contains(Val))
			{
				return false;
			}
		}
		return true;
	}
	else
	{
		return Lhs == Rhs;
	}
}

// Forwards an unscoped enum
template <typename T>
UE_REWRITE decltype(auto) CopyToOutArg(const T& Ref)
{
	if constexpr (UE::CUnscopedEnum<T>)
	{
		return TEnumAsByte<T>(Ref);
	}
	else
	{
		return Ref;
	}
}

template <typename T>
auto TryReturnInArg()
{
	if constexpr (!std::is_void_v<T>)
	{
		return TInOutArgPair<T>::In;
	}
}

template <typename ParamType, typename VarType, typename T>
void TryWriteOutArg(T& OutArg)
{
	// If the param type is a non-const lvalue reference, assume it's an out parameter and write to it.
	if constexpr (std::is_lvalue_reference_v<ParamType> && !std::is_const_v<std::remove_reference_t<ParamType>>)
	{
		OutArg = TInOutArgPair<VarType>::Out;
	}
}

#define UDYNAMICDELEGATETESTOBJECT_FUNCTION_PARAMETER(ParamType, Name, VarType) ParamType Name
#define UDYNAMICDELEGATETESTOBJECT_CHECK_FUNCTION_PARAMETER(ParamType, Name, VarType) CHECK(TestValuesEqual(Name, TInOutArgPair<VarType>::In));
#define UDYNAMICDELEGATETESTOBJECT_WRITE_OUT_FUNCTION_PARAMETER(ParamType, Name, VarType) TryWriteOutArg<ParamType, VarType>(Name);

// Implements a single UDynamicDelegateTestObject member function.
//
// ReturnType: the return type of the function.
//
// Name: the name type of the function.
//
// ParamVarTypes: a tuple of triples: ((ParamType0, Name0, VarType0), (ParamType1, Name1, VarType1), ...)
// - ParamTypeN: The type of the parameter in the member function definition.
// - ParamNameN: The name of the parameter.
// - VarTypeN:   The type that is used to look up values in TInOutArgPair to use for testing that that parameter is being processed correctly.
//               This can differ from the param type which can be an lvalue reference (for out params) or wrapped in TEnumAsByte.
//
// RefQualifier: the ref-qualifier to apply to the function - typically const or nothing..
//
#define IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION(ReturnType, Name, ParamVarTypes, RefQualifier) \
	ReturnType UDynamicDelegateTestObject::Name(UE_FOR_EACH_IN_TUPLE_WITH_SEPARATOR(UDYNAMICDELEGATETESTOBJECT_FUNCTION_PARAMETER, UE_COMMA, ParamVarTypes)) RefQualifier \
	{ \
		/* Set the name of the function that was dispatched to, so it can be checked by the caller. */ \
		CHECK(GCalledFunctionName.IsEmpty()); \
		GCalledFunctionName = __func__; \
		\
		/* Check that the arguments passed were correctly dispatched. */ \
		UE_FOR_EACH_IN_TUPLE(UDYNAMICDELEGATETESTOBJECT_CHECK_FUNCTION_PARAMETER, ParamVarTypes) \
		\
		/* Write to any out parameters so they can be checked by the caller. */ \
		UE_FOR_EACH_IN_TUPLE(UDYNAMICDELEGATETESTOBJECT_WRITE_OUT_FUNCTION_PARAMETER, ParamVarTypes) \
		\
		return TryReturnInArg<ReturnType>(); \
	}

// Per-type function bodies. Each type T has a fixed set of methods:
//   - T    FuncRetSuffix()                                                      [+ Const]
//   - void FuncInSuffix(T Val)                                                  [+ Const]
//   - void FuncInSandwichSuffix(uint8 First, T Val, FString Str)                [+ Const]
//
// The ellisis is an optional OutType.  If provided, these signatures are also provided
//
//   - void FuncOutSuffix(T& Val)                                                [+ Const]
//   - void FuncOutSandwichSuffix(uint8 First, T& Val, FString Str)              [+ Const]
//
// All bodies follow the same pattern via these helper macros to keep the
// per-type repetition compact.
#define IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION_VARIANTS_FOR_TYPE(Suffix, InType, ...) \
	IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION(InType, FuncRet##Suffix,             (),                                                                      UE_EMPTY) \
	IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION(InType, ConstFuncRet##Suffix,        (),                                                                      const) \
	IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION(void,   FuncIn##Suffix,              ((InType, Val, InType)),                                                 UE_EMPTY) \
	IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION(void,   ConstFuncIn##Suffix,         ((InType, Val, InType)),                                                 const) \
	IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION(void,   FuncInSandwich##Suffix,      ((uint8, First, uint8), (InType, Val, InType), (FString, Str, FString)), UE_EMPTY) \
	IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION(void,   ConstFuncInSandwich##Suffix, ((uint8, First, uint8), (InType, Val, InType), (FString, Str, FString)), const) \
	__VA_OPT__( \
		IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION(void, FuncOut##Suffix,              ((__VA_ARGS__&, Val, InType)),                                                 UE_EMPTY) \
		IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION(void, ConstFuncOut##Suffix,         ((__VA_ARGS__&, Val, InType)),                                                 const) \
		IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION(void, FuncOutSandwich##Suffix,      ((uint8, First, uint8), (__VA_ARGS__&, Val, InType), (FString, Str, FString)), UE_EMPTY) \
		IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION(void, ConstFuncOutSandwich##Suffix, ((uint8, First, uint8), (__VA_ARGS__&, Val, InType), (FString, Str, FString)), const) \
	)

IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION_VARIANTS_FOR_TYPE(Int16,        int16,                                      int16)
IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION_VARIANTS_FOR_TYPE(Byte,         uint8,                                      uint8)
IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION_VARIANTS_FOR_TYPE(Int64,        int64,                                      int64)
IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION_VARIANTS_FOR_TYPE(Bool,         bool,                                       bool)
IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION_VARIANTS_FOR_TYPE(Float,        float,                                      float)
IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION_VARIANTS_FOR_TYPE(Double,       double,                                     double)
IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION_VARIANTS_FOR_TYPE(Str,          FString,                                    FString)
IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION_VARIANTS_FOR_TYPE(Name,         FName,                                      FName)
IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION_VARIANTS_FOR_TYPE(Text,         FText,                                      FText)
IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION_VARIANTS_FOR_TYPE(Vector,       FVector,                                    FVector)
IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION_VARIANTS_FOR_TYPE(Struct,       FTestPayloadStruct,                         FTestPayloadStruct)
IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION_VARIANTS_FOR_TYPE(ScopedEnum,   ETestScopedEnum,                            ETestScopedEnum)
IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION_VARIANTS_FOR_TYPE(UnscopedEnum, ETestUnscopedEnum::Type,                    TEnumAsByte<ETestUnscopedEnum::Type>)
IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION_VARIANTS_FOR_TYPE(IntArray,     TArray<int32>,                              TArray<int32>)
IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION_VARIANTS_FOR_TYPE(IntSet,       TSet<int32>,                                TSet<int32>)
IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION_VARIANTS_FOR_TYPE(OptionalInt,  TOptional<int32>,                           TOptional<int32>)
IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION_VARIANTS_FOR_TYPE(WeakObjPtr,   TWeakObjectPtr<UDynamicDelegateTestObject>, TWeakObjectPtr<UDynamicDelegateTestObject>)
IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION_VARIANTS_FOR_TYPE(SoftClassPtr, TSoftClassPtr<UObject>,                     TSoftClassPtr<UObject>)

// These types aren't supported as out parameters
IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION_VARIANTS_FOR_TYPE(RawObjPtr,    UObject*)
IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION_VARIANTS_FOR_TYPE(TestObjPtr,   const UDynamicDelegateTestObject*)

#define IN_VARIABLE_FOR_TYPE(Type) TInOutArgPair<Type>::In

// bCompareAgainstOut selects which side of TInOutArgPair to compare against
// after the delegate has been invoked: 1 means the variable should equal
// TInOutArgPair<Type>::Out (i.e. the delegate target wrote it as an out-param),
// 0 means it should still equal TInOutArgPair<Type>::In (i.e. it's an in-param
// the function shouldn't have modified through the test's local).
#define DEFINE_ARG_VARIABLE(Name, Type, bCompareAgainstOut) auto Name = CopyToOutArg(TInOutArgPair<Type>::In);
#define ARG_VARIABLE_NAME(  Name, Type, bCompareAgainstOut) Name
#define CHECK_ARG_VARIABLE( Name, Type, bCompareAgainstOut) CHECK(TestValuesEqual(Name, UE_IF(bCompareAgainstOut, TInOutArgPair<Type>::Out, TInOutArgPair<Type>::In)));

// Types is a tuple of types used as in-arguments to invoke the delegate.
#define RUN_SINGLE_IN_TEST(DelegateType, bMulticast, FuncName, Types) \
	{ \
		/* Reset the called function name so we can check the correct function was called afterwards */ \
		GCalledFunctionName.Reset(); \
		\
		/* Create and bind delegate to the specified function */ \
		DelegateType Delegate; \
		Delegate.UE_IF(bMulticast, AddDynamic, BindDynamic)(this, &UDynamicDelegateTestObject::FuncName); \
		\
		/* Create arguments and use them to invoke the delegate */ \
		Delegate.UE_IF(bMulticast, Broadcast, Execute)(UE_FOR_EACH_IN_TUPLE_WITH_SEPARATOR(IN_VARIABLE_FOR_TYPE, UE_COMMA, Types)); \
		\
		/* Check the out variables are correct */ \
		CHECK(GCalledFunctionName == UE_STRINGIZE(FuncName)); \
	}

// Types is a tuple of types used as in-arguments to invoke the delegate.
#define RUN_SINGLE_RETVAL_TEST(Type, DelegateType, FuncName, Types) \
	{ \
		/* Reset the called function name so we can check the correct function was called afterwards */ \
		GCalledFunctionName.Reset(); \
		\
		/* Create and bind delegate to the specified function */ \
		DelegateType Delegate; \
		Delegate.BindDynamic(this, &UDynamicDelegateTestObject::FuncName); \
		\
		/* Create arguments and use them to invoke the delegate */ \
		auto RetVal = Delegate.Execute(UE_FOR_EACH_IN_TUPLE_WITH_SEPARATOR(IN_VARIABLE_FOR_TYPE, UE_COMMA, Types)); \
		CHECK(TestValuesEqual(RetVal, TInOutArgPair<Type>::In)); \
		\
		/* Check the out variables are correct */ \
		CHECK(GCalledFunctionName == UE_STRINGIZE(FuncName)); \
	}

// Args is a tuple of (Name, Type, bCompareAgainstOut) tuples used as arguments to invoke the delegate.
#define RUN_SINGLE_OUT_TEST(DelegateType, bMulticast, FuncName, Args) \
	{ \
		/* Reset the called function name so we can check the correct function was called afterwards */ \
		GCalledFunctionName.Reset(); \
		\
		/* Create and bind delegate to the specified function */ \
		DelegateType Delegate; \
		Delegate.UE_IF(bMulticast, AddDynamic, BindDynamic)(this, &UDynamicDelegateTestObject::FuncName); \
		\
		/* Create arguments and use them to invoke the delegate */ \
		UE_FOR_EACH_IN_TUPLE(DEFINE_ARG_VARIABLE, Args) \
		Delegate.UE_IF(bMulticast, Broadcast, Execute)(UE_FOR_EACH_IN_TUPLE_WITH_SEPARATOR(ARG_VARIABLE_NAME, UE_COMMA, Args) ); \
		\
		/* Check the right function was called */ \
		CHECK(GCalledFunctionName == UE_STRINGIZE(FuncName)); \
		\
		/* Check the out variables are correct */ \
		UE_FOR_EACH_IN_TUPLE(CHECK_ARG_VARIABLE, Args) \
	}

// SigTypes is a tuple of types passed at the delegate signature (may be empty).
// PayloadTypes is a tuple of types bound to the delegate as payload args at
// bind time. Concatenated, SigTypes + PayloadTypes must match the bound
// function's signature. Both lists draw from TInOutArgPair<T>::In for values.
#define RUN_SINGLE_PAYLOAD_TEST(DelegateType, bMulticast, FuncName, SigTypes, PayloadTypes) \
	{ \
		/* Reset the called function name so we can check the correct function was called afterwards */ \
		GCalledFunctionName.Reset(); \
		\
		/* Create and bind delegate to the specified function with payload args */ \
		DelegateType Delegate; \
		Delegate.UE_IF(bMulticast, AddDynamic, BindDynamic)(this, &UDynamicDelegateTestObject::FuncName, UE_FOR_EACH_IN_TUPLE_WITH_SEPARATOR(IN_VARIABLE_FOR_TYPE, UE_COMMA, PayloadTypes)); \
		\
		/* Invoke the delegate with the signature args; the payload tail is supplied by the binding */ \
		Delegate.UE_IF(bMulticast, Broadcast, Execute)(UE_FOR_EACH_IN_TUPLE_WITH_SEPARATOR(IN_VARIABLE_FOR_TYPE, UE_COMMA, SigTypes)); \
		\
		/* Check the right function was called */ \
		CHECK(GCalledFunctionName == UE_STRINGIZE(FuncName)); \
	}

// Macro which groups together the return value tests
#define RUN_RETVAL_TESTS(Suffix, Type) \
	RUN_SINGLE_RETVAL_TEST(Type, FTestDDRet##Suffix, FuncRet##Suffix,      ()); \
	RUN_SINGLE_RETVAL_TEST(Type, FTestDDRet##Suffix, ConstFuncRet##Suffix, ());

// Macro which groups together the in-parameter tests
#define RUN_IN_TESTS(Suffix, Type) \
	RUN_SINGLE_IN_TEST(FTestDMDIn##Suffix::FDelegate,         0, FuncIn##Suffix,      (Type)); \
	RUN_SINGLE_IN_TEST(FTestDDIn##Suffix,                     0, FuncIn##Suffix,      (Type)); \
	RUN_SINGLE_IN_TEST(FTestDMDIn##Suffix,                    1, FuncIn##Suffix,      (Type)); \
	RUN_SINGLE_IN_TEST(FTestDMDIn##Suffix::FDelegate,         0, ConstFuncIn##Suffix, (Type)); \
	RUN_SINGLE_IN_TEST(FTestDDIn##Suffix,                     0, ConstFuncIn##Suffix, (Type)); \
	RUN_SINGLE_IN_TEST(FTestDMDIn##Suffix,                    1, ConstFuncIn##Suffix, (Type)); \
	\
	RUN_SINGLE_IN_TEST(FTestDMDInSandwich##Suffix::FDelegate, 0, FuncInSandwich##Suffix,      (uint8, Type, FString)); \
	RUN_SINGLE_IN_TEST(FTestDDInSandwich##Suffix,             0, FuncInSandwich##Suffix,      (uint8, Type, FString)); \
	RUN_SINGLE_IN_TEST(FTestDMDInSandwich##Suffix,            1, FuncInSandwich##Suffix,      (uint8, Type, FString)); \
	RUN_SINGLE_IN_TEST(FTestDMDInSandwich##Suffix::FDelegate, 0, ConstFuncInSandwich##Suffix, (uint8, Type, FString)); \
	RUN_SINGLE_IN_TEST(FTestDDInSandwich##Suffix,             0, ConstFuncInSandwich##Suffix, (uint8, Type, FString)); \
	RUN_SINGLE_IN_TEST(FTestDMDInSandwich##Suffix,            1, ConstFuncInSandwich##Suffix, (uint8, Type, FString));

// Macro which groups together the out-parameter tests
#define RUN_OUT_TESTS(Suffix, Type) \
	RUN_SINGLE_OUT_TEST(FTestDMDOut##Suffix::FDelegate,         0, FuncOut##Suffix,              ((Val, Type, 1))); \
	RUN_SINGLE_OUT_TEST(FTestDDOut##Suffix,                     0, FuncOut##Suffix,              ((Val, Type, 1))); \
	RUN_SINGLE_OUT_TEST(FTestDMDOut##Suffix,                    1, FuncOut##Suffix,              ((Val, Type, 1))); \
	RUN_SINGLE_OUT_TEST(FTestDMDOut##Suffix::FDelegate,         0, ConstFuncOut##Suffix,         ((Val, Type, 1))); \
	RUN_SINGLE_OUT_TEST(FTestDDOut##Suffix,                     0, ConstFuncOut##Suffix,         ((Val, Type, 1))); \
	RUN_SINGLE_OUT_TEST(FTestDMDOut##Suffix,                    1, ConstFuncOut##Suffix,         ((Val, Type, 1))); \
	\
	RUN_SINGLE_OUT_TEST(FTestDMDOutSandwich##Suffix::FDelegate, 0, FuncOutSandwich##Suffix,      ((First, uint8, 0), (Val, Type, 1), (Str, FString, 0))); \
	RUN_SINGLE_OUT_TEST(FTestDDOutSandwich##Suffix,             0, FuncOutSandwich##Suffix,      ((First, uint8, 0), (Val, Type, 1), (Str, FString, 0))); \
	RUN_SINGLE_OUT_TEST(FTestDMDOutSandwich##Suffix,            1, FuncOutSandwich##Suffix,      ((First, uint8, 0), (Val, Type, 1), (Str, FString, 0))); \
	RUN_SINGLE_OUT_TEST(FTestDMDOutSandwich##Suffix::FDelegate, 0, ConstFuncOutSandwich##Suffix, ((First, uint8, 0), (Val, Type, 1), (Str, FString, 0))); \
	RUN_SINGLE_OUT_TEST(FTestDDOutSandwich##Suffix,             0, ConstFuncOutSandwich##Suffix, ((First, uint8, 0), (Val, Type, 1), (Str, FString, 0))); \
	RUN_SINGLE_OUT_TEST(FTestDMDOutSandwich##Suffix,            1, ConstFuncOutSandwich##Suffix, ((First, uint8, 0), (Val, Type, 1), (Str, FString, 0)));

// Macro which groups together the payload tests. Each cell exercises a
// different binding split of the FuncInSandwich<T>(uint8, T, FString) function
// (or FuncIn<T>(T) for the single-arg case) so that combined with the in-tests
// every split point of the sandwich shape is covered per type:
//   #1: () sig + (T) payload, FuncIn<T>
//   #2: () sig + (uint8, T, FString) payload, FuncInSandwich<T>
//   #3: (uint8) sig + (T, FString) payload, FuncInSandwich<T>
//   #4: (uint8, T) sig + (FString) payload, FuncInSandwich<T>
// Gated on UE_USE_DYNAMIC_DELEGATE_PAYLOADS — the underlying BindDynamic
// machinery static_asserts when payloads are passed but the feature is off,
// so the cells must not exist in that build.
#if UE_USE_DYNAMIC_DELEGATE_PAYLOADS
#define RUN_PAYLOAD_TESTS(Suffix, Type) \
	/* Cell #1 */ \
	RUN_SINGLE_PAYLOAD_TEST(FTestDMDPayload0::FDelegate,         0, FuncIn##Suffix,              (), (Type)); \
	RUN_SINGLE_PAYLOAD_TEST(FTestDDPayload0,                     0, FuncIn##Suffix,              (), (Type)); \
	RUN_SINGLE_PAYLOAD_TEST(FTestDMDPayload0,                    1, FuncIn##Suffix,              (), (Type)); \
	RUN_SINGLE_PAYLOAD_TEST(FTestDMDPayload0::FDelegate,         0, ConstFuncIn##Suffix,         (), (Type)); \
	RUN_SINGLE_PAYLOAD_TEST(FTestDDPayload0,                     0, ConstFuncIn##Suffix,         (), (Type)); \
	RUN_SINGLE_PAYLOAD_TEST(FTestDMDPayload0,                    1, ConstFuncIn##Suffix,         (), (Type)); \
	\
	/* Cell #2 */ \
	RUN_SINGLE_PAYLOAD_TEST(FTestDMDPayload0::FDelegate,         0, FuncInSandwich##Suffix,      (), (uint8, Type, FString)); \
	RUN_SINGLE_PAYLOAD_TEST(FTestDDPayload0,                     0, FuncInSandwich##Suffix,      (), (uint8, Type, FString)); \
	RUN_SINGLE_PAYLOAD_TEST(FTestDMDPayload0,                    1, FuncInSandwich##Suffix,      (), (uint8, Type, FString)); \
	RUN_SINGLE_PAYLOAD_TEST(FTestDMDPayload0::FDelegate,         0, ConstFuncInSandwich##Suffix, (), (uint8, Type, FString)); \
	RUN_SINGLE_PAYLOAD_TEST(FTestDDPayload0,                     0, ConstFuncInSandwich##Suffix, (), (uint8, Type, FString)); \
	RUN_SINGLE_PAYLOAD_TEST(FTestDMDPayload0,                    1, ConstFuncInSandwich##Suffix, (), (uint8, Type, FString)); \
	\
	/* Cell #3 */ \
	RUN_SINGLE_PAYLOAD_TEST(FTestDMDPayload1::FDelegate,         0, FuncInSandwich##Suffix,      (uint8), (Type, FString)); \
	RUN_SINGLE_PAYLOAD_TEST(FTestDDPayload1,                     0, FuncInSandwich##Suffix,      (uint8), (Type, FString)); \
	RUN_SINGLE_PAYLOAD_TEST(FTestDMDPayload1,                    1, FuncInSandwich##Suffix,      (uint8), (Type, FString)); \
	RUN_SINGLE_PAYLOAD_TEST(FTestDMDPayload1::FDelegate,         0, ConstFuncInSandwich##Suffix, (uint8), (Type, FString)); \
	RUN_SINGLE_PAYLOAD_TEST(FTestDDPayload1,                     0, ConstFuncInSandwich##Suffix, (uint8), (Type, FString)); \
	RUN_SINGLE_PAYLOAD_TEST(FTestDMDPayload1,                    1, ConstFuncInSandwich##Suffix, (uint8), (Type, FString)); \
	\
	/* Cell #4 */ \
	RUN_SINGLE_PAYLOAD_TEST(FTestDMDPayload2##Suffix::FDelegate, 0, FuncInSandwich##Suffix,      (uint8, Type), (FString)); \
	RUN_SINGLE_PAYLOAD_TEST(FTestDDPayload2##Suffix,             0, FuncInSandwich##Suffix,      (uint8, Type), (FString)); \
	RUN_SINGLE_PAYLOAD_TEST(FTestDMDPayload2##Suffix,            1, FuncInSandwich##Suffix,      (uint8, Type), (FString)); \
	RUN_SINGLE_PAYLOAD_TEST(FTestDMDPayload2##Suffix::FDelegate, 0, ConstFuncInSandwich##Suffix, (uint8, Type), (FString)); \
	RUN_SINGLE_PAYLOAD_TEST(FTestDDPayload2##Suffix,             0, ConstFuncInSandwich##Suffix, (uint8, Type), (FString)); \
	RUN_SINGLE_PAYLOAD_TEST(FTestDMDPayload2##Suffix,            1, ConstFuncInSandwich##Suffix, (uint8, Type), (FString));
#else
#define RUN_PAYLOAD_TESTS(Suffix, Type)
#endif

// Macro which groups together the in, out, return value and payload tests
#define RUN_INOUT_RETVAL_TESTS(Suffix, Type) \
	RUN_IN_TESTS     (Suffix, Type); \
	RUN_OUT_TESTS    (Suffix, Type); \
	RUN_RETVAL_TESTS (Suffix, Type); \
	RUN_PAYLOAD_TESTS(Suffix, Type);

// Macro which groups together the in, return value and payload tests — for types which don't support out parameters
#define RUN_IN_RETVAL_TESTS(Suffix, Type) \
	RUN_IN_TESTS     (Suffix, Type); \
	RUN_RETVAL_TESTS (Suffix, Type); \
	RUN_PAYLOAD_TESTS(Suffix, Type);

// RunTests inlines several hundred test cells via macro expansion. MSVC
// non-Debug builds emit C4883 ("function size suppresses optimizations")
// because the function exceeds the optimizer's size threshold. Optimization
// is irrelevant here — the test runs once at startup — so disable it for
// this function only.
UE_DISABLE_OPTIMIZATION_SHIP
void UDynamicDelegateTestObject::RunTests()
{
	UDynamicDelegateTestObject* TestOut = NewObject<UDynamicDelegateTestObject>();

	// Update ptr args, because they can't be given a reasonable default as a global
	TGuardValue<const UDynamicDelegateTestObject*>          PtrArgGuard         (TInOutArgPair<const UDynamicDelegateTestObject*>::In, this);
	TGuardValue<const UDynamicDelegateTestObject*>          OutPtrArgGuard      (TInOutArgPair<const UDynamicDelegateTestObject*>::Out, TestOut);
	TGuardValue<TWeakObjectPtr<UDynamicDelegateTestObject>> WeakPtrArgGuard     (TInOutArgPair<TWeakObjectPtr<UDynamicDelegateTestObject>>::In, this);
	TGuardValue<TWeakObjectPtr<UDynamicDelegateTestObject>> WeakPtrOutGuard     (TInOutArgPair<TWeakObjectPtr<UDynamicDelegateTestObject>>::Out, TestOut);
	TGuardValue<TSoftClassPtr<UObject>>                     SoftClassPtrArgGuard(TInOutArgPair<TSoftClassPtr<UObject>>::In, UDynamicDelegateTestObject::StaticClass());
	TGuardValue<TSoftClassPtr<UObject>>                     SoftClassPtrOutGuard(TInOutArgPair<TSoftClassPtr<UObject>>::Out, UObject::StaticClass());
	TGuardValue<UObject*>                                   RawObjPtrArgGuard   (TInOutArgPair<UObject*>::In, this);
	TGuardValue<UObject*>                                   RawObjPtrOrgGuard   (TInOutArgPair<UObject*>::Out, TestOut);

	RUN_INOUT_RETVAL_TESTS(Int16,        int16)
	RUN_INOUT_RETVAL_TESTS(Byte,         uint8)
	RUN_INOUT_RETVAL_TESTS(Int64,        int64)
	RUN_INOUT_RETVAL_TESTS(Bool,         bool)
	RUN_INOUT_RETVAL_TESTS(Float,        float)
	RUN_INOUT_RETVAL_TESTS(Double,       double)
	RUN_INOUT_RETVAL_TESTS(Str,          FString)
	RUN_INOUT_RETVAL_TESTS(Name,         FName)
	RUN_INOUT_RETVAL_TESTS(Text,         FText)
	RUN_INOUT_RETVAL_TESTS(Vector,       FVector)
	RUN_INOUT_RETVAL_TESTS(Struct,       FTestPayloadStruct)
	RUN_INOUT_RETVAL_TESTS(ScopedEnum,   ETestScopedEnum)
	RUN_INOUT_RETVAL_TESTS(UnscopedEnum, ETestUnscopedEnum::Type)
	RUN_INOUT_RETVAL_TESTS(IntArray,     TArray<int32>)
	RUN_INOUT_RETVAL_TESTS(IntSet,       TSet<int32>)
	RUN_INOUT_RETVAL_TESTS(OptionalInt,  TOptional<int32>)
	RUN_INOUT_RETVAL_TESTS(WeakObjPtr,   TWeakObjectPtr<UDynamicDelegateTestObject>)
	RUN_INOUT_RETVAL_TESTS(SoftClassPtr, TSoftClassPtr<UObject>)
	RUN_IN_RETVAL_TESTS   (RawObjPtr,    UObject*)
	RUN_IN_RETVAL_TESTS   (TestObjPtr,   const UDynamicDelegateTestObject*)
}
UE_ENABLE_OPTIMIZATION_SHIP

#undef RUN_IN_RETVAL_TESTS
#undef RUN_INOUT_RETVAL_TESTS
#undef RUN_PAYLOAD_TESTS
#undef RUN_OUT_TESTS
#undef RUN_IN_TESTS
#undef RUN_RETVAL_TESTS

#undef RUN_SINGLE_PAYLOAD_TEST
#undef RUN_SINGLE_OUT_TEST
#undef RUN_SINGLE_RETVAL_TEST
#undef RUN_SINGLE_IN_TEST

#undef CHECK_ARG_VARIABLE
#undef ARG_VARIABLE_NAME
#undef DEFINE_ARG_VARIABLE
#undef IN_VARIABLE_FOR_TYPE

#undef IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION_VARIANTS_FOR_TYPE
#undef IMPLEMENT_UDYNAMICDELEGATETESTOBJECT_FUNCTION

#undef UDYNAMICDELEGATETESTOBJECT_WRITE_OUT_FUNCTION_PARAMETER
#undef UDYNAMICDELEGATETESTOBJECT_CHECK_FUNCTION_PARAMETER
#undef UDYNAMICDELEGATETESTOBJECT_FUNCTION_PARAMETER

TEST_CASE_NAMED(DynamicDelegateTest, "UE::CoreUObject::DynamicDelegateTest", "[ApplicationContextMask][SmokeFilter]")
{
	UDynamicDelegateTestObject* TestObj = NewObject<UDynamicDelegateTestObject>();
	TestObj->RunTests();
}

// ---- Migration test bed (Step 3b CL 2) ----
//
// Per-type sweep mirroring RUN_PAYLOAD_TESTS — every reflected type T runs the full eight-scenario
// migration battery via RunMigrationTestsForType<T>.  Bodies are generated by IMPL_MIGRATIONFUNCS_FOR_TYPE
// below; each function records into TMigrationCallRecord<T> so the test can verify post-migration
// state by Execute()ing the delegate and inspecting what the function received.

// Baseline record captured by the type-independent MigrationFunc_Int (used by test 2: function lost
// its tail param at load).  Kept separate from TMigrationCallRecord<T> since the function has no T.
struct FMigrationBaselineCall
{
	bool bCalled = false;
	FName FunctionName;
	int32 Int = 0;
};

static FMigrationBaselineCall GMigrationBaselineCall;

void UDynamicDelegateTestObject::MigrationFunc_Int(int32 Int)
{
	GMigrationBaselineCall = {};
	GMigrationBaselineCall.bCalled = true;
	GMigrationBaselineCall.FunctionName = __func__;
	GMigrationBaselineCall.Int = Int;
}

// Per-type call record.  Each MigrationFunc_* body writes its arguments into the instance for its
// type so post-migration state can be inspected.  Field names match the function parameter names
// used across the per-type bind targets.
template <typename T>
struct TMigrationCallRecord
{
	bool bCalled = false;
	FName FunctionName;
	int32 Int = 0;
	T ArgA{};
	T ArgB{};
	T ArgC{};
	T Arg{};
};

template <typename T>
static TMigrationCallRecord<T>& MigrationCallRecord()
{
	static TMigrationCallRecord<T> Instance;
	return Instance;
}

// Per-(ParamType, ParamName) operations used inside MIGRATIONFUNC_BODY: declare the parameter in
// the function signature, and assign it into the per-type call record after the function fires.
// Function parameter names are chosen to match TMigrationCallRecord<T>'s field names exactly so
// the assign-step is a uniform Record.<Name> = MoveTempIfPossible(<Name>).
#define MIGRATIONFUNC_PARAM_DECL(ParamType, Name)   ParamType Name
#define MIGRATIONFUNC_PARAM_ASSIGN(ParamType, Name) Record.Name = MoveTempIfPossible(Name);

// Defines a single MigrationFunc_* on UDynamicDelegateTestObject.  Params is a tuple of
// (ParamType, Name) pairs; the macro emits the function signature, body, and recorder hook.
#define MIGRATIONFUNC_BODY(RecordType, FuncName, Params) \
	void UDynamicDelegateTestObject::FuncName(UE_FOR_EACH_IN_TUPLE_WITH_SEPARATOR(MIGRATIONFUNC_PARAM_DECL, UE_COMMA, Params)) \
	{ \
		TMigrationCallRecord<RecordType>& Record = MigrationCallRecord<RecordType>(); \
		Record = {}; \
		Record.bCalled = true; \
		Record.FunctionName = __func__; \
		UE_FOR_EACH_IN_TUPLE(MIGRATIONFUNC_PARAM_ASSIGN, Params) \
	}

// Generates the six MigrationFunc_* bodies for a single reflected type T (Suffix is the per-type
// token used in the function name; Type is the C++ type).
#define IMPL_MIGRATIONFUNCS_FOR_TYPE(Suffix, Type) \
	MIGRATIONFUNC_BODY(Type, MigrationFunc_Int_TailA_##Suffix, ((int32, Int), (Type, ArgA))) \
	MIGRATIONFUNC_BODY(Type, MigrationFunc_Int_TailB_##Suffix, ((int32, Int), (Type, ArgB))) \
	MIGRATIONFUNC_BODY(Type, MigrationFunc_Int_TTT_##Suffix,   ((int32, Int), (Type, ArgA), (Type, ArgB), (Type, ArgC))) \
	MIGRATIONFUNC_BODY(Type, MigrationFunc_TIntT_AIB_##Suffix, ((Type, ArgA), (int32, Int), (Type, ArgB))) \
	MIGRATIONFUNC_BODY(Type, MigrationFunc_TIntT_BAI_##Suffix, ((Type, ArgB), (Type, ArgA), (int32, Int))) \
	MIGRATIONFUNC_BODY(Type, MigrationFunc_TInt_##Suffix,      ((Type, Arg),  (int32, Int)))

IMPL_MIGRATIONFUNCS_FOR_TYPE(Int16,        int16)
IMPL_MIGRATIONFUNCS_FOR_TYPE(Byte,         uint8)
IMPL_MIGRATIONFUNCS_FOR_TYPE(Int64,        int64)
IMPL_MIGRATIONFUNCS_FOR_TYPE(Bool,         bool)
IMPL_MIGRATIONFUNCS_FOR_TYPE(Float,        float)
IMPL_MIGRATIONFUNCS_FOR_TYPE(Double,       double)
IMPL_MIGRATIONFUNCS_FOR_TYPE(Str,          FString)
IMPL_MIGRATIONFUNCS_FOR_TYPE(Name,         FName)
IMPL_MIGRATIONFUNCS_FOR_TYPE(Text,         FText)
IMPL_MIGRATIONFUNCS_FOR_TYPE(Vector,       FVector)
IMPL_MIGRATIONFUNCS_FOR_TYPE(Struct,       FTestPayloadStruct)
IMPL_MIGRATIONFUNCS_FOR_TYPE(ScopedEnum,   ETestScopedEnum)
IMPL_MIGRATIONFUNCS_FOR_TYPE(UnscopedEnum, ETestUnscopedEnum::Type)
IMPL_MIGRATIONFUNCS_FOR_TYPE(IntArray,     TArray<int32>)
IMPL_MIGRATIONFUNCS_FOR_TYPE(IntSet,       TSet<int32>)
IMPL_MIGRATIONFUNCS_FOR_TYPE(OptionalInt,  TOptional<int32>)
IMPL_MIGRATIONFUNCS_FOR_TYPE(RawObjPtr,    UObject*)
IMPL_MIGRATIONFUNCS_FOR_TYPE(TestObjPtr,   const UDynamicDelegateTestObject*)
IMPL_MIGRATIONFUNCS_FOR_TYPE(WeakObjPtr,   TWeakObjectPtr<UDynamicDelegateTestObject>)
IMPL_MIGRATIONFUNCS_FOR_TYPE(SoftClassPtr, TSoftClassPtr<UObject>)

#undef IMPL_MIGRATIONFUNCS_FOR_TYPE

#if UE_USE_DYNAMIC_DELEGATE_PAYLOADS

#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "UObject/DelegatePayloadSchema.h"
#include "UObject/FortniteMainBranchObjectVersion.h"

namespace UE::CoreUObject::Private::MigrationTest
{
	using FFieldDesc = UE::Core::Private::FDelegatePayloadFieldDesc;
	using FSchema = UE::Core::Private::FDelegatePayloadSchema;

	// Round-trip helpers.  Templated on the delegate type so the same helpers work for both
	// FTestDynamicDelegateMigration (1-param int) and FTestDynamicDelegateMigrationNoArg (0-param).
	template <typename TDelegate>
	static void Save(TDelegate& D, TArray<uint8>& OutBytes)
	{
		FObjectWriter Writer(OutBytes);
		Writer.UsingCustomVersion(FFortniteMainBranchObjectVersion::GUID);
		SerializeScriptDelegateWithSchema(static_cast<FArchive&>(Writer), static_cast<TScriptDelegate<>&>(D));
	}

	template <typename TDelegate>
	static void Load(TDelegate& D, TArray<uint8>& InBytes, const FSchema* TargetSchema)
	{
		FObjectReader Reader(InBytes);
		Reader.UsingCustomVersion(FFortniteMainBranchObjectVersion::GUID);
		SerializeScriptDelegateWithSchema(static_cast<FArchive&>(Reader), static_cast<TScriptDelegate<>&>(D), TargetSchema);
	}

	// Schema-construction helpers.  TargetSchema is always hand-built because it represents the
	// delegate property's declared signature (we can't introspect a hypothetical "older" signature
	// from any UFunction); use UE::Core::Private::MakePayloadFieldDesc<U>(Name) to keep the field
	// shape consistent with what BuildSchemaFromUFunction would produce.
	template <typename T>
	static FSchema Schema_Int()
	{
		FSchema Result;
		Result.Fields.Add(UE::Core::Private::MakePayloadFieldDesc<int32>("Int"));
		return Result;
	}

	// Three-field schema used by test 8 as TargetSchema to make Loaded.Num()<Target.Num().  Type-
	// independent (all int32) because the .Num()-mismatch check fires before any field-type
	// comparison; avoiding T here also dodges DelegatePayloadSchema.h's MakePayloadFieldDesc
	// short-circuit gap for raw object pointer types.
	static FSchema Schema_3Ints()
	{
		FSchema Result;
		Result.Fields.Add(UE::Core::Private::MakePayloadFieldDesc<int32>("A"));
		Result.Fields.Add(UE::Core::Private::MakePayloadFieldDesc<int32>("B"));
		Result.Fields.Add(UE::Core::Private::MakePayloadFieldDesc<int32>("C"));
		return Result;
	}

	// Test 5 TargetSchema: a deliberate prefix-type-mismatch.  We swap T for an unrelated property
	// type so the CreateForMigration prefix check trips on FieldDescsEqual.  Float covers every T
	// in our 20-type sweep except T==float — for that case, fall back to double.
	template <typename T>
	static FSchema Schema_MismatchInt()
	{
		FSchema Result;
		using Mismatch = std::conditional_t<std::is_same_v<T, float>, double, float>;
		Result.Fields.Add(UE::Core::Private::MakePayloadFieldDesc<Mismatch>("Arg"));
		Result.Fields.Add(UE::Core::Private::MakePayloadFieldDesc<int32>("Int"));
		return Result;
	}

	template <typename T>
	static FSchema Schema_Empty()
	{
		return FSchema{};
	}
}

// Runs all eight migration scenarios for a single reflected type T.  The Bind* parameters are
// lambdas (forwarded from the per-type macro) that perform the actual BindDynamic call against a
// literal `&UDynamicDelegateTestObject::MigrationFunc_..._<Suffix>` expression — taking them as
// lambdas is necessary because BindDynamic's #FuncName stringification requires a literal
// `&Class::Fn` token at the macro call site, which a function-pointer variable doesn't provide.
//
// ---- The BindUFunction trick ----
//
// Several scenarios below need to test "save with one function signature, load with another" —
// the migration path's whole point is to handle signature drift across a save/reload cycle.  We
// can't actually change a UFunction's signature mid-test, so the tests fake it by:
//
//   1. Calling BindDynamic(Obj, &Cls::FnA, payload...) to set the delegate's Object/FunctionName
//      and build a payload whose schema reflects FnA's parameter shape (and its parameter names).
//   2. Calling BindUFunction(Obj, "FnB") afterwards to overwrite Object/FunctionName with FnB's
//      identity.  BindUFunction does NOT touch the Payload member.
//
// The resulting delegate is intentionally in an *inconsistent* state — the held payload was built
// for FnA but the FunctionName now points at FnB.  This state could never arise from legitimate
// bind machinery (BindDynamic verifies signature compatibility), but it's exactly what a
// real saved-then-loaded delegate looks like when the bound UFunction's signature changed in the
// codebase between save and load: the serialized payload describes the *old* shape and the
// FunctionName resolves to a UFunction with the *new* shape.
//
// When we then Save the inconsistent delegate, the stream contains:
//   - FunctionName = FnB (the "after" shape's identity)
//   - serialized payload schema + values matching FnA's tail (the "before" shape)
//
// On Load, the framing resolves FunctionName→FnB at the loaded class, builds LoadedSchema from
// FnB, then runs the migration against the FnA-shaped saved payload.  Exactly the cross-version
// scenario we want to exercise.
template <typename T, typename BindTailAType, typename BindAIBType, typename BindTTTType>
static void RunMigrationTestsForType(
	UDynamicDelegateTestObject* TestObj,
	FName                       FnTailAName,
	FName                       FnTailBName,
	FName                       FnAIBName,
	FName                       FnBAIName,
	FName                       FnTIntName,
	BindTailAType               BindTailA,
	BindAIBType                 BindAIB,
	BindTTTType                 BindTTT
)
{
	namespace MT = UE::CoreUObject::Private::MigrationTest;
	using FSchema = UE::Core::Private::FDelegatePayloadSchema;

	TMigrationCallRecord<T>& Record = MigrationCallRecord<T>();
	const T& InValue  = TInOutArgPair<T>::In;
	const T& OutValue = TInOutArgPair<T>::Out;

	// ==== Test 1: Function gained tail param T ====
	//
	// Save with no payload bound to a function whose tail is (T).  Load with TargetSchema=(int)
	// representing the older delegate signature.  Migration produces a default-init T payload.
	{
		FTestDynamicDelegateMigration Delegate;
		Delegate.BindUFunction(TestObj, FnTailAName);

		TArray<uint8> Bytes;
		MT::Save(Delegate, Bytes);

		FTestDynamicDelegateMigration Loaded;
		const FSchema Target = MT::Schema_Int<T>();
		MT::Load(Loaded, Bytes, &Target);

		CHECK(Loaded.IsBound());
		CHECK(Loaded.GetFunctionName() == FnTailAName);
		REQUIRE(Loaded.GetPayloadForTest() != nullptr);

		Record = {};
		Loaded.Execute(42);
		CHECK(Record.bCalled);
		CHECK(Record.FunctionName == FnTailAName);
		CHECK(Record.Int == 42);
	}

	// ==== Test 2: Function lost tail param T ====
	//
	// Bind with a T payload (saved schema captures the field), swap FunctionName to a function with
	// no tail.  At load, CreateForMigration sees an empty tail; the saved T value is drained and the
	// binding kept with a null payload.
	{
		FTestDynamicDelegateMigration Delegate;
		BindTailA(Delegate, InValue);
		Delegate.BindUFunction(TestObj, "MigrationFunc_Int");

		TArray<uint8> Bytes;
		MT::Save(Delegate, Bytes);

		FTestDynamicDelegateMigration Loaded;
		const FSchema Target = MT::Schema_Int<T>();
		MT::Load(Loaded, Bytes, &Target);

		CHECK(Loaded.IsBound());
		CHECK(Loaded.GetFunctionName() == "MigrationFunc_Int");
		CHECK(Loaded.GetPayloadForTest() == nullptr);

		GMigrationBaselineCall = {};
		Loaded.Execute(42);
		CHECK(GMigrationBaselineCall.bCalled);
		CHECK(GMigrationBaselineCall.FunctionName == "MigrationFunc_Int");
		CHECK(GMigrationBaselineCall.Int == 42);
	}

	// ==== Test 3: Tail param renamed (ArgA → ArgB) ====
	//
	// Save schema has FieldName="ArgA"; LoadedSchema's tail field is "ArgB".  No name match in
	// migration; ArgB stays at default and the saved ArgA value is lost.
	{
		FTestDynamicDelegateMigration Delegate;
		BindTailA(Delegate, InValue);
		Delegate.BindUFunction(TestObj, FnTailBName);

		TArray<uint8> Bytes;
		MT::Save(Delegate, Bytes);

		FTestDynamicDelegateMigration Loaded;
		const FSchema Target = MT::Schema_Int<T>();
		MT::Load(Loaded, Bytes, &Target);

		CHECK(Loaded.IsBound());
		CHECK(Loaded.GetFunctionName() == FnTailBName);
		REQUIRE(Loaded.GetPayloadForTest() != nullptr);

		Record = {};
		Loaded.Execute(7);
		CHECK(Record.FunctionName == FnTailBName);
		CHECK(Record.Int == 7);
		// ArgB must NOT equal the saved value — the rename caused the migration to drop it.
		CHECK_FALSE(TestValuesEqual(Record.ArgB, InValue));
	}

	// ==== Test 4: Full-signature reorder ====
	//
	// Save (T ArgA, int Int, T ArgB) with payload (In, 42, Out).  Swap to a function whose signature
	// is (T ArgB, T ArgA, int Int) — same fields, different order.  TargetSchema is empty so the
	// whole signature is the migration target; name-keyed migration places values into the right
	// slots regardless of position.
	{
		FTestDynamicDelegateMigrationNoArg Delegate;
		BindAIB(Delegate, InValue, 42, OutValue);
		Delegate.BindUFunction(TestObj, FnBAIName);

		TArray<uint8> Bytes;
		MT::Save(Delegate, Bytes);

		FTestDynamicDelegateMigrationNoArg Loaded;
		const FSchema Target = MT::Schema_Empty<T>();
		MT::Load(Loaded, Bytes, &Target);

		CHECK(Loaded.IsBound());
		CHECK(Loaded.GetFunctionName() == FnBAIName);
		REQUIRE(Loaded.GetPayloadForTest() != nullptr);

		Record = {};
		Loaded.Execute();
		CHECK(Record.FunctionName == FnBAIName);
		CHECK(Record.Int == 42);
		CHECK(TestValuesEqual(Record.ArgA, InValue));
		CHECK(TestValuesEqual(Record.ArgB, OutValue));
	}

	// ==== Test 5: Prefix type mismatch — binding discarded ====
	//
	// LoadedSchema starts with T at position 0.  TargetSchema starts with a deliberately different
	// property type (float, or double if T==float).  FieldDescsEqual fails on the prefix → discard.
	{
		FTestDynamicDelegateMigration Delegate;
		Delegate.BindUFunction(TestObj, FnTIntName);

		TArray<uint8> Bytes;
		MT::Save(Delegate, Bytes);

		FTestDynamicDelegateMigration Loaded;
		const FSchema Target = MT::Schema_MismatchInt<T>();
		MT::Load(Loaded, Bytes, &Target);

		CHECK_FALSE(Loaded.IsBound());
		CHECK(Loaded.GetPayloadForTest() == nullptr);
	}

	// ==== Test 6: Function not found at load — binding discarded ====
	//
	// Bind with a T payload (exercises drain of T-shaped saved bytes), then swap FunctionName to one
	// that doesn't exist.  CreateForMigration's FindFunction returns null → discard.  Saved bytes are
	// drained regardless.
	{
		FTestDynamicDelegateMigration Delegate;
		BindTailA(Delegate, InValue);
		Delegate.BindUFunction(TestObj, "ThisFunctionDoesNotExistOnTestObject");

		TArray<uint8> Bytes;
		MT::Save(Delegate, Bytes);

		FTestDynamicDelegateMigration Loaded;
		const FSchema Target = MT::Schema_Int<T>();
		MT::Load(Loaded, Bytes, &Target);

		CHECK_FALSE(Loaded.IsBound());
		CHECK(Loaded.GetPayloadForTest() == nullptr);
	}

	// ==== Test 7: Saved tail longer than loaded tail — excess fields dropped by name ====
	//
	// Save with three-field tail (ArgA, ArgB, ArgC), swap FunctionName so load-time tail is just
	// (ArgA).  Migration matches ArgA by name and copies; ArgB and ArgC are silently dropped.
	{
		FTestDynamicDelegateMigration Delegate;
		BindTTT(Delegate, InValue, OutValue, OutValue);
		Delegate.BindUFunction(TestObj, FnTailAName);

		TArray<uint8> Bytes;
		MT::Save(Delegate, Bytes);

		FTestDynamicDelegateMigration Loaded;
		const FSchema Target = MT::Schema_Int<T>();
		MT::Load(Loaded, Bytes, &Target);

		CHECK(Loaded.IsBound());
		CHECK(Loaded.GetFunctionName() == FnTailAName);
		REQUIRE(Loaded.GetPayloadForTest() != nullptr);

		Record = {};
		Loaded.Execute(9);
		CHECK(Record.FunctionName == FnTailAName);
		CHECK(Record.Int == 9);
		CHECK(TestValuesEqual(Record.ArgA, InValue));
	}

	// ==== Test 8: Loaded function shorter than target signature — discarded ====
	//
	// Save with the three-param AIB function.  Swap FunctionName to the two-param TInt function.
	// TargetSchema has three fields (matching what AIB looked like at save), so Loaded.Num()=2 <
	// Target.Num()=3 → discard.
	{
		FTestDynamicDelegateMigrationNoArg Delegate;
		BindAIB(Delegate, InValue, 42, OutValue);
		Delegate.BindUFunction(TestObj, FnTIntName);

		TArray<uint8> Bytes;
		MT::Save(Delegate, Bytes);

		FTestDynamicDelegateMigrationNoArg Loaded;
		const FSchema Target = MT::Schema_3Ints();
		MT::Load(Loaded, Bytes, &Target);

		CHECK_FALSE(Loaded.IsBound());
		CHECK(Loaded.GetPayloadForTest() == nullptr);
	}
}

// Invokes RunMigrationTestsForType<Type> with per-type FNames and binding lambdas generated from
// the Suffix token.  The lambdas wrap BindDynamic with a literal `&Class::Fn_Suffix` expression so
// the BindDynamic macro's #FuncName stringification produces a valid `Class::Fn_Suffix` token
// (function-pointer variables would stringify to their variable name with no `::` and break the
// constexpr FuncName lookup in Delegate.h).
#define RUN_MIGRATION_TESTS_FOR_TYPE(Suffix, Type) \
	SECTION(#Suffix " migration sweep") \
	{ \
		RunMigrationTestsForType<Type>( \
			TestObj, \
			TEXT("MigrationFunc_Int_TailA_" #Suffix), \
			TEXT("MigrationFunc_Int_TailB_" #Suffix), \
			TEXT("MigrationFunc_TIntT_AIB_" #Suffix), \
			TEXT("MigrationFunc_TIntT_BAI_" #Suffix), \
			TEXT("MigrationFunc_TInt_" #Suffix), \
			[TestObj](auto& D, auto&& InVal) \
			{ \
				D.BindDynamic(TestObj, &UDynamicDelegateTestObject::MigrationFunc_Int_TailA_##Suffix, InVal); \
			}, \
			[TestObj](auto& D, auto&& InA, int32 InInt, auto&& InB) \
			{ \
				D.BindDynamic(TestObj, &UDynamicDelegateTestObject::MigrationFunc_TIntT_AIB_##Suffix, InA, InInt, InB); \
			}, \
			[TestObj](auto& D, auto&& InA, auto&& InB, auto&& InC) \
			{ \
				D.BindDynamic(TestObj, &UDynamicDelegateTestObject::MigrationFunc_Int_TTT_##Suffix, InA, InB, InC); \
			}); \
	}

TEST_CASE_NAMED(DynamicDelegateMigrationTest, "UE::CoreUObject::DynamicDelegateTest::Migration", "[ApplicationContextMask][SmokeFilter]")
{
	UDynamicDelegateTestObject* TestObj = NewObject<UDynamicDelegateTestObject>();
	UDynamicDelegateTestObject* TestOut = NewObject<UDynamicDelegateTestObject>();

	// Object-pointer types need their TInOutArgPair<T>::In/Out pointing at real objects for the
	// test scope.  This mirrors the setup in RunTests() above.
	TGuardValue<UObject*>                                   RawObjPtrIn  (TInOutArgPair<UObject*>::In,                                   TestObj);
	TGuardValue<UObject*>                                   RawObjPtrOut (TInOutArgPair<UObject*>::Out,                                  TestOut);
	TGuardValue<const UDynamicDelegateTestObject*>          TestObjPtrIn (TInOutArgPair<const UDynamicDelegateTestObject*>::In,          TestObj);
	TGuardValue<const UDynamicDelegateTestObject*>          TestObjPtrOut(TInOutArgPair<const UDynamicDelegateTestObject*>::Out,         TestOut);
	TGuardValue<TWeakObjectPtr<UDynamicDelegateTestObject>> WeakObjPtrIn (TInOutArgPair<TWeakObjectPtr<UDynamicDelegateTestObject>>::In, TestObj);
	TGuardValue<TWeakObjectPtr<UDynamicDelegateTestObject>> WeakObjPtrOut(TInOutArgPair<TWeakObjectPtr<UDynamicDelegateTestObject>>::Out,TestOut);
	TGuardValue<TSoftClassPtr<UObject>>                     SoftClassPtrIn (TInOutArgPair<TSoftClassPtr<UObject>>::In,                   UDynamicDelegateTestObject::StaticClass());
	TGuardValue<TSoftClassPtr<UObject>>                     SoftClassPtrOut(TInOutArgPair<TSoftClassPtr<UObject>>::Out,                  UObject::StaticClass());

	RUN_MIGRATION_TESTS_FOR_TYPE(Int16,        int16)
	RUN_MIGRATION_TESTS_FOR_TYPE(Byte,         uint8)
	RUN_MIGRATION_TESTS_FOR_TYPE(Int64,        int64)
	RUN_MIGRATION_TESTS_FOR_TYPE(Bool,         bool)
	RUN_MIGRATION_TESTS_FOR_TYPE(Float,        float)
	RUN_MIGRATION_TESTS_FOR_TYPE(Double,       double)
	RUN_MIGRATION_TESTS_FOR_TYPE(Str,          FString)
	RUN_MIGRATION_TESTS_FOR_TYPE(Name,         FName)
	RUN_MIGRATION_TESTS_FOR_TYPE(Text,         FText)
	RUN_MIGRATION_TESTS_FOR_TYPE(Vector,       FVector)
	RUN_MIGRATION_TESTS_FOR_TYPE(Struct,       FTestPayloadStruct)
	RUN_MIGRATION_TESTS_FOR_TYPE(ScopedEnum,   ETestScopedEnum)
	RUN_MIGRATION_TESTS_FOR_TYPE(UnscopedEnum, ETestUnscopedEnum::Type)
	RUN_MIGRATION_TESTS_FOR_TYPE(IntArray,     TArray<int32>)
	RUN_MIGRATION_TESTS_FOR_TYPE(IntSet,       TSet<int32>)
	RUN_MIGRATION_TESTS_FOR_TYPE(OptionalInt,  TOptional<int32>)
	RUN_MIGRATION_TESTS_FOR_TYPE(RawObjPtr,    UObject*)
	RUN_MIGRATION_TESTS_FOR_TYPE(TestObjPtr,   const UDynamicDelegateTestObject*)
	RUN_MIGRATION_TESTS_FOR_TYPE(WeakObjPtr,   TWeakObjectPtr<UDynamicDelegateTestObject>)
	RUN_MIGRATION_TESTS_FOR_TYPE(SoftClassPtr, TSoftClassPtr<UObject>)

	// ==== Test 9: Tail param type changed (convertible) — FString → FName ====
	//
	// Save bound to (int32 Int, FString ArgA) with payload "Hello"; swap FunctionName to
	// (int32 Int, FName ArgA).  CreateForMigration's prefix check passes (the [int32 Int] prefix is
	// identical).  At the tail, target ArgA is FNameProperty, saved ArgA is FStrProperty — different
	// FFieldClass but same FName.  CopyOrConvertPropertyValue's same-class/weak-to-strong gate fails,
	// so the migration falls through to FProperty::ConvertFromType, which FNameProperty handles for
	// NAME_StrProperty by constructing FName(*Str).  Resulting payload has ArgA == FName("Hello").
	SECTION("Convertible type change (FString -> FName)")
	{
		FTestDynamicDelegateMigration Delegate;
		Delegate.BindDynamic(TestObj, &UDynamicDelegateTestObject::MigrationFunc_Int_TailA_Str, FString("Hello"));
		Delegate.BindUFunction(TestObj, "MigrationFunc_Int_TailA_Name");

		TArray<uint8> Bytes;
		UE::CoreUObject::Private::MigrationTest::Save(Delegate, Bytes);

		FTestDynamicDelegateMigration Loaded;
		const UE::Core::Private::FDelegatePayloadSchema Target = UE::CoreUObject::Private::MigrationTest::Schema_Int<int32>();
		UE::CoreUObject::Private::MigrationTest::Load(Loaded, Bytes, &Target);

		CHECK(Loaded.IsBound());
		CHECK(Loaded.GetFunctionName() == "MigrationFunc_Int_TailA_Name");
		REQUIRE(Loaded.GetPayloadForTest() != nullptr);

		TMigrationCallRecord<FName>& NameRecord = MigrationCallRecord<FName>();
		NameRecord = {};
		Loaded.Execute(42);
		CHECK(NameRecord.bCalled);
		CHECK(NameRecord.FunctionName == "MigrationFunc_Int_TailA_Name");
		CHECK(NameRecord.Int == 42);
		CHECK(NameRecord.ArgA == FName("Hello"));
	}

	// ==== Test 10: Tail param type changed (not convertible) — FString → int16 ====
	//
	// Same save shape as test 9 (FString ArgA), load shape changed to (int32 Int, int16 ArgA).
	// FInt16Property::ConvertFromType has no branch for NAME_StrProperty (its switch only handles
	// arithmetic source types + bool/enum), so it returns UseSerializeItem.  TryConvertPropertyValueViaTag
	// reports failure and the migration loop leaves ArgA at its default-init value (0).
	SECTION("Non-convertible type change (FString -> int16)")
	{
		FTestDynamicDelegateMigration Delegate;
		Delegate.BindDynamic(TestObj, &UDynamicDelegateTestObject::MigrationFunc_Int_TailA_Str, FString("Hello"));
		Delegate.BindUFunction(TestObj, "MigrationFunc_Int_TailA_Int16");

		TArray<uint8> Bytes;
		UE::CoreUObject::Private::MigrationTest::Save(Delegate, Bytes);

		FTestDynamicDelegateMigration Loaded;
		const UE::Core::Private::FDelegatePayloadSchema Target = UE::CoreUObject::Private::MigrationTest::Schema_Int<int32>();
		UE::CoreUObject::Private::MigrationTest::Load(Loaded, Bytes, &Target);

		CHECK(Loaded.IsBound());
		CHECK(Loaded.GetFunctionName() == "MigrationFunc_Int_TailA_Int16");
		REQUIRE(Loaded.GetPayloadForTest() != nullptr);

		TMigrationCallRecord<int16>& Int16Record = MigrationCallRecord<int16>();
		Int16Record = {};
		Loaded.Execute(42);
		CHECK(Int16Record.bCalled);
		CHECK(Int16Record.FunctionName == "MigrationFunc_Int_TailA_Int16");
		CHECK(Int16Record.Int == 42);
		CHECK(Int16Record.ArgA == 0);
	}
}

#undef RUN_MIGRATION_TESTS_FOR_TYPE

#endif // UE_USE_DYNAMIC_DELEGATE_PAYLOADS

#endif // WITH_TESTS
