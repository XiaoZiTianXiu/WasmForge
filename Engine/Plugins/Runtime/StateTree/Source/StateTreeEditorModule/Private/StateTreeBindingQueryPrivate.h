// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "EdGraph/EdGraphPin.h"

class FProperty;
class IStateTreeEditorPropertyBindingsOwner;
struct FStateTreePropertyPathBinding;
struct FStateTreeBindableStructDesc;

namespace UE::StateTree::Editor::Bindings::Private
{

/** Borrowed reflected data for a source already identified in the target's accessible scope. */
struct FBindingSourceData
{
	const FStateTreeBindableStructDesc& Descriptor;
	TConstArrayView<const FProperty*> Properties;
	bool bIsFunctionTemplate = false;
	bool bIsAccessibleForPropertyRef = false;
};

/** Checks source restrictions without resolving paths or accessing editor UI state. */
[[nodiscard]] bool CanUseSource(const FBindingSourceData& InSource, const FProperty& InTarget, bool bIsOutput);

/** Checks whole-struct compatibility, including whether a task-completion condition is required. */
[[nodiscard]] bool CanBindToWholeSource(const FStateTreeBindableStructDesc& InSource, const FProperty& InTarget, bool bIsOutput, bool bTaskCompletion);

/**
 * Lists the parameter types a property reference can be promoted to, as the details panel offers them.
 * @param InPropertyRefAddress The reference's value, which types a Blueprint property reference. Without it, a Blueprint reference has no types.
 * @param bInCanRefToArray Whether the reference also accepts arrays, which adds the array variant of each type.
 */
[[nodiscard]] TArray<FEdGraphPinType, TInlineAllocator<1>> GetPropertyRefParameterTypes(const FProperty& InPropertyRef, const void* InPropertyRefAddress, bool bInCanRefToArray);

/** Commits after validation, including promotion's prospective-source validation. The owner must have a binding collection. */
void ApplyValidatedBinding(IStateTreeEditorPropertyBindingsOwner& InEditorData, const FStateTreePropertyPathBinding& InBinding);

}
