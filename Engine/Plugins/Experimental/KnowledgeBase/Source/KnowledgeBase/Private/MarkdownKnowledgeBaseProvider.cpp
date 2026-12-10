// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MarkdownKnowledgeBaseProvider.h"

#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/StringView.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Hash/CityHash.h"
#include "Internationalization/LocKeyFuncs.h"
#include "KnowledgeBaseLog.h"
#include "KnowledgeBaseMarkdownDocument.h"
#include "KnowledgeBaseMarkdownParser.h"
#include "KnowledgeBaseMarker.h"
#include "KnowledgeBaseRegistry.h"
#include "KnowledgeBaseText.h"
#include "Misc/Char.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Misc/StringBuilder.h"
#include "Templates/UniquePtr.h"
#include "Types/KnowledgeBaseQuery.h"

namespace UE::KnowledgeBase
{

namespace Private
{
	/** Returns true when Stem, the segment up to its first dot, is a name Windows reserves for a device whatever the extension. */
	bool IsReservedDeviceName(const FString& Segment)
	{
		// Win32 ignores spaces before the extension, so "con .v2" is still the console.
		int32 DotIndex = INDEX_NONE;
		const FString Stem = (Segment.FindChar(TEXT('.'), DotIndex) ? Segment.Left(DotIndex) : Segment).TrimEnd();

		static constexpr FStringView Reserved[] =
		{
			TEXTVIEW("con"), TEXTVIEW("prn"), TEXTVIEW("aux"), TEXTVIEW("nul"),
		};
		for (const FStringView& Name : Reserved)
		{
			if (Name.Equals(Stem, ESearchCase::IgnoreCase))
			{
				return true;
			}
		}

		// COM0-9 and LPT0-9, including the superscript digits Win32 also accepts. ASCII digits are tested by
		// range rather than FChar::IsDigit, which goes through the C runtime.
		if (Stem.Len() != 4 || !(Stem.StartsWith(TEXT("com"), ESearchCase::IgnoreCase) || Stem.StartsWith(TEXT("lpt"), ESearchCase::IgnoreCase)))
		{
			return false;
		}

		const TCHAR Digit = Stem[3];
		return (Digit >= TEXT('0') && Digit <= TEXT('9')) || Digit == 0x00B9 || Digit == 0x00B2 || Digit == 0x00B3;
	}

