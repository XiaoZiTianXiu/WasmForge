// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/** [EXPERIMENTAL] Compiler diagnostic severity.
* Note: This struct is subject to change without deprecation.
*/
enum class EPCGDiagnosticLevel : uint8
{
	None,
	Info,
	Warning,
	Error
};

/** [EXPERIMENTAL] Diagnostic message emitted by shader compiler.
* Note: This struct is subject to change without deprecation.
*/
struct FPCGCompilerDiagnostic
{
	FPCGCompilerDiagnostic() = default;
	FPCGCompilerDiagnostic(const FPCGCompilerDiagnostic&) = default;
	FPCGCompilerDiagnostic& operator=(const FPCGCompilerDiagnostic&) = default;

	// The severity of the issue.
	EPCGDiagnosticLevel Level = EPCGDiagnosticLevel::None;

	// The actual diagnostic message.
	FText Message;

	// Line location in source.
	int32 Line = INDEX_NONE;

	// Starting column (inclusive).
	int32 ColumnStart = INDEX_NONE;

	// Ending column (inclusive).
	int32 ColumnEnd = INDEX_NONE;
};

/** [EXPERIMENTAL] Convenience struct to wrap up array of diagnostics.
 * Note: This struct is subject to change without deprecation.
 */
struct FPCGCompilerDiagnostics
{
	TArray<FPCGCompilerDiagnostic> Diagnostics;
};
