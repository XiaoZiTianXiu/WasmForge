// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasResultPasses.h"

#include "Dom/JsonObject.h"
#include "UnrealCanvasFileTypes.h"
#include "Misc/Paths.h"

namespace UnrealCanvasResultPasses
{
	FString PassIdForFile(const FString& Path)
	{
		// FPaths::GetBaseFilename splits on both separators and drops the extension, which is the
		// whole of the web's `baseName`. Not lowercased: the id is shown to the user as the tab's
		// label ("Beauty", not "beauty"), and comparisons below lowercase at the point of comparison.
		return FPaths::GetBaseFilename(Path);
	}

	bool IsPassFile(const FString& Path)
	{
		if (UnrealCanvasFileTypes::KindFromPath(Path) == EUnrealCanvasMediaKind::Image)
		{
			return true;
		}

		if (UnrealCanvasFileTypes::GetExtension(Path) != TEXT("webm"))
		{
			return false;
		}

		// The sidecar exclusion. `foo.webm` and `foo_original.mp4` are one video, and the `.mp4` is
		// already excluded by the extension test above -- but a `_original.webm` does occur, and
		// admitting it would put a two-tab picker on an ordinary single-video result.
		return !PassIdForFile(Path).EndsWith(TEXT("_original"), ESearchCase::CaseSensitive);
	}

	TArray<FString> ListPassIds(const TArray<FString>& Files)
	{
		TArray<FString> Ids;
		for (const FString& File : Files)
		{
			if (!IsPassFile(File))
			{
				continue;
			}

			const FString Id = PassIdForFile(File);
			if (!Id.IsEmpty())
			{
				// AddUnique rather than Add: a result whose files list repeats a path -- which happens
				// when `_outputValues` names the same file the cache entry already found -- would
				// otherwise grow a duplicate tab that switches to itself.
				Ids.AddUnique(Id);
			}
		}

		return Ids;
	}

	FString ResolvePassFile(const TArray<FString>& Files, const FString& PassId)
	{
		FString FirstPassFile;
		for (const FString& File : Files)
		{
			if (!IsPassFile(File))
			{
				continue;
			}

			if (FirstPassFile.IsEmpty())
			{
				FirstPassFile = File;
			}

			if (!PassId.IsEmpty() && PassIdForFile(File).Equals(PassId, ESearchCase::IgnoreCase))
			{
				return File;
			}
		}

		return FirstPassFile;
	}

	FString ResolvePassIdForPin(
		const TSharedPtr<FJsonObject>& VersionJson,
		const FString& PinId,
		const FString& PinName)
	{
		const TSharedPtr<FJsonObject>* Metadata = nullptr;
		if (VersionJson.IsValid() && VersionJson->TryGetObjectField(TEXT("metadata"), Metadata) && Metadata)
		{
			const TSharedPtr<FJsonObject>* OutputValues = nullptr;
			if ((*Metadata)->TryGetObjectField(TEXT("_outputValues"), OutputValues) && OutputValues)
			{
				// Name first, id second -- see the header. Both are tried before the fallback because a
				// document written by an older adapter carries only the id key.
				for (const FString& Key : {PinName, PinId})
				{
					FString Raw;
					if (!Key.IsEmpty() && (*OutputValues)->TryGetStringField(Key, Raw) && !Raw.IsEmpty())
					{
						const FString Id = PassIdForFile(Raw);
						if (!Id.IsEmpty())
						{
							return Id;
						}
					}
				}
			}
		}

		return PinName;
	}
}
