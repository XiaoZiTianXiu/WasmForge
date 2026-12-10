// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

enum
{
	CE_RESULT_ok,
	CE_RESULT_syntax_error,
	CE_RESULT_division_by_zero,
	CE_RESULT_overflow,
};

#ifdef __cplusplus
#define CONDEXPR_DEF extern "C"
#else
#define CONDEXPR_DEF extern
#endif

CONDEXPR_DEF int evaluate_integer_constant_expression(char* p, int* error);
CONDEXPR_DEF int evaluate_integer_constant_expression_as_condition(char* p, int* error);