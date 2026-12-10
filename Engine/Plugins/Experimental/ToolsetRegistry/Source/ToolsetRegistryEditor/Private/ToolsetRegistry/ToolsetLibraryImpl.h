// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"
#include "UObject/UnrealType.h"

#include "ToolsetRegistry/ToolsetLibrary.h"

class FJsonValue;
class FProperty;
struct FPropertyAccessChangeNotify;
class UStruct;

namespace UE::ToolsetRegistry::Internal
{

class FDeferredOwnerNotifyScope;

/** One JSON key that did not resolve to an FProperty, plus the struct it was matched against. */
struct FUnmatchedKey
{
	FString Path;
	const UStruct* Struct = nullptr;
};

/** One leaf write where JsonDataToProperty failed, plus the property whose value could not be set. */
struct FConversionFailure
{
	FString Path;
	const FProperty* Property = nullptr;
};

/**
 * Accumulated context passed down through recursive property import calls.
 * Each recursive frame receives its own copy so inner frames can extend the chain
 * and element-index map without affecting sibling calls.
 */
struct FPropertyImportContext
{
	/** Property chain, outermost-to-innermost. Chain[0] is always a direct UObject member. */
	TArray<FProperty*> Chain;
	/**
	 * Element indices accumulated as we descend into containers. Keyed by container property
	 * name; used to populate FPropertyAccessChangeNotify::ElementIndicesMap for the change
	 * notification framework. NOTE: this is a name-keyed flat map, so if the same property name
	 * appears at two different chain depths the inner overwrites the outer. That is acceptable
	 * for notifications (consumers only care about the leaf element). Path construction for
	 * error reporting uses PropertyPath instead, which is collision-free.
	 */
	TMap<FString, int32> ElementIndices;
	/**
	 * Pre-built dotted path of every Chain.Add() and container descent taken so far, e.g.
	 * "StructProp.Items[3].Tag" or "Mappings[KeyName]". Each push into Chain appends ".Name";
	 * each descent into a container element appends "[Index]" (arrays/sets) or "[KeyString]"
	 * (maps). Read by the unmatched-key emission to produce paths that survive name collisions
	 * across chain depths and that distinguish map keys from iteration indices.
	 */
	FString PropertyPath;
	UObject* Object = nullptr;
	/** The options of the SetObjectProperties call this import serves. */
	ESetObjectPropertiesFlags Flags = ESetObjectPropertiesFlags::None;
	/** Set while editing the fields of an instanced sub-object: the owner's notification, pre-sent on the first field that changes. */
	FDeferredOwnerNotifyScope* OwnerNotify = nullptr;
	/**
	 * If non-null, ImportStructFieldsWithNotify appends one FUnmatchedKey here for any JSON key
	 * that didn't resolve to an FProperty on the nested struct (carrying both the dotted path and
	 * the UStruct it was matched against, so the caller can build a valid-field list and exemplar).
	 */
	TArray<FUnmatchedKey>* OutUnmatchedKeys = nullptr;
	/**
	 * If non-null, every leaf write appends one FConversionFailure here whenever JsonDataToProperty
	 * fails to deserialize a value — carrying the dotted path and the property that could not be set
	 * — so the caller can report the precise location and an exemplar of the expected shape.
	 */
	TArray<FConversionFailure>* OutConversionFailures = nullptr;
};

/**
 * Imports NewJson into the property at PropertyMemory, emitting the correct Pre/Post change
 * notifications (ArrayAdd/ArrayRemove/ArrayClear/ValueSet) based on the detected change type.
 * Recurses into structs and same-size containers to find nested container changes.
 * FObjectProperty and special struct types (FInstancedStruct, IJsonObjectStructConverter implementors)
 * fall through to ValueSet. A value that fails to convert or leaves its property unchanged is skipped without a notification,
 * an unchanged one recorded as an override on an object that tracks them when the context asks for it, an existing instanced sub-object
 * is edited field by field, a "refPath" naming another sub-object is its own value, landing even when that sub-object's fields
 * are refused, and a write that would edit one any other way is refused before converting.
 * TODO: Update JsonObjectConverter to track property and subobject chains and pass
 * this information to its ImportCb. We can then move this logic to the JsonObjectConverter
 * and our ImportCb overrides, making it more tractable to handle notifies within FObjectProperty, 
 * for example (UE-379502)
 */
bool ImportPropertyWithNotify(
	const TSharedPtr<FJsonValue>& NewJson,
	FProperty* Property,
	void* PropertyMemory,
	FPropertyImportContext Ctx);

/** The change notification for the context's object and property chain, carrying ElementIndices for its containers. */
TUniquePtr<FPropertyAccessChangeNotify> BuildNotify(const FPropertyImportContext& Context, EPropertyChangeType::Type ChangeType,
	const TMap<FString, int32>& ElementIndices);

/**
 * True when Object is a child actor instance, or a component owned by one, while per-instance
 * child actor editing is disabled. Such a write does not survive the child's next
 * reconstruction, so callers should refuse rather than write.
 */
bool IsPerInstanceChildActorEditingBlocked(const UObject* Object);

}  // namespace UE::ToolsetRegistry::Internal