	/**
	 * Returns true when every "/"-separated segment is non-empty, unpadded, made of allowed characters only,
	 * neither starts nor ends with a dot, and is not a Windows device name. Win32 strips a trailing dot, so
	 * "Rigging." and "Rigging" would be one directory under two root strings, and the overlap check compares
	 * strings.
	 */
	bool AreValidPathSegments(const FString& Path, int32 MaxSegments)
	{
		if (Path.IsEmpty() || Path.Contains(TEXT("\\")) || Path.Contains(TEXT(":")))
		{
			return false;
		}

		TArray<FString> Segments;
		Path.ParseIntoArray(Segments, TEXT("/"), false);
		if (Segments.IsEmpty() || (MaxSegments > 0 && Segments.Num() > MaxSegments))
		{
			return false;
		}

		for (const FString& Segment : Segments)
		{
			if (Segment.IsEmpty() || Segment != Segment.TrimStartAndEnd())
			{
				return false;
			}

			// An allowlist, because the path is also a wildcard pattern to FindFiles and a file name to every
			// platform: letters, digits, space, dot, dash and underscore are the characters a hand-authored file
			// name is made of, and none of them is a wildcard, a separator or forbidden anywhere.
			if (Segment.StartsWith(TEXT(".")) || Segment.EndsWith(TEXT(".")) || IsReservedDeviceName(Segment))
			{
				return false;
			}

			for (const TCHAR Char : Segment)
			{
				// The shared word rule rather than IsAlnum, so a hand-authored "Uebersicht.md" is writable on every platform.
				const bool bAllowed = Text::IsWordCharacter(Char) || Char == TEXT(' ') || Char == TEXT('.') || Char == TEXT('-') || Char == TEXT('_');
				if (!bAllowed)
				{
					return false;
				}
			}
		}

		return true;
	}
}

FMarkdownKnowledgeBaseProvider::FMarkdownKnowledgeBaseProvider(FName InAlias, FString InDescription, FString InRootDirectory)
	: Alias(InAlias)
	, Description(MoveTemp(InDescription))
	, RootDirectory(MoveTemp(InRootDirectory))
{
	FPaths::NormalizeDirectoryName(RootDirectory);
}

FName FMarkdownKnowledgeBaseProvider::FindOverlappingBase(const FString& Directory)
{
	// Full paths, because the project content dir may be relative while a plugin's is absolute.
	const FString FullDirectory = FPaths::ConvertRelativePathToFull(Directory) / TEXT("");

	FKnowledgeBaseRegistry& Registry = FKnowledgeBaseRegistry::Get();
	for (const FKnowledgeBaseInfo& Info : Registry.GetRegisteredBases())
	{
		const TSharedPtr<FMarkdownKnowledgeBaseProvider> Other = TryCast(Registry.FindProvider(Info.Alias));
		if (!Other.IsValid())
		{
			continue;
		}

		const FString OtherRoot = FPaths::ConvertRelativePathToFull(Other->GetRootDirectory()) / TEXT("");
		if (FullDirectory.StartsWith(OtherRoot, ESearchCase::IgnoreCase) || OtherRoot.StartsWith(FullDirectory, ESearchCase::IgnoreCase))
		{
			return Info.Alias;
		}
	}

	return NAME_None;
}

FName FMarkdownKnowledgeBaseProvider::StaticProviderClassName()
{
	static const FName ClassName("FMarkdownKnowledgeBaseProvider");
	return ClassName;
}

TSharedPtr<FMarkdownKnowledgeBaseProvider> FMarkdownKnowledgeBaseProvider::TryCast(const TSharedPtr<IKnowledgeBaseProvider>& Provider)
{
	if (Provider.IsValid() && Provider->GetProviderClassName() == StaticProviderClassName())
	{
		return StaticCastSharedPtr<FMarkdownKnowledgeBaseProvider>(Provider);
	}

	return nullptr;
}

bool FMarkdownKnowledgeBaseProvider::IsValidRelativePath(const FString& RelativePath)
{
	return Private::AreValidPathSegments(RelativePath, 2);
}

bool FMarkdownKnowledgeBaseProvider::IsValidFileId(const FString& FileId)
{
	return Private::AreValidPathSegments(FileId, 0) && !FileId.EndsWith(TEXT(".md"), ESearchCase::IgnoreCase);
}

TArray<FKnowledgeBaseConsumerInfo> FMarkdownKnowledgeBaseProvider::GetConsumers() const
{
	FScopeLock Lock(&ConsumersLock);
	return Consumers;
}

void FMarkdownKnowledgeBaseProvider::SetConsumers(TArray<FKnowledgeBaseConsumerInfo> InConsumers)
{
	FScopeLock Lock(&ConsumersLock);
	Consumers = MoveTemp(InConsumers);
}

TSharedPtr<FMarkdownKnowledgeBaseProvider> FMarkdownKnowledgeBaseProvider::FindOrCreate(
	const FName InAlias,
	const FString& InRelativePath,
	const FString& InDescription,
	TArray<FKnowledgeBaseConsumerInfo> InConsumers)
{
	if (InAlias.IsNone() || InAlias.GetStringLength() > FKnowledgeBaseRegistry::MaxAliasLength)
	{
		return nullptr;
	}

	if (!IsValidRelativePath(InRelativePath))
	{
		UE_LOGF(LogKnowledgeBase, Warning,
			"'%ls' is not a valid path for knowledge base '%ls'; one or two plain segments under Content/KnowledgeBases are expected.",
			*InRelativePath, *InAlias.ToString());
		return nullptr;
	}

	FKnowledgeBaseRegistry& Registry = FKnowledgeBaseRegistry::Get();

	// One lock across lookup, overlap check, marker and registration: two callers racing for one alias would
	// otherwise both register, and the loser would hold a provider that can no longer resolve ids.
	static FCriticalSection FindOrCreateLock;
	FScopeLock Lock(&FindOrCreateLock);

	// Already registered by discovery or an earlier call; the marker on disk stays authoritative. Consumers
	// are the exception, since discovery cannot know them.
	if (TSharedPtr<IKnowledgeBaseProvider> Existing = Registry.FindProvider(InAlias))
	{
		TSharedPtr<FMarkdownKnowledgeBaseProvider> ExistingMarkdown = TryCast(Existing);
		if (!ExistingMarkdown.IsValid())
		{
			UE_LOGF(LogKnowledgeBase, Warning,
				"Alias '%ls' is registered by a provider that is not a markdown base; nothing is created for it.",
				*InAlias.ToString());
			return nullptr;
		}

		if (!InConsumers.IsEmpty() && ExistingMarkdown->GetConsumers().IsEmpty())
		{
			ExistingMarkdown->SetConsumers(MoveTemp(InConsumers));
		}

		return ExistingMarkdown;
	}

	FString Directory = FPaths::ProjectContentDir() / Marker::RootDirectoryName / InRelativePath;
	FPaths::NormalizeDirectoryName(Directory);
	const FString MarkerPath = Directory / Marker::FileName;

	const FName Overlapping = FindOverlappingBase(Directory);
	if (!Overlapping.IsNone())
	{
		UE_LOGF(LogKnowledgeBase, Warning,
			"'%ls' overlaps the directory of base '%ls'; a base cannot nest inside another.",
			*Directory, *Overlapping.ToString());
		return nullptr;
	}

	FString Description = InDescription;
	if (IFileManager::Get().FileExists(*MarkerPath))
	{
		// An existing marker is the author's: never overwritten, and its alias says who the directory belongs to.
		Marker::FMarker ExistingMarker;
		if (!Marker::ReadMarker(MarkerPath, ExistingMarker))
		{
			return nullptr;
		}

		if (FName(*ExistingMarker.Alias, FNAME_Find) != InAlias)
		{
			UE_LOGF(LogKnowledgeBase, Warning,
				"Marker '%ls' declares alias '%ls', not '%ls'; the directory already belongs to another base.",
				*MarkerPath, *ExistingMarker.Alias, *InAlias.ToString());
			return nullptr;
		}

		if (!ExistingMarker.Description.IsEmpty())
		{
			Description = MoveTemp(ExistingMarker.Description);
		}
		if (!ExistingMarker.Consumers.IsEmpty())
		{
			InConsumers = MoveTemp(ExistingMarker.Consumers);
		}
	}
	else
	{
		if (!IFileManager::Get().DirectoryExists(*Directory)
			&& !IFileManager::Get().MakeDirectory(*Directory, /* Tree */ true))
		{
			UE_LOGF(LogKnowledgeBase, Warning,
				"Could not create the knowledge base directory '%ls'; nothing will be registered for '%ls'.",
				*Directory, *InAlias.ToString());
			return nullptr;
		}

		if (!Marker::WriteMarker(MarkerPath, InAlias.ToString(), InDescription))
		{
			UE_LOGF(LogKnowledgeBase, Warning,
				"Could not write the knowledge base marker '%ls'; nothing will be registered for '%ls'.",
				*MarkerPath, *InAlias.ToString());
			return nullptr;
		}
	}

	TSharedRef<FMarkdownKnowledgeBaseProvider> Provider = MakeShared<FMarkdownKnowledgeBaseProvider>(InAlias, MoveTemp(Description), Directory);
	Provider->SetConsumers(MoveTemp(InConsumers));
	if (!Registry.RegisterProvider(Provider))
	{
		return nullptr;
	}

	UE_LOGF(LogKnowledgeBase, Verbose, "Registered writable base '%ls' at '%ls'.", *InAlias.ToString(), *Directory);
	return Provider;
}

FString FMarkdownKnowledgeBaseProvider::GetFilePath(const FString& FileId) const
{
	return FPaths::Combine(RootDirectory, FileId + TEXT(".md"));
}

TArray<FMarkdownKnowledgeBaseProvider::FSourceFile> FMarkdownKnowledgeBaseProvider::FindSourceFiles() const
{
	// An empty or missing directory is a valid base; the first write creates the first file. One walk that
	// hands back size and time per entry, rather than a listing followed by two calls per file.
	TArray<FSourceFile> Files;
	IFileManager::Get().IterateDirectoryStatRecursively(*RootDirectory, [&Files](const TCHAR* Path, const FFileStatData& Stat)
	{
		if (!Stat.bIsDirectory && FStringView(Path).EndsWith(TEXTVIEW(".md"), ESearchCase::IgnoreCase))
		{
			FSourceFile& File = Files.AddDefaulted_GetRef();
			File.Path = Path;
			File.Size = Stat.FileSize;
			File.ModificationTicks = Stat.ModificationTime.GetTicks();
		}
		return true;
	});

	// Sorted, because a duplicate id goes to whichever file is seen first, and an id an agent kept from an
	// earlier session must still name the same file.
	// Byte order, not FString's case-insensitive one: on a case-sensitive file system "Notes.md" and "notes.md"
	// are two files, and an unstable sort that saw them as equal would let the duplicate-id winner flip
	// between sessions.
	Files.Sort([](const FSourceFile& A, const FSourceFile& B)
	{
		return A.Path.Compare(B.Path, ESearchCase::CaseSensitive) < 0;
	});
	return Files;
}

uint64 FMarkdownKnowledgeBaseProvider::ComputeSourceFingerprint(const TArray<FSourceFile>& Files)
{
	TStringBuilder<1024> Builder;
	for (const FSourceFile& File : Files)
	{
		Builder.Append(File.Path);
		Builder.Appendf(TEXT("|%lld|%lld\n"), File.Size, File.ModificationTicks);
	}

	// Never zero for a built base, so the first build after construction is never mistaken for a fresh one.
	return CityHash64(reinterpret_cast<const char*>(Builder.GetData()), Builder.Len() * sizeof(TCHAR)) | 1;
}

bool FMarkdownKnowledgeBaseProvider::IsBuildStale() const
{
	if (UnreadableRetryTime > 0.0 && FPlatformTime::Seconds() >= UnreadableRetryTime)
	{
		return true;
	}
	return BuiltFingerprint != ComputeSourceFingerprint(FindSourceFiles());
}

void FMarkdownKnowledgeBaseProvider::Build(TArray<FKnowledgeBaseEntry>& OutEntries)
{
	const TArray<FSourceFile> Files = FindSourceFiles();

	// Taken before the files are read, so an edit landing mid-build looks stale on the next query rather
	// than being missed.
	BuiltFingerprint = ComputeSourceFingerprint(Files);

	TArray<FString> FilePaths;
	FilePaths.Reserve(Files.Num());
	for (const FSourceFile& File : Files)
	{
		FilePaths.Add(File.Path);
	}

	// Every file is parsed before any id is settled: a duplicate's "-N" suffix must never take an id a later
	// file really declares, so the declared set has to be complete first.
	struct FParsedFile
	{
		FString Path;
		FString Source;
		TUniquePtr<FMarkdownDocument> Document;
	};

	TArray<FParsedFile> Parsed;
	Parsed.Reserve(FilePaths.Num());
	TSet<FString, FLocKeySetFuncs> DeclaredIds;
	bool bAnyUnreadable = false;

	// Case-sensitive, as the index is: a default TMap would suffix "Setup" after "setup" into an id nobody declared.
	TMap<FString, FString, FDefaultSetAllocator, FLocKeyMapFuncs<FString>> BlockIdToPath;

	for (const FString& FilePath : FilePaths)
	{
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *FilePath))
		{
			UE_LOGF(LogKnowledgeBase, Warning, "Failed to read '%ls'; skipping it and retrying in %.0f seconds.", *FilePath, UnreadableRetryIntervalSeconds);
			bAnyUnreadable = true;
			continue;
		}

