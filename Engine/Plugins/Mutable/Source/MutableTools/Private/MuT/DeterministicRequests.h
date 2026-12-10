// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Async/Mutex.h"
#include "Async/UniqueLock.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "CoreTypes.h"
#include "HAL/PlatformTLS.h"
#include "Misc/AssertionMacros.h"
#include "Misc/Optional.h"
#include "MuR/ManagedPointer.h"
#include "MuR/Mesh.h"
#include "Tasks/Task.h"

/**
 * Primitives that make "first one wins" decisions between parallel code generation tasks independent of thread timing:
 * - TDeterministicRequestRegistry orders the requests for each key, so the work of one key runs in request order.
 * - TDeterministicCache keeps the first value stored for a key and makes later writers adopt it.
 * - FUniqueMeshIds gives equal content the same mesh id and different content different ids.
 * Nothing here depends on completion order or on pointer values.
 */
namespace UE::Mutable::Private
{
	/**
	 * Orders the requests made for each key. Every request gets the work of the latest earlier request for the key as a
	 * prerequisite, so the work of one key runs in request order.
	 *
	 * Usage, on the requesting thread:
	 *   FTicket Ticket = Registry.Request(Key);
	 *   FTask Work = Launch(..., Prerequisites(Ticket.Previous, ...));   // Work may call PublishIfUnset and FindPublishedBefore.
	 *   Registry.SetWork(Ticket, Work);
	 *
	 * Previous only ever refers to work that has already been launched, so it never waits for a request that is still open.
	 * A request made while an earlier one of the same key is open (for example while generating that request's inputs) waits
	 * for the request before the open one, and is not ordered relative to it; later requests wait for both.
	 *
	 * Request indices follow the order of the Request() calls. FindPublishedBefore compares indices across keys, so they are
	 * deterministic only if all requests are made from one thread in a deterministic sequence, e.g. the compile thread and
	 * what it calls synchronously. Request() ensures that every request comes from the thread of the first.
	 * Thread-safe.
	 */
	template<typename KeyType, typename ValueType>
	class TDeterministicRequestRegistry
	{
	public:
		struct FTicket
		{
			KeyType Key;

			/** Position of this request among all requests made to the registry. */
			uint32 RequestIndex = 0;

			/** Work of the latest earlier request for the key whose work was set. Invalid if there is none. */
			UE::Tasks::FTask Previous;
		};

		FTicket Request(const KeyType& Key)
		{
			UE::TUniqueLock Lock(Mutex);

			const uint32 ThreadId = FPlatformTLS::GetCurrentThreadId();
			if (NextRequestIndex == 0)
			{
				RequestingThreadId = ThreadId;
			}
			else
			{
				ensureMsgf(ThreadId == RequestingThreadId,
					TEXT("Request %u made from thread %u, but earlier requests came from thread %u. Request order then depends on thread timing."),
					NextRequestIndex, ThreadId, RequestingThreadId);
			}

			FKeyState& State = Keys.FindOrAdd(Key);

			FTicket Ticket;
			Ticket.Key = Key;
			Ticket.RequestIndex = NextRequestIndex++;
			Ticket.Previous = State.LastWork;

			return Ticket;
		}

		/** Registers the work launched for Ticket. It should have Ticket.Previous as a prerequisite. */
		void SetWork(const FTicket& Ticket, const UE::Tasks::FTask& Work)
		{
			UE::TUniqueLock Lock(Mutex);

			FKeyState& State = Keys.FindChecked(Ticket.Key);
			if (State.LastWork.IsValid() && State.LastWork != Ticket.Previous)
			{
				// Another request of this key set its work after this one was requested, so Work does not wait for it. The
				// requests that follow wait for both.
				UE::Tasks::FTaskEvent Joined(TEXT("DeterministicRequestJoin"));
				Joined.AddPrerequisites(UE::Tasks::Prerequisites(State.LastWork, Work));
				Joined.Trigger();
				State.LastWork = Joined;
			}
			else
			{
				State.LastWork = Work;
			}
		}

		/**
		 * Stores the key's value unless one is already stored, so the first work to run publishes. That is deterministic
		 * when the work of the key runs in a fixed order: the chain through Previous gives request order, and a nested
		 * request runs before the open request that waits for it. Use it when other state that the first work to run fills
		 * must agree with the value. RequestIndex is the publishing ticket's. Returns whether Value was stored.
		 */
		bool PublishIfUnset(const KeyType& Key, uint32 RequestIndex, const ValueType& Value)
		{
			UE::TUniqueLock Lock(Mutex);

			FKeyState& State = Keys.FindOrAdd(Key);
			if (State.Value.IsSet())
			{
				return false;
			}

			State.Value.Emplace(Value);
			State.PublisherRequestIndex = RequestIndex;
			return true;
		}

