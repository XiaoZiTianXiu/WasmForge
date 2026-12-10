// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "CrossRig/RigMapperCrossRigTypes.h"

#define UE_API RIGMAPPEREDITOR_API

class URigMapperDefinition;

/**
 * FRigMapperGraphPatchService
 *
 * Applies structured authoring edits on the editor game thread.
 *
 * When a definition has an editor graph, that graph is authoritative. Existing weighted-sum weights,
 * ranges and SDK keys are edited in place, preserving unsaved work, pins and layout. Structural edits
 * are rejected in this mode; use the graph editor for them. The definition is updated on save as usual.
 * Without an editor graph, operations edit the definition directly. SDK ConnectPins accepts one
 * nonempty name and rejects replacing an occupied input; disconnect first to replace it. MathOp
 * ConnectPins is unsupported because the patch has no operand index and unnamed operands are constants.
 * MathOp DisconnectPins clears matching names in place, preserving operand positions and constants.
 * MathOp RetuneNode is unsupported for the same reason: the patch cannot carry operand constants.
 * Connection edits require at least one nonempty name and reject empty names within the request.
 *
 * Batches are staged before mutation. A rejected batch changes neither the graph nor the definition;
 * a successful batch commits as one undo unit. Solvers and other callers do not need graph internals.
 */
class FRigMapperGraphPatchService
{
public:
	/**
	 * Raised after a definition-only batch commits and its cache is invalidated.
	 * Graph parameter edits use the graph's normal change notifications instead: rebuilding from
	 * the saved definition would discard unsaved authoring state. Rejected batches raise neither event.
	 */
	DECLARE_MULTICAST_DELEGATE_OneParam(FRigMapperOnDefinitionPatched, URigMapperDefinition*);
	static UE_API FRigMapperOnDefinitionPatched& OnDefinitionPatched();

	/**
	 * Apply one patch operation.
	 *
	 * Convenience wrapper over ApplyPatchBatch - a single op still gets its own transaction, so undo
	 * granularity matches what the caller actually did.
	 */
	static UE_API FRigMapperGraphPatchResult ApplyPatch(URigMapperDefinition* InDefinition, const FRigMapperGraphPatch& InPatch);

	/**
	 * Apply a batch of patch operations as ONE undo unit.
	 *
	 * All operations must succeed before any change is committed. bStopOnFirstFailure controls only
	 * whether staging stops at the first rejected operation or collects the remaining diagnostics.
	 * Successful operations in a rejected batch are reported as uncommitted failures.
	 * Parameter edits reject nonfinite values, inverted enabled ranges and duplicate SDK input coordinates.
	 * Definition validation errors are reported separately: temporarily incomplete authoring states
	 * are allowed. A successful operation batch is not a guarantee of a valid runtime definition.
	 */
	static UE_API FRigMapperGraphPatchBatchResult ApplyPatchBatch(URigMapperDefinition* InDefinition, const FRigMapperGraphPatchBatch& InBatch);

	/**
	 * Serialize current authoring state to JSON on the editor game thread. When a compatible graph
	 * exists, describe a scratch compilation of its unsaved state; otherwise describe the definition.
	 *
	 * Deliberately not URigMapperDefinition::ExportAsJsonString: that emits the on-disk interchange
	 * format, which is a poor description for a reader that has to DECIDE something. This reports the
	 * graph as a reader needs it - every feature with its type, inputs and payload, plus which inputs
	 * and outputs are currently unconnected, which is the question an author actually asks.
	 */
	static UE_API FString DescribeDefinition(const URigMapperDefinition* InDefinition);

private:
	/**
	 * Apply one operation to a transient staging definition. Never modifies live objects or opens a transaction.
	 */
	static FRigMapperGraphPatchResult ApplySinglePatch_Internal(URigMapperDefinition& InDefinition, const FRigMapperGraphPatch& InPatch);
};

#undef UE_API
