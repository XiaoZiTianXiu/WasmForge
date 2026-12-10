// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Memory/SharedBuffer.h"
#include "Data/ChunkData.h"
#include "Common/Crypto.h"
#include "BuildPatchHash.h"
#include "Tests/TestHelpers.h"
#include "Tests/Fake/FileSystem.fake.h"

#if WITH_DEV_AUTOMATION_TESTS

// GoogleTest-style "fatal" variants: record the failure (just like TEST_*) and then return from the enclosing test function
// so the remainder of the test is skipped. Use when continuing past the check is unsafe (null pointer, uninitialised buffer, etc.).
#define ASSERT_TRUE(expression) \
	do { if (!TEST_TRUE(expression)) { return; } } while (0)

#define ASSERT_NOT_NULL(expression) \
	do { if (!TEST_NOT_NULL(expression)) { return; } } while (0)

BEGIN_DEFINE_SPEC(FChunkDataSerializationSpec, "BuildPatchServices.Unit", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
	// Dependencies
	TUniquePtr<BuildPatchServices::FFakeFileSystem> FakeFileSystem;
	TUniquePtr<BuildPatchServices::ICrypto> RealCrypto;

	// Serializers: RawSerializer (no encryption), EncryptedSerializer (with encryption key for writing).
	// Compression is controlled by SaveChunk vs SaveChunkUncompressed, not by the serializer.
	TUniquePtr<BuildPatchServices::IChunkDataSerialization> RawSerializer;
	TUniquePtr<BuildPatchServices::IChunkDataSerialization> EncryptedSerializer;

	// Read-side serializer (has decrypt keys but no write encryption ID)
	TUniquePtr<BuildPatchServices::IChunkDataSerialization> ReadSerializer;

	// Encryption setup
	FGuid EncryptionSecretId;
	TArray<uint8> EncryptionKey;

	// Test data
	static constexpr uint32 TestDataSize = 128 * 1024; // 128 KiB, large enough to compress
	TArray<uint8> OriginalData;
	FGuid TestChunkGuid;

	// Helper to create a chunk with known data and save it to memory
	BuildPatchServices::IChunkDataAccess* CreateTestChunk()
	{
		using namespace BuildPatchServices;
		IChunkDataAccess* Chunk = FChunkDataAccessFactory::Create(TestDataSize);
		uint8* Data;
		FChunkHeader* Header;
		Chunk->GetDataLock(&Data, &Header);
		Header->Guid = TestChunkGuid;
		Header->DataSizeUncompressed = TestDataSize;
		Header->HashType = EChunkHashFlags::RollingPoly64 | EChunkHashFlags::Sha1;
		FMemory::Memcpy(Data, OriginalData.GetData(), TestDataSize);
		Header->RollingHash = FRollingHash::GetHashForDataSet(Data, TestDataSize);
		FSHA1::HashBuffer(Data, TestDataSize, Header->SHAHash.Hash);
		Chunk->ReleaseDataLock();
		return Chunk;
	}

	// Helper to save a chunk with compression (for compressed/encrypted tests)
	TArray<uint8> SaveChunk(BuildPatchServices::IChunkDataSerialization* Serializer)
	{
		using namespace BuildPatchServices;
		TUniquePtr<IChunkDataAccess> Chunk(CreateTestChunk());
		TArray<uint8> Memory;
		const EChunkSaveResult SaveResult = Serializer->SaveToMemory(Memory, Chunk.Get());
		verify(SaveResult == EChunkSaveResult::Success);
		return Memory;
	}

	// Helper to save a chunk WITHOUT compression (for raw/uncompressed tests)
	TArray<uint8> SaveChunkUncompressed(BuildPatchServices::IChunkDataSerialization* Serializer)
	{
		using namespace BuildPatchServices;
		TUniquePtr<IChunkDataAccess> Chunk(CreateTestChunk());
		TArray<uint8> Memory;
		FMemoryWriter Writer(Memory);
		const EChunkSaveResult SaveResult = Serializer->SaveToArchiveUncompressed(Writer, Chunk.Get());
		verify(SaveResult == EChunkSaveResult::Success);
		return Memory;
	}

	// Context for ValidateAndRead + DecompressAndDecryptValidatedRead round-trip
	struct FValidateReadContext
	{
		FUniqueBuffer DestBuffer;
		FMutableMemoryView DestView;
		BuildPatchServices::FChunkHeader Header;
		FUniqueBuffer CompressedBuffer;

		explicit FValidateReadContext(uint32 DestSize)
			: DestBuffer(FUniqueBuffer::Alloc(DestSize))
			, DestView(DestBuffer.GetView())
		{
			// Sentinel-fill so a missed/no-op copy into the destination is detectable.
			FMemory::Memset(DestBuffer.GetData(), 0xCD, DestSize);
		}
	};

	// Helper to verify destination buffer matches original data
	bool VerifyData(const uint8* Buffer, uint32 Size) const
	{
		if (Size > (uint32)OriginalData.Num())
		{
			return false;
		}
		return FMemory::Memcmp(Buffer, OriginalData.GetData(), Size) == 0;
	}

	bool VerifyData(FMemoryView Buffer) const
	{
		return VerifyData((const uint8*)Buffer.GetData(), (uint32)Buffer.GetSize());
	}
END_DEFINE_SPEC(FChunkDataSerializationSpec)

void FChunkDataSerializationSpec::Define()
{
	using namespace BuildPatchServices;

	// One-time data setup
	FRollingHashConst::Init();

	TestChunkGuid = FGuid::NewGuid();

	// Fill with compressible but deterministic pattern (repeating sequence)
	OriginalData.SetNumUninitialized(TestDataSize);
	for (uint32 i = 0; i < TestDataSize; ++i)
	{
		OriginalData[i] = (uint8)(i % 251); // prime modulus for variety, still compressible
	}

	// Encryption key
	EncryptionSecretId = FGuid::NewGuid();
	EncryptionKey.SetNumZeroed(AES256_GCM_KeySizeInBytes);
	FMemory::Memset(EncryptionKey.GetData(), 0xAA, AES256_GCM_KeySizeInBytes);

	BeforeEach([this]()
	{
		FakeFileSystem.Reset(new FFakeFileSystem());
		RealCrypto.Reset(FCryptoFactory::Create());

		// Non-encrypted serializer. Compression controlled by SaveChunk vs SaveChunkUncompressed.
		FChunkDataSerializationConfig RawConfig;
		RawConfig.FeatureLevel = EFeatureLevel::StoresUninstallActions;
		RawSerializer.Reset(FChunkDataSerializationFactory::Create(FakeFileSystem.Get(), RealCrypto.Get(), RawConfig));

		// Encrypted serializer (writes with encryption). Compression controlled by save helper.
		FChunkDataSerializationConfig EncryptedConfig;
		EncryptedConfig.FeatureLevel = EFeatureLevel::ChunkEncryptionSupport;
		EncryptedConfig.EncryptionSecrets.Add(EncryptionSecretId, EncryptionKey);
		EncryptedConfig.WriteEncryptionSecretId = EncryptionSecretId;
		EncryptedSerializer.Reset(FChunkDataSerializationFactory::Create(FakeFileSystem.Get(), RealCrypto.Get(), EncryptedConfig));

		// Read-side serializer: has the decrypt key but doesn't write encrypted
		FChunkDataSerializationConfig ReadConfig;
		ReadConfig.FeatureLevel = EFeatureLevel::ChunkEncryptionSupport;
		ReadConfig.EncryptionSecrets.Add(EncryptionSecretId, EncryptionKey);
		// Note: WriteEncryptionSecretId intentionally not set
		ReadSerializer.Reset(FChunkDataSerializationFactory::Create(FakeFileSystem.Get(), RealCrypto.Get(), ReadConfig));
	});

	// ===========================================================================================
	// Priority 1: ValidateAndRead + DecompressAndDecryptValidatedRead
	// ===========================================================================================
	Describe("ValidateAndRead + DecompressAndDecryptValidatedRead", [this]()
	{
		Describe("with raw uncompressed chunk", [this]()
		{
			It("should read directly into destination buffer and verify hash", [this]()
			{
				const TArray<uint8> SavedChunk = SaveChunkUncompressed(RawSerializer.Get());
				TEST_TRUE(SavedChunk.Num() > 0);

				FMemoryReader Reader(SavedChunk);
				FValidateReadContext Ctx(TestDataSize);

				const bool bValidateResult = RawSerializer->ValidateAndRead(Reader, Ctx.DestView, Ctx.Header, Ctx.CompressedBuffer);
				ASSERT_TRUE(bValidateResult);
				TEST_TRUE(Ctx.Header.Guid.IsValid());
				TEST_EQUAL(Ctx.Header.Guid, TestChunkGuid);
				// Raw data should have been read directly into destination, no compressed buffer
				TEST_EQUAL(Ctx.CompressedBuffer.GetSize(), (uint64)0);

				const bool bDecompressResult = RawSerializer->DecompressAndDecryptValidatedRead(Ctx.Header, Ctx.DestView, Ctx.CompressedBuffer);
				TEST_TRUE(bDecompressResult);
				TEST_TRUE(VerifyData(Ctx.DestView));
			});
		});

		Describe("with compressed chunk", [this]()
		{
			It("should read into compressed buffer and decompress successfully", [this]()
			{
				const TArray<uint8> SavedChunk = SaveChunk(RawSerializer.Get());
				FMemoryReader Reader(SavedChunk);
				FValidateReadContext Ctx(TestDataSize);

				const bool bValidateResult = RawSerializer->ValidateAndRead(Reader, Ctx.DestView, Ctx.Header, Ctx.CompressedBuffer);
				ASSERT_TRUE(bValidateResult);
				TEST_TRUE(Ctx.Header.Guid.IsValid());
				TEST_TRUE(EnumHasAnyFlags(Ctx.Header.StoredAs, EChunkStorageFlags::Compressed));
				TEST_TRUE(Ctx.CompressedBuffer.GetSize() > 0);

				const bool bDecompressResult = RawSerializer->DecompressAndDecryptValidatedRead(Ctx.Header, Ctx.DestView, Ctx.CompressedBuffer);
				TEST_TRUE(bDecompressResult);
				TEST_TRUE(VerifyData(Ctx.DestView));
			});
		});

		Describe("with encrypted chunk", [this]()
		{
			It("should decrypt and verify hash", [this]()
			{
				const TArray<uint8> SavedChunk = SaveChunkUncompressed(EncryptedSerializer.Get());
				FMemoryReader Reader(SavedChunk);
				FValidateReadContext Ctx(TestDataSize);

				const bool bValidateResult = ReadSerializer->ValidateAndRead(Reader, Ctx.DestView, Ctx.Header, Ctx.CompressedBuffer);
				ASSERT_TRUE(bValidateResult);
				TEST_TRUE(EnumHasAllFlags(Ctx.Header.StoredAs, EChunkStorageFlags::Encrypted));

				const bool bDecompressResult = ReadSerializer->DecompressAndDecryptValidatedRead(Ctx.Header, Ctx.DestView, Ctx.CompressedBuffer);
				TEST_TRUE(bDecompressResult);
				TEST_TRUE(VerifyData(Ctx.DestView));
			});
		});

		Describe("with compressed + encrypted chunk", [this]()
		{
			It("should decrypt then decompress successfully", [this]()
			{
				const TArray<uint8> SavedChunk = SaveChunk(EncryptedSerializer.Get());
				FMemoryReader Reader(SavedChunk);
				FValidateReadContext Ctx(TestDataSize);

				const bool bValidateResult = ReadSerializer->ValidateAndRead(Reader, Ctx.DestView, Ctx.Header, Ctx.CompressedBuffer);
				ASSERT_TRUE(bValidateResult);

				const bool bDecompressResult = ReadSerializer->DecompressAndDecryptValidatedRead(Ctx.Header, Ctx.DestView, Ctx.CompressedBuffer);
				TEST_TRUE(bDecompressResult);
				TEST_TRUE(VerifyData(Ctx.DestView));
			});
		});

		Describe("with sub-chunk (undersized) destination buffer", [this]()
		{
			// Production issues reads smaller than DataSizeUncompressed when a chunkinfo describes
			// only a sub-window of the chunk. The destination must end up containing the first
			// SubChunkSize bytes of the original chunk data. See DISTRO-13495 / FORT-1095729.
			const uint32 SubChunkSize = TestDataSize / 2;

			It("raw uncompressed: should populate destination with the first SubChunkSize bytes", [this, SubChunkSize]()
			{
				const TArray<uint8> SavedChunk = SaveChunkUncompressed(RawSerializer.Get());
				FMemoryReader Reader(SavedChunk);
				FValidateReadContext Ctx(SubChunkSize);

				const bool bValidateResult = RawSerializer->ValidateAndRead(Reader, Ctx.DestView, Ctx.Header, Ctx.CompressedBuffer);
				ASSERT_TRUE(bValidateResult);
				// Raw + sub-chunk routes the full chunk through CompressedBuffer.
				TEST_EQUAL(Ctx.Header.StoredAs, EChunkStorageFlags::RawData);
				TEST_EQUAL(Ctx.CompressedBuffer.GetSize(), (uint64)TestDataSize);

				const bool bDecompressResult = RawSerializer->DecompressAndDecryptValidatedRead(Ctx.Header, Ctx.DestView, Ctx.CompressedBuffer);
				TEST_TRUE(bDecompressResult);
				TEST_TRUE(VerifyData(Ctx.DestView));
			});

			It("compressed: should populate destination with the first SubChunkSize bytes", [this, SubChunkSize]()
			{
				const TArray<uint8> SavedChunk = SaveChunk(RawSerializer.Get());
				FMemoryReader Reader(SavedChunk);
				FValidateReadContext Ctx(SubChunkSize);

				const bool bValidateResult = RawSerializer->ValidateAndRead(Reader, Ctx.DestView, Ctx.Header, Ctx.CompressedBuffer);
				ASSERT_TRUE(bValidateResult);
				TEST_TRUE(EnumHasAnyFlags(Ctx.Header.StoredAs, EChunkStorageFlags::Compressed));

				const bool bDecompressResult = RawSerializer->DecompressAndDecryptValidatedRead(Ctx.Header, Ctx.DestView, Ctx.CompressedBuffer);
				TEST_TRUE(bDecompressResult);
				TEST_TRUE(VerifyData(Ctx.DestView));
			});

			It("encrypted only: should populate destination with the first SubChunkSize bytes", [this, SubChunkSize]()
			{
				const TArray<uint8> SavedChunk = SaveChunkUncompressed(EncryptedSerializer.Get());
				FMemoryReader Reader(SavedChunk);
				FValidateReadContext Ctx(SubChunkSize);

				const bool bValidateResult = ReadSerializer->ValidateAndRead(Reader, Ctx.DestView, Ctx.Header, Ctx.CompressedBuffer);
				ASSERT_TRUE(bValidateResult);
				TEST_TRUE(EnumHasAllFlags(Ctx.Header.StoredAs, EChunkStorageFlags::Encrypted));
				TEST_FALSE(EnumHasAnyFlags(Ctx.Header.StoredAs, EChunkStorageFlags::Compressed));

				const bool bDecompressResult = ReadSerializer->DecompressAndDecryptValidatedRead(Ctx.Header, Ctx.DestView, Ctx.CompressedBuffer);
				TEST_TRUE(bDecompressResult);
				TEST_TRUE(VerifyData(Ctx.DestView));
			});

			It("compressed + encrypted: should populate destination with the first SubChunkSize bytes", [this, SubChunkSize]()
			{
				const TArray<uint8> SavedChunk = SaveChunk(EncryptedSerializer.Get());
				FMemoryReader Reader(SavedChunk);
				FValidateReadContext Ctx(SubChunkSize);

				const bool bValidateResult = ReadSerializer->ValidateAndRead(Reader, Ctx.DestView, Ctx.Header, Ctx.CompressedBuffer);
				ASSERT_TRUE(bValidateResult);
				TEST_TRUE(EnumHasAllFlags(Ctx.Header.StoredAs, EChunkStorageFlags::Compressed | EChunkStorageFlags::Encrypted));

				const bool bDecompressResult = ReadSerializer->DecompressAndDecryptValidatedRead(Ctx.Header, Ctx.DestView, Ctx.CompressedBuffer);
				TEST_TRUE(bDecompressResult);
				TEST_TRUE(VerifyData(Ctx.DestView));
			});
		});

		Describe("with corrupt data", [this]()
		{
			It("should fail hash check on tampered data", [this]()
			{
				TArray<uint8> SavedChunk = SaveChunkUncompressed(RawSerializer.Get());

				// Tamper with the data portion (after the header)
				if (SavedChunk.Num() > 100)
				{
					SavedChunk[SavedChunk.Num() - 1] ^= 0xFF;
				}

				FMemoryReader Reader(SavedChunk);
				FValidateReadContext Ctx(TestDataSize);

				const bool bValidateResult = RawSerializer->ValidateAndRead(Reader, Ctx.DestView, Ctx.Header, Ctx.CompressedBuffer);
				TEST_TRUE(bValidateResult); // ValidateAndRead succeeds (it just reads)

				const bool bDecompressResult = RawSerializer->DecompressAndDecryptValidatedRead(Ctx.Header, Ctx.DestView, Ctx.CompressedBuffer);
				TEST_FALSE(bDecompressResult); // Hash verification should fail
			});
		});

		Describe("with missing encryption key", [this]()
		{
			It("should fail decryption gracefully", [this]()
			{
				const TArray<uint8> SavedChunk = SaveChunkUncompressed(EncryptedSerializer.Get());

				// Create a reader serializer WITHOUT the encryption key
				FChunkDataSerializationConfig NoKeyConfig;
				NoKeyConfig.FeatureLevel = EFeatureLevel::ChunkEncryptionSupport;
				TUniquePtr<IChunkDataSerialization> NoKeySerializer(
					FChunkDataSerializationFactory::Create(FakeFileSystem.Get(), RealCrypto.Get(), NoKeyConfig));

				FMemoryReader Reader(SavedChunk);
				FValidateReadContext Ctx(TestDataSize);

				const bool bValidateResult = NoKeySerializer->ValidateAndRead(Reader, Ctx.DestView, Ctx.Header, Ctx.CompressedBuffer);
				TEST_TRUE(bValidateResult); // Read succeeds, data is just encrypted bytes

				const bool bDecompressResult = NoKeySerializer->DecompressAndDecryptValidatedRead(Ctx.Header, Ctx.DestView, Ctx.CompressedBuffer);
				TEST_FALSE(bDecompressResult); // Decryption should fail - no key
			});
		});

		Describe("with truncated archive", [this]()
		{
			It("should return false from ValidateAndRead", [this]()
			{
				TArray<uint8> SavedChunk = SaveChunkUncompressed(RawSerializer.Get());
				SavedChunk.SetNum(10); // Truncate to less than minimum header

				FMemoryReader Reader(SavedChunk);
				FValidateReadContext Ctx(TestDataSize);

				const bool bValidateResult = RawSerializer->ValidateAndRead(Reader, Ctx.DestView, Ctx.Header, Ctx.CompressedBuffer);
				TEST_FALSE(bValidateResult);
			});
		});
	});

	// ===========================================================================================
	// Priority 2: Wrapper methods
	// ===========================================================================================
	Describe("LoadFromMemory", [this]()
	{
		It("should load raw chunk and return valid IChunkDataAccess", [this]()
		{
			const TArray<uint8> SavedChunk = SaveChunkUncompressed(RawSerializer.Get());

			EChunkLoadResult LoadResult;
			TUniquePtr<IChunkDataAccess> Loaded(RawSerializer->LoadFromMemory(SavedChunk, LoadResult));
			TEST_EQUAL(LoadResult, EChunkLoadResult::Success);
			ASSERT_NOT_NULL(Loaded.Get());

			const uint8* Data;
			const FChunkHeader* Header;
			Loaded->GetDataLock(&Data, &Header);
			TEST_EQUAL(Header->Guid, TestChunkGuid);
			TEST_TRUE(VerifyData(Data, Header->DataSizeUncompressed));
			Loaded->ReleaseDataLock();
		});

		It("should load compressed chunk successfully", [this]()
		{
			const TArray<uint8> SavedChunk = SaveChunk(RawSerializer.Get());

			EChunkLoadResult LoadResult;
			TUniquePtr<IChunkDataAccess> Loaded(RawSerializer->LoadFromMemory(SavedChunk, LoadResult));
			TEST_EQUAL(LoadResult, EChunkLoadResult::Success);
			ASSERT_NOT_NULL(Loaded.Get());

			const uint8* Data;
			const FChunkHeader* Header;
			Loaded->GetDataLock(&Data, &Header);
			TEST_EQUAL(Header->Guid, TestChunkGuid);
			TEST_TRUE(VerifyData(Data, Header->DataSizeUncompressed));
			Loaded->ReleaseDataLock();
		});

		It("should report HashCheckFailed on corrupt data", [this]()
		{
			TArray<uint8> SavedChunk = SaveChunkUncompressed(RawSerializer.Get());

			// Corrupt the data section
			if (SavedChunk.Num() > 100)
			{
				SavedChunk[SavedChunk.Num() - 1] ^= 0xFF;
			}

			EChunkLoadResult LoadResult;
			TUniquePtr<IChunkDataAccess> Loaded(RawSerializer->LoadFromMemory(SavedChunk, LoadResult));
			TEST_EQUAL(LoadResult, EChunkLoadResult::HashCheckFailed);
			TEST_NULL(Loaded.Get());
		});

		It("should return MissingSecretKey with encrypted data when key is unavailable", [this]()
		{
			// Save a compressed+encrypted chunk (typical production scenario).
			const TArray<uint8> SavedChunk = SaveChunk(EncryptedSerializer.Get());

			// Create a serializer WITHOUT the encryption key
			FChunkDataSerializationConfig NoKeyConfig;
			NoKeyConfig.FeatureLevel = EFeatureLevel::ChunkEncryptionSupport;
			TUniquePtr<IChunkDataSerialization> NoKeySerializer(
				FChunkDataSerializationFactory::Create(FakeFileSystem.Get(), RealCrypto.Get(), NoKeyConfig));

			EChunkLoadResult LoadResult;
			TUniquePtr<IChunkDataAccess> Loaded(NoKeySerializer->LoadFromMemory(SavedChunk, LoadResult));
			TEST_EQUAL(LoadResult, EChunkLoadResult::MissingSecretKey);
			ASSERT_NOT_NULL(Loaded.Get());

			// The returned data should preserve the encrypted chunk for later decryption.
			const uint8* Data;
			const FChunkHeader* Header;
			Loaded->GetDataLock(&Data, &Header);
			TEST_EQUAL(Header->Guid, TestChunkGuid);
			TEST_TRUE(EnumHasAllFlags(Header->StoredAs, EChunkStorageFlags::Encrypted));
			TEST_TRUE(Header->DataSizeCompressed > 0u);
			Loaded->ReleaseDataLock();
		});
	});

	Describe("LoadFromArchive", [this]()
	{
		It("should load from a reading archive", [this]()
		{
			const TArray<uint8> SavedChunk = SaveChunkUncompressed(RawSerializer.Get());
			FMemoryReader Reader(SavedChunk);

			EChunkLoadResult LoadResult;
			TUniquePtr<IChunkDataAccess> Loaded(RawSerializer->LoadFromArchive(Reader, LoadResult));
			TEST_EQUAL(LoadResult, EChunkLoadResult::Success);
			ASSERT_NOT_NULL(Loaded.Get());

			const uint8* Data;
			const FChunkHeader* Header;
			Loaded->GetDataLock(&Data, &Header);
			TEST_EQUAL(Header->Guid, TestChunkGuid);
			TEST_TRUE(VerifyData(Data, Header->DataSizeUncompressed));
			Loaded->ReleaseDataLock();
		});

		It("should return BadArchive for a saving archive", [this]()
		{
			TArray<uint8> WriteDummy;
			FMemoryWriter Writer(WriteDummy);

			EChunkLoadResult LoadResult;
			TUniquePtr<IChunkDataAccess> Loaded(RawSerializer->LoadFromArchive(Writer, LoadResult));
			TEST_EQUAL(LoadResult, EChunkLoadResult::BadArchive);
			TEST_NULL(Loaded.Get());
		});
	});

	Describe("LoadFromFile", [this]()
	{
		It("should load chunk via FileSystem and return valid data", [this]()
		{
			TArray<uint8> SavedChunk = SaveChunkUncompressed(RawSerializer.Get());

			// Write the chunk through the fake file system so the path gets normalized consistently
			const FString TestFilename = TEXT("/TestChunkFile.chunk");
			{
				TUniquePtr<FArchive> FileWriter = FakeFileSystem->CreateFileWriter(*TestFilename);
				FileWriter->Serialize(SavedChunk.GetData(), SavedChunk.Num());
				FileWriter->Close();
			}

			EChunkLoadResult LoadResult;
			TUniquePtr<IChunkDataAccess> Loaded(RawSerializer->LoadFromFile(TestFilename, LoadResult));
			TEST_EQUAL(LoadResult, EChunkLoadResult::Success);
			ASSERT_NOT_NULL(Loaded.Get());

			const uint8* Data;
			const FChunkHeader* Header;
			Loaded->GetDataLock(&Data, &Header);
			TEST_EQUAL(Header->Guid, TestChunkGuid);
			TEST_TRUE(VerifyData(Data, Header->DataSizeUncompressed));
			Loaded->ReleaseDataLock();
		});

		It("should return OpenFileFail for missing file", [this]()
		{
			// Don't add any file to DiskData - FFakeFileSystem will return nullptr
			EChunkLoadResult LoadResult;
			TUniquePtr<IChunkDataAccess> Loaded(RawSerializer->LoadFromFile(TEXT("/NonExistent.chunk"), LoadResult));
			TEST_EQUAL(LoadResult, EChunkLoadResult::OpenFileFail);
			TEST_NULL(Loaded.Get());
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