		/**
		 * Value published for Key by a request made before RequestIndex, if any. The work of such a request either precedes
		 * this one in the chain, so it has always run, or belongs to an open outer request, so it never has. The answer does
		 * not depend on timing even when a nested request published first.
		 */
		TOptional<ValueType> FindPublishedBefore(const KeyType& Key, uint32 RequestIndex) const
		{
			UE::TUniqueLock Lock(Mutex);

			const FKeyState* State = Keys.Find(Key);
			if (!State || !State->Value.IsSet() || State->PublisherRequestIndex >= RequestIndex)
			{
				return TOptional<ValueType>();
			}

			return State->Value;
		}

	private:
		struct FKeyState
		{
			UE::Tasks::FTask LastWork;
			TOptional<ValueType> Value;
			uint32 PublisherRequestIndex = 0;
		};

		mutable UE::FMutex Mutex;
		TMap<KeyType, FKeyState> Keys;
		uint32 NextRequestIndex = 0;
		uint32 RequestingThreadId = 0;
	};


	/**
	 * Cache for results that several tasks may generate concurrently for the same key. The first value stored for a key
	 * is kept, and every later task adopts it instead of its own, so all users of a key share one instance whichever task
	 * finished first. The number of instances that reach the output then does not depend on timing, as long as generating
	 * a key is a pure function of the key. Thread-safe.
	 *
	 * Mirrors the TMap API, but returns values by copy: a reference into the map is not safe once the lock is released.
	 *
	 * Usage:
	 *   if (TOptional<FResult> Found = Cache.Find(Key)) { Result = *Found; return; }
	 *   ... generate Result ...
	 *   Result = Cache.FindOrAdd(Key, Result);   // May be another task's value; use it, not the generated one.
	 */
	template<typename KeyType, typename ValueType>
	class TDeterministicCache
	{
	public:
		/** Copy of the value stored for Key. Unset if there is none. */
		[[nodiscard]] TOptional<ValueType> Find(const KeyType& Key) const
		{
			UE::TUniqueLock Lock(Mutex);

			if (const ValueType* Found = Map.Find(Key))
			{
				return *Found;
			}

			return TOptional<ValueType>();
		}

		/** Copy of the value stored for Key. If Key has no value yet, Value is stored first. */
		[[nodiscard]] ValueType FindOrAdd(const KeyType& Key, const ValueType& Value)
		{
			UE::TUniqueLock Lock(Mutex);

			return Map.FindOrAdd(Key, Value);
		}

	private:
		mutable UE::FMutex Mutex;
		TMap<KeyType, ValueType> Map;
	};


	/**
	 * True if Mesh serialises to the same bytes as Other once both have the same MeshIDPrefix: the constant data they would
	 * produce is identical. Mesh is modified during the comparison and restored before returning.
	 */
	bool HasSameMeshData(FMesh& Mesh, const FMesh& Other);


	/**
	 * Ids that must be unique in a program: constant mesh MeshIDPrefix and skeletal mesh break MeshID.
	 *
	 * Requests with equal content share an id. Equality is checked on the content itself; the key only selects the candidates,
	 * so contents whose keys collide still get different ids. The first request for a content reserves the first free id from
	 * its PreferredId. An entry is only shared by requests with the same PreferredId, so its id does not depend on which of
	 * them arrived first.
	 *
	 * Ids are independent of arrival order as long as no content probes past its PreferredId. A content probes when its
	 * PreferredId is taken by a different content (same PreferredId, or one pushed there by an earlier probe), or is 0 or
	 * UINT32_MAX. It then takes the next free id: ids stay unique, but the ids of the contents involved depend on arrival order.
	 * Thread-safe.
	 */
	class FUniqueMeshIds
	{
	public:
		/**
		 * Id for constant mesh data. Mesh is the copy that becomes the constant: it is compared with the meshes of earlier
		 * entries through HasSameMeshData, and its MeshIDPrefix is set to the returned id. It must not be shared with other
		 * threads yet.
		 */
		uint32 FindOrReserve(uint64 ContentKey, uint32 PreferredId, const TManagedPtr<FMesh>& Mesh);

		/** Id for content given as bytes. */
		uint32 FindOrReserve(uint64 ContentKey, uint32 PreferredId, TConstArrayView<uint8> Content);

	private:
		struct FEntry
		{
			uint32 Id = 0;
			uint32 PreferredId = 0;

			/** Set for constant mesh entries. */
			TManagedPtr<const FMesh> Mesh;

			/** Set for byte content entries. */
			TArray<uint8> Content;
		};

		/** Reserves and returns the first id from Id on that is free, and is neither 0 nor UINT32_MAX. */
		uint32 ReserveLocked(uint32 Id);

		UE::FMutex Mutex;
		TSet<uint32> ReservedIds;
		TMap<uint64, TArray<FEntry>> EntriesPerKey;
	};
}
