// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "HAL/CriticalSection.h"
#include "KnowledgeBaseProvider.h"
#include "Templates/SharedPointer.h"
#include "Types/KnowledgeBaseEntry.h"
#include "Types/KnowledgeBaseInfo.h"
#include "UObject/NameTypes.h"

namespace UE::KnowledgeBase
{
	struct FMarkdownBlock;
	class FMarkdownDocument;

	/**
	 * A base backed by a directory of markdown files. The files are the source of truth: a write is a file
	 * operation followed by an invalidation, never a database operation.
	 *
	 * Concrete rather than abstract, because a markdown base is fully specified by its alias and root.
	 * Writes are serialised on a per-provider lock and resolve ids through the registry, so the provider must
	 * be the one registered under its alias to be written to. Reads through the registry take the registry
	 * lock instead, so a Build may observe a file mid-write and be invalidated again once the write lands.
	 *
	 * The files are hand-edited, so the index is checked against them on every query: a fingerprint of every
	 * file's path, size and modification time is taken at Build and compared before a cached index is served.
	 * The check is one recursive directory listing with no per-file calls, so it costs about what listing the
	 * folder costs. An edit that keeps a file's size and lands within the file system's timestamp resolution
	 * is missed.
	 */
	class FMarkdownKnowledgeBaseProvider : public IKnowledgeBaseProvider, public IWritableKnowledgeBaseProvider
	{
	public:
		KNOWLEDGEBASE_API FMarkdownKnowledgeBaseProvider(FName InAlias, FString InDescription, FString InRootDirectory);

		/**
		 * Returns the markdown base registered for InAlias, or registers one at Content/KnowledgeBases/InRelativePath
		 * and creates the directory and the marker file when they are missing. For a base code writes to:
		 * discovery runs once at startup and only sees markers that already exist, so a base a later-loading
		 * plugin needs would otherwise appear on the next launch.
		 *
		 * Serialised against other FindOrCreate calls, so two callers racing for one alias get the same provider.
		 *
		 * Returns nullptr and changes no file when InAlias belongs to a provider that is not a markdown one, when
		 * an existing marker at that path declares another alias, when the path lies inside or contains another
		 * registered markdown base (the outer base would index the inner one's files, and discovery would not
		 * find the inner marker after a restart), when InAlias is None or longer than the registry accepts, when
		 * InRelativePath fails IsValidRelativePath, or when the directory or the marker cannot be written. Keeps an existing marker
		 * file unchanged and takes its description. Sets InConsumers only on a base that has no consumers yet;
		 * they are a fact about the calling code and are never written into the marker.
		 */
		static KNOWLEDGEBASE_API TSharedPtr<FMarkdownKnowledgeBaseProvider> FindOrCreate(
			FName InAlias,
			const FString& InRelativePath,
			const FString& InDescription,
			TArray<FKnowledgeBaseConsumerInfo> InConsumers = TArray<FKnowledgeBaseConsumerInfo>());

		/** Downcasts a provider, or returns null when it is not a markdown one. GetKind is display text, not a type test. */
		static KNOWLEDGEBASE_API TSharedPtr<FMarkdownKnowledgeBaseProvider> TryCast(const TSharedPtr<IKnowledgeBaseProvider>& Provider);

		/**
		 * Returns true for one or two plain path segments under Content/KnowledgeBases, the depth discovery scans.
		 * Segments are letters, digits, spaces, dots, dashes and underscores only, may not start or end with a
		 * dot, and may not be a Windows device name such as "con" or "nul"; anything else, including a wildcard
		 * or a separator, is refused rather than normalised.
		 */
		static KNOWLEDGEBASE_API bool IsValidRelativePath(const FString& RelativePath);

		/**
		 * Returns true for slash-separated plain segments naming a file under the root without its extension,
		 * e.g. "ik-setup" or "limbs/ik-setup". Segments follow IsValidRelativePath's allowlist, so a wildcard or
		 * a character some platform forbids in a file name is refused, as is a FileId already ending in ".md".
		 */
		static KNOWLEDGEBASE_API bool IsValidFileId(const FString& FileId);

		/**
		 * Returns the alias of a registered markdown base whose root directory contains Directory or lies inside
		 * it, or None. Two bases over the same files would both index and both write them, and discovery stops
		 * at the first marker, so the inner one would be lost on restart.
		 */
		static KNOWLEDGEBASE_API FName FindOverlappingBase(const FString& Directory);

		static KNOWLEDGEBASE_API FName StaticProviderClassName();

		virtual FName GetAlias() const override
		{
			return Alias;
		}

		virtual FString GetDescription() const override
		{
			return Description;
		}

		KNOWLEDGEBASE_API virtual TArray<FKnowledgeBaseConsumerInfo> GetConsumers() const override;

		/**
		 * Declares who uses this base. Settable after registration because a markdown base is usually
		 * registered from its marker file by discovery, before the code that consumes it has loaded.
		 */
		KNOWLEDGEBASE_API void SetConsumers(TArray<FKnowledgeBaseConsumerInfo> InConsumers);

		KNOWLEDGEBASE_API virtual void Build(TArray<FKnowledgeBaseEntry>& OutEntries) override;
		KNOWLEDGEBASE_API virtual bool IsBuildStale() const override;

		virtual FString GetKind() const override
		{
			return TEXT("markdown");
		}

