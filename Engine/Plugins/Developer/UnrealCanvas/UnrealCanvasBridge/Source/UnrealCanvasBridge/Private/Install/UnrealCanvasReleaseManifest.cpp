// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Install/UnrealCanvasReleaseManifest.h"

#include "UnrealCanvasExternalNames.h"
#include "Dom/JsonObject.h"
#include "HAL/PlatformFileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/CString.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace UE::UnrealCanvasBridge
{
	namespace
	{
		/** The only manifest schema this plugin understands. */
		constexpr int32 SupportedManifestSchema = 1;

		/** A sha256 is exactly 64 hex characters. Anything else means a corrupt or
		 *  hand-edited manifest, and we would rather refuse than hand a bogus digest
		 *  to the bootstrap. */
		bool IsWellFormedSha256(const FString& Value)
		{
			if (Value.Len() != 64)
			{
				return false;
			}
			for (const TCHAR Char : Value)
			{
				if (!FChar::IsHexDigit(Char))
				{
					return false;
				}
			}
			return true;
		}

		/** One download serving every platform. */
		const TCHAR* AllPlatformsKey = TEXT("all");

		bool IsKnownPlatformKey(const FString& Key)
		{
			return Key == TEXT("windows-x64") || Key == TEXT("macos-arm64") ||
				Key == TEXT("linux-x64") || Key == AllPlatformsKey;
		}

		/** A dest is joined to an install root, so it must stay under it. The
		 *  dangerous case is an absolute path: FPaths::Combine, like pathlib,
		 *  discards the root when the second operand is absolute. The git side
		 *  rejects this inside resolve_dest; this is the same rule enforced on the
		 *  side that builds the command line, so neither has to trust the other. */

		bool ParseAssetPlatform(const TSharedPtr<FJsonObject>& Entry, FUnrealCanvasAssetPlatform& OutPlatform)
		{
			if (!Entry->TryGetStringField(TEXT("url"), OutPlatform.Url) ||
				!Entry->TryGetStringField(TEXT("sha256"), OutPlatform.Sha256) ||
				!Entry->TryGetStringField(TEXT("dest"), OutPlatform.Dest) ||
				OutPlatform.Url.IsEmpty() ||
				!IsWellFormedSha256(OutPlatform.Sha256) ||
				!IsSafeRelativeSubpath(OutPlatform.Dest))
			{
				return false;
			}

			double Size = 0.0;
			if (!Entry->TryGetNumberField(TEXT("size"), Size) || Size < 0.0)
			{
				return false;
			}
			OutPlatform.Size = static_cast<int64>(Size);

			const TSharedPtr<FJsonObject>* Extract = nullptr;
			if (!Entry->TryGetObjectField(TEXT("extract"), Extract) || !Extract || !Extract->IsValid())
			{
				return true;
			}

			double StripComponents = 0.0;
			if ((*Extract)->TryGetNumberField(TEXT("strip_components"), StripComponents))
			{
				OutPlatform.StripComponents = static_cast<int32>(StripComponents);
			}

			const TArray<TSharedPtr<FJsonValue>>* Keep = nullptr;
			if ((*Extract)->TryGetArrayField(TEXT("keep"), Keep) && Keep)
			{
				for (const TSharedPtr<FJsonValue>& Value : *Keep)
				{
					FString KeepEntry;
					// Keep entries are combined onto <Root>/<Dest> by DeriveFfmpegPath to
					// produce the ffmpeg path handed to the server as a binary to run, so
					// they are held to the same bar as Dest itself. Validating Dest alone is
					// not enough: FPaths::Combine discards everything before an absolute
					// operand, so an absolute keep entry replaces the validated prefix.
					if (!Value.IsValid() || !Value->TryGetString(KeepEntry) ||
						!IsSafeRelativeSubpath(KeepEntry))
					{
						return false;
					}
					OutPlatform.Keep.Add(MoveTemp(KeepEntry));
				}
			}
			return true;
		}

		/**
		 * True for an https URL made only of RFC 3986 URL characters, less the quote.
		 *
		 * The consent dialog passes the URL to FPlatformProcess::LaunchURL, and on
		 * Windows the default browser receives it as "%1" on a command line it re-splits,
		 * so a quote or a space would add arguments to the browser's own launch.
		 */
		bool IsSafeLinkUrl(const FString& Url)
		{
			if (!Url.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase) || Url.Len() <= 8)
			{
				return false;
			}

			for (const TCHAR Char : Url)
			{
				const bool bAllowed =
					(Char >= TEXT('a') && Char <= TEXT('z')) ||
					(Char >= TEXT('A') && Char <= TEXT('Z')) ||
					(Char >= TEXT('0') && Char <= TEXT('9')) ||
					FCString::Strchr(TEXT("-._~:/?#[]@!$&()*+,;=%"), Char) != nullptr;
				if (!bAllowed)
				{
					return false;
				}
			}
			return true;
		}

		bool ParseAssetGroup(const TSharedPtr<FJsonObject>& Object, FUnrealCanvasAssetGroup& OutGroup)
		{
			if (!Object->TryGetStringField(TEXT("id"), OutGroup.Id) ||
				!Object->TryGetStringField(TEXT("label"), OutGroup.Label) ||
				OutGroup.Id.IsEmpty() ||
				OutGroup.Label.IsEmpty())
			{
				return false;
			}
			Object->TryGetStringField(TEXT("summary"), OutGroup.Summary);

			// Display-only like an item's license page: a bad value costs the dialog its link.
			FString InfoUrl;
			if (Object->TryGetStringField(TEXT("info_url"), InfoUrl) && IsSafeLinkUrl(InfoUrl))
			{
				OutGroup.InfoUrl = MoveTemp(InfoUrl);
			}
			return true;
		}

		bool ParseAssetItem(const TSharedPtr<FJsonObject>& Object, FUnrealCanvasAssetItem& OutItem)
		{
			if (!Object->TryGetStringField(TEXT("id"), OutItem.Id) ||
				!Object->TryGetStringField(TEXT("label"), OutItem.Label) ||
				!Object->TryGetStringField(TEXT("scope"), OutItem.Scope) ||
				!Object->TryGetStringField(TEXT("kind"), OutItem.Kind) ||
				// Id is not merely a display key: it is joined with commas into the
				// quoted --only argument of the asset runner's command line, so it needs
				// the same refusal of quote characters as any other manifest string that
				// reaches a command line, plus a refusal of the comma that does the
				// joining. Label and Summary are display-only and never leave the UI.
				!IsSafeAssetId(OutItem.Id) ||
				OutItem.Label.IsEmpty())
			{
				return false;
			}
			Object->TryGetStringField(TEXT("summary"), OutItem.Summary);
			Object->TryGetStringField(TEXT("group"), OutItem.Group);
			Object->TryGetStringField(TEXT("license"), OutItem.License);

			// Display-only like Label, so a bad value costs the dialog its link rather
			// than costing the user the whole install.
			FString LicenseUrl;
			if (Object->TryGetStringField(TEXT("license_url"), LicenseUrl) && IsSafeLinkUrl(LicenseUrl))
			{
				OutItem.LicenseUrl = MoveTemp(LicenseUrl);
			}

			if (OutItem.Scope != TEXT("local") && OutItem.Scope != TEXT("shared"))
			{
				return false;
			}
			if (OutItem.Kind != TEXT("file") && OutItem.Kind != TEXT("archive"))
			{
				return false;
			}

			const TSharedPtr<FJsonObject>* Platforms = nullptr;
			if (!Object->TryGetObjectField(TEXT("platforms"), Platforms) || !Platforms || !Platforms->IsValid())
			{
				return false;
			}

			for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : (*Platforms)->Values)
			{
				const FString PlatformKey(Pair.Key);
				if (!IsKnownPlatformKey(PlatformKey))
				{
					return false;
				}

				const TSharedPtr<FJsonObject>* Entry = nullptr;
				if (!Pair.Value.IsValid() || !Pair.Value->TryGetObject(Entry) || !Entry || !Entry->IsValid())
				{
					return false;
				}

				FUnrealCanvasAssetPlatform Platform;
				if (!ParseAssetPlatform(*Entry, Platform))
				{
					return false;
				}
				OutItem.Platforms.Add(PlatformKey, MoveTemp(Platform));
			}

			if (OutItem.Platforms.Num() == 0)
			{
				return false;
			}

			// "all" already covers every platform, so a sibling key would make the
			// chosen descriptor depend on TMap iteration order.
			return !OutItem.Platforms.Contains(AllPlatformsKey) || OutItem.Platforms.Num() == 1;
		}
	}

	const FUnrealCanvasPlatformAsset* FUnrealCanvasReleaseInfo::FindPlatform(const FString& PlatformKey) const
	{
		return Platforms.Find(PlatformKey);
	}

	const FUnrealCanvasAssetItem* FUnrealCanvasReleaseInfo::FindAsset(const FString& Id) const
	{
		return Assets.FindByPredicate(
			[&Id](const FUnrealCanvasAssetItem& Item) { return Item.Id == Id; });
	}

	const FUnrealCanvasAssetGroup* FUnrealCanvasReleaseInfo::FindAssetGroup(const FString& Id) const
	{
		return AssetGroups.FindByPredicate(
			[&Id](const FUnrealCanvasAssetGroup& Group) { return Group.Id == Id; });
	}

	const FUnrealCanvasAssetPlatform* FUnrealCanvasAssetItem::FindPlatform(const FString& PlatformKey) const
	{
		// An empty key is how GetRunningPlatformKey() reports an unsupported
		// platform. Falling through to "all" there would offer downloads on a
		// platform the plugin refuses to install the server on.
		if (PlatformKey.IsEmpty())
		{
			return nullptr;
		}

		if (const FUnrealCanvasAssetPlatform* Exact = Platforms.Find(PlatformKey))
		{
			return Exact;
		}
		return Platforms.Find(AllPlatformsKey);
	}

	FString GetRunningPlatformKey()
	{
		// Gated on the CPU family as well as the OS, because the manifest offers one
		// architecture per OS and the payload is a native Rust binary. An arm64 build
		// handed to an Intel Mac does not run at all, so answering "macos-arm64"
		// there would trade the honest "no build for this platform" error for a
		// successful install that cannot be launched. Empty stays the signal for
		// "this machine has no build", which UnrealCanvasInstallDecision.cpp already
		// reports terminally.
#if PLATFORM_WINDOWS && PLATFORM_CPU_X86_FAMILY
		return TEXT("windows-x64");
#elif PLATFORM_MAC && PLATFORM_MAC_ARM64
		return TEXT("macos-arm64");
#elif PLATFORM_LINUX && PLATFORM_CPU_X86_FAMILY
		return TEXT("linux-x64");
#else
		return FString();
#endif
	}

	const TCHAR* GetServerExecutableName()
	{
#if PLATFORM_WINDOWS
		return UE::UnrealCanvas::ExternalNames::ServerExeName;
#else
		return UE::UnrealCanvas::ExternalNames::ServerName;
#endif
	}

	FString GetServerExecutablePath(const FString& VersionFolderPath)
	{
		return FPaths::Combine(VersionFolderPath, GetServerExecutableName());
	}

	bool IsSafeAssetId(const FString& Id)
	{
		if (Id.IsEmpty())
		{
			return false;
		}

		for (const TCHAR Char : Id)
		{
			const bool bAllowed =
				(Char >= TEXT('a') && Char <= TEXT('z')) ||
				(Char >= TEXT('A') && Char <= TEXT('Z')) ||
				(Char >= TEXT('0') && Char <= TEXT('9')) ||
				Char == TEXT('-') || Char == TEXT('_') || Char == TEXT('.');
			if (!bAllowed)
			{
				return false;
			}
		}
		return true;
	}

	bool IsSafeRelativeSubpath(const FString& Path)
	{
		if (Path.IsEmpty() || Path[0] == TEXT('/') || Path[0] == TEXT('\\'))
		{
			return false;
		}
		if (Path.Len() >= 2 && Path[1] == TEXT(':'))
		{
			return false;
		}

		// Path confinement is not the only job. Every string this gate guards is also
		// interpolated into a QUOTED child-process argument (see BeginInstall's --dest,
		// --zip), and CreateProc on Windows hands the assembled command line to the
		// child to re-split. A quote character therefore escapes its own argument and
		// appends new ones. That is not theoretical: argparse honours the LAST
		// occurrence of a repeated option, and --dest sits after --zip on the command
		// line, so a version of the form  v1" --zip "C:/evil.zip  overrides the very
		// --zip this validator confined, and with it the sha256 the manifest pinned.
		//
		// Control characters go too: a newline can split a command line or corrupt the
		// progress protocol the plugin parses back out of the child's stdout.
		for (const TCHAR Char : Path)
		{
			if (Char == TEXT('"') || Char == TEXT('\'') || Char == TEXT('`'))
			{
				return false;
			}
			if (Char < TEXT(' ') || Char == TCHAR(0x7F))
			{
				return false;
			}
		}

		TArray<FString> Components;
		Path.Replace(TEXT("\\"), TEXT("/")).ParseIntoArray(Components, TEXT("/"), /*InCullEmpty=*/true);
		return !Components.Contains(TEXT(".."));
	}

	TOptional<FUnrealCanvasReleaseInfo> ParseReleaseManifest(const FString& Json)
	{
		if (Json.IsEmpty())
		{
			return {};
		}

		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			return {};
		}

		int32 Schema = 0;
		if (!Root->TryGetNumberField(TEXT("schema"), Schema) || Schema != SupportedManifestSchema)
		{
			return {};
		}

		FUnrealCanvasReleaseInfo Info;
		if (!Root->TryGetStringField(TEXT("version"), Info.Version) ||
			!Root->TryGetStringField(TEXT("server_version"), Info.ServerVersion) ||
			Info.Version.IsEmpty() ||
			Info.ServerVersion.IsEmpty())
		{
			return {};
		}

		// Version is not just a label: the installer combines it onto the install root
		// to form the bootstrap's --dest, so it is held to the same bar as an asset
		// dest. Rejecting here rather than at that one sink keeps every future consumer
		// of Version safe by construction.
		if (!IsSafeRelativeSubpath(Info.Version))
		{
			return {};
		}
		Root->TryGetStringField(TEXT("commit_date"), Info.CommitDate);

		const TSharedPtr<FJsonObject>* Platforms = nullptr;
		if (!Root->TryGetObjectField(TEXT("platforms"), Platforms) || !Platforms || !Platforms->IsValid())
		{
			return {};
		}

		// FJsonObject::FStringType is UE::FSharedString here, not FString. Spelling
		// the pair as TPair<FString, ...> compiles a temporary per iteration, which
		// clang rejects under -Wrange-loop-construct.
		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : (*Platforms)->Values)
		{
			const TSharedPtr<FJsonObject>* Entry = nullptr;
			if (!Pair.Value.IsValid() || !Pair.Value->TryGetObject(Entry) || !Entry || !Entry->IsValid())
			{
				return {};
			}

			FUnrealCanvasPlatformAsset Asset;
			if (!(*Entry)->TryGetStringField(TEXT("zip"), Asset.Zip) ||
				!(*Entry)->TryGetStringField(TEXT("sha256"), Asset.Sha256) ||
				// Zip is combined onto <PluginDir>/Binaries to pick the archive the
				// installer hashes and extracts, so an absolute or traversing value would
				// have it read an archive from outside the plugin entirely.
				!IsSafeRelativeSubpath(Asset.Zip) ||
				!IsWellFormedSha256(Asset.Sha256))
			{
				return {};
			}
			(*Entry)->TryGetStringField(TEXT("source_asset"), Asset.SourceAsset);

			double Size = 0.0;
			if ((*Entry)->TryGetNumberField(TEXT("size"), Size))
			{
				Asset.Size = static_cast<int64>(Size);
			}

			Info.Platforms.Add(FString(Pair.Key), MoveTemp(Asset));
		}

		if (Info.Platforms.Num() == 0)
		{
			return {};
		}

		// An absent "assets" block is the normal case for every release up to
		// v0.9.0 and must keep parsing. Present-but-malformed is a different thing:
		// it means the deploy pipeline wrote something this plugin does not
		// understand, and installing the subset we happened to recognise would be
		// worse than refusing.
		if (Root->HasField(TEXT("assets")))
		{
			const TSharedPtr<FJsonObject>* Assets = nullptr;
			if (!Root->TryGetObjectField(TEXT("assets"), Assets) || !Assets || !Assets->IsValid())
			{
				return {};
			}

			const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
			if (!(*Assets)->TryGetArrayField(TEXT("items"), Items) || !Items)
			{
				return {};
			}

			for (const TSharedPtr<FJsonValue>& Value : *Items)
			{
				const TSharedPtr<FJsonObject>* Object = nullptr;
				if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !Object->IsValid())
				{
					return {};
				}

				FUnrealCanvasAssetItem Item;
				if (!ParseAssetItem(*Object, Item) || Info.FindAsset(Item.Id))
				{
					return {};
				}
				Info.Assets.Add(MoveTemp(Item));
			}

			// Absent in manifests that predate groups, like the assets block itself in
			// older ones, and malformed only when the deploy wrote something unknown.
			if ((*Assets)->HasField(TEXT("groups")))
			{
				const TArray<TSharedPtr<FJsonValue>>* Groups = nullptr;
				if (!(*Assets)->TryGetArrayField(TEXT("groups"), Groups) || !Groups)
				{
					return {};
				}

				for (const TSharedPtr<FJsonValue>& Value : *Groups)
				{
					const TSharedPtr<FJsonObject>* Object = nullptr;
					if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !Object->IsValid())
					{
						return {};
					}

					FUnrealCanvasAssetGroup Group;
					if (!ParseAssetGroup(*Object, Group) || Info.FindAssetGroup(Group.Id))
					{
						return {};
					}
					Info.AssetGroups.Add(MoveTemp(Group));
				}
			}
		}

		return Info;
	}

	FString GetReleaseManifestPath()
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealCanvasBridge"));
		if (!Plugin.IsValid())
		{
			return FString();
		}
		return FPaths::Combine(Plugin->GetBaseDir(), TEXT("Binaries"), UE::UnrealCanvas::ExternalNames::ReleaseManifestName);
	}

	TOptional<FUnrealCanvasReleaseInfo> LoadReleaseManifest()
	{
		const FString Path = GetReleaseManifestPath();
		if (Path.IsEmpty() || !FPaths::FileExists(Path))
		{
			return {};
		}

		FString Json;
		if (!FFileHelper::LoadFileToString(Json, *Path))
		{
			return {};
		}
		return ParseReleaseManifest(Json);
	}

	FString GetBuildManifestPath(const FString& VersionFolderPath)
	{
		if (!VersionFolderPath.IsEmpty())
		{
			const FString OwnPath = FPaths::Combine(VersionFolderPath, UE::UnrealCanvas::ExternalNames::ReleaseManifestName);
			if (FPaths::FileExists(OwnPath))
			{
				return OwnPath;
			}
		}
		return GetReleaseManifestPath();
	}

	TOptional<FUnrealCanvasReleaseInfo> LoadBuildManifest(const FString& VersionFolderPath)
	{
		const FString Path = GetBuildManifestPath(VersionFolderPath);
		FString Json;
		if (Path.IsEmpty() || !FFileHelper::LoadFileToString(Json, *Path))
		{
			return {};
		}
		return ParseReleaseManifest(Json);
	}
}
