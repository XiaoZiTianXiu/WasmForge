// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasBlobHash.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Serialization/Archive.h"

namespace
{
	/**
	 * SHA-256, FIPS 180-4, because the engine does not have one that runs here.
	 *
	 * `FPlatformMisc::GetSHA256Signature` exists and is the obvious answer, and on Windows it is a stub:
	 * `FGenericPlatformMisc`'s implementation is `check(false); "No SHA256 Platform implementation"`, and
	 * no Windows override supplies it -- so calling it does not fail, it takes the editor down. (It is
	 * also worth knowing that a crash inside an automation run still reports as a PASS, which is how this
	 * was nearly missed.) The engine's only real SHA-256 is the one inside OpenSSL, reached through
	 * `AddEngineThirdPartyPrivateStaticDependencies`, itself platform-gated -- and this module is
	 * deliberately dependency-light so that the document model stays usable headless and on Linux. Ninety
	 * lines of a fully-specified algorithm is the smaller commitment than a gated third-party static lib
	 * in the one module that must build everywhere.
	 *
	 * Vendoring a hash is only safe with a real oracle, and there is one: UnrealCanvas.BlobHash.Contents asserts
	 * the NIST vectors for "abc" and the empty input, plus a multi-block input, against the same constants
	 * the web's `sha256Hex` is defined by. If this were wrong, that test says so rather than the product
	 * quietly filling <ConversionCacheMountRoot> with entries no other client can find.
	 */
	class FSha256
	{
	public:
		void Update(const uint8* Data, int64 Size)
		{
			Length += static_cast<uint64>(Size);

			// Top up a partial block first, so a caller streaming arbitrary chunk sizes gets the same
			// answer as one handing over the whole file at once.
			if (Used > 0)
			{
				const int64 Take = FMath::Min<int64>(Size, BlockSize - Used);
				FMemory::Memcpy(Block + Used, Data, Take);
				Used += static_cast<uint32>(Take);
				Data += Take;
				Size -= Take;

				if (Used < BlockSize)
				{
					return;
				}
				Compress(Block);
				Used = 0;
			}

			while (Size >= BlockSize)
			{
				Compress(Data);
				Data += BlockSize;
				Size -= BlockSize;
			}

			FMemory::Memcpy(Block, Data, Size);
			Used = static_cast<uint32>(Size);
		}

		void Final(uint8 (&OutDigest)[32])
		{
			// The padding is part of the definition, not a convenience: a 0x80 terminator, zeroes, and the
			// message length in BITS as a big-endian 64. Getting the length units wrong is the classic way
			// to produce a hash that is stable, plausible, and not SHA-256.
			const uint64 Bits = Length * 8;

			Block[Used++] = 0x80;
			if (Used > BlockSize - 8)
			{
				FMemory::Memzero(Block + Used, BlockSize - Used);
				Compress(Block);
				Used = 0;
			}
			FMemory::Memzero(Block + Used, BlockSize - 8 - Used);
			for (int32 Index = 0; Index < 8; ++Index)
			{
				Block[BlockSize - 1 - Index] = static_cast<uint8>(Bits >> (8 * Index));
			}
			Compress(Block);

			for (int32 Index = 0; Index < 8; ++Index)
			{
				OutDigest[Index * 4 + 0] = static_cast<uint8>(State[Index] >> 24);
				OutDigest[Index * 4 + 1] = static_cast<uint8>(State[Index] >> 16);
				OutDigest[Index * 4 + 2] = static_cast<uint8>(State[Index] >> 8);
				OutDigest[Index * 4 + 3] = static_cast<uint8>(State[Index]);
			}
		}

	private:
		static constexpr int64 BlockSize = 64;

		static constexpr uint32 RotR(const uint32 Value, const uint32 Bits)
		{
			return (Value >> Bits) | (Value << (32 - Bits));
		}

