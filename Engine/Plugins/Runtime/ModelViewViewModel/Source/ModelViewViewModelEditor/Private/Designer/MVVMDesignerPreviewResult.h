// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Math/Color.h"
#include "Misc/Optional.h"

/** Reason a designer-preview evaluation failed; surfaced by the per-row indicator's red-X tooltip. */
enum class EMVVMBindingPreviewError : uint8
{
	None,
	UnknownBinding,
	UnknownDestination,
	UnknownSourceClass,
	SourceCreationFailed,
	SourcePathEvaluationFailed,
	UnsupportedDestinationType,
	// Not a failure: the authored view changed since the last successful compile (or the WBP was
	// never compiled with a view), so the compiled preview cannot represent it yet.
	CompileRequired,
	// Not failures: the binding is authored off, so the compiled view never runs it.
	NotCompiled,
	Disabled,
};

/** Result of evaluating a single binding's source path against a transient design-time view-model. */
struct FMVVMBindingPreviewResult
{
	bool bResolved = false;
	bool bHasValue = false;
	FString DisplayText;
	// Populated when the leaf source value is FLinearColor / FColor / FSlateColor so the per-row
	// indicator can render a swatch instead of "(R=...,G=...,B=...)". DisplayText still holds the
	// string form for the hover tooltip.
	TOptional<FLinearColor> ResolvedColor;
	EMVVMBindingPreviewError Error = EMVVMBindingPreviewError::None;
};
