// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GraphDsl/DslForm.h"
#include "GraphDsl/DslNames.h"

namespace UE::GraphDsl
{
	/** Canonical two-space formatter. It owns name delimiting and never emits InternalNodeId.
	 * Expressions have no width-based wrapping; structural statement bodies and comments create
	 * blocks. Comments inside inline-rendered values cannot be represented and are dropped.
	 *
	 * DisplayBlockHeads are dialect statement heads (FGraphDslDomainInfo::DisplayBlockHeads) whose
	 * forms display as blocks when they contain a list item: the signature stays on the head line
	 * (keyword pairs whose list values render inline stay with their keyword) and each remaining
	 * item takes its own line. Display-only; parsing accepts any layout. */
	class FDslFormatter
	{
	public:
		// Formats top-level forms with a trailing newline after each form.
		GRAPHDSL_API static FString Format(const TArray<FDslForm>& Forms, const TSet<FDslName>* DisplayBlockHeads = nullptr);

		// Formats one top-level form without a trailing newline.
		GRAPHDSL_API static FString FormatForm(const FDslForm& Form, const TSet<FDslName>* DisplayBlockHeads = nullptr);

		// Formats one form on a single line and omits comments.
		GRAPHDSL_API static FString FormatInline(const FDslForm& Form);
	};
}
