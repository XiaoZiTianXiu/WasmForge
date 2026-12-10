// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Interfaces/TypedElementDataStorageInterface.h"
#include "Folder.h"

#include "ActorFolderColumns.generated.h"

/**
 * Column that stores a constructed FFolder
 */
USTRUCT(meta = (DisplayName = "FFolder compatibility"))
struct UE_EXPERIMENTAL(5.8, "The TEDS+Folders integration is experimental and the API subject to change.") FFolderCompatibilityColumn final : public FEditorDataStorageColumn
{
	GENERATED_BODY()
	FFolder Folder;
};

/**
 * Event column that is added to a folder row for one frame when it is duplicated or pasted, to redirect to the new folder
 */
USTRUCT(meta = (DisplayName = "FFolder duplicate event"))
struct UE_EXPERIMENTAL(5.8, "The TEDS+Folders integration is experimental and the API subject to change.") FFolderDuplicateEventColumn final : public FEditorDataStorageColumn
{
	GENERATED_BODY()
	FFolder DuplicatedFolder;
};

/**
 * Column that stores the FFolder::FRootObject of the row's owning level / level instance / world.
 */
USTRUCT(meta = (DisplayName = "FFolder root object"))
struct UE_EXPERIMENTAL(5.8, "The TEDS+Folders integration is experimental and the API subject to change.") FRootObjectColumn final : public FEditorDataStorageColumn
{
	GENERATED_BODY()
	FFolder::FRootObject RootObject = FFolder::GetInvalidRootObject();
};

/**
 * Tag placed on folder rows whose visibility needs recomputing. Removed once the folder has been
 * processed by the PostOrder visibility walk.
 */
USTRUCT()
struct UE_EXPERIMENTAL(5.8, "The TEDS+Folders integration is experimental and the API subject to change.") FFolderVisibilityDirtyTag final : public FEditorDataStorageTag
{
	GENERATED_BODY()
};