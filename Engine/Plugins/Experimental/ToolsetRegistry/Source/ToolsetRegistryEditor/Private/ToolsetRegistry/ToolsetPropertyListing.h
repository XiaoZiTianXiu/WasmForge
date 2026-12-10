// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/StringFwd.h"
#include "Containers/UnrealString.h"
#include "Templates/SharedPointer.h"
#include "Templates/ValueOrError.h"

class FJsonObject;
class FProperty;
class UStruct;

/// Shared machinery behind the Object toolset's two property listings.
namespace UE::ToolsetRegistry::Internal::PropertyListing
{
	/** Property name as the ToolsetJson serializer emits it as a JSON key. */
	FString ToWireKey(const FProperty* Property);

	/** Struct's property named Name, matched on its FName first, then on its ToWireKey ignoring case. Null when none does. */
	FProperty* FindPropertyByName(const UStruct* Struct, FStringView Name);

	/**
	 * Bounded, closest-first list of Container's field names in wire casing, for an error that
	 * reports an unmatched name. ListHint names the caller's tool for fetching the full set when the
	 * list is truncated; empty omits that suffix. Container may be null, in which case the
	 * suggestion list is empty.
	 */
	FString SummarizeWireFieldNames(
		const UStruct* Container, const FString& BadName, const FString& ListHint = FString());

	/**
	 * The one wording for a path segment that names no property, shared by every entry point that
	 * resolves a path, so a caller who mistypes a segment meets a single message shape wherever they
	 * hit it. Each caller supplies its own candidate list, since the set of names a schema walk, an
	 * instance walk and a live resolve can legitimately suggest is not the same.
	 *
	 * @param ContainerName Type the segment was matched against. Empty omits that clause, for a
	 *        caller that cannot name the type the segment was actually matched against.
	 * @param CandidateSummary Suggestion text, already summarized.
	 * @param SegmentName The segment as the caller wrote it.
	 * @param SegmentIndex Zero-based position of the segment within FullPath, or INDEX_NONE.
	 * @param FullPath The path the segment came from. Empty, or equal to SegmentName, omits the
	 *        position clause.
	 */
	FString DescribeUnknownSegment(
		const FString& ContainerName, const FString& CandidateSummary, const FString& SegmentName,
		int32 SegmentIndex, const FString& FullPath);

	/** DescribeUnknownSegment naming Container and suggesting from its own listable fields. */
	FString DescribeUnknownSegment(
		const UStruct* Container, const FString& SegmentName, int32 SegmentIndex,
		const FString& FullPath, const FString& ListHint = FString());

	/**
	 * Whether Property appears in a listing of Owner.
	 *
	 * The schema listing and the instance listing must reach the same answer, so both call this and
	 * neither reimplements it: a name surfaced by one and denied by the other strands the caller.
	 * The visibility test comes from ToolsetJson::GetCheckFlags, the same call the schema generator
	 * is configured with, so the instance walk - which has no generator downstream to apply it -
	 * cannot drift from the rule the schema path gets for free.
	 */
	bool IsPropertyListable(const UStruct* Owner, const FProperty* Property, bool bUserVisiblePropertiesOnly);

	/**
	 * Renders the path listing for a live instance: one line per property reached, as a dotted path relative to
	 * RootPath, parents before children, a struct cut by MaxDepth ending in " {...}".
	 *
	 * @param Struct The type being walked.
	 * @param Container Instance memory for Struct, or null for a type-only listing.
	 * @param RootPath Dotted path to list from. Empty lists Struct/Container itself; each segment
	 *        must name a listable property (subject to bUserVisiblePropertiesOnly). A container
	 *        segment may carry a subscript selecting one element, whose occupancy is then reported
	 *        from that element's memory; without one it crosses to the element type carrying no
	 *        memory, so everything below is described by type alone.
	 * @param NameFilter Regular expression matched, ignoring case, against each property's wire key and Keywords metadata, empty
	 *        for no filter. A passing property renders with its subtree. A failing one gets no line of its own and
	 *        survives only as the prefix of descendants that pass within MaxDepth.
	 * @param MaxDepth Levels below RootPath to expand. Zero or less expands every level, bounded by
	 *        cycle detection rather than depth when the type graph revisits a struct already being
	 *        expanded on the current path.
	 * @return The path lines on success, a message describing the error.
	 */
	TValueOrError<TArray<FString>, FString> RenderInstanceNames(
		const UStruct* Struct, const void* Container, bool bUserVisiblePropertiesOnly,
		const FString& RootPath, const FString& NameFilter, int32 MaxDepth);

	/**
	 * Narrows a generated schema's "properties" object to RootPath and prunes below MaxDepth.
	 *
	 * @param PropertiesSchema The "properties" object from StructToJsonSchema.
	 * @param Struct The type PropertiesSchema was generated from, used to name unknown segments.
	 * @param RootPath Dotted path to the subtree to describe. Empty describes the whole struct. A
	 *        container hop crossed while resolving a segment is elided from the result type (every
	 *        element of a container shares one type), so it does not consume a segment of its own. A
	 *        subscript is refused: selecting one element needs an instance, which a schema has not.
	 * @param MaxDepth Levels below RootPath to describe. Zero or less describes every level.
	 */
	TValueOrError<TSharedPtr<FJsonObject>, FString> ExtractSchemaSubtree(
		const TSharedRef<FJsonObject>& PropertiesSchema, const UStruct* Struct,
		const FString& RootPath, int32 MaxDepth);
}
