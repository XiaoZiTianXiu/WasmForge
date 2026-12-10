// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

/**
 * Type trait which yields the number of arguments in a function type, e.g.:
 *
 * TFunctionArity_V<int(float, bool, const char*)> == 3
 *
 * This doesn't work for pointers or references to functions, or member function pointer types  - use the correct one of these to get a pure function type:
 * - std::remove_pointer_t
 * - std::remove_reference_t
 * - TRemoveMemberPtr_T
 */
template <typename FunctionType>
struct TFunctionArity
{
};

template <typename RetType, typename... ParamTypes> struct TFunctionArity<RetType(ParamTypes...)                 > { inline static constexpr unsigned int Value = sizeof...(ParamTypes); };
template <typename RetType, typename... ParamTypes> struct TFunctionArity<RetType(ParamTypes...)               & > { inline static constexpr unsigned int Value = sizeof...(ParamTypes); };
template <typename RetType, typename... ParamTypes> struct TFunctionArity<RetType(ParamTypes...)               &&> { inline static constexpr unsigned int Value = sizeof...(ParamTypes); };
template <typename RetType, typename... ParamTypes> struct TFunctionArity<RetType(ParamTypes...) const           > { inline static constexpr unsigned int Value = sizeof...(ParamTypes); };
template <typename RetType, typename... ParamTypes> struct TFunctionArity<RetType(ParamTypes...) const         & > { inline static constexpr unsigned int Value = sizeof...(ParamTypes); };
template <typename RetType, typename... ParamTypes> struct TFunctionArity<RetType(ParamTypes...) const         &&> { inline static constexpr unsigned int Value = sizeof...(ParamTypes); };
template <typename RetType, typename... ParamTypes> struct TFunctionArity<RetType(ParamTypes...)       volatile  > { inline static constexpr unsigned int Value = sizeof...(ParamTypes); };
template <typename RetType, typename... ParamTypes> struct TFunctionArity<RetType(ParamTypes...)       volatile& > { inline static constexpr unsigned int Value = sizeof...(ParamTypes); };
template <typename RetType, typename... ParamTypes> struct TFunctionArity<RetType(ParamTypes...)       volatile&&> { inline static constexpr unsigned int Value = sizeof...(ParamTypes); };
template <typename RetType, typename... ParamTypes> struct TFunctionArity<RetType(ParamTypes...) const volatile  > { inline static constexpr unsigned int Value = sizeof...(ParamTypes); };
template <typename RetType, typename... ParamTypes> struct TFunctionArity<RetType(ParamTypes...) const volatile& > { inline static constexpr unsigned int Value = sizeof...(ParamTypes); };
template <typename RetType, typename... ParamTypes> struct TFunctionArity<RetType(ParamTypes...) const volatile&&> { inline static constexpr unsigned int Value = sizeof...(ParamTypes); };

template <typename FunctionType>
inline constexpr unsigned int TFunctionArity_V = TFunctionArity<FunctionType>::Value;
