// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AgentCapability.h"
#include "CapabilityMarkdownParser.h"

#include "Containers/Set.h"
#include "Containers/StringConv.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/UnrealMemory.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#if PLATFORM_UNIX || PLATFORM_MAC
#include <sys/stat.h>
#endif

namespace UE::AgentCapability
{
namespace Private
{
	struct FPluginManifestFormat
	{
		const TCHAR* Source;
		const TCHAR* RelativePath;
	};

	// Priority order keeps a directory's plugin identity stable when several manifests are present.
	constexpr FPluginManifestFormat PluginManifestFormats[] =
	{
		{ TEXT("Codex"), TEXT(".codex-plugin/plugin.json") },
		{ TEXT("Claude"), TEXT(".claude-plugin/plugin.json") },
	};

	constexpr TCHAR DefaultSkillsDirectoryName[] = TEXT("skills");
	constexpr TCHAR DefaultAgentsDirectoryName[] = TEXT("agents");
	constexpr TCHAR PluginCacheDirectoryPath[] = TEXT("plugins/cache");
	constexpr TCHAR SkillFileName[] = TEXT("SKILL.md");
	constexpr TCHAR AgentFileExtension[] = TEXT(".md");
	constexpr TCHAR PluginIdScheme[] = TEXT("plugin://");
	constexpr TCHAR SkillIdScheme[] = TEXT("skill://");
	constexpr TCHAR AgentIdScheme[] = TEXT("agent://");
	constexpr TCHAR WorkspaceIdScheme[] = TEXT("workspace://");
	constexpr int64 MaximumExternalTextFileBytes = 1024 * 1024;
	constexpr int32 MaximumScannedFileCount = 1000;
	constexpr int32 MaximumScannedDirectoryEntryCount = 1000;
	constexpr int32 MaximumScannedPluginCacheEntryCount = 1000;
	constexpr int64 MaximumCapabilityCharacterCount = 8 * 1024 * 1024;
	constexpr int32 MaximumWarningCount = 1000;
	constexpr int64 MaximumWarningCharacterCount = 1024 * 1024;
	constexpr TCHAR WarningLimitMessage[] = TEXT("Further warnings were omitted because the warning response limit was reached.");

	/// Instruction files read from the current tool execution's working directory root.
	constexpr TCHAR AgentsInstructionFileName[] = TEXT("AGENTS.md");
	constexpr TCHAR ClaudeInstructionFileName[] = TEXT("CLAUDE.md");
	constexpr const TCHAR* WorkspaceInstructionFileNames[] = { AgentsInstructionFileName, ClaudeInstructionFileName };

	enum class ECapabilityContent
	{
		Summary,
		Details,
	};

	struct FDiscoveryBudget
	{
		explicit FDiscoveryBudget(TFunction<bool()>&& InIsCanceled = {})
			: IsCanceledFunction(MoveTemp(InIsCanceled))
		{
		}

		bool IsCanceled() const
		{
			return IsCanceledFunction && IsCanceledFunction();
		}

		bool ShouldStop() const
		{
			return bScanLimitReached || IsCanceled();
		}

		bool TryConsumeScannedFile(FString& OutFailure)
		{
			if (ScannedFileCount >= MaximumScannedFileCount)
			{
				OutFailure = FString::Printf(TEXT("Capability scan stopped at the %d file limit."), MaximumScannedFileCount);
				bScanLimitReached = true;
				return false;
			}
			++ScannedFileCount;
			return true;
		}

		bool TryConsumePluginCacheEntry()
		{
			if (ScannedPluginCacheEntryCount >= MaximumScannedPluginCacheEntryCount)
			{
				bScanLimitReached = true;
				return false;
			}
			++ScannedPluginCacheEntryCount;
			return true;
		}

		bool TryConsumeWarning(const FString& Warning)
		{
			const int64 MaximumRegularWarningCharacterCount = MaximumWarningCharacterCount - (UE_ARRAY_COUNT(WarningLimitMessage) - 1);
			if (bWarningLimitReached || WarningCount >= MaximumWarningCount - 1 || Warning.Len() > MaximumRegularWarningCharacterCount - ConsumedWarningCharacterCount)
			{
				bWarningLimitReached = true;
				return false;
			}
			++WarningCount;
			ConsumedWarningCharacterCount += Warning.Len();
			return true;
		}

		bool TryConsumeDetailCharacters(int64 CharacterCount, FString& OutFailure)
		{
			if (CharacterCount > MaximumCapabilityCharacterCount - ConsumedDetailCharacterCount)
			{
				OutFailure = TEXT("Capability discovery stopped at the 8,388,608 character aggregate capability text limit.");
				bScanLimitReached = true;
				return false;
			}
			ConsumedDetailCharacterCount += CharacterCount;
			return true;
		}

		bool TryBeginCapabilityDetails(const FString& CapabilityId)
		{
			bool bAlreadyLoaded = false;
			LoadedDetailCapabilityIds.Add(CapabilityId, &bAlreadyLoaded);
			return !bAlreadyLoaded;
		}

		TFunction<bool()> IsCanceledFunction;
		int32 ScannedFileCount = 0;
		int32 ScannedPluginCacheEntryCount = 0;
		bool bScanLimitReached = false;
		int32 WarningCount = 0;
		int64 ConsumedWarningCharacterCount = 0;
		int64 ConsumedDetailCharacterCount = 0;
		TSet<FString> LoadedDetailCapabilityIds;
		bool bWarningLimitReached = false;
		bool bWarningLimitReported = false;
	};

	struct FCapabilityResponseBudget
	{
		explicit FCapabilityResponseBudget(ECapabilityContent InContent) : Content(InContent) {}

		bool TryConsume(const FCapability& Capability, FString& OutFailure)
		{
			if (CapabilityCount >= MaximumCapabilityCount)
			{
				OutFailure = FString::Printf(TEXT("Capability response stopped at the %d capability limit."), MaximumCapabilityCount);
				return false;
			}
			int64 CapabilityCharacterCount = static_cast<int64>(Capability.Id.Len()) + Capability.Reference.Len() + Capability.Description.Len();
			if (Content == ECapabilityContent::Details)
			{
				CapabilityCharacterCount += Capability.Instructions.Len() + Capability.SourceDirectory.Len() + Capability.SourceFile.Len();
			}
			if (CapabilityCharacterCount > MaximumCapabilityCharacterCount - ConsumedCharacterCount)
			{
				OutFailure = TEXT("Capability response stopped at the 8,388,608 character aggregate capability text limit.");
				return false;
			}
			++CapabilityCount;
			ConsumedCharacterCount += CapabilityCharacterCount;
			return true;
		}