		FParsedFile& File = Parsed.AddDefaulted_GetRef();
		File.Path = FilePath;

		// Root-relative rather than absolute, so a Source names a FileId the caller can pass back and no
		// machine path reaches tool output.
		File.Source = FilePath;
		if (!FPaths::MakePathRelativeTo(File.Source, *(RootDirectory / TEXT(""))))
		{
			File.Source = FilePath;
		}

		File.Document = MakeUnique<FMarkdownDocument>(Text, FPaths::GetBaseFilename(FilePath), FilePath);
		if (File.Document->HasExplicitId())
		{
			DeclaredIds.Add(File.Document->GetId());
		}

		// Block ids too: the index keeps one id space. A document colliding with a block yields here, where its
		// generated block ids follow it, rather than in the index, where whichever inserts second is suffixed
		// silently and in file order.
		for (const FMarkdownBlock& Block : File.Document->GetBlocks())
		{
			DeclaredIds.Add(Block.Id);
			BlockIdToPath.FindOrAdd(Block.Id, FilePath);
		}
	}

	// The fingerprint already covers an unreadable file, so without a timed retry it would stay out of the index
	// until it changed on disk.
	UnreadableRetryTime = bAnyUnreadable ? FPlatformTime::Seconds() + UnreadableRetryIntervalSeconds : 0.0;

	TMap<FString, FString, FDefaultSetAllocator, FLocKeyMapFuncs<FString>> IdToPath;

	for (FParsedFile& File : Parsed)
	{
		FMarkdownDocument& Document = *File.Document;

		// Suffix the loser rather than let one file silently shadow the other, skipping any id another file
		// declares as its own. A stem-derived id yields to a declared one even when it comes first.
		const FString* ExistingPath = IdToPath.Find(Document.GetId());
		if (ExistingPath == nullptr)
		{
			ExistingPath = BlockIdToPath.Find(Document.GetId());
		}
		const bool bYieldsToDeclared = !Document.HasExplicitId() && DeclaredIds.Contains(Document.GetId());
		if (ExistingPath != nullptr || bYieldsToDeclared)
		{
			// A candidate is taken by a document, by any declared id, or by what the rename would do to this file's
			// generated block ids: they follow the new prefix, and "shared-2#rule" may be an id another file declares.
			const FString CollidingId = Document.GetId();
			FString Resolved = CollidingId;
			int32 Suffix = 2;
			while (true)
			{
				bool bTaken = IdToPath.Contains(Resolved) || DeclaredIds.Contains(Resolved);
				if (!bTaken)
				{
					Document.SetId(Resolved);
					const TArray<FMarkdownBlock>& Blocks = Document.GetBlocks();
					for (int32 BlockIndex = 0; BlockIndex < Blocks.Num() && !bTaken; ++BlockIndex)
					{
						bTaken = Document.IsBlockIdGenerated(BlockIndex) && DeclaredIds.Contains(Blocks[BlockIndex].Id);
					}
				}
				if (!bTaken)
				{
					break;
				}
				Resolved = FString::Printf(TEXT("%s-%d"), *CollidingId, Suffix++);
			}

			UE_LOGF(LogKnowledgeBase, Warning,
				"Duplicate id '%ls' in '%ls' and '%ls'; the latter is stored as '%ls'.",
				*CollidingId, ExistingPath != nullptr ? **ExistingPath : TEXT("another file's frontmatter"), *File.Path, *Resolved);
		}

		IdToPath.Add(Document.GetId(), File.Path);
		Markdown::DocumentToEntries(Document, File.Source, OutEntries);
	}
}