		void Compress(const uint8* Chunk)
		{
			static constexpr uint32 K[64] = {
				0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
				0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
				0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
				0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
				0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
				0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
				0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
				0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2 };

			uint32 W[64];
			for (int32 Index = 0; Index < 16; ++Index)
			{
				// Big-endian, which is the byte order the standard is written in and has nothing to do with
				// this machine's -- so it is spelled out rather than memcpy'd.
				W[Index] = (static_cast<uint32>(Chunk[Index * 4 + 0]) << 24)
					| (static_cast<uint32>(Chunk[Index * 4 + 1]) << 16)
					| (static_cast<uint32>(Chunk[Index * 4 + 2]) << 8)
					| static_cast<uint32>(Chunk[Index * 4 + 3]);
			}
			for (int32 Index = 16; Index < 64; ++Index)
			{
				const uint32 S0 = RotR(W[Index - 15], 7) ^ RotR(W[Index - 15], 18) ^ (W[Index - 15] >> 3);
				const uint32 S1 = RotR(W[Index - 2], 17) ^ RotR(W[Index - 2], 19) ^ (W[Index - 2] >> 10);
				W[Index] = W[Index - 16] + S0 + W[Index - 7] + S1;
			}

			uint32 A = State[0], B = State[1], C = State[2], D = State[3];
			uint32 E = State[4], F = State[5], G = State[6], H = State[7];

			for (int32 Index = 0; Index < 64; ++Index)
			{
				const uint32 Sigma1 = RotR(E, 6) ^ RotR(E, 11) ^ RotR(E, 25);
				const uint32 Choice = (E & F) ^ (~E & G);
				const uint32 T1 = H + Sigma1 + Choice + K[Index] + W[Index];
				const uint32 Sigma0 = RotR(A, 2) ^ RotR(A, 13) ^ RotR(A, 22);
				const uint32 Majority = (A & B) ^ (A & C) ^ (B & C);
				const uint32 T2 = Sigma0 + Majority;

				H = G; G = F; F = E; E = D + T1;
				D = C; C = B; B = A; A = T1 + T2;
			}

			State[0] += A; State[1] += B; State[2] += C; State[3] += D;
			State[4] += E; State[5] += F; State[6] += G; State[7] += H;
		}

		uint32 State[8] = {
			0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
		uint64 Length = 0;
		uint32 Used = 0;
		uint8 Block[BlockSize] = {};
	};
}

namespace UnrealCanvasBlobHash
{
	bool IsContentHash(const FString& Candidate)
	{
		if (Candidate.Len() != 64)
		{
			return false;
		}

		for (const TCHAR C : Candidate)
		{
			const bool bHexDigit = (C >= TEXT('0') && C <= TEXT('9')) || (C >= TEXT('a') && C <= TEXT('f'));
			if (!bHexDigit)
			{
				// Lowercase only, matching the web's `/^[0-9a-f]{64}$/`. Accepting uppercase would be a
				// kindness that costs a duplicated cache entry, since the hash goes straight into a
				// package path and `AB…` and `ab…` are two different folders.
				return false;
			}
		}

		return true;
	}

	FString FromBlobPath(const FString& FilePath)
	{
		TArray<FString> Segments;
		// Both separators, because these paths arrive from three places that spell them differently: the
		// document (written by a browser, forward slashes), the cache's meta.json (same), and UE's own
		// path handling (backslashes on Windows).
		FilePath.ParseIntoArray(Segments, TEXT("/"), true);
		for (int32 Index = Segments.Num() - 1; Index >= 0; --Index)
		{
			TArray<FString> SubSegments;
			Segments[Index].ParseIntoArray(SubSegments, TEXT("\\"), true);
			if (SubSegments.Num() > 1)
			{
				Segments.RemoveAt(Index);
				Segments.Insert(SubSegments, Index);
			}
		}

		if (Segments.Num() < 2)
		{
			return FString();
		}

		const FString& Candidate = Segments[Segments.Num() - 2];
		return IsContentHash(Candidate) ? Candidate : FString();
	}