		ECapabilityContent Content;
		int32 CapabilityCount = 0;
		int64 ConsumedCharacterCount = 0;
	};

	bool IsInsideDirectory(const FString& Root, const FString& Candidate)
	{
		return FPaths::IsSamePath(Candidate, Root) || FPaths::IsUnderDirectory(Candidate, Root);
	}

	bool IsSymbolicLink(const FString& Path)
	{
#if PLATFORM_UNIX || PLATFORM_MAC
		struct stat FileInfo;
		return lstat(TCHAR_TO_UTF8(*Path), &FileInfo) == 0 && S_ISLNK(FileInfo.st_mode);
#else
		return IFileManager::Get().IsSymlink(*Path);
#endif
	}

	bool ContainsSymbolicLink(const FString& Root, const FString& Candidate)
	{
		FString RelativePath = Candidate;
		FString RelativeRoot = Root;
		FPaths::NormalizeDirectoryName(RelativeRoot);
		RelativeRoot += TEXT("/");
		if (!FPaths::MakePathRelativeTo(RelativePath, *RelativeRoot))
		{
			return true;
		}

		TArray<FString> Components;
		RelativePath.ParseIntoArray(Components, TEXT("/"), true);
		FString CurrentPath = Root;
		for (const FString& Component : Components)
		{
			CurrentPath = FPaths::Combine(CurrentPath, Component);
			if (IsSymbolicLink(CurrentPath))
			{
				return true;
			}
		}
		return false;
	}

	void ReportWarning(TArray<FString>& InOutWarnings, FDiscoveryBudget& InOutBudget, FString&& Message)
	{
		if (!InOutBudget.TryConsumeWarning(Message))
		{
			if (InOutBudget.bWarningLimitReported)
			{
				return;
			}
			InOutBudget.bWarningLimitReported = true;
			Message = WarningLimitMessage;
		}
		InOutWarnings.Add(MoveTemp(Message));
	}

	void ReportWarning(FDirectoryPreview& InOutPreview, FDiscoveryBudget& InOutBudget, FString&& Message)
	{
		ReportWarning(InOutPreview.Warnings, InOutBudget, MoveTemp(Message));
	}

	struct FPluginManifest
	{
		FString PluginName;
		FString Description;
		FString SkillsPath;
		FString AgentsPath;
	};