FMarkdownKnowledgeBaseProvider::EEntryLookup FMarkdownKnowledgeBaseProvider::FindFileIdOfEntry(const FString& EntryId, FString& OutFileId, FString& OutRelativePath, bool& bOutNamesFile, FString& OutError) const
{
	FKnowledgeBaseRegistry& Registry = FKnowledgeBaseRegistry::Get();

	// The registry answers for whatever is registered under the alias; if that is not this provider, its
	// answer is about another base and a write placed by it would duplicate or clobber ids here.
	if (Registry.FindProvider(Alias).Get() != this)
	{
		OutError = FString::Printf(TEXT("Base '%s' is not registered with this provider, so ids cannot be resolved; register it before writing."), *Alias.ToString());
		return EEntryLookup::Failed;
	}

	FKnowledgeBaseQuery Query;
	Query.Base = Alias;
	Query.Id = EntryId;
	Query.Limit = 1;

	const FKnowledgeBaseQueryResult Result = Registry.Query(Query);
	if (!Result.IsValid())
	{
		OutError = Result.Error;
		return EEntryLookup::Failed;
	}

	if (Result.Entries.IsEmpty())
	{
		return EEntryLookup::NotFound;
	}

	const FKnowledgeBaseEntry& Entry = Result.Entries[0].Entry;
	bOutNamesFile = Entry.Parent.IsEmpty();
	OutRelativePath = Entry.Source;
	OutFileId = Entry.Source.EndsWith(TEXT(".md"), ESearchCase::IgnoreCase) ? Entry.Source.LeftChop(3) : Entry.Source;
	return EEntryLookup::Found;
}

