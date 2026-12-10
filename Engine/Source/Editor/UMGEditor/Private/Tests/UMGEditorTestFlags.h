// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "Engine/Engine.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Subsystems/EditorAssetSubsystem.h"
#include "Templates/UniquePtr.h"

namespace UE::UMGEditor::Tests
{
	const auto Flags =
		EAutomationTestFlags::EditorContext |
		EAutomationTestFlags::ProductFilter |
		EAutomationTestFlags::CriticalPriority;

	/** The sandbox's name, which names its mounted root. */
	constexpr const TCHAR* SandboxName = TEXT("UMGEditorTest");

	/** Folder, with a trailing slash, that test assets are created in while a mount point is registered. */
	static const FString TestMountPoint = FString(TEXT("/")) + SandboxName + TEXT("/");

	/**
	 * RAII writable, mounted content root for fixture assets the tests create.
	 *
	 * Mounts /UMGEditorTest/ on the project's automation-transient dir, which is the one location
	 * UWidgetBlueprintOperationUtils's path validation accepts outside the project's real content roots, and
	 * deletes the whole mounted folder on destruction. Nothing is ever saved, so cleanup acts on
	 * in-memory packages only.
	 */
	class FTestAssetSandbox
	{
	public:
		explicit FTestAssetSandbox(const TCHAR* MountPointName)
			: MountPoint(FString::Printf(TEXT("/%s/"), MountPointName))
		{
			MountDir = FPaths::AutomationTransientDir() / MountPointName;
			IFileManager::Get().MakeDirectory(*MountDir, /*Tree=*/true);
			FPackageName::RegisterMountPoint(MountPoint, MountDir);
		}

		~FTestAssetSandbox()
		{
			// Re-resolves the mounted folder's contents at call time rather than deleting a
			// long-held raw object list that GC could have invalidated out from under us.
			if (UEditorAssetSubsystem* EditorAssetSubsystem =
				GEditor ? GEditor->GetEditorSubsystem<UEditorAssetSubsystem>() : nullptr)
			{
				EditorAssetSubsystem->DeleteDirectory(MountPoint);
			}
			// Collect the deleted packages before the root goes away; unmounting with packages
			// still live under it makes later name resolution fail for the rest of the run.
			GEngine->ForceGarbageCollection(true);
			FPackageName::UnRegisterMountPoint(MountPoint, MountDir);
		}

		FTestAssetSandbox(const FTestAssetSandbox&) = delete;
		FTestAssetSandbox& operator=(const FTestAssetSandbox&) = delete;

	private:
		FString MountPoint;
		FString MountDir;
	};

	inline TUniquePtr<FTestAssetSandbox>& TestSandbox()
	{
		static TUniquePtr<FTestAssetSandbox> Sandbox;
		return Sandbox;
	}

	/** Mounts TestMountPoint as a fresh sandbox for test assets. */
	inline void RegisterTestMountPoint()
	{
		TestSandbox().Reset();
		TestSandbox() = MakeUnique<FTestAssetSandbox>(SandboxName);
	}

	/** Deletes the sandbox's assets and unmounts it. */
	inline void UnregisterTestMountPoint()
	{
		TestSandbox().Reset();
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