		virtual FName GetProviderClassName() const override
		{
			return StaticProviderClassName();
		}

		virtual IWritableKnowledgeBaseProvider* AsWritable() override
		{
			return this;
		}

		/** Stores the entry as a JSON block, in the file that already holds its id or else in the file GroupId names. */
		KNOWLEDGEBASE_API virtual bool WriteEntry(const FString& GroupId, const FKnowledgeBaseEntry& Entry, FString& OutError, FString& OutWrittenId) override;

		const FString& GetRootDirectory() const
		{
			return RootDirectory;
		}

		/**
		 * Creates or replaces a structured block, preserving the prose and any blocks it does not touch, then
		 * invalidates the base. A summary is required: it is what search ranks, and a block without one would
		 * take the file's on the next parse. The JSON must parse as an object, or the next parse would fold the
		 * block into the prose and the id handed back would name nothing.
		 *
		 * An id already in the base is replaced in the file that holds it, and FileId is then neither used nor
		 * validated; a new block goes into FileId, created if absent. With bRequireExistingId, as WriteEntry
		 * passes, an explicit id the base does not hold fails instead of becoming a new block, and the check runs
		 * under the write lock so an entry removed between a caller's lookup and the write cannot slip through
		 * as an append. A file created here takes its stem as its
		 * document id, suffixed when another file in the base already holds that id, so creating "arms/ik" next
		 * to "limbs/ik" never renames the existing file's entries. A block with no id gets one derived from
		 * its summary, suffixed until it is unique across the whole base. Ids and summaries are normalised to
		 * what the file format can carry (no double quotes, no newlines); OutWrittenId is the id as stored.
		 * Fails rather than guessing when the registry cannot answer which file holds an id, when the id is
		 * the target file's own prose id, when the id is one the index assigned to resolve a collision and
		 * no block in the file declares it, when a new block would land inside a fence the file never closes,
		 * or when the file declares an id another file also declares (the index serves it suffixed, and a write
		 * would pin block ids under the wrong prefix; the author has to make the id unique). A file with no
		 * authored id that lost a stem collision is written with the id the index serves it under, so its ids stay stable.
		 */
		KNOWLEDGEBASE_API bool WriteBlock(const FString& FileId, const FMarkdownBlock& Block, FString& OutError, FString* OutWrittenId = nullptr, bool bRequireExistingId = false);

		/** Creates or replaces a whole file, then invalidates the base. FileId must pass IsValidFileId. */
		KNOWLEDGEBASE_API bool WriteFile(const FString& FileId, const FMarkdownDocument& Document, FString& OutError);

	private:
		enum class EEntryLookup : uint8
		{
			Found,
			NotFound,

			/** The registry could not answer: this provider is not the one registered under its alias, or the base failed to build. */
			Failed,
		};

		/** Returns the absolute path for a file id, whether or not the file exists yet. */
		FString GetFilePath(const FString& FileId) const;

		struct FSourceFile
		{
			FString Path;
			int64 Size = 0;
			int64 ModificationTicks = 0;
		};

		/**
		 * Returns every markdown file under the root with its size and modification time, sorted by path, from a
		 * single directory walk: no per-file calls, since this runs on every query under the registry lock.
		 */
		TArray<FSourceFile> FindSourceFiles() const;

		/** Returns a hash over every source file's path, size and modification time. */
		static uint64 ComputeSourceFingerprint(const TArray<FSourceFile>& Files);

		/**
		 * Looks up which file holds EntryId through the registry. OutFileId is the file's id (its root-relative
		 * path without the extension), OutRelativePath the path as indexed, extension and case included, so a
		 * write lands in that exact file on a case-sensitive file system; bOutNamesFile is true when the id is
		 * a file's prose entry rather than a block.
		 */
		EEntryLookup FindFileIdOfEntry(const FString& EntryId, FString& OutFileId, FString& OutRelativePath, bool& bOutNamesFile, FString& OutError) const;

		/** Renders and saves the document at an absolute path, then invalidates the base. Callers hold WriteLock. */
		bool WriteDocumentToPath(const FString& FilePath, const FMarkdownDocument& Document, FString& OutError);

		/**
		 * Returns the id the index serves FileId's prose entry under, whatever Build settled on when the file
		 * collided, found by the entry's source rather than by guessing at a suffix. NotFound when the index
		 * holds no prose entry for the file; Failed when the registry could not answer.
		 */
		EEntryLookup FindIndexedDocumentId(const FString& FileId, FString& OutIndexedId, FString& OutError) const;

		/** WriteFile without taking WriteLock, for callers that already hold it. */
		bool WriteFileLocked(const FString& FileId, const FMarkdownDocument& Document, FString& OutError);

		FName Alias;
		FString Description;
		FString RootDirectory;

		/** What the files looked like when Build last ran; zero before the first build. */
		uint64 BuiltFingerprint = 0;

		/**
		 * When to retry a file Build could not read, as FPlatformTime::Seconds(); zero when every file was read.
		 * Bounded rather than immediate: an unreadable file would otherwise rebuild the base on every query.
		 */
		double UnreadableRetryTime = 0.0;
		static constexpr double UnreadableRetryIntervalSeconds = 30.0;

		mutable FCriticalSection ConsumersLock;
		TArray<FKnowledgeBaseConsumerInfo> Consumers;

		FCriticalSection WriteLock;
	};
}
