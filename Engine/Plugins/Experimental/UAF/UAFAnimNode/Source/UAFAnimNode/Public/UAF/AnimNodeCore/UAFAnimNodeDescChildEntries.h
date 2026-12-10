// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

// Entry discovery reads UPROPERTY metadata, which only an editor build carries.
#if WITH_EDITORONLY_DATA

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "UObject/NameTypes.h"

class FProperty;
class FStructProperty;
class UScriptStruct;

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	/**  Kind of property used to reference child node. */
	enum class EUAFChildNodeEntryKind : uint8
	{
		// FUAFAnimNodeDescEx member (used by non-modifiers)
		DescEx,

		// TInstancedStruct property of FUAFAnimNodeDesc or a type derived from it (used by modifiers)
		InstancedStruct,
	};

	/** A single child node reference on an FUAFAnimNodeDesc, as discovered by reflection. */
	struct FUAFChildNodeEntry
	{
		const FStructProperty* Property = nullptr;

		// The property's name and input pin name
		FName Name;

		EUAFChildNodeEntryKind Kind = EUAFChildNodeEntryKind::DescEx;

		// The type an InstancedStruct entry is declared to hold, which limits what can be stored in it. Null for a DescEx entry
		const UScriptStruct* BaseStruct = nullptr;
	};

	/**
	 * Creates the entry cache on the calling thread. The cache listens for the reloads that drop its lists, and
	 * for the garbage collections that free the dropped lists.
	 *
	 * The UAFAnimNode module calls this during startup so the cache exists before any package loads. The cache
	 * is reachable from the async loading thread, and creating it there would register its delegates off the
	 * game thread.
	 */
	UE_API void InitChildNodeEntries();

	/**
	 * Get all child node entries from a FUAFAnimNodeDesc type and its bases, base-most struct first and in declaration order
	 * Computed from reflection on first call and cached.
	 *
	 * This lives in the runtime module rather than beside the graph code because the content upgrade walk needs it, and
	 * that walk runs from FUAFAnimNodeDescEx serialization. Every container that stores a descriptor therefore reaches
	 * it, not only an anim tree asset.
	 *
	 * Callable from any thread: FUAFAnimNodeDescEx deserializes on the async loading thread when an editor
	 * enables it. The view stays readable across a Live Coding reload until the next garbage collection frees
	 * it, so do not keep it past the walk that asked for it.
	 */
	UE_API TConstArrayView<FUAFChildNodeEntry> GetChildNodeEntries(const UScriptStruct* DescStruct);

	/**
	 * Child node entries on deprecated members, which GetChildNodeEntries leaves out because they are not pins.
	 *
	 * Old content can still hold a child in one, and the content upgrade walk must reach it before the descriptor that
	 * holds it upgrades and moves it. The same caching and threading rules as GetChildNodeEntries apply.
	 */
	UE_API TConstArrayView<FUAFChildNodeEntry> GetDeprecatedChildNodeEntries(const UScriptStruct* DescStruct);

	/** Returns true if Property is a child node reference. Use this to test one property without its owning struct. */
	UE_API bool IsChildNodeEntryProperty(const FProperty* Property);

	/** Child Node arrays are not supported as pins yet, they throw a warning on compile if found (No descriptor declares one yet) */
	UE_API TConstArrayView<const FProperty*> GetUnsupportedChildArrays(const UScriptStruct* DescStruct);
}

#undef UE_API

#endif // WITH_EDITORONLY_DATA