FMarkdownKnowledgeBaseProvider::EEntryLookup FMarkdownKnowledgeBaseProvider::FindIndexedDocumentId(const FString& FileId, FString& OutIndexedId, FString& OutError) const
{
	FKnowledgeBaseRegistry& Registry = FKnowledgeBaseRegistry::Get();
	if (Registry.FindProvider(Alias).Get() != this)
	{
		OutError = FString::Printf(TEXT("Base '%s' is not registered with this provider, so ids cannot be resolved; register it before writing."), *Alias.ToString());
		return EEntryLookup::Failed;
	}

	FKnowledgeBaseQuery Query;
	Query.Base = Alias;
	Query.Limit = 0;

	const FKnowledgeBaseQueryResult Result = Registry.Query(Query);
	if (!Result.IsValid())
	{
		OutError = Result.Error;
		return EEntryLookup::Failed;
	}

	// By source, not by guessing which suffix Build chose: the two would have to agree on every collision rule.
	// Byte for byte, as Build tells files apart: on a case-sensitive file system "Limbs/ik" and "limbs/ik" are
	// two files with two ids, and matching them would pin one file's id into the other.
	const FString NormalizedFileId = FileId.Replace(TEXT("\\"), TEXT("/"));
	for (const FKnowledgeBaseResultEntry& Hit : Result.Entries)
	{
		const FKnowledgeBaseEntry& Entry = Hit.Entry;
		if (!Entry.Parent.IsEmpty())
		{
			continue;
		}

		const FString OwningFileId = Entry.Source.EndsWith(TEXT(".md"), ESearchCase::IgnoreCase) ? Entry.Source.LeftChop(3) : Entry.Source;
		if (OwningFileId.Replace(TEXT("\\"), TEXT("/")).Equals(NormalizedFileId, ESearchCase::CaseSensitive))
		{
			OutIndexedId = Entry.Id;
			return EEntryLookup::Found;
		}
	}

	return EEntryLookup::NotFound;
}

