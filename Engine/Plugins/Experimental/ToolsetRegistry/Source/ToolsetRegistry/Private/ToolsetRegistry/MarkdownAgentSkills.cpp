// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// UE 5.9: Markdown agent skills. This file is 5.9-only (not in UE6).

#include "ToolsetRegistry/MarkdownAgentSkills.h"

#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"

namespace UE::ToolsetRegistry::MarkdownSkills
{
	namespace Private
	{
		struct FRoot
		{
			FString Directory;
			FString Prefix;
		};

		FCriticalSection ExtraRootsLock;
		TArray<FRoot> ExtraRoots;

		TArray<FRoot> GetRoots()
		{
			TArray<FRoot> Roots;
			for (const TSharedRef<IPlugin>& Plugin : IPluginManager::Get().GetEnabledPlugins())
			{
				Roots.Add({ FPaths::Combine(Plugin->GetBaseDir(), TEXT("Skills")), Plugin->GetName() });
			}
			// Platform skills: Engine/Platforms/<Platform>/Skills/<name>/SKILL.md -> /Skills/Platforms/<Platform>/<name>. A platform
			// is not a plugin, so its skills need their own root; keeping them under the platform keeps platforms separable.
			TArray<FString> PlatformDirs;
			IFileManager::Get().FindFiles(PlatformDirs, *FPaths::Combine(FPaths::EngineDir(), TEXT("Platforms"), TEXT("*")), /*Files*/ false, /*Directories*/ true);
			PlatformDirs.Sort();
			for (const FString& Platform : PlatformDirs)
			{
				Roots.Add({ FPaths::Combine(FPaths::EngineDir(), TEXT("Platforms"), Platform, TEXT("Skills")), FString::Printf(TEXT("Platforms/%s"), *Platform) });
			}
			// Engine skills (A3b): Engine/Extras/AgentTools/Skills/<name>/SKILL.md -> /Skills/Engine/<name>; listed before the
			// AgentTools root so a file is listed once, under its short key.
			Roots.Add({ FPaths::Combine(FPaths::EngineDir(), TEXT("Extras"), TEXT("AgentTools"), TEXT("Skills")), TEXT("Engine") });
			Roots.Add({ FPaths::Combine(FPaths::EngineDir(), TEXT("Extras"), TEXT("AgentTools")), TEXT("Engine/AgentTools") });
			if (FPaths::IsProjectFilePathSet())
			{
				Roots.Add({ FPaths::Combine(FPaths::ProjectDir(), TEXT("Skills")), TEXT("Project") });
			}
			FScopeLock Lock(&ExtraRootsLock);
			Roots.Append(ExtraRoots);
			return Roots;
		}

		FString Normalize(const FString& Path)
		{
			FString Result = FPaths::ConvertRelativePathToFull(Path);
			FPaths::NormalizeFilename(Result);
			return Result;
		}
	}

	bool IsMarkdownSkillKey(const FString& Key)
	{
		return Key.StartsWith(KeyPrefix, ESearchCase::CaseSensitive); // "/skills/..." class paths still reach LoadObject
	}

	void ParseSkillText(const FString& Text, FString& OutName, FString& OutDescription, FString& OutBody)
	{
		OutName.Reset();
		OutDescription.Reset();
		TArray<FString> Lines;
		Text.ParseIntoArrayLines(Lines, /*bCullEmpty*/ false);
		int32 BodyStart = 0;
		if (Lines.Num() > 0 && Lines[0].TrimEnd() == TEXT("---"))
		{
			for (int32 Index = 1; Index < Lines.Num(); ++Index)
			{
				const FString Line = Lines[Index].TrimEnd();
				if (Line == TEXT("---"))
				{
					BodyStart = Index + 1;
					break;
				}
				FString Field, Value;
				if (Line.Split(TEXT(":"), &Field, &Value))
				{
					Value = Value.TrimStartAndEnd();
					if (Value.Len() >= 2 && ((Value.StartsWith(TEXT("\"")) && Value.EndsWith(TEXT("\""))) || (Value.StartsWith(TEXT("'")) && Value.EndsWith(TEXT("'")))))
					{
						Value = Value.Mid(1, Value.Len() - 2);
					}
					if (Field.TrimStartAndEnd() == TEXT("name"))
					{
						OutName = Value;
					}
					else if (Field.TrimStartAndEnd() == TEXT("description"))
					{
						OutDescription = Value;
					}
				}
			}
		}
		if (OutDescription.IsEmpty())
		{
			// No frontmatter description: the first line of prose.
			for (int32 Index = BodyStart; Index < Lines.Num(); ++Index)
			{
				const FString Line = Lines[Index].TrimStartAndEnd();
				if (!Line.IsEmpty() && !Line.StartsWith(TEXT("#")))
				{
					OutDescription = Line;
					break;
				}
			}
		}
		OutBody = FString::Join(TArrayView<const FString>(Lines).RightChop(BodyStart), TEXT("\n"));
	}

