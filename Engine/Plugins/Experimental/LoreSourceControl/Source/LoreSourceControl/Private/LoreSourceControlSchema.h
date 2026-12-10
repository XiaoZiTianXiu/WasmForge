// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Serialization/JsonSerializerMacros.h"

// This should be in sync with the schema's within LoreCLI.
// Not everything needs to be included - only that what's being used by LoreUE.

namespace LoreSchema
{

struct FUser : public FJsonSerializable
{
	BEGIN_JSON_SERIALIZER
		JSON_SERIALIZE("id", Id);
		JSON_SERIALIZE("display_name", DisplayName);
	END_JSON_SERIALIZER

	FString Id;
	FString DisplayName;
};

struct FProject : public FJsonSerializable
{
	BEGIN_JSON_SERIALIZER
		JSON_SERIALIZE("id", Id);
		JSON_SERIALIZE("name", Name);
		JSON_SERIALIZE("created_by", CreatedBy);
		JSON_SERIALIZE("created_by_id", CreatedById);
		JSON_SERIALIZE("created_at", CreatedAt);
	END_JSON_SERIALIZER

	FString Id;
	FString Name;
	FString CreatedBy;
	FString CreatedById;
	FDateTime CreatedAt;
};

struct FSnapshot : public FJsonSerializable
{
	BEGIN_JSON_SERIALIZER
		JSON_SERIALIZE("id", Id);
		JSON_SERIALIZE("message", Message);
		JSON_SERIALIZE("created_by", CreatedBy);
		JSON_SERIALIZE("created_by_id", CreatedById);
		JSON_SERIALIZE("created_at", CreatedAt);
		JSON_SERIALIZE("sequence", Sequence);
		JSON_SERIALIZE("size", Size);
		JSON_SERIALIZE("is_skipped", bIsSkipped);
		JSON_SERIALIZE("promoted_from_sequence", PromotedFromSequence);
	END_JSON_SERIALIZER

	FString Id;
	FString Message;
	FString CreatedBy;
	FString CreatedById;
	FDateTime CreatedAt;
	int64 Sequence;
	int64 Size;
	int64 PromotedFromSequence;
	bool bIsSkipped;

	FString BranchId;				// Unused by URCv1 so not part of the Json schema.

	FString ParentIdSelf;			// Unused by URCv1 so not part of the Json schema.
	FString ParentIdMerge;			// Unused by URCv1 so not part of the Json schema.

	FString CommittedBy;			// Unused by URCv1 so not part of the Json schema.
	FString CommittedById;			// Unused by URCv1 so not part of the Json schema.

	FString MergedBy;				// Unused by URCv1 so not part of the Json schema.
	FString MergedById;				// Unused by URCv1 so not part of the Json schema.

	FString PromotedFromId;			// Unused by URCv1 so not part of the Json schema.

	FString CompatibilityVersion;	// Unusued by URCv1 so not part of the Json schema.
};

struct FAsset : public FJsonSerializable
{
	BEGIN_JSON_SERIALIZER
		JSON_SERIALIZE("asset_name", AssetName);
		JSON_SERIALIZE("asset_class", AssetClass);
		JSON_SERIALIZE("file_path", FilePath);
		JSON_SERIALIZE("file_size", Size);
		JSON_SERIALIZE("snapshot_state", SnapshotState);
	END_JSON_SERIALIZER

	FString AssetName;
	FString AssetClass;
	FString FilePath;
	int64 Size;
	FString SnapshotState;
};

struct FCheckoutStates : public FJsonSerializable
{
	BEGIN_JSON_SERIALIZER
		JSON_SERIALIZE("timestamp", Timestamp);
		JSON_SERIALIZE("latest_snapshot_id", LatestSnapshotId);
		JSON_SERIALIZE("latest_snapshot_sequence", LatestSnapshotSequence);
		JSON_SERIALIZE_ARRAY("paths", Paths);
		JSON_SERIALIZE_ARRAY("flags", Flags);
	END_JSON_SERIALIZER

	FString Timestamp;
	FString LatestSnapshotId;
	int64 LatestSnapshotSequence;
	TArray<FString> Paths;
	TArray<int32> Flags;
};

struct FProgress : public FJsonSerializable
{
	BEGIN_JSON_SERIALIZER
		JSON_SERIALIZE("message", Message);
		JSON_SERIALIZE("cur_ticks", CurTicks);
		JSON_SERIALIZE("max_ticks", MaxTicks);
		JSON_SERIALIZE("child", Child);
		JSON_SERIALIZE("is_progress", bIsValid);
	END_JSON_SERIALIZER