bool FMarkdownKnowledgeBaseProvider::WriteBlock(const FString& FileId, const FMarkdownBlock& Block, FString& OutError, FString* OutWrittenId, bool bRequireExistingId)
{
	// Summary and tags are normalised up front, so what is handed back is what the file will carry. The id is
	// looked up exactly as given first: a hand-authored id may hold double quotes or padding the writer could
	// never produce, and normalising it before the lookup would miss it and append a second block.
	FMarkdownBlock Written = Block;
	Written.Summary = Markdown::NormalizeAttributeValue(Written.Summary).TrimStartAndEnd();
	Written.Json = Markdown::StripParentFromJson(Written.Json);

	if (Written.Summary.IsEmpty())
	{
		OutError = TEXT("A block must carry a summary: it is what search ranks, and the next parse would substitute the file's.");
		return false;
	}

	if (!Markdown::IsJsonObject(Written.Json))
	{
		OutError = TEXT("A block's JSON must be an object; anything else would be folded into the prose on the next parse.");
		return false;
	}

	TArray<FString> Tags;
	for (const FString& Tag : Written.Tags)
	{
		// Brackets and a wrapping quote pair are what the tag list parser strips, so a tag carrying them would
		// read back changed; they go before the write, as a comma does.
		FString Normalized = Markdown::NormalizeAttributeValue(Tag)
			.Replace(TEXT(","), TEXT(" ")).Replace(TEXT("["), TEXT(" ")).Replace(TEXT("]"), TEXT(" ")).TrimStartAndEnd();
		while (Normalized.Len() >= 2 && Normalized[0] == TEXT('\'') && Normalized[Normalized.Len() - 1] == TEXT('\''))
		{
			Normalized.MidInline(1, Normalized.Len() - 2);
			Normalized.TrimStartAndEndInline();
		}
		if (!Normalized.IsEmpty())
		{
			Markdown::AddTagUnique(Tags, Normalized);
		}
	}
	Written.Tags = MoveTemp(Tags);

	FScopeLock Lock(&WriteLock);

	const auto ProseIdError = [](const FString& Id)
	{
		return FString::Printf(
			TEXT("'%s' is the id of a file's prose entry, not of a block. Pass it as the file id and leave the entry id empty to add a block to that file."),
			*Id);
	};

	FString TargetFileId = FileId;

	// The indexed path, extension and case included, when the id already lives in a file: on a case-sensitive
	// file system "Notes.MD" and the "Notes.md" a file id would resolve to are different files.
	FString TargetRelativePath;
	bool bReplacingExisting = false;
	if (!Written.Id.IsEmpty())
	{
		FString OwningFileId;
		bool bNamesFile = false;
		switch (FindFileIdOfEntry(Written.Id, OwningFileId, TargetRelativePath, bNamesFile, OutError))
		{
		case EEntryLookup::Failed:
			return false;

		case EEntryLookup::Found:
			if (bNamesFile)
			{
				OutError = ProseIdError(Written.Id);
				return false;
			}

			// An id lives in exactly one file; writing it anywhere else would duplicate it.
			TargetFileId = MoveTemp(OwningFileId);
			bReplacingExisting = true;
			break;

		case EEntryLookup::NotFound:
		{
			if (bRequireExistingId)
			{
				OutError = FString::Printf(TEXT("'%s' is not an entry in base '%s', so there is nothing to replace; pass an empty id to add a new entry."), *Written.Id, *Alias.ToString());
				return false;
			}

			// A new explicit id: normalised now, so the id handed back is the id the file will carry. If the
			// normalised form already exists, the caller asked for a new block under an id that is taken.
			const FString Normalized = Markdown::NormalizeAttributeValue(Written.Id).TrimStartAndEnd();
			if (!Normalized.Equals(Written.Id, ESearchCase::CaseSensitive) && !Normalized.IsEmpty())
			{
				FString TakenFileId;
				FString TakenRelativePath;
				bool bTakenNamesFile = false;
				switch (FindFileIdOfEntry(Normalized, TakenFileId, TakenRelativePath, bTakenNamesFile, OutError))
				{
				case EEntryLookup::Failed:
					return false;

				case EEntryLookup::Found:
					OutError = FString::Printf(
						TEXT("'%s' normalises to '%s', which already exists in '%s'. Pass that id to replace it, or choose another."),
						*Written.Id, *Normalized, *TakenRelativePath);
					return false;

				case EEntryLookup::NotFound:
					break;
				}
			}
			Written.Id = Normalized;
			break;
		}
		}
	}

	// Only a new file's id is validated: a replace writes to the indexed path, whatever the hand-authored file
	// is called, and FileId is documented as ignored then.
	if (!bReplacingExisting && !IsValidFileId(TargetFileId))
	{
		OutError = FString::Printf(TEXT("'%s' is not a valid file id. Pass slash-separated plain segments without an extension."), *TargetFileId);
		return false;
	}

	// Re-read the file rather than reconstruct it from the index, so untouched prose and blocks survive. A file
	// that exists but cannot be read must not be replaced by the one block we were about to add.
	const FString FilePath = bReplacingExisting ? FPaths::Combine(RootDirectory, TargetRelativePath) : GetFilePath(TargetFileId);

	// Decided once and shared with the id derivation below: a file appearing between two tests would be taken
	// for an existing file that was never read and be overwritten with the one block being added. An exact
	// test rather than a listing: a listing is a case-insensitive pattern, and an indexed name may hold '*' or '?'.
	const bool bFileExists = IFileManager::Get().FileExists(*FilePath);
	FString Text;
	if (bFileExists && !FFileHelper::LoadFileToString(Text, *FilePath))
	{
		OutError = FString::Printf(TEXT("Failed to read '%s'; nothing was written."), *FilePath);
		return false;
	}
	// The default id must be what Build will derive from the file on disk: the real filename's case when the
	// file exists, and the whole leaf otherwise, since GetBaseFilename would cut "notes.v2" to "notes".
	FString DefaultId = FPaths::GetCleanFilename(TargetFileId);
	// For an existing file, the id the index knows it by is spelled as the path is on disk, directories
	// included, so the lookup below must use that spelling rather than the caller's.
	FString IndexedFileId = TargetFileId;
	if (bFileExists)
	{
		const FString OnDiskPath = IFileManager::Get().GetFilenameOnDisk(*FilePath);
		DefaultId = FPaths::GetBaseFilename(OnDiskPath);

		FString OnDiskRelative = OnDiskPath;
		if (FPaths::MakePathRelativeTo(OnDiskRelative, *(RootDirectory / TEXT(""))))
		{
			OnDiskRelative.RemoveFromEnd(TEXT(".md"), ESearchCase::IgnoreCase);
			IndexedFileId = OnDiskRelative;
		}
	}
	else
	{
		// A new file gets its stem pinned into its frontmatter as its id. "arms/ik" and "limbs/ik" are a normal
		// layout, so the stem may already be another file's id; the build would then suffix whichever sorts
		// later, which can be the file nobody touched. Suffix the newcomer here instead.
		const FString Stem = DefaultId;
		int32 Suffix = 2;
		while (true)
		{
			FString UnusedFileId;
			FString UnusedRelativePath;
			bool bUnusedNamesFile = false;
			const EEntryLookup Lookup = FindFileIdOfEntry(DefaultId, UnusedFileId, UnusedRelativePath, bUnusedNamesFile, OutError);
			if (Lookup == EEntryLookup::Failed)
			{
				return false;
			}
			if (Lookup == EEntryLookup::NotFound)
			{
				break;
			}

			DefaultId = FString::Printf(TEXT("%s-%d"), *Stem, Suffix++);
		}
	}

	FMarkdownDocument Document(Text, DefaultId, FilePath);

	// An existing file may be served by the index under a suffixed id because it lost a collision at build
	// time. Writing it under its declared id would pin generated block ids under the wrong prefix and
	// rename what the index has already handed out.
	if (bFileExists)
	{
		FString IndexedId;
		switch (FindIndexedDocumentId(IndexedFileId, IndexedId, OutError))
		{
		case EEntryLookup::Failed:
			return false;

		case EEntryLookup::Found:
			if (!IndexedId.Equals(Document.GetId(), ESearchCase::CaseSensitive))
			{
				if (Document.HasExplicitId())
				{
					OutError = FString::Printf(
						TEXT("'%s' declares id '%s', which another file's frontmatter or block also declares; the index serves it as '%s'. Give the file a unique id in its frontmatter and retry."),
						*FilePath, *Document.GetId(), *IndexedId);
					return false;
				}

				// No authored id to respect: adopt the index's, which the write then pins into the file.
				Document.SetId(IndexedId);
			}
			break;

		case EEntryLookup::NotFound:
			break;
		}
	}

	if (!Written.Id.IsEmpty())
	{
		// The prose entry takes the document id on the next build and the index would rename this block,
		// so the id handed back would name the wrong entry.
		if (Document.GetId().Equals(Written.Id, ESearchCase::CaseSensitive))
		{
			OutError = ProseIdError(Written.Id);
			return false;
		}

		// Found by the index but absent from the file: the index assigned this id to resolve a collision, and
		// appending a block under it would collide again on the next build.
		const bool bDeclaredInFile = Document.GetBlocks().ContainsByPredicate([&Written](const FMarkdownBlock& Existing)
		{
			return Existing.Id.Equals(Written.Id, ESearchCase::CaseSensitive);
		});
		if (bReplacingExisting && !bDeclaredInFile)
		{
			OutError = FString::Printf(
				TEXT("'%s' is an id the index assigned because the block in '%s' collides with another file; rename the block's id in that file and retry."),
				*Written.Id, *FilePath);
			return false;
		}
	}
	else
	{
		// From the summary, not a position, so reordering cannot rename it; unique base-wide, or the index
		// would suffix a collision into an id nobody was told about.
		const FString BaseId = Markdown::MakeBlockId(Document.GetId(), Written.Summary, Document.GetBlocks().Num());
		Written.Id = BaseId;
		int32 Suffix = 2;
		while (true)
		{
			const bool bInFile = Document.GetId().Equals(Written.Id, ESearchCase::CaseSensitive)
				|| Document.GetBlocks().ContainsByPredicate([&Written](const FMarkdownBlock& Existing)
				{
					return Existing.Id.Equals(Written.Id, ESearchCase::CaseSensitive);
				});

			FString UnusedFileId;
			FString UnusedRelativePath;
			bool bUnusedNamesFile = false;
			const EEntryLookup Lookup = bInFile ? EEntryLookup::Found : FindFileIdOfEntry(Written.Id, UnusedFileId, UnusedRelativePath, bUnusedNamesFile, OutError);
			if (Lookup == EEntryLookup::Failed)
			{
				return false;
			}
			if (Lookup == EEntryLookup::NotFound)
			{
				break;
			}

			Written.Id = FString::Printf(TEXT("%s-%d"), *BaseId, Suffix++);
		}
	}

	const bool bReplacesInFile = Document.GetBlocks().ContainsByPredicate([&Written](const FMarkdownBlock& Existing)
	{
		return Existing.Id.Equals(Written.Id, ESearchCase::CaseSensitive);
	});
	if (!bReplacesInFile && Document.EndsInOpenFence())
	{
		OutError = FString::Printf(
			TEXT("'%s' ends inside a fenced block that never closes, so a block appended after it would be read back as prose. Close the fence in the file first."),
			*FilePath);
		return false;
	}

	Document.AddOrReplaceBlock(Written);

	if (OutWrittenId != nullptr)
	{
		*OutWrittenId = Written.Id;
	}

	return WriteDocumentToPath(FilePath, Document, OutError);
}

