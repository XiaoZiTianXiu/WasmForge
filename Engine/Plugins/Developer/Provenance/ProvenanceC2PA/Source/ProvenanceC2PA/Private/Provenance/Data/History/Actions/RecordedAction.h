// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Provenance/Data/History/Actions/ERecordedActionType.h"
#include "Provenance/Data/History/Actions/RecordedActionData.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/ObjectMacros.h"

#include "RecordedAction.generated.h"

/**
 * One thing a caller recorded, in the order they recorded it.
 *
 * The type says which details struct sits in Details, so nothing can hold an entry with no payload or two payloads for
 * one entry - which a set of parallel containers keyed by index could. Order is inherent for the same reason: there is
 * one array, and it is the order the actions were recorded in.
 *
 * That order is not quite the order a manifest states, and the difference is the library's. A c2pa.created or
 * c2pa.opened is moved to the front whatever position it arrived in, and the specification permits at most one of the
 * two - so anything presenting a history has to apply the same rule, or the working manifest and the signed one
 * disagree about which action came first.
 *
 * At global scope with the plugin's name on it because UHT has no support for a reflected type inside a namespace. Use
 * the alias below, not this name.
 */
USTRUCT()
struct FProvenanceC2PA_RecordedAction
{
	GENERATED_BODY()

	/**
	 * Which kind of action this is, and so what Details holds.
	 *
	 * Defaulted to the one kind that carries no details, so a default-constructed entry is at worst uninformative rather
	 * than claiming a payload it does not have. Every construction site sets it.
	 */
	UPROPERTY()
	EProvenanceC2PA_RecordedActionType Type = EProvenanceC2PA_RecordedActionType::Converted;

	/** The description, time, tags and custom data, which every kind of action can carry. */
	UPROPERTY()
	FProvenanceC2PA_RecordedActionData Common;

	/**
	 * The details for this kind of action, and empty for Converted.
	 *
	 * @see FCreationByHumanDetails, FCreationByAIDetails, FEditByHumanDetails, FEditByAIDetails, FPlacementDetails,
	 * FAssetPathChangedDetails - one per value of the type above that needs more than the common data.
	 */
	UPROPERTY()
	FInstancedStruct Details;
};

namespace UE::ProvenanceC2PA
{
using FRecordedAction = FProvenanceC2PA_RecordedAction;
}
