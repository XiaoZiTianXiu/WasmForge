// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorSubsystem.h"

#include "MetaSoundToolsetSubsystem.generated.h"

class UMetaSoundBuilderBase;

/**
 * A builder attached to an asset on disk, and the asset it writes back to.
 *
 * The builder is pinned alongside the path so an external unregister and re-register under the same
 * name is caught rather than saving the wrong asset.
 */
USTRUCT()
struct FMetaSoundToolsetAttachment
{
	GENERATED_BODY()

	UPROPERTY()
	FString AssetPath;

	UPROPERTY()
	TObjectPtr<UObject> Asset;

	UPROPERTY()
	TObjectPtr<UMetaSoundBuilderBase> Builder;
};

/**
 * Holds the builder-to-asset attachments the authoring toolset commits through.
 *
 * A subsystem rather than a file-static because the attachments own UObject references: an
 * unregistered builder has no other strong reference and is collected out from under the caller.
 * UPROPERTY on a live subsystem is what roots them.
 */
UCLASS()
class UMetaSoundToolsetSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	static UMetaSoundToolsetSubsystem* Get();

	void RegisterAttachment(FName BuilderName, const FString& AssetPath, UObject* Asset,
		UMetaSoundBuilderBase* Builder);

	const FMetaSoundToolsetAttachment* FindAttachment(FName BuilderName) const;

	void DropAttachment(FName BuilderName);

	/**
	 * Calls Modify() on the attached asset; no-op when the builder has none.
	 *
	 * Builder mutations do not dirty the owning package by themselves, so without this the editor
	 * shows no unsaved changes and undo has nothing recorded. The commit path saves regardless, so
	 * a save does not depend on it. Must stay toolset-side: builder consumers that run outside the
	 * editor must not dirty packages.
	 */
	void MarkDirty(FName BuilderName);

private:
	UPROPERTY()
	TMap<FName, FMetaSoundToolsetAttachment> Attachments;
};