	FString FromMetadata(const TSharedPtr<FJsonObject>& VersionMetadata)
	{
		if (!VersionMetadata.IsValid())
		{
			return FString();
		}

		const TSharedPtr<FJsonObject>* Table = nullptr;
		if (!VersionMetadata->TryGetObjectField(TEXT("_contentHashes"), Table) || !Table || !Table->IsValid())
		{
			return FString();
		}

		FString Found;
		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : (*Table)->Values)
		{
			FString Value;
			if (!Pair.Value.IsValid() || !Pair.Value->TryGetString(Value) || !IsContentHash(Value))
			{
				// Skipped rather than refused, matching the web's filter: a malformed entry beside a good
				// one says nothing about the good one.
				continue;
			}

			if (Found.IsEmpty())
			{
				Found = MoveTemp(Value);
			}
			else if (Found != Value)
			{
				// Two distinct artifacts, no per-file key. See the header: refusing beats guessing.
				return FString();
			}
		}

		return Found;
	}

	FString FromFileContents(const FString& FilePath)
	{
		if (FilePath.IsEmpty())
		{
			return FString();
		}

		/**
		 * The web's `MAX_HASH_BYTES`, kept for RULE parity rather than for memory.
		 *
		 * The digest below is streamed, so this side could hash any size without trouble -- but the web
		 * does not, and above the cap it writes no hash and falls back to a path-based cache key. Hashing
		 * what the web declines to hash would therefore not be a bonus: the two clients would address the
		 * same artifact two different ways and convert it twice, which is precisely the outcome this whole
		 * file exists to prevent. Diverging generously is still diverging.
		 *
		 * `FileSize` answers -1 for a path that does not exist -- the common case here, since
		 * `FromOutputValue` runs over values that may name a file on a machine this one cannot see -- and
		 * that is the same "no" as the cap, needing no separate branch.
		 */
		static constexpr int64 MaxHashBytes = 512ll * 1024ll * 1024ll;

		const int64 Size = IFileManager::Get().FileSize(*FilePath);
		if (Size < 0 || Size > MaxHashBytes)
		{
			return FString();
		}

		const TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*FilePath, FILEREAD_Silent));
		if (!Reader)
		{
			return FString();
		}

		// Streamed in chunks rather than read whole: a half-gigabyte mesh is under the cap and would
		// otherwise be a half-gigabyte allocation on a path that runs when a generation completes.
		FSha256 Digest;
		TArray<uint8> Buffer;
		Buffer.SetNumUninitialized(1024 * 1024);

		int64 Remaining = Size;
		while (Remaining > 0)
		{
			const int64 Chunk = FMath::Min<int64>(Remaining, Buffer.Num());
			Reader->Serialize(Buffer.GetData(), Chunk);
			if (Reader->IsError())
			{
				return FString();
			}
			Digest.Update(Buffer.GetData(), Chunk);
			Remaining -= Chunk;
		}

		uint8 Bytes[32];
		Digest.Final(Bytes);

		FString Hash;
		Hash.Reserve(64);
		for (const uint8 Byte : Bytes)
		{
			// Lowercase `%02x`, which is what `IsContentHash` -- and the cache's package paths -- require.
			Hash.Appendf(TEXT("%02x"), Byte);
		}

		// Round-tripped through the same predicate every other source answers to, so a caller never has to
		// ask which source produced the value it is holding.
		return IsContentHash(Hash) ? Hash : FString();
	}

	FString DeriveArtifactHash(const FString& FilePath, const FString& MetadataHash)
	{
		const FString FromPath = FromBlobPath(FilePath);
		if (!FromPath.IsEmpty())
		{
			return FromPath;
		}

		return IsContentHash(MetadataHash) ? MetadataHash : FString();
	}
}