	FString Message;
	int64 CurTicks;
	int64 MaxTicks;
	FString Child;
	bool bIsValid = false;
};

struct FState : public FJsonSerializable
{
	BEGIN_JSON_SERIALIZER
		JSON_SERIALIZE("project_id", ProjectId);
		JSON_SERIALIZE("snapshot_id", SnapshotId);
		JSON_SERIALIZE("snapshot_sequence", SnapshotSequence);
		JSON_SERIALIZE("exclusive_globs", ExclusiveGlobs);
		JSON_SERIALIZE("mergeable_globs", MergeableGlobs);
		JSON_SERIALIZE("is_rewound", bIsRewound);
	END_JSON_SERIALIZER

	FString ProjectId;
	FString SnapshotId;
	int64 SnapshotSequence;
	FString ExclusiveGlobs;
	FString MergeableGlobs;
	bool bIsRewound;
};

struct FMetadata : public FJsonSerializable
{
	struct FTag : public FJsonSerializable
	{
		BEGIN_JSON_SERIALIZER
			JSON_SERIALIZE("name", Name);
			JSON_SERIALIZE("value", Value);
		END_JSON_SERIALIZER

		FString Name;
		FString Value;
	};

	struct FExtended : public FJsonSerializable
	{
		BEGIN_JSON_SERIALIZER
			JSON_SERIALIZE_OBJECT_SERIALIZABLE("created_by", User);
			JSON_SERIALIZE("file_size", FileSize);
			JSON_SERIALIZE("snapshot_sequence", SnapshotSequence);
			JSON_SERIALIZE("snapshot_id", SnapshotId);
			JSON_SERIALIZE("snapshot_description", SnapshotDescription);
			JSON_SERIALIZE("branch_id", BranchId);
			JSON_SERIALIZE("branch_name", BranchName);
			JSON_SERIALIZE("created_at", CreatedAt);
			JSON_SERIALIZE("deleted", bDeleted);
		END_JSON_SERIALIZER

		FExtended()
			: User()
			, FileSize(0)
			, SnapshotSequence(0)
			, SnapshotId()
			, SnapshotDescription()
			, BranchId()
			, BranchName()
			, CreatedAt(FDateTime::MinValue())
			, bDeleted(false)
		{
		}

		FUser User;
		int64 FileSize;
		int64 SnapshotSequence;
		FString SnapshotId;
		FString SnapshotDescription;
		FString BranchId;
		FString BranchName;
		FDateTime CreatedAt;
		bool bDeleted;
	};

	BEGIN_JSON_SERIALIZER
		JSON_SERIALIZE_OBJECT_SERIALIZABLE("extended", Extended);
		JSON_SERIALIZE("name", AssetName);
		JSON_SERIALIZE("class", AssetClass);
		JSON_SERIALIZE("class_color", AssetColor);
		JSON_SERIALIZE_ARRAY_SERIALIZABLE("tags", Tags, FTag);
	END_JSON_SERIALIZER

	FString AssetName;
	FString AssetClass;
	FString AssetColor;

	FExtended Extended;

	TArray<FTag> Tags;
};

struct FBranchPoint
{
	FString Branch;				// Context
	FString Revision;			// Hash
};

struct FBranch
{
	FString Id;					// Context
	FString Name;
	FString Category;
	FString HeadLocal;			// Hash
	FString HeadRemote;			// Hash
	FString Parent;				// Context
	FString BranchPoint;		// Hash
	FString CreatedById;
	FString CreatedBy;
	FDateTime CreatedAt;
	bool bDeletedLocal = false;
	bool bDeletedRemote = false;
	TArray<FBranchPoint> Stack;	// Context
};

struct FLock
{
	FString AbsolutePath;
	FString Branch;
	FString Owner;
};

}

typedef LoreSchema::FProject FLoreSourceControlProject;
typedef LoreSchema::FSnapshot FLoreSourceControlSnapshot;
typedef LoreSchema::FAsset FLoreSourceControlAsset;
typedef LoreSchema::FCheckoutStates FLoreSourceControlCheckoutStates;
typedef LoreSchema::FMetadata FLoreSourceControlMetadata;
typedef LoreSchema::FBranchPoint FLoreSourceControlBranchPoint;
typedef LoreSchema::FBranch FLoreSourceControlBranch;
typedef LoreSchema::FLock FLoreSourceControlLock;

typedef TSharedPtr<LoreSchema::FProject> FLoreSourceControlProjectPtr;
typedef TSharedRef<LoreSchema::FProject> FLoreSourceControlProjectRef;

typedef TSharedPtr<LoreSchema::FSnapshot> FLoreSourceControlSnapshotPtr;
typedef TSharedRef<LoreSchema::FSnapshot> FLoreSourceControlSnapshotRef;

typedef TSharedPtr<LoreSchema::FAsset> FLoreSourceControlAssetPtr;
typedef TSharedRef<LoreSchema::FAsset> FLoreSourceControlAssetRef;

typedef TSharedPtr<LoreSchema::FBranch> FLoreSourceControlBranchPtr;
typedef TSharedRef<LoreSchema::FBranch> FLoreSourceControlBranchRef;