	bool TryLoadExternalTextFile(const FString& AllowedRoot, const FString& FilePath, FDiscoveryBudget& InOutBudget, FString& OutContents, FString& OutFailure)
	{
		if (!InOutBudget.TryConsumeScannedFile(OutFailure))
		{
			return false;
		}
		FString NormalizedFilePath = FPaths::ConvertRelativePathToFull(FilePath);
		FPaths::NormalizeFilename(NormalizedFilePath);
		if (!IsInsideDirectory(AllowedRoot, NormalizedFilePath))
		{
			OutFailure = TEXT("it is outside its configured root");
			return false;
		}
		if (ContainsSymbolicLink(AllowedRoot, NormalizedFilePath))
		{
			OutFailure = TEXT("its path contains a symbolic link or junction");
			return false;
		}
		const int64 FileSize = IFileManager::Get().FileSize(*NormalizedFilePath);
		if (FileSize < 0)
		{
			OutFailure = TEXT("it could not be read");
			return false;
		}
		if (FileSize > MaximumExternalTextFileBytes)
		{
			OutFailure = TEXT("it exceeds 1 MiB");
			return false;
		}
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *NormalizedFilePath))
		{
			OutFailure = TEXT("it could not be read");
			return false;
		}
		if (Bytes.Num() > MaximumExternalTextFileBytes)
		{
			OutFailure = TEXT("it exceeds 1 MiB");
			return false;
		}
		const int32 ByteOrderMarkBytes = Bytes.Num() >= 3 && Bytes[0] == 0xef && Bytes[1] == 0xbb && Bytes[2] == 0xbf ? 3 : 0;
		const ANSICHAR* TextBytes = reinterpret_cast<const ANSICHAR*>(Bytes.GetData() + ByteOrderMarkBytes);
		const int32 TextByteCount = Bytes.Num() - ByteOrderMarkBytes;
		const FUTF8ToTCHAR UTF8(TextBytes, TextByteCount);
		const FTCHARToUTF8 RoundTrip(UTF8.Get(), UTF8.Length());
		if (RoundTrip.Length() != TextByteCount || FMemory::Memcmp(RoundTrip.Get(), TextBytes, TextByteCount) != 0)
		{
			OutFailure = TEXT("it is not valid UTF-8 text");
			return false;
		}
		OutContents = FString::ConstructFromPtrSize(UTF8.Get(), UTF8.Length());
		return true;
	}

	bool TryReadPluginManifest(const FString& PluginRoot, const FString& ManifestFilePath, FDiscoveryBudget& InOutBudget, FPluginManifest& OutManifest, FString& OutFailure)
	{
		FString Contents;
		if (!TryLoadExternalTextFile(PluginRoot, ManifestFilePath, InOutBudget, Contents, OutFailure))
		{
			return false;
		}
		TSharedPtr<FJsonObject> Manifest;
		const TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(Contents);
		if (!FJsonSerializer::Deserialize(Reader, Manifest) || !Manifest.IsValid())
		{
			OutFailure = TEXT("it is not readable JSON");
			return false;
		}
		FString PluginName;
		if (!Manifest->TryGetStringField(TEXT("name"), PluginName) || PluginName.TrimStartAndEnd().IsEmpty())
		{
			OutFailure = TEXT("it has no non-empty 'name' field");
			return false;
		}
		OutManifest.PluginName = PluginName.TrimStartAndEnd();
		if (OutManifest.PluginName.Contains(TEXT("/"), ESearchCase::CaseSensitive) || OutManifest.PluginName.Contains(TEXT(":"), ESearchCase::CaseSensitive))
		{
			OutFailure = TEXT("its 'name' field contains a reserved '/' or ':' character");
			return false;
		}
		FString Description;
		OutManifest.Description = Manifest->TryGetStringField(TEXT("description"), Description) ? Description.TrimStartAndEnd() : FString();
		FString SkillsPath;
		OutManifest.SkillsPath = Manifest->TryGetStringField(TEXT("skills"), SkillsPath) ? SkillsPath.TrimStartAndEnd() : FString();
		FString AgentsPath;
		OutManifest.AgentsPath = Manifest->TryGetStringField(TEXT("agents"), AgentsPath) ? AgentsPath.TrimStartAndEnd() : FString();
		return true;
	}

	/// Resolves a manifest-declared subdirectory, rejecting anything that escapes the plugin root.
	bool TryResolvePluginSubdirectory(const FString& PluginRoot, const FString& ConfiguredPath, const TCHAR* DefaultDirectoryName, FString& OutDirectory)
	{
		FString Directory = FPaths::Combine(PluginRoot, DefaultDirectoryName);
		if (!ConfiguredPath.IsEmpty())
		{
			Directory = FPaths::IsRelative(ConfiguredPath) ? FPaths::Combine(PluginRoot, ConfiguredPath) : ConfiguredPath;
		}
		Directory = NormalizeDirectory(Directory);
		if (!IsInsideDirectory(PluginRoot, Directory) || ContainsSymbolicLink(PluginRoot, Directory))
		{
			return false;
		}
		OutDirectory = MoveTemp(Directory);
		return true;
	}

	/// Uses the file name when optional agent frontmatter omits a name.
	bool TryParseCapabilityFile(const FString& PluginRoot, const FString& FilePath, const FString& FallbackName, FDirectoryPreview& InOutPreview, FDiscoveryBudget& InOutBudget, FString& OutName, FString& OutDescription, FString& OutContents)
	{
		FString Failure;
		if (!TryLoadExternalTextFile(PluginRoot, FilePath, InOutBudget, OutContents, Failure))
		{
			ReportWarning(InOutPreview, InOutBudget, FString::Printf(TEXT("Skipping '%s': %s."), *FilePath, *Failure));
			return false;
		}

		FCapabilityMarkdownFile ParsedFile;
		if (!TryParseCapabilityMarkdown(OutContents, ParsedFile, false))
		{
			ReportWarning(InOutPreview, InOutBudget, FString::Printf(TEXT("Skipping '%s': its YAML frontmatter is missing or malformed."), *FilePath));
			return false;
		}

		const FString* NameField = ParsedFile.Fields.Find(TEXT("name"));
		const FString* DescriptionField = ParsedFile.Fields.Find(TEXT("description"));
		// Agent files identify themselves by file name, so the frontmatter name is optional there.
		const FString Name = NameField && !NameField->TrimStartAndEnd().IsEmpty() ? NameField->TrimStartAndEnd() : FallbackName;
		const FString Description = DescriptionField ? DescriptionField->TrimStartAndEnd() : FString();
		if (Name.IsEmpty() || Description.IsEmpty())
		{
			ReportWarning(InOutPreview, InOutBudget, FString::Printf(
				TEXT("Skipping '%s': its frontmatter must define a non-empty 'description', and a 'name' when the file name does not supply one."), *FilePath));
			return false;
		}
		if (Name.Contains(TEXT("/"), ESearchCase::CaseSensitive) || Name.Contains(TEXT(":"), ESearchCase::CaseSensitive))
		{
			ReportWarning(InOutPreview, InOutBudget, FString::Printf(TEXT("Skipping '%s': its name contains a reserved '/' or ':' character."), *FilePath));
			return false;
		}

		OutName = Name;
		OutDescription = Description;
		return true;
	}

	bool TryGetCapabilityBody(const FString& Contents, FDiscoveryBudget& InOutBudget, FString& OutBody, FString& OutFailure)
	{
		FCapabilityMarkdownFile ParsedFile;
		if (!TryParseCapabilityMarkdown(Contents, ParsedFile, true))
		{
			OutFailure = TEXT("its YAML frontmatter is missing or malformed");
			return false;
		}
		if (!InOutBudget.TryConsumeDetailCharacters(ParsedFile.Body.Len(), OutFailure))
		{
			return false;
		}
		OutBody = MoveTemp(ParsedFile.Body);
		return true;
	}

	/**
	 * Skills live in '<skills>/<skill-name>/SKILL.md'. Only direct child directories are scanned.
	 * An empty PluginName means the directory declared no manifest, so identity falls back to the
	 * absolute path. Two directories cannot share an absolute path, so those IDs are unique by
	 * construction, which a name derived from the directory's leaf would not be.
	 */
	void AppendPluginSkills(
		const FString& PluginRoot, const FString& PluginName, const FString& SkillsDirectory, ECapabilityContent Content, const TSet<FString>* RequestedCapabilityIds,
		TArray<FCapability>& InOutCapabilities, FDirectoryPreview& InOutPreview, FDiscoveryBudget& InOutBudget)
	{
		if (!IFileManager::Get().DirectoryExists(*SkillsDirectory))
		{
			// A plugin may legitimately ship no skills, so this is not a warning.
			return;
		}

		TArray<FString> ChildDirectories;
		int32 ScannedEntryCount = 0;
		bool bEntryLimitExceeded = false;
		const bool bTraversalSucceeded = IFileManager::Get().IterateDirectory(*SkillsDirectory,
			[&ChildDirectories, &ScannedEntryCount, &bEntryLimitExceeded, &InOutBudget](const TCHAR* EntryPath, bool bIsDirectory)
			{
				if (InOutBudget.ShouldStop())
				{
					return false;
				}
				if (++ScannedEntryCount > MaximumScannedDirectoryEntryCount)
				{
					bEntryLimitExceeded = true;
					return false;
				}
				if (bIsDirectory)
				{
					ChildDirectories.Add(NormalizeDirectory(EntryPath));
				}
				return true;
			});
		if (InOutBudget.ShouldStop())
		{
			return;
		}
		if (bEntryLimitExceeded)
		{
			ReportWarning(InOutPreview, InOutBudget, FString::Printf(TEXT("Skipping skills directory '%s': it contains more than %d entries."), *SkillsDirectory, MaximumScannedDirectoryEntryCount));
			return;
		}
		if (!bTraversalSucceeded)
		{
			ReportWarning(InOutPreview, InOutBudget, FString::Printf(TEXT("Skipping skills directory '%s': it could not be read."), *SkillsDirectory));
			return;
		}
		// Sorting keeps duplicate resolution inside one plugin stable.
		ChildDirectories.Sort([](const FString& Left, const FString& Right) { return Left < Right; });

		for (const FString& ChildDirectory : ChildDirectories)
		{
			if (InOutBudget.ShouldStop())
			{
				return;
			}
			const FString SkillFilePath = FPaths::Combine(ChildDirectory, SkillFileName);
			if (!IFileManager::Get().FileExists(*SkillFilePath))
			{
				continue;
			}
			FString Name;
			FString Description;
			FString Contents;
			if (!TryParseCapabilityFile(PluginRoot, SkillFilePath, FString(), InOutPreview, InOutBudget, Name, Description, Contents))
			{
				continue;
			}
			FCapability Capability;
			Capability.Id = PluginName.IsEmpty()
				? FString::Printf(TEXT("%s%s"), SkillIdScheme, *ChildDirectory)
				: FString::Printf(TEXT("%s%s/%s"), SkillIdScheme, *PluginName, *Name);
			Capability.Type = ECapabilityType::Skill;
			Capability.Reference = PluginName.IsEmpty() ? Name : FString::Printf(TEXT("%s:%s"), *PluginName, *Name);
			Capability.Description = Description;
			if (Content == ECapabilityContent::Details && RequestedCapabilityIds && RequestedCapabilityIds->Contains(Capability.Id) && InOutBudget.TryBeginCapabilityDetails(Capability.Id))
			{
				FString Failure;
				if (!TryGetCapabilityBody(Contents, InOutBudget, Capability.Instructions, Failure))
				{
					ReportWarning(InOutPreview, InOutBudget, FString::Printf(TEXT("Skipping '%s': %s."), *SkillFilePath, *Failure));
					return;
				}
			}
			Capability.SourceDirectory = ChildDirectory;
			Capability.SourceFile = SkillFilePath;
			InOutCapabilities.Add(MoveTemp(Capability));
		}
	}

	/**
	 * Agents live as flat '<agents>/<agent-name>.md' files, not in per-agent directories. Skills spell a
	 * plugin agent as '<plugin-name>:<agent-name>', so that exact string becomes the capability's
	 * reference. An empty PluginName means the directory declared no manifest, so the agent is personal
	 * rather than plugin-namespaced: it references by bare name and is identified by its absolute path.
	 */
	void AppendPluginAgents(
		const FString& PluginRoot, const FString& PluginName, const FString& AgentsDirectory, ECapabilityContent Content, const TSet<FString>* RequestedCapabilityIds,
		TArray<FCapability>& InOutCapabilities, FDirectoryPreview& InOutPreview, FDiscoveryBudget& InOutBudget)
	{
		if (!IFileManager::Get().DirectoryExists(*AgentsDirectory))
		{
			// A plugin may legitimately ship no agents, so this is not a warning.
			return;
		}

		TArray<FString> AgentFilePaths;
		int32 ScannedEntryCount = 0;
		bool bEntryLimitExceeded = false;
		const bool bTraversalSucceeded = IFileManager::Get().IterateDirectory(*AgentsDirectory,
			[&AgentFilePaths, &ScannedEntryCount, &bEntryLimitExceeded, &InOutBudget](const TCHAR* EntryPath, bool bIsDirectory)
			{
				if (InOutBudget.ShouldStop())
				{
					return false;
				}
				if (++ScannedEntryCount > MaximumScannedDirectoryEntryCount)
				{
					bEntryLimitExceeded = true;
					return false;
				}
				if (!bIsDirectory && FString(EntryPath).EndsWith(AgentFileExtension, ESearchCase::IgnoreCase))
				{
					AgentFilePaths.Add(FPaths::ConvertRelativePathToFull(EntryPath));
				}
				return true;
			});
		if (InOutBudget.ShouldStop())
		{
			return;
		}
		if (bEntryLimitExceeded)
		{
			ReportWarning(InOutPreview, InOutBudget, FString::Printf(TEXT("Skipping agents directory '%s': it contains more than %d entries."), *AgentsDirectory, MaximumScannedDirectoryEntryCount));
			return;
		}
		if (!bTraversalSucceeded)
		{
			ReportWarning(InOutPreview, InOutBudget, FString::Printf(TEXT("Skipping agents directory '%s': it could not be read."), *AgentsDirectory));
			return;
		}
		AgentFilePaths.Sort([](const FString& Left, const FString& Right) { return Left < Right; });

		for (const FString& AgentFilePath : AgentFilePaths)
		{
			if (InOutBudget.ShouldStop())
			{
				return;
			}
			FString Name;
			FString Description;
			FString Contents;
			if (!TryParseCapabilityFile(PluginRoot, AgentFilePath, FPaths::GetBaseFilename(AgentFilePath), InOutPreview, InOutBudget, Name, Description, Contents))
			{
				continue;
			}
			FCapability Capability;
			Capability.Id = PluginName.IsEmpty()
				? FString::Printf(TEXT("%s%s"), AgentIdScheme, *AgentFilePath)
				: FString::Printf(TEXT("%s%s/%s"), AgentIdScheme, *PluginName, *Name);
			Capability.Type = ECapabilityType::Agent;
			Capability.Reference = PluginName.IsEmpty() ? Name : FString::Printf(TEXT("%s:%s"), *PluginName, *Name);
			Capability.Description = Description;
			if (Content == ECapabilityContent::Details && RequestedCapabilityIds && RequestedCapabilityIds->Contains(Capability.Id) && InOutBudget.TryBeginCapabilityDetails(Capability.Id))
			{
				FString Failure;
				if (!TryGetCapabilityBody(Contents, InOutBudget, Capability.Instructions, Failure))
				{
					ReportWarning(InOutPreview, InOutBudget, FString::Printf(TEXT("Skipping '%s': %s."), *AgentFilePath, *Failure));
					return;
				}
			}
			Capability.SourceDirectory = AgentsDirectory;
			Capability.SourceFile = AgentFilePath;
			InOutCapabilities.Add(MoveTemp(Capability));
		}
	}

	/**
	 * Scans one plugin root for its manifest, its skills, and its agents. Both ListCapabilities and the
	 * settings preview use this per-directory scan.
	 */
	void ScanAgentPluginDirectory(const FString& AgentPluginDirectory, ECapabilityContent Content, const TSet<FString>* RequestedCapabilityIds, TArray<FCapability>& InOutCapabilities, FDirectoryPreview& InOutPreview, FDiscoveryBudget& InOutBudget, bool bAllowEmptyDirectory = false)
	{
		if (InOutBudget.ShouldStop())
		{
			return;
		}
		InOutPreview.bDirectoryExists = IFileManager::Get().DirectoryExists(*AgentPluginDirectory);
		if (!InOutPreview.bDirectoryExists)
		{
			ReportWarning(InOutPreview, InOutBudget, FString::Printf(
				TEXT("Skipping configured agent plugin directory '%s': it does not exist."), *AgentPluginDirectory));
			return;
		}

		// Manifest-free personal directories still contribute skills and agents.
		FString ManifestFilePath;
		FPluginManifest Manifest;
		for (const FPluginManifestFormat& Format : PluginManifestFormats)
		{
			if (InOutBudget.ShouldStop())
			{
				return;
			}
			const FString CandidateFilePath = FPaths::Combine(AgentPluginDirectory, Format.RelativePath);
			if (!IFileManager::Get().FileExists(*CandidateFilePath))
			{
				continue;
			}
			FManifestSummary& Summary = InOutPreview.Manifests.AddDefaulted_GetRef();
			Summary.Source = Format.Source;
			Summary.FilePath = CandidateFilePath;
			FPluginManifest Candidate;
			FString Failure;
			if (!TryReadPluginManifest(AgentPluginDirectory, CandidateFilePath, InOutBudget, Candidate, Failure))
			{
				ReportWarning(InOutPreview, InOutBudget, FString::Printf(TEXT("Ignoring '%s': %s."), *CandidateFilePath, *Failure));
			}
			else
			{
				Summary.PluginName = Candidate.PluginName;
				Summary.Status = ManifestFilePath.IsEmpty() ? EManifestStatus::Selected : EManifestStatus::Unselected;
				if (Summary.Status == EManifestStatus::Selected)
				{
					ManifestFilePath = CandidateFilePath;
					Manifest = MoveTemp(Candidate);
				}
			}
			if (InOutBudget.ShouldStop())
			{
				return;
			}
		}

		FString SkillsDirectory;
		if (!TryResolvePluginSubdirectory(AgentPluginDirectory, Manifest.SkillsPath, DefaultSkillsDirectoryName, SkillsDirectory))
		{
			const FString& SourcePath = ManifestFilePath.IsEmpty() ? AgentPluginDirectory : ManifestFilePath;
			ReportWarning(InOutPreview, InOutBudget, FString::Printf(
				TEXT("Skipping '%s': its skills directory uses a path outside the agent plugin directory '%s' or contains a symbolic link."), *SourcePath, *AgentPluginDirectory));
			return;
		}
		FString AgentsDirectory;
		if (!TryResolvePluginSubdirectory(AgentPluginDirectory, Manifest.AgentsPath, DefaultAgentsDirectoryName, AgentsDirectory))
		{
			const FString& SourcePath = ManifestFilePath.IsEmpty() ? AgentPluginDirectory : ManifestFilePath;
			ReportWarning(InOutPreview, InOutBudget, FString::Printf(
				TEXT("Skipping '%s': its agents directory uses a path outside the agent plugin directory '%s' or contains a symbolic link."), *SourcePath, *AgentPluginDirectory));
			return;
		}

		const bool bHasSkillsDirectory = IFileManager::Get().DirectoryExists(*SkillsDirectory);
		const bool bHasAgentsDirectory = IFileManager::Get().DirectoryExists(*AgentsDirectory);
		if (!ManifestFilePath.IsEmpty() && !Manifest.SkillsPath.IsEmpty() && !bHasSkillsDirectory)
		{
			ReportWarning(InOutPreview, InOutBudget, FString::Printf(TEXT("Skills directory '%s' declared by '%s' does not exist."), *SkillsDirectory, *ManifestFilePath));
		}
		if (!ManifestFilePath.IsEmpty() && !Manifest.AgentsPath.IsEmpty() && !bHasAgentsDirectory)
		{
			ReportWarning(InOutPreview, InOutBudget, FString::Printf(TEXT("Agents directory '%s' declared by '%s' does not exist."), *AgentsDirectory, *ManifestFilePath));
		}
		if (ManifestFilePath.IsEmpty() && !bHasSkillsDirectory && !bHasAgentsDirectory)
		{
			if (bAllowEmptyDirectory)
			{
				return;
			}
			// Without a manifest there has to be something to read, or any directory would succeed.
			ReportWarning(InOutPreview, InOutBudget, FString::Printf(
				TEXT("Skipping '%s': it has no readable plugin manifest and neither a '%s' nor an '%s' directory."),
				*AgentPluginDirectory, DefaultSkillsDirectoryName, DefaultAgentsDirectoryName));
			return;
		}

		InOutPreview.PluginName = Manifest.PluginName;
		InOutPreview.PluginDescription = Manifest.Description;
		InOutPreview.SkillsDirectory = SkillsDirectory;
		InOutPreview.AgentsDirectory = AgentsDirectory;

		// Only a manifest declares a plugin. Without one there is nothing to describe, so nothing is listed.
		if (!ManifestFilePath.IsEmpty())
		{
			FCapability PluginCapability;
			PluginCapability.Id = FString::Printf(TEXT("%s%s"), PluginIdScheme, *Manifest.PluginName);
			PluginCapability.Type = ECapabilityType::Plugin;
			PluginCapability.Description = Manifest.Description.IsEmpty()
				? FString::Printf(TEXT("Agent plugin '%s'."), *Manifest.PluginName)
				: Manifest.Description;
			if (Content == ECapabilityContent::Details && RequestedCapabilityIds && RequestedCapabilityIds->Contains(PluginCapability.Id) && InOutBudget.TryBeginCapabilityDetails(PluginCapability.Id))
			{
				PluginCapability.Instructions = FString::Printf(TEXT("Plugin '%s' loaded from '%s'.\nSkills directory: '%s'.\nAgents directory: '%s'.\nSkills and agents in this plugin use the '%s:<capability-name>' namespace."), *Manifest.PluginName, *ManifestFilePath, *SkillsDirectory, *AgentsDirectory, *Manifest.PluginName);
				FString Failure;
				if (!InOutBudget.TryConsumeDetailCharacters(PluginCapability.Instructions.Len(), Failure))
				{
					ReportWarning(InOutPreview, InOutBudget, MoveTemp(Failure));
					return;
				}
			}
			PluginCapability.SourceDirectory = AgentPluginDirectory;
			PluginCapability.SourceFile = ManifestFilePath;
			InOutCapabilities.Add(MoveTemp(PluginCapability));
		}

		AppendPluginSkills(AgentPluginDirectory, Manifest.PluginName, SkillsDirectory, Content, RequestedCapabilityIds, InOutCapabilities, InOutPreview, InOutBudget);
		if (!InOutBudget.ShouldStop())
		{
			AppendPluginAgents(AgentPluginDirectory, Manifest.PluginName, AgentsDirectory, Content, RequestedCapabilityIds, InOutCapabilities, InOutPreview, InOutBudget);
		}
	}

	/**
	 * Adds CLAUDE.md and AGENTS.md from the current tool execution's working directory root. Parent directories
	 * and subdirectories are never searched, so the result follows the active execution settings.
	 */
	void AppendWorkspaceCapabilities(const FString& WorkingDirectory, ECapabilityContent Content, const TSet<FString>* RequestedCapabilityIds, TArray<FCapability>& InOutCapabilities, TArray<FString>& InOutWarnings, FDiscoveryBudget& InOutBudget)
	{
		for (const TCHAR* FileName : WorkspaceInstructionFileNames)
		{
			if (InOutBudget.ShouldStop())
			{
				return;
			}
			const FString FilePath = FPaths::Combine(WorkingDirectory, FileName);
			if (!IFileManager::Get().FileExists(*FilePath))
			{
				// These files are optional, so their absence is the common case and never a warning.
				continue;
			}
			FString Contents;
			FString Failure;
			if (!TryLoadExternalTextFile(WorkingDirectory, FilePath, InOutBudget, Contents, Failure))
			{
				FString Message = FString::Printf(TEXT("Skipping '%s': %s."), *FilePath, *Failure);
				ReportWarning(InOutWarnings, InOutBudget, MoveTemp(Message));
				continue;
			}
			FCapability Capability;
			Capability.Id = FString::Printf(TEXT("%s%s"), WorkspaceIdScheme, FileName);
			Capability.Type = ECapabilityType::WorkspaceInstructions;
			Capability.Description = FString::Printf(TEXT("Working directory instructions from %s in '%s'."), FileName, *WorkingDirectory);
			if (Content == ECapabilityContent::Details && RequestedCapabilityIds && RequestedCapabilityIds->Contains(Capability.Id) && InOutBudget.TryBeginCapabilityDetails(Capability.Id))
			{
				if (!InOutBudget.TryConsumeDetailCharacters(Contents.Len(), Failure))
				{
					ReportWarning(InOutWarnings, InOutBudget, MoveTemp(Failure));
					return;
				}
				Capability.Instructions = MoveTemp(Contents);
			}
			Capability.SourceDirectory = WorkingDirectory;
			Capability.SourceFile = FilePath;
			InOutCapabilities.Add(MoveTemp(Capability));
		}
	}

	TArray<FCapability> ResolveDuplicateCapabilities(TArray<FCapability>&& Discovered, TArray<FString>& InOutWarnings, FDiscoveryBudget& InOutBudget)
	{
		TArray<FCapability> Unique;
		Unique.Reserve(Discovered.Num());
		TMap<FString, int32> CapabilityIds;
		CapabilityIds.Reserve(Discovered.Num());
		TMap<ECapabilityType, TMap<FString, int32>> CapabilityReferences;
		for (FCapability& Capability : Discovered)
		{
			if (const int32* ExistingIndex = CapabilityIds.Find(Capability.Id))
			{
				const FCapability& Existing = Unique[*ExistingIndex];
				FString Message = FString::Printf(TEXT("Ignoring duplicate capability '%s' from '%s': '%s' already provides that ID."), *Capability.Id, *Capability.SourceFile, *Existing.SourceFile);
				ReportWarning(InOutWarnings, InOutBudget, MoveTemp(Message));
				continue;
			}
			if (!Capability.Reference.IsEmpty())
			{
				TMap<FString, int32>& ReferencesForType = CapabilityReferences.FindOrAdd(Capability.Type);
				if (const int32* ExistingIndex = ReferencesForType.Find(Capability.Reference))
				{
					const FCapability& Existing = Unique[*ExistingIndex];
					FString Message = FString::Printf(TEXT("Ignoring capability '%s' from '%s': '%s' already provides reference '%s' for that capability type."), *Capability.Id, *Capability.SourceFile, *Existing.SourceFile, *Capability.Reference);
					ReportWarning(InOutWarnings, InOutBudget, MoveTemp(Message));
					continue;
				}
				ReferencesForType.Add(Capability.Reference, Unique.Num());
			}
			CapabilityIds.Add(Capability.Id, Unique.Num());
			Unique.Add(MoveTemp(Capability));
		}
		Unique.Sort([](const FCapability& Left, const FCapability& Right) { return Left.Id < Right.Id; });
		return Unique;
	}

	bool FindPluginCacheChildDirectories(const FString& Directory, TArray<FString>& OutChildDirectories, TArray<FString>& InOutWarnings, FDiscoveryBudget& InOutBudget)
	{
		bool bEntryLimitReached = false;
		const bool bTraversalSucceeded = IFileManager::Get().IterateDirectory(*Directory, [&OutChildDirectories, &InOutWarnings, &InOutBudget, &bEntryLimitReached](const TCHAR* EntryPath, bool bIsDirectory)
		{
			if (InOutBudget.ShouldStop())
			{
				return false;
			}
			if (!InOutBudget.TryConsumePluginCacheEntry())
			{
				bEntryLimitReached = true;
				return false;
			}
			if (bIsDirectory)
			{
				const FString ChildDirectory = NormalizeDirectory(EntryPath);
				if (IsSymbolicLink(ChildDirectory))
				{
					ReportWarning(InOutWarnings, InOutBudget, FString::Printf(TEXT("Skipping agent plugin cache directory '%s': it is a symbolic link."), *ChildDirectory));
				}
				else
				{
					OutChildDirectories.Add(ChildDirectory);
				}
			}
			return true;
		});
		if (InOutBudget.IsCanceled())
		{
			return false;
		}
		if (bEntryLimitReached)
		{
			ReportWarning(InOutWarnings, InOutBudget, FString::Printf(TEXT("Agent plugin cache discovery stopped at the %d entry limit."), MaximumScannedPluginCacheEntryCount));
			return false;
		}
		if (!bTraversalSucceeded)
		{
			ReportWarning(InOutWarnings, InOutBudget, FString::Printf(TEXT("Skipping agent plugin cache directory '%s': it could not be read."), *Directory));
			return false;
		}
		OutChildDirectories.Sort([](const FString& Left, const FString& Right) { return Left < Right; });
		return true;
	}

	TArray<FString> FindCachedAgentPluginDirectories(const FString& AgentPluginDirectory, TArray<FString>& InOutWarnings, FDiscoveryBudget& InOutBudget)
	{
		TArray<FString> CachedAgentPluginDirectories;
		const FString PluginCacheDirectory = NormalizeDirectory(FPaths::Combine(AgentPluginDirectory, PluginCacheDirectoryPath));
		if (!IFileManager::Get().DirectoryExists(*PluginCacheDirectory))
		{
			return CachedAgentPluginDirectories;
		}
		if (ContainsSymbolicLink(AgentPluginDirectory, PluginCacheDirectory))
		{
			ReportWarning(InOutWarnings, InOutBudget, FString::Printf(TEXT("Skipping agent plugin cache directory '%s': its path contains a symbolic link or junction."), *PluginCacheDirectory));
			return CachedAgentPluginDirectories;
		}

		TSharedPtr<FJsonObject> InstalledPluginDocument;
		const TSharedPtr<FJsonObject>* InstalledPlugins = nullptr;
		const FString InstalledPluginsPath = FPaths::Combine(AgentPluginDirectory, TEXT("plugins/installed_plugins.json"));
		if (IFileManager::Get().FileExists(*InstalledPluginsPath))
		{
			FString Contents;
			FString Failure;
			if (!TryLoadExternalTextFile(AgentPluginDirectory, InstalledPluginsPath, InOutBudget, Contents, Failure) || !FJsonSerializer::Deserialize(TJsonReaderFactory<TCHAR>::Create(Contents), InstalledPluginDocument) || !InstalledPluginDocument.IsValid() || !InstalledPluginDocument->TryGetObjectField(TEXT("plugins"), InstalledPlugins))
			{
				ReportWarning(InOutWarnings, InOutBudget, FString::Printf(TEXT("Skipping plugin cache: installed plugin records '%s' could not be read."), *InstalledPluginsPath));
				return CachedAgentPluginDirectories;
			}
		}

		TArray<FString> MarketplaceDirectories;
		if (!FindPluginCacheChildDirectories(PluginCacheDirectory, MarketplaceDirectories, InOutWarnings, InOutBudget))
		{
			return CachedAgentPluginDirectories;
		}
		for (const FString& MarketplaceDirectory : MarketplaceDirectories)
		{
			TArray<FString> PluginDirectories;
			if (!FindPluginCacheChildDirectories(MarketplaceDirectory, PluginDirectories, InOutWarnings, InOutBudget))
			{
				if (InOutBudget.ShouldStop())
				{
					return CachedAgentPluginDirectories;
				}
				continue;
			}
			for (const FString& PluginDirectory : PluginDirectories)
			{
				TArray<FString> VersionDirectories;
				if (!FindPluginCacheChildDirectories(PluginDirectory, VersionDirectories, InOutWarnings, InOutBudget))
				{
					if (InOutBudget.ShouldStop())
					{
						return CachedAgentPluginDirectories;
					}
					continue;
				}
				VersionDirectories.RemoveAll([](const FString& VersionDirectory)
				{
					for (const FPluginManifestFormat& Format : PluginManifestFormats)
					{
						if (IFileManager::Get().FileExists(*FPaths::Combine(VersionDirectory, Format.RelativePath)))
						{
							return false;
						}
					}
					return true;
				});
				const TArray<TSharedPtr<FJsonValue>>* InstalledRecords = nullptr;
				const FString PluginKey = FPaths::GetCleanFilename(PluginDirectory) + TEXT("@") + FPaths::GetCleanFilename(MarketplaceDirectory);
				if (InstalledPlugins && (*InstalledPlugins)->TryGetArrayField(PluginKey, InstalledRecords))
				{
					VersionDirectories.RemoveAll([InstalledRecords](const FString& VersionDirectory)
					{
						return !InstalledRecords->ContainsByPredicate([&VersionDirectory](const TSharedPtr<FJsonValue>& Record)
						{
							const TSharedPtr<FJsonObject>* Object = nullptr;
							FString InstallPath;
							return Record.IsValid() && Record->TryGetObject(Object) && (*Object)->TryGetStringField(TEXT("installPath"), InstallPath) && FPaths::IsSamePath(VersionDirectory, InstallPath);
						});
					});
				}
				if (VersionDirectories.Num() == 1)
				{
					CachedAgentPluginDirectories.Add(VersionDirectories[0]);
				}
				else if (!VersionDirectories.IsEmpty() || InstalledRecords)
				{
					ReportWarning(InOutWarnings, InOutBudget, FString::Printf(TEXT("Skipping cached plugin '%s': no unique installed version. Configure its version directory explicitly."), *PluginKey));
				}
			}
		}
		return CachedAgentPluginDirectories;
	}

	void ScanConfiguredAgentPluginDirectory(const FString& AgentPluginDirectory, ECapabilityContent Content, const TSet<FString>* RequestedCapabilityIds, TArray<FCapability>& InOutCapabilities, FDirectoryPreview& InOutPreview, FDiscoveryBudget& InOutBudget)
	{
		const bool bHasPluginCache = IFileManager::Get().DirectoryExists(*FPaths::Combine(AgentPluginDirectory, PluginCacheDirectoryPath));
		ScanAgentPluginDirectory(AgentPluginDirectory, Content, RequestedCapabilityIds, InOutCapabilities, InOutPreview, InOutBudget, bHasPluginCache);
		for (const FString& CachedAgentPluginDirectory : FindCachedAgentPluginDirectories(AgentPluginDirectory, InOutPreview.Warnings, InOutBudget))
		{
			if (InOutBudget.ShouldStop())
			{
				return;
			}
			FDirectoryPreview CachedPreview;
			ScanAgentPluginDirectory(CachedAgentPluginDirectory, Content, RequestedCapabilityIds, InOutCapabilities, CachedPreview, InOutBudget);
			InOutPreview.Warnings.Append(MoveTemp(CachedPreview.Warnings));
		}
	}

	TArray<FCapability> ApplyCapabilityResponseBudget(TArray<FCapability>&& Capabilities, ECapabilityContent Content, TArray<FString>& InOutWarnings, FDiscoveryBudget& InOutDiscoveryBudget)
	{
		TArray<FCapability> LimitedCapabilities;
		LimitedCapabilities.Reserve(Capabilities.Num());
		FCapabilityResponseBudget ResponseBudget(Content);
		for (FCapability& Capability : Capabilities)
		{
			FString Failure;
			if (!ResponseBudget.TryConsume(Capability, Failure))
			{
				ReportWarning(InOutWarnings, InOutDiscoveryBudget, MoveTemp(Failure));
				break;
			}
			LimitedCapabilities.Add(MoveTemp(Capability));
		}
		return LimitedCapabilities;
	}

	/**
	 * Rescans the current tool execution's agent plugin directories and working directory. There is no cache.
	 * InOutWarnings collects bounded rejection messages, so the caller can distinguish absent and rejected capabilities.
	 */
	TArray<FCapability> DiscoverCapabilities(const FDiscoverySettings& Settings, ECapabilityContent Content, const TSet<FString>* RequestedCapabilityIds, TArray<FString>& InOutWarnings, FDiscoveryBudget& InOutBudget)
	{
		TArray<FCapability> Discovered;
		AppendWorkspaceCapabilities(Settings.WorkingDirectory, Content, RequestedCapabilityIds, Discovered, InOutWarnings, InOutBudget);
		for (const FString& AgentPluginDirectory : Settings.AgentPluginDirectories)
		{
			if (InOutBudget.ShouldStop())
			{
				break;
			}
			FDirectoryPreview Preview;
			ScanConfiguredAgentPluginDirectory(AgentPluginDirectory, Content, RequestedCapabilityIds, Discovered, Preview, InOutBudget);
			InOutWarnings.Append(MoveTemp(Preview.Warnings));
		}
		return ResolveDuplicateCapabilities(MoveTemp(Discovered), InOutWarnings, InOutBudget);
	}

	FCapabilityListResult BuildCapabilityListingInternal(const FDiscoverySettings& Settings, TFunction<bool()>&& IsCanceled)
	{
		FCapabilityListResult Listing;
		FDiscoveryBudget DiscoveryBudget(MoveTemp(IsCanceled));
		TArray<FCapability> DiscoveredCapabilities = DiscoverCapabilities(Settings, ECapabilityContent::Summary, nullptr, Listing.Warnings, DiscoveryBudget);
		Listing.Capabilities = ApplyCapabilityResponseBudget(MoveTemp(DiscoveredCapabilities), ECapabilityContent::Summary, Listing.Warnings, DiscoveryBudget);
		return Listing;
	}

	FCapabilityDetailsResult BuildCapabilityDetailsInternal(const FDiscoverySettings& Settings, const TArray<FString>& CapabilityIds, TFunction<bool()>&& IsCanceled)
	{
		FCapabilityDetailsResult Result;
		TSet<FString> RequestedCapabilityIds;
		RequestedCapabilityIds.Reserve(CapabilityIds.Num());
		for (const FString& CapabilityId : CapabilityIds)
		{
			RequestedCapabilityIds.Add(CapabilityId);
		}
		FDiscoveryBudget DiscoveryBudget(MoveTemp(IsCanceled));
		TArray<FCapability> RequestedCapabilities;
		for (FCapability& Discovered : DiscoverCapabilities(Settings, ECapabilityContent::Details, &RequestedCapabilityIds, Result.Warnings, DiscoveryBudget))
		{
			if (RequestedCapabilityIds.Contains(Discovered.Id))
			{
				RequestedCapabilities.Add(MoveTemp(Discovered));
			}
		}
		for (FCapability& Discovered : ApplyCapabilityResponseBudget(MoveTemp(RequestedCapabilities), ECapabilityContent::Details, Result.Warnings, DiscoveryBudget))
		{
			const FString CapabilityId = Discovered.Id;
			Result.Capabilities.Add(CapabilityId, MoveTemp(Discovered));
		}
		return Result;
	}
}