	FString ResolveRelativeLinks(const FString& Text, const FString& BaseDirectory)
	{
		// Rewrites the target of every Markdown link "](target)" that is a relative path.
		FString Result;
		Result.Reserve(Text.Len());
		int32 Cursor = 0;
		while (true)
		{
			const int32 Open = Text.Find(TEXT("]("), ESearchCase::CaseSensitive, ESearchDir::FromStart, Cursor);
			if (Open == INDEX_NONE)
			{
				break;
			}
			const int32 TargetStart = Open + 2;
			const int32 Close = Text.Find(TEXT(")"), ESearchCase::CaseSensitive, ESearchDir::FromStart, TargetStart);
			if (Close == INDEX_NONE)
			{
				break;
			}
			Result += Text.Mid(Cursor, TargetStart - Cursor);
			const FString Target = Text.Mid(TargetStart, Close - TargetStart);
			const bool bAbsolute = Target.IsEmpty() || Target.StartsWith(TEXT("#")) || Target.Contains(TEXT("://"))
				|| Target.StartsWith(TEXT("/")) || Target.StartsWith(TEXT("mailto:")) || (Target.Len() > 1 && Target[1] == TEXT(':'))
				|| Target.Contains(TEXT(" "));
			if (bAbsolute)
			{
				Result += Target;
			}
			else
			{
				FString Path = Target, Anchor;
				Target.Split(TEXT("#"), &Path, &Anchor);
				FString Full = FPaths::Combine(BaseDirectory, Path.IsEmpty() ? Target : Path);
				FPaths::CollapseRelativeDirectories(Full);
				Result += Full;
				if (!Anchor.IsEmpty())
				{
					Result += TEXT("#") + Anchor;
				}
			}
			Cursor = Close;
		}
		Result += Text.Mid(Cursor);
		return Result;
	}

	TArray<FMarkdownSkill> Discover()
	{
		TArray<FMarkdownSkill> Skills;
		TSet<FString> SeenKeys;
		TSet<FString> SeenFiles;
		for (const Private::FRoot& Root : Private::GetRoots())
		{
			const FString RootDir = Private::Normalize(Root.Directory);
			if (!IFileManager::Get().DirectoryExists(*RootDir))
			{
				continue;
			}
			TArray<FString> Files;
			IFileManager::Get().FindFilesRecursive(Files, *RootDir, TEXT("SKILL.md"), /*Files*/ true, /*Directories*/ false);
			Files.Sort();
			for (const FString& File : Files)
			{
				FString RelativeDir = FPaths::GetPath(Private::Normalize(File));
				if (!FPaths::MakePathRelativeTo(RelativeDir, *(RootDir + TEXT("/"))))
				{
					continue;
				}
				FString Key = FString(KeyPrefix) + Root.Prefix;
				if (!RelativeDir.IsEmpty() && RelativeDir != TEXT("."))
				{
					Key += TEXT("/") + RelativeDir;
				}
				if (SeenKeys.Contains(Key) || SeenFiles.Contains(Private::Normalize(File)))
				{
					continue;
				}
				FString Text;
				if (!FFileHelper::LoadFileToString(Text, *File))
				{
					continue;
				}
				FMarkdownSkill Skill;
				FString Body;
				ParseSkillText(Text, Skill.Name, Skill.Description, Body);
				Skill.Key = Key;
				Skill.File = Private::Normalize(File);
				SeenKeys.Add(Key);
				SeenFiles.Add(Skill.File);
				Skills.Add(MoveTemp(Skill));
			}
		}
		return Skills;
	}

	TOptional<FString> LoadInstructions(const FString& Key)
	{
		if (!IsMarkdownSkillKey(Key))
		{
			return {};
		}
		for (const FMarkdownSkill& Skill : Discover())
		{
			if (Skill.Key == Key)
			{
				FString Text;
				if (!FFileHelper::LoadFileToString(Text, *Skill.File))
				{
					return {};
				}
				FString Name, Description, Body;
				ParseSkillText(Text, Name, Description, Body);
				const FString BaseDirectory = FPaths::GetPath(Skill.File);
				return FString::Printf(TEXT("Skill file: %s\nRelative links below are resolved against %s.\n\n%s"),
					*Skill.File, *BaseDirectory, *ResolveRelativeLinks(Body, BaseDirectory));
			}
		}
		return {};
	}

	void AddSearchRoot(const FString& Directory, const FString& Prefix)
	{
		FScopeLock Lock(&Private::ExtraRootsLock);
		Private::ExtraRoots.Add({ Directory, Prefix });
	}

	void RemoveSearchRoot(const FString& Directory)
	{
		FScopeLock Lock(&Private::ExtraRootsLock);
		Private::ExtraRoots.RemoveAll([&Directory](const Private::FRoot& Root) { return Root.Directory == Directory; });
	}
}
