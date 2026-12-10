// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantAgentCaptureTransaction.h"

#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"

#include "AIAssistantAgentUndoRecords.h"

namespace UE::AIAssistant
{

void FAgentCaptureTransaction::SaveObject(UObject* Object)
{
	if (const TSharedPtr<FAgentUndoRecordStore> Store = RecordStore.Pin(); Store && Object)
	{
		Store->CaptureObject(Object);
	}
	FTransaction::SaveObject(Object);
}

void FAgentCaptureTransaction::SaveArray(
	UObject* Object, FScriptArray* Array, int32 Index, int32 Count, int32 Oper,
	int32 ElementSize, uint32 ElementAlignment, STRUCT_DC DefaultConstructor,
	STRUCT_AR Serializer, STRUCT_DTOR Destructor)
{
	if (const TSharedPtr<FAgentUndoRecordStore> Store = RecordStore.Pin(); Store && Object)
	{
		Store->CaptureObject(Object);
	}
	// Deliberately record the whole object instead of delegating to
	// FTransaction::SaveArray: an array-delta record stores a raw FScriptArray*
	// computed as an offset into the live object, which dangles if the object
	// is reinstanced during the window (the reference remap cannot see it).
	FTransaction::SaveObject(Object);
}

void FAgentCaptureTransaction::StoreUndo(UObject* Object, TUniquePtr<FChange> UndoChange)
{
	if (const TSharedPtr<FAgentUndoRecordStore> Store = RecordStore.Pin(); Store && Object)
	{
		Store->CaptureObject(Object);
	}
	FTransaction::StoreUndo(Object, MoveTemp(UndoChange));
}

// Objects carrying any of these flags are never agent world edits. Checked at
// creation time to keep the tracked set small (Blueprint compiles and imports
// create large numbers of transient and loaded objects) and re-checked at
// flush time in case flags changed during the window.
static constexpr EObjectFlags AgentIgnoredObjectFlags =
	RF_Transient | RF_WasLoaded | RF_ClassDefaultObject | RF_ArchetypeObject;

FAgentCreatedObjectTracker::FAgentCreatedObjectTracker(const UTransactor* InOwningBuffer)
	: OwningBuffer(InOwningBuffer)
{
	check(IsInGameThread());
	GUObjectArray.AddUObjectCreateListener(this);
	bRegistered = true;
}

FAgentCreatedObjectTracker::~FAgentCreatedObjectTracker()
{
	Unregister();
}

void FAgentCreatedObjectTracker::NotifyUObjectCreated(const UObjectBase* Object, int32 Index)
{
	// Off-thread creation is async loading, never an agent world edit.
	if (!IsInGameThread())
	{
		return;
	}

	// Calls overlap, so every open call's tracker sees this. The creation belongs
	// to whichever one has its buffer installed. A tracker with no buffer claims
	// nothing, which a bare inequality would not give when both sides are null.
	if (!OwningBuffer || !GEditor || GEditor->Trans != OwningBuffer)
	{
		return;
	}
	const UObject* CreatedObject = static_cast<const UObject*>(Object);
	if (CreatedObject->HasAnyFlags(AgentIgnoredObjectFlags))
	{
		return;
	}
	CreatedObjects.Add(FWeakObjectPtr(CreatedObject), AllocateAgentCaptureSequence());
}

void FAgentCreatedObjectTracker::OnUObjectArrayShutdown()
{
	Unregister();
}

void FAgentCreatedObjectTracker::HandleObjectsReinstanced(
	const TMap<UObject*, UObject*>& OldToNewInstances)
{
	check(IsInGameThread());
	for (const TPair<UObject*, UObject*>& OldToNew : OldToNewInstances)
	{
		if (!OldToNew.Value)
		{
			continue;
		}
		const FWeakObjectPtr OldObject(OldToNew.Key);
		const FWeakObjectPtr NewObject(OldToNew.Value);

		// The reinstancer created the replacement, so it is in the tracked set,
		// but it stands in for an object that may predate the window. A
		// replacement for a tracked object takes over its creation sequence,
		// since that is when the object it stands in for came to exist.
		CreatedObjects.Remove(NewObject);
		uint64 OldCreationSequence = 0;
		if (CreatedObjects.RemoveAndCopyValue(OldObject, OldCreationSequence))
		{
			CreatedObjects.Add(NewObject, OldCreationSequence);
		}
	}
}

void FAgentCreatedObjectTracker::FlushTo(FAgentUndoRecordStore& Store)
{
	check(IsInGameThread());
	for (const TPair<FWeakObjectPtr, uint64>& CreatedObject : CreatedObjects)
	{
		UObject* Object = CreatedObject.Key.Get();
		if (!Object)
		{
			// Died during the window; there is nothing to roll back.
			continue;
		}
		if (!Object->HasAnyFlags(RF_Transactional))
		{
			continue;
		}
		if (Object->HasAnyFlags(AgentIgnoredObjectFlags))
		{
			continue;
		}
		Store.MarkCreated(Object, CreatedObject.Value);
	}
	CreatedObjects.Reset();
}

void FAgentCreatedObjectTracker::Unregister()
{
	if (bRegistered)
	{
		GUObjectArray.RemoveUObjectCreateListener(this);
		bRegistered = false;
	}
}

} // namespace UE::AIAssistant