FString NormalizeDirectory(const FString& Directory)
{
	FString Normalized = FPaths::ConvertRelativePathToFull(Directory);
	FPaths::NormalizeDirectoryName(Normalized);
	return Normalized;
}

TArray<FString> NormalizeAgentPluginDirectories(const TArray<FString>& AgentPluginDirectories)
{
	TArray<FString> Normalized;
	Normalized.Reserve(AgentPluginDirectories.Num());
	for (const FString& AgentPluginDirectory : AgentPluginDirectories)
	{
		const FString Trimmed = AgentPluginDirectory.TrimStartAndEnd();
		if (Trimmed.IsEmpty())
		{
			continue;
		}
		const FString NormalizedDirectory = NormalizeDirectory(Trimmed);
		if (!Normalized.ContainsByPredicate([&NormalizedDirectory](const FString& ExistingDirectory) { return FPaths::IsSamePath(ExistingDirectory, NormalizedDirectory); }))
		{
			Normalized.Add(NormalizedDirectory);
		}
	}
	return Normalized;
}

FCapabilityListResult BuildCapabilityListing(const FDiscoverySettings& Settings, TFunction<bool()>&& IsCanceled)
{
	return Private::BuildCapabilityListingInternal(Settings, MoveTemp(IsCanceled));
}

