// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LoreSourceControlRevision.h"
#include "LoreSourceControlUtils.h"
#include "LoreSourceControlAPI.h"
#include "Logging/MessageLog.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "ISourceControlModule.h"

#define LOCTEXT_NAMESPACE "LoreSourceControl"

FLoreSourceControlRevision:: FLoreSourceControlRevision()
	: FileSize(0)
	, SnapshotNumber(0)
	, SnapshotCreatedAt(0)
{
}

bool FLoreSourceControlRevision::Get(FString& InOutFilename, EConcurrency::Type InConcurrency) const
{
	// If a filename for the temp file wasn't supplied generate a unique-ish one
	if (InOutFilename.Len() == 0)
	{
		// Create the diff dir if we don't already have it (Lore won't)
		IFileManager::Get().MakeDirectory(*FPaths::DiffDir(), true);
		
		// Create a unique temp file name based on the unique snapshot id
		const FString TempId = FPaths::MakeValidFileName(SnapshotId).Left(6);
		const FString TempFileName = FString::Printf(TEXT("%stemp-rev%llu-%s-%s"), *FPaths::DiffDir(), SnapshotNumber, *TempId, *FPaths::GetCleanFilename(FileName));

		InOutFilename = FPaths::ConvertRelativePathToFull(TempFileName);
	}

	if (FileAction == TEXT("delete"))
	{
		IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
		if (PlatformFile.FileExists(*InOutFilename))
		{
			return PlatformFile.DeleteFile(*InOutFilename);
		}
		else
		{
			return true;
		}
	}
	else
	{
		const FString DiffDir = FPaths::ConvertRelativePathToFull(FPaths::DiffDir());

		IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
		if (PlatformFile.FileExists(*InOutFilename) &&
			PlatformFile.FileSize(*InOutFilename) != 0 &&
			FPaths::IsUnderDirectory(InOutFilename, DiffDir))
		{
			// If the temp file already exists, reuse it directly
			return true;
		}
		else
		{
			const FString RepositoryRoot = LoreSourceControlUtils::FindRepositoryRoot(FileName);
			const FString& Revision = SnapshotId;
			const FString& File = FileName;
			const FString& Destination = InOutFilename;

			TArray<FString> Messages;
			TArray<FString> Warnings;
			TArray<FString> Errors;
			bool bCommandSuccessful = false;

			if (RepositoryRoot.IsEmpty())
			{
				FText Error = NSLOCTEXT("LoreSourceControlProvider", "LoreProjectMissing", "The Lore project is not initialized.");
				Errors.Add(Error.ToString());
			}
			else
			{
				bCommandSuccessful = LoreSourceControlAPI::RunFileWriteByPath(RepositoryRoot, Revision, File, Destination, Messages, Warnings, Errors);
			}

			for (auto Iter(Errors.CreateConstIterator()); Iter; Iter++)
			{
				FMessageLog("SourceControl").Error(FText::FromString(*Iter));
			}
			for (auto Iter(Warnings.CreateConstIterator()); Iter; Iter++)
			{
				FMessageLog("SourceControl").Warning(FText::FromString(*Iter));
			}

			return bCommandSuccessful;
		}
	}
}

bool FLoreSourceControlRevision::GetAnnotated(TArray<FAnnotationLine>& OutLines) const
{
	return false;
}

bool FLoreSourceControlRevision::GetAnnotated(FString& InOutFilename) const
{
	return false;
}

const FString& FLoreSourceControlRevision::GetFilename() const
{
	return FileName;
}

int32 FLoreSourceControlRevision::GetRevisionNumber() const
{
	return StaticCast<int32>(SnapshotNumber);
}

const FString& FLoreSourceControlRevision::GetRevision() const
{
	return Snapshot;
}

const FString& FLoreSourceControlRevision::GetDescription() const
{
	return SnapshotMessage;
}

const FString& FLoreSourceControlRevision::GetUserName() const
{
	return SnapshotCommittedBy.IsEmpty() ? SnapshotCreatedBy : SnapshotCommittedBy;
}

const FString& FLoreSourceControlRevision::GetClientSpec() const
{
	static FString EmptyString(TEXT(""));
	return EmptyString;
}

const FString& FLoreSourceControlRevision::GetAction() const
{
	return FileAction;
}

TSharedPtr<ISourceControlRevision, ESPMode::ThreadSafe> FLoreSourceControlRevision::GetBranchSource() const
{
	return nullptr;
}

const FDateTime& FLoreSourceControlRevision::GetDate() const
{
	return SnapshotCreatedAt;
}

int32 FLoreSourceControlRevision::GetCheckInIdentifier() const
{
	return StaticCast<int32>(SnapshotNumber);
}

int32 FLoreSourceControlRevision::GetFileSize() const
{
	return StaticCast<int32>(FileSize);
}

#undef LOCTEXT_NAMESPACE
