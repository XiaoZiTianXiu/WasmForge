// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/DeterministicRequests.h"

#include "HAL/UnrealMemory.h"
#include "MuR/Serialisation.h"

namespace UE::Mutable::Private
{
	namespace
	{
		void SerialiseMesh(const FMesh& Mesh, FOutputMemoryStream& Stream)
		{
			FOutputArchive Archive(&Stream);
			FMesh::Serialise(&Mesh, Archive);
		}
	}


	bool HasSameMeshData(FMesh& Mesh, const FMesh& Other)
	{
		if (Mesh.GetVertexCount() != Other.GetVertexCount() || Mesh.GetIndexCount() != Other.GetIndexCount())
		{
			return false;
		}

		const uint32 MeshIDPrefix = Mesh.MeshIDPrefix;
		Mesh.MeshIDPrefix = Other.MeshIDPrefix;
		FOutputMemoryStream MeshStream;
		SerialiseMesh(Mesh, MeshStream);
		Mesh.MeshIDPrefix = MeshIDPrefix;

		FOutputMemoryStream OtherStream;
		SerialiseMesh(Other, OtherStream);

		return MeshStream.GetBufferSize() == OtherStream.GetBufferSize()
			&& FMemory::Memcmp(MeshStream.GetBuffer(), OtherStream.GetBuffer(), MeshStream.GetBufferSize()) == 0;
	}


	uint32 FUniqueMeshIds::FindOrReserve(uint64 ContentKey, uint32 PreferredId, const TManagedPtr<FMesh>& Mesh)
	{
		check(Mesh);

		UE::TUniqueLock Lock(Mutex);

		TArray<FEntry>& Entries = EntriesPerKey.FindOrAdd(ContentKey);
		for (const FEntry& Entry : Entries)
		{
			// The full comparison only runs on a key match: identical data from another source, or a hash collision.
			if (Entry.Mesh && Entry.PreferredId == PreferredId && HasSameMeshData(*Mesh, *Entry.Mesh))
			{
				Mesh->MeshIDPrefix = Entry.Id;
				return Entry.Id;
			}
		}

		const uint32 Id = ReserveLocked(PreferredId);
		Mesh->MeshIDPrefix = Id;

		FEntry& NewEntry = Entries.AddDefaulted_GetRef();
		NewEntry.Id = Id;
		NewEntry.PreferredId = PreferredId;
		NewEntry.Mesh = Mesh;
		return Id;
	}


	uint32 FUniqueMeshIds::FindOrReserve(uint64 ContentKey, uint32 PreferredId, TConstArrayView<uint8> Content)
	{
		UE::TUniqueLock Lock(Mutex);

		TArray<FEntry>& Entries = EntriesPerKey.FindOrAdd(ContentKey);
		for (const FEntry& Entry : Entries)
		{
			if (!Entry.Mesh && Entry.PreferredId == PreferredId && Entry.Content.Num() == Content.Num()
				&& FMemory::Memcmp(Entry.Content.GetData(), Content.GetData(), Content.Num()) == 0)
			{
				return Entry.Id;
			}
		}

		const uint32 Id = ReserveLocked(PreferredId);

		FEntry& NewEntry = Entries.AddDefaulted_GetRef();
		NewEntry.Id = Id;
		NewEntry.PreferredId = PreferredId;
		NewEntry.Content = Content;
		return Id;
	}


	uint32 FUniqueMeshIds::ReserveLocked(uint32 Id)
	{
		while (true)
		{
			bool bAlreadyPresent = false;
			ReservedIds.FindOrAdd(Id, &bAlreadyPresent);

			const bool bValid = !bAlreadyPresent && Id != 0 && Id != UINT32_MAX;
			if (bValid)
			{
				break;
			}

			++Id;
		}

		return Id;
	}
}