FCapabilityDetailsResult BuildCapabilityDetails(const FDiscoverySettings& Settings, const TArray<FString>& CapabilityIds, TFunction<bool()>&& IsCanceled)
{
	return Private::BuildCapabilityDetailsInternal(Settings, CapabilityIds, MoveTemp(IsCanceled));
}

FDirectoryPreview PreviewAgentPluginDirectory(const FString& AgentPluginDirectory, TFunction<bool()>&& IsCanceled)
{
	FDirectoryPreview Preview;
	const FString Trimmed = AgentPluginDirectory.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		return Preview;
	}
	TArray<FCapability> Capabilities;
	Private::FDiscoveryBudget Budget(MoveTemp(IsCanceled));
	Private::ScanConfiguredAgentPluginDirectory(NormalizeDirectory(Trimmed), Private::ECapabilityContent::Summary, nullptr, Capabilities, Preview, Budget);
	Capabilities = Private::ResolveDuplicateCapabilities(MoveTemp(Capabilities), Preview.Warnings, Budget);
	Capabilities = Private::ApplyCapabilityResponseBudget(MoveTemp(Capabilities), Private::ECapabilityContent::Summary, Preview.Warnings, Budget);
	for (const FCapability& Capability : Capabilities)
	{
		if (Capability.Type == ECapabilityType::Skill)
		{
			Preview.Skills.Add(FCapabilitySummary{ Capability.Id, Capability.Reference, Capability.Description });
		}
		else if (Capability.Type == ECapabilityType::Agent)
		{
			Preview.Agents.Add(FCapabilitySummary{ Capability.Id, Capability.Reference, Capability.Description });
		}
	}
	return Preview;
}
}
