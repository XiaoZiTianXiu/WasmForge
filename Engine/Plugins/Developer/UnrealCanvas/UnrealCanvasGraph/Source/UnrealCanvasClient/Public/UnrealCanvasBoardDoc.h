// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "UnrealCanvasBoardContainer.h"

/** Lifetime marker for FUnrealCanvasBoardDoc's async completions. See FUnrealCanvasBoardDoc::Lifetime. */
struct FUnrealCanvasBoardDocLifetime
{
};

/**
 * An open canvas document.
 *
 * The raw parsed JSON is the source of truth, not a C++ struct mirror of it. Unreal Canvas's canvas schema
 * is large and moves faster than this editor will, and the web UI keeps writing fields this editor
 * knows nothing about (annotations, collab state, face designer settings). Editing the JSON in place
 * and re-serialising the whole object means unmodelled fields survive untouched, which is the entire
 * round-trip-coexistence contract. Typed accessors are added on top as the editor learns to model
 * more of the schema.
 */
class UNREALCANVASCLIENT_API FUnrealCanvasBoardDoc
{
public:
	/** Reports a save's outcome. Fires exactly once, on the game thread. */
	using FOnSaveComplete = IUnrealCanvasBoardContainer::FOnWriteComplete;

	explicit FUnrealCanvasBoardDoc(TSharedRef<IUnrealCanvasBoardContainer> InContainer);

	/** Reads and parses the document. Returns false and fills OutError on failure. */
	bool Load(FText& OutError);

	/**
	 * Serialises and writes the document back through the container, reporting the outcome through
	 * OnDone. Clears the dirty flag on success. Refuses when the load was lossy -- see CanSave.
	 *
	 * OnDone fires exactly once, and fires INLINE for everything decided before the write reaches the
	 * container (not loaded, lossy load, serialisation failure) and for any container that writes
	 * synchronously -- the file backend does. So a caller must not assume it gets a turn of the loop
	 * before being told, and must not assume it doesn't.
	 *
	 * Async because the server container PUTs the document over HTTP; see
	 * IUnrealCanvasBoardContainer::WriteDocument on why reporting success at dispatch is not an option.
	 */
	void Save(FOnSaveComplete OnDone);

	bool IsLoaded() const { return Root.IsValid(); }
	bool IsDirty() const { return bDirty; }

	/** Marks unsaved changes. The serial is what lets an in-flight save tell whether the document it
	 *  serialised is still the current one -- see Save. */
	void MarkDirty()
	{
		bDirty = true;
		++EditSerial;
	}

	/**
	 * False when parsing this document lost something, which makes saving it destructive.
	 *
	 * UE's JSON DOM stores fields in a TMap keyed by FString, and FString's equality and hash are
	 * case-insensitive -- so an object holding both "Normal" and "normal" collapses to one field on
	 * load, and saving would write the survivor and silently drop the other. Real canvases do this:
	 * 51 of 283 in the reference corpus carry both spellings under a render node's `_outputValues`.
	 * Rather than let a save destroy a field, a document that lost anything opens read-only and says
	 * why. Half a round trip is worse than none: the file still parses and the web UI still opens it,
	 * so nobody finds out until the field is needed.
	 */
	bool CanSave() const { return LossyLoadReason.IsEmpty(); }

	/** Empty unless the load was lossy; names the fields that collided. */
	const FText& GetLossyLoadReason() const { return LossyLoadReason; }

	/**
	 * Finds sibling fields that UE's JSON DOM cannot tell apart, as JSON-pointer paths.
	 *
	 * Walks the token stream rather than the parsed object, because by the time there is a parsed
	 * object the evidence is gone -- this is exactly the class of damage a parse-compare-parse test
	 * cannot see, since both sides went through the same lossy reader.
	 */
	static void FindUnrepresentableFields(const FString& Json, TArray<FString>& OutPaths);

	/** The whole document. Never rebuild this from a lossy struct -- see the class comment. */
	const TSharedPtr<FJsonObject>& GetRoot() const { return Root; }

	/** Mutable access for edits. Callers are responsible for calling MarkDirty. */
	const TSharedPtr<FJsonObject>& GetRootMutable() { return Root; }

	/**
	 * The node with this id, or null.
	 *
	 * Linear over `nodes`, deliberately: the callers that need it (a face resolving the tiles it
	 * points at, an edge endpoint) ask a handful of times against documents of a few dozen nodes, and
	 * an index would have to be invalidated by every edit through GetRootMutable -- a cache that lies
	 * is worse than a scan that doesn't.
	 */
	TSharedPtr<FJsonObject> FindNodeById(const FString& NodeId) const;

	IUnrealCanvasBoardContainer& GetContainer() const { return Container.Get(); }

private:
	TSharedRef<IUnrealCanvasBoardContainer> Container;
	TSharedPtr<FJsonObject> Root;
	FText LossyLoadReason;
	bool bDirty = false;

	/** Bumped by every MarkDirty. A save that completes against a stale serial leaves bDirty alone,
	 *  because an edit landed while its bytes were in flight and those changes are still unsaved. */
	uint64 EditSerial = 0;

	/**
	 * Destroyed with this document, so an async save can tell whether the document that started it is
	 * still there before touching any of its state.
	 *
	 * TSharedFromThis is deliberately not used: automation tests construct documents on the stack, and
	 * AsWeak() on a stack object is undefined behaviour. A token member is safe either way, at the cost
	 * of one allocation per document.
	 */
	TSharedRef<FUnrealCanvasBoardDocLifetime> Lifetime = MakeShared<FUnrealCanvasBoardDocLifetime>();
};
