// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "HAL/FileManager.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Templates/UnrealTemplate.h"

namespace UE
{

/** Creates an empty directory for the lifetime of the scope, deleting it and its contents on exit.
 * If the given path already exists, its contents are deleted!
 */
class FScopedTemporaryDirectory
{
public:
	explicit FScopedTemporaryDirectory(const FString& InPath)
		: Path(InPath)
	{
		IFileManager& FileManager = IFileManager::Get();
		FileManager.DeleteDirectory(*Path, /* bRequireExists */ false, /* bTree */ true);
		if (!FileManager.MakeDirectory(*Path, /* bTree */ true))
		{
			Path.Empty();
		}
	}

	/** Creates a uniquely-named directory under ProjectSavedDir()/Temp. */
	FScopedTemporaryDirectory()
		: FScopedTemporaryDirectory(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Temp"), FGuid::NewGuid().ToString()))
	{
	}

	FScopedTemporaryDirectory(FScopedTemporaryDirectory&& In)
		: Path(MoveTemp(In.Path))
	{
	}

	FScopedTemporaryDirectory& operator=(FScopedTemporaryDirectory&& Other) noexcept
	{
		if (this == &Other)
		{
			return *this;
		}
		this->~FScopedTemporaryDirectory();
		new (this)FScopedTemporaryDirectory(MoveTemp(Other));
		return *this;
	}

	~FScopedTemporaryDirectory()
	{
		if (IsValid())
		{
			IFileManager::Get().DeleteDirectory(*Path, /* bRequireExists */ false, /* bTree */ true);
		}
	}

	const FString& GetPath() const
	{
		return Path;
	}

	bool IsValid() const
	{
		return !Path.IsEmpty();
	}

private:
	FString Path;
};

}