bool FMarkdownKnowledgeBaseProvider::WriteEntry(const FString& GroupId, const FKnowledgeBaseEntry& Entry, FString& OutError, FString& OutWrittenId)
{
	FMarkdownBlock Block;
	Block.Id = Entry.Id;
	Block.Summary = Entry.Summary;
	Block.Tags = Entry.Tags;
	Block.Json = Entry.Body;

	return WriteBlock(GroupId, Block, OutError, &OutWrittenId, /* bRequireExistingId */ true);
}

bool FMarkdownKnowledgeBaseProvider::WriteFile(const FString& FileId, const FMarkdownDocument& Document, FString& OutError)
{
	FScopeLock Lock(&WriteLock);
	return WriteFileLocked(FileId, Document, OutError);
}

bool FMarkdownKnowledgeBaseProvider::WriteFileLocked(const FString& FileId, const FMarkdownDocument& Document, FString& OutError)
{
	if (!IsValidFileId(FileId))
	{
		OutError = FString::Printf(TEXT("'%s' is not a valid file id. Pass slash-separated plain segments without an extension."), *FileId);
		return false;
	}

	return WriteDocumentToPath(GetFilePath(FileId), Document, OutError);
}

bool FMarkdownKnowledgeBaseProvider::WriteDocumentToPath(const FString& FilePath, const FMarkdownDocument& Document, FString& OutError)
{
	const FString Text = Document.ToText();

	if (!FFileHelper::SaveStringToFile(Text, *FilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutError = FString::Printf(TEXT("Failed to write '%s'."), *FilePath);
		return false;
	}

	FKnowledgeBaseRegistry::Get().Invalidate(Alias);
	return true;
}

}
