// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreMinimal.h"
#include "Delegates/Delegate.h"
#include "HAL/Platform.h"
#include "ISourceControlProvider.h"
#include "ISourceControlRevision.h"
#include "ISourceControlState.h"
#include "Internationalization/Text.h"
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"
#include "UObject/TextProperty.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtr.h"

#include "ToolsetCore/ToolsetProvider.h"

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "AsyncFunctionResult/AsyncFunctionResultString.h"
#include "AsyncFunctionResult/AsyncFunctionResultStringArray.h"
#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"

#include "SourceControlHelpers.generated.h"

#define UE_API SOURCECONTROL_API

class FAnnotationLine;
class FName;
class FPackagePath;
class ISourceControlProvider;
class UPackage;
class USourceControlHelpers;
struct FAssetData;
struct FFrame;

/**
 * Snapshot of source control state of a file
 * @see	USourceControlHelpers::QueryFileState()
 */
USTRUCT(BlueprintType)
struct FSourceControlState
{
	GENERATED_BODY()

public:

	FSourceControlState() :
		bIsValid(false),
		bIsUnknown(false),
		bCanCheckIn(false),
		bCanCheckOut(false),
		bIsCheckedOut(false),
		bIsCurrent(false),
		bIsSourceControlled(false),
		bIsAdded(false),
		bIsDeleted(false),
		bIsIgnored(false),
		bCanEdit(false),
		bCanDelete(false),
		bIsModified(false),
		bCanAdd(false),
		bIsConflicted(false),
		bCanRevert(false),
		bIsCheckedOutOther(false)
	{}

	void SetFromStatus(const FSourceControlStatePtr& InStatus)
	{
		if (InStatus)
		{
			bIsValid = true;

			// Copy over state info
			// - make these assignments a method of FSourceControlState if anything else sets a state
			bIsUnknown = InStatus->IsUnknown();
			bIsSourceControlled = InStatus->IsSourceControlled();
			bCanCheckIn = InStatus->CanCheckIn();
			bCanCheckOut = InStatus->CanCheckout();
			bIsCheckedOut = InStatus->IsCheckedOut();
			bIsCurrent = InStatus->IsCurrent();
			bIsAdded = InStatus->IsAdded();
			bIsDeleted = InStatus->IsDeleted();
			bIsIgnored = InStatus->IsIgnored();
			bCanEdit = InStatus->CanEdit();
			bCanDelete = InStatus->CanDelete();
			bCanAdd = InStatus->CanAdd();
			bIsConflicted = InStatus->IsConflicted();
			bCanRevert = InStatus->CanRevert();
			bIsModified = InStatus->IsModified();
			bIsCheckedOutOther = InStatus->IsCheckedOutOther();
			bIsCheckedOutInOtherBranch = InStatus->IsCheckedOutInOtherBranch();
			bIsModifiedInOtherBranch = InStatus->IsModifiedInOtherBranch();
			Filename = InStatus->GetFilename();

			if (bIsCheckedOutOther)
			{
				InStatus->IsCheckedOutOther(&CheckedOutOther);
			}

			//Go through the history to find the most recent user
			const int32 HistorySize = InStatus->GetHistorySize();
			for ( int32 Index = 0; Index < HistorySize; Index++ )
			{
				if ( const ISourceControlRevision* Revision = InStatus->GetHistoryItem( Index ).Get() )
				{
					const FString User = Revision->GetUserName();
					if ( !User.IsEmpty() )
					{
						PreviousUser = User;
						break;
					}
				}
			}
		}
		else
		{
			bIsValid = false;
		}
	}

	/** Get the local filename that this state represents */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	FString Filename;

	/** Indicates whether this source control state has valid information (true) or not (false) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	bool bIsValid = false;

	/** Determine if we know anything about the source control state of this file */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	bool bIsUnknown = false;

	/** Determine if this file can be checked in. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	bool bCanCheckIn = false;

	/** Determine if this file can be checked out */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	bool bCanCheckOut = false;

	/** Determine if this file is checked out */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	bool bIsCheckedOut = false;

	/** Determine if this file is up-to-date with the version in source control */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	bool bIsCurrent = false;

	/** Determine if this file is under source control */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	bool bIsSourceControlled = false;

	/**
	 * Determine if this file is marked for add
	 * @note	if already checked in then not considered mid add
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	bool bIsAdded = false;

	/** Determine if this file is marked for delete */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	bool bIsDeleted = false;

	/** Determine if this file is ignored by source control */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	bool bIsIgnored = false;

	/** Determine if source control allows this file to be edited */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	bool bCanEdit = false;

	/** Determine if source control allows this file to be deleted. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	bool bCanDelete = false;

	/** Determine if this file is modified compared to the version in source control. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	bool bIsModified = false;

	/** 
	 * Determine if this file can be added to source control (i.e. is part of the directory 
	 * structure currently under source control) 
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	bool bCanAdd = false;

	/** Determine if this file is in a conflicted state */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	bool bIsConflicted = false;

	/** Determine if this file can be reverted, i.e. discard changes and the file will no longer be checked-out. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	bool bCanRevert = false;

	/** Determine if this file is checked out by someone else */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	bool bIsCheckedOutOther = false;

	/**
	 * Get name of other user who this file already checked out or "" if no other user has it checked out
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	FString CheckedOutOther;

	/** Determine if this file is checked out by someone else in another branch */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	bool bIsCheckedOutInOtherBranch = false;

	/** Determine if this file is modified by someone in another branch */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	bool bIsModifiedInOtherBranch = false;

	/** The username of the previous user to modify this file */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	FString PreviousUser;
};  // FSourceControlState

/** Snapshot of an asset's source-control state. Returned by USourceControlHelpers::GetAssetSourceControlState. */
USTRUCT(BlueprintType)
struct FSourceControlAssetState
{
	GENERATED_BODY()

	/** Whether the asset is tracked by source control. False for local-only files (not yet submitted, or outside source-controlled directories). */
	UPROPERTY(BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers")
	bool bIsSourceControlled = false;

	/** Whether the asset can be edited and saved. False only when another user holds an exclusive lock. */
	UPROPERTY(BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers")
	bool bCanEdit = true;

	/** Name of the user holding the lock when bCanEdit is false. Empty otherwise. */
	UPROPERTY(BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers")
	FString CheckedOutBy;
};

/** Metadata for a single source-control revision of an asset. Returned by USourceControlHelpers::ListAssetRevisions. */
USTRUCT(BlueprintType)
struct FSourceControlRevisionInfo
{
	GENERATED_BODY()

	/** Provider-specific revision identifier. */
	UPROPERTY(BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers")
	FString Revision;

	/**
	 * Changelist or commit identifier as an integer (-1 if not applicable).
	 * For Perforce this is the changelist number; for Git the abbreviated hash int.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers")
	int32 Changelist = -1;

	/** User who submitted the revision. */
	UPROPERTY(BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers")
	FString UserName;

	/** When the revision was submitted. */
	UPROPERTY(BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers")
	FDateTime Date;

	/** Changelist description or commit message. */
	UPROPERTY(BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers")
	FString Description;

	/** Provider-specific action of the revision, such as "edit", "branch", "integrate" or "delete". */
	UPROPERTY(BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers")
	FString Action;
};

/** A pending changelist. Returned by USourceControlHelpers::ListChangelists. */
USTRUCT(BlueprintType)
struct FSourceControlChangelistInfo
{
	GENERATED_BODY()

	/** Provider-specific identifier (e.g. the Perforce changelist number as a string). */
	UPROPERTY(BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers")
	FString Identifier;

	/** Changelist description. */
	UPROPERTY(BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers")
	FString Description;

	/** Whether this is the default changelist, which collects files not placed in another changelist. Its description cannot be edited. */
	UPROPERTY(BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers")
	bool bIsDefault = false;

	/** Number of files in the changelist. */
	UPROPERTY(BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers")
	int32 NumFiles = 0;
};

/** A file in a pending changelist. Returned by USourceControlHelpers::GetChangelistFiles. */
USTRUCT(BlueprintType)
struct FSourceControlChangelistFileInfo
{
	GENERATED_BODY()

	/** Absolute local path of the file. */
	UPROPERTY(BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers")
	FString FilePath;

	/** Content path of the asset in the file. Empty for files that are not content, such as source or config. */
	UPROPERTY(BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers")
	FString ContentPath;

	/** What is pending for the file: "edit", "add", "delete" or "other". */
	UPROPERTY(BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers")
	FString Action;
};

/** The outcome of validating a pending changelist. Returned by USourceControlHelpers::ValidateChangelist. */
USTRUCT(BlueprintType)
struct FSourceControlChangelistValidationResult
{
	GENERATED_BODY()

	/** Overall outcome across the changelist itself and every asset validated for it. */
	UPROPERTY(BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers")
	EDataValidationResult Verdict = EDataValidationResult::NotValidated;

	/** Errors found in the changelist or any of its assets. */
	UPROPERTY(BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers")
	TArray<FString> Errors;

	/** Warnings found in the changelist or any of its assets. */
	UPROPERTY(BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers")
	TArray<FString> Warnings;
};

/** Async result that completes with a file's revision history. */
UCLASS(MinimalAPI)
class UAsyncFunctionResultSourceControlRevisions : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	/** The revisions, newest first. Valid once the result completes without an error. */
	UPROPERTY(BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers")
	TArray<FSourceControlRevisionInfo> Value;

	bool SetValue(TArray<FSourceControlRevisionInfo> InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}
};

/** Async result that completes with the source control states of files. */
UCLASS(MinimalAPI)
class UAsyncFunctionResultSourceControlStates : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	/** The states, one per file. Valid once the result completes without an error. */
	UPROPERTY(BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers")
	TArray<FSourceControlState> Value;

	bool SetValue(TArray<FSourceControlState> InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}
};

/** Async result that completes with string values by key. */
UCLASS(MinimalAPI)
class UAsyncFunctionResultSourceControlStringMap : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	/** The values by key. Valid once the result completes without an error. */
	UPROPERTY(BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers")
	TMap<FString, FString> Value;

	bool SetValue(TMap<FString, FString> InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}
};

/** Async result that completes with the outcome of validating a changelist. */
UCLASS(MinimalAPI)
class UAsyncFunctionResultSourceControlChangelistValidation : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	/** The validation outcome. Valid once the result completes without an error. */
	UPROPERTY(BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers")
	FSourceControlChangelistValidationResult Value;

	bool SetValue(FSourceControlChangelistValidationResult InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}
};


/**
 * Snapshot of a single revision from a file's source control history
 * @see	USourceControlHelpers::GetFileHistoryInDateRange()
 */
USTRUCT(BlueprintType)
struct FSourceControlFileRevision
{
	GENERATED_BODY()

public:

	FSourceControlFileRevision() = default;

	FSourceControlFileRevision(const ISourceControlRevision& InRevision, const FString& InQueriedFilename)
		: QueriedFilename(InQueriedFilename)
		, Filename(InRevision.GetFilename())
		, Revision(InRevision.GetRevision())
		, CheckInIdentifier(InRevision.GetCheckInIdentifier())
		, UserName(InRevision.GetUserName())
		, Description(InRevision.GetDescription())
		, ClientSpec(InRevision.GetClientSpec())
		, Action(InRevision.GetAction())
		, BranchSource(InRevision.GetBranchSource().IsValid() ? InRevision.GetBranchSource()->GetFilename() : FString())
		, Date(InRevision.GetDate())
		, FileSize(InRevision.GetFileSize())
	{}

	/** The queried file whose history this revision is part of */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	FString QueriedFilename;

	/** The filename that this revision belongs to - differs from QueriedFilename when the revision is from a file the queried file was branched from */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	FString Filename;

	/** String representation of the revision */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	FString Revision;

	/** Changelist number/revision number of the revision - an identifier for the check-in */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	int32 CheckInIdentifier = 0;

	/** User name of the submitter */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	FString UserName;

	/** Changelist/Commit description */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	FString Description;

	/** Workspace/Clientspec of the submitter (if any) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	FString ClientSpec;

	/** Action taken to the file this revision (branch/integrate/edit/etc.) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	FString Action;

	/** Filename of the branch source of this revision, if any */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	FString BranchSource;

	/** Date of the revision (UTC) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	FDateTime Date;

	/** File size of the revision (0 if the file was deleted) */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	int32 FileSize = 0;
};  // FSourceControlFileRevision


/**
 * Delegate used for performing operation on files that may need a checkout, but before they are added to source control 
 * @param	InDestFile			The filename that was potentially checked out
 * @param	InFileDescription	Description of the file to display to the user, e.g. "Text" or "Image"
 * @param	OutFailReason		Text describing why the operation failed
 * @return true if the operation was successful
 */
DECLARE_DELEGATE_RetVal_ThreeParams(bool, FOnPostCheckOut, const FString& /*InDestFile*/, const FText& /*InFileDescription*/, FText& /*OutFailReason*/);

// For backwards compatibility
typedef class USourceControlHelpers SourceControlHelpers;

/**
 * Editor source control common functionality.
 * Functions tagged AICallable are also exposed over MCP as the toolset "SourceControl.SourceControlHelpers".
 *
 * @note Many of these source control methods use *smart* file strings which can be one of:
 *   - fully qualified path
 *   - relative path
 *   - long package name
 *   - asset path
 *   - export text path (often stored on clipboard)
 *
 *   For example:
 *	 - D:\Epic\Dev-Ent\Projects\Python3rdBP\Content\Mannequin\Animations\ThirdPersonIdle.uasset
 *	 - Content\Mannequin\Animations\ThirdPersonIdle.uasset
 *	 - /Game/Mannequin/Animations/ThirdPersonIdle
 *	 - /Game/Mannequin/Animations/ThirdPersonIdle.ThirdPersonIdle
 *	 - AnimSequence'/Game/Mannequin/Animations/ThirdPersonIdle.ThirdPersonIdle'
 */
UCLASS(MinimalAPI, Abstract, Transient, meta = (ScriptName = "SourceControl"))
class USourceControlHelpers : public UObject, public IToolsetProvider
{	// Note - would use UBlueprintFunctionLibrary however it requires Engine module which breaks some
	// other modules that depend on the SourceControl module and expect to be Engine independent.

	GENERATED_BODY()

public:
	//~ Begin IToolsetProvider
	virtual bool IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End IToolsetProvider

	/**
	 * Determine the name of the current source control provider.
	 * @return	the name of the current source control provider. If one is not set then "None" is returned.
	 */
	UFUNCTION(BlueprintPure, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API FString CurrentProvider();

	/**
	 * Determine if there is a source control system enabled
	 * @return	true if enabled, false if not
	 */
	UFUNCTION(BlueprintPure, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API bool IsEnabled();

	/**
	 * Quick check if currently set source control provider is enabled and available for use
	 * (server-based providers can use this to return whether the server is available or not)
	 *
	 * @return	true if source control is available, false if it is not
	 */
	UFUNCTION(BlueprintPure, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API bool IsAvailable();

	/**
	* Get status text set by SourceControl system if an error occurs regardless whether bSilent is set or not.
	* Only set if there was an error.
	*/
	UFUNCTION(BlueprintPure, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API FText LastErrorMsg();

	/**
	 * Use currently set source control provider to sync a file or directory to the head revision.
	 * @note	Blocks until action is complete.
	 *
	 * @param	InFile	The file or directory to sync - can be either fully qualified path, relative path, long package name, asset path or export text path (often stored on clipboard)
	 * @param	bSilent	if false (default) then write out any error info to the Log. Any error text can be retrieved by LastErrorMsg() regardless.
	 * @return	true if succeeded, false if failed and can call LastErrorMsg() for more info.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API bool SyncFile(const FString& InFile, bool bSilent = false);

	/**
	 * Use currently set source control provider to sync files or directories to the head revision.
	 * @note	Blocks until action is complete.
	 *
	 * @param	InFiles	Files or directories to sync - can be either fully qualified path, relative path, long package name, asset path or export text path (often stored on clipboard)
	 * @param	bSilent	if false (default) then write out any error info to the Log. Any error text can be retrieved by LastErrorMsg() regardless.
	 * @return	true if succeeded, false if failed and can call LastErrorMsg() for more info.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API bool SyncFiles(const TArray<FString>& InFiles, bool bSilent = false);

	/**
	 * Use currently set source control provider to check out a file.
	 * @note	Blocks until action is complete.
	 *
	 * @param	InFile		The file to check out - can be either fully qualified path, relative path, long package name, asset path or export text path (often stored on clipboard)
	 * @param	bSilent		if false (default) then write out any error info to the Log. Any error text can be retrieved by LastErrorMsg() regardless.
	 * @return	true if succeeded, false if failed and can call LastErrorMsg() for more info.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API bool CheckOutFile(const FString& InFile, bool bSilent = false);

	/**
	 * Use currently set source control provider to check out specified files.
	 * @note	Blocks until action is complete.
	 *
	 * @param	InFiles		Files to check out - can be either fully qualified path, relative path, long package name, asset path or export text path (often stored on clipboard)
	 * @param	bSilent		if false (default) then write out any error info to the Log. Any error text can be retrieved by LastErrorMsg() regardless.
	 * @return	true if succeeded, false if failed and can call LastErrorMsg() for more info.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API bool CheckOutFiles(const TArray<FString>& InFiles, bool bSilent = false);

	/**
	 * Use currently set source control provider to check out file or mark it for add.
	 * @note	Blocks until action is complete.
	 *
	 * @param	InFile		The file to check out/add - can be either fully qualified path, relative path, long package name, asset path or export text path (often stored on clipboard)
	 * @param	bSilent		if false (default) then write out any error info to the Log. Any error text can be retrieved by LastErrorMsg() regardless.
	 * @return	true if succeeded, false if failed and can call LastErrorMsg() for more info.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API bool CheckOutOrAddFile(const FString& InFile, bool bSilent = false);

	/**
	 * Use currently set source control provider to check out files or mark them for add.
	 * @note	Blocks until action is complete.
	 *
	 * @param	InFiles		The files to check out/add - can be either fully qualified path, relative path, long package name, asset path or export text path (often stored on clipboard)
	 * @param	bSilent		if false (default) then write out any error info to the Log. Any error text can be retrieved by LastErrorMsg() regardless.
	 * @return	true if succeeded, false if failed and can call LastErrorMsg() for more info.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API bool CheckOutOrAddFiles(const TArray<FString>& InFiles, bool bSilent = false);

	/**
	 * Helper function perform an operation on files in our 'source controlled' directories, handling checkout/add etc.
	 * @note	Blocks until action is complete. Older C++ only version of CheckOutOrAddFile().
	 *
	 * @param	InDestFile			The path to the destination file
	 * @param	InFileDescription	Description of the file to display to the user, e.g. "Text" or "Image"
	 * @param	OnPostCheckOut		Delegate used for performing operation on files that may need a checkout, but before they are added to source control 
	 * @param	OutFailReason		Text describing why the operation failed
	 * @return	Success or failure of the operation
	 * @see     CheckOutOrAddFile()
	 */
	static UE_API bool CheckoutOrMarkForAdd(const FString& InDestFile, const FText& InFileDescription, const FOnPostCheckOut& OnPostCheckOut, FText& OutFailReason);

	/**
	 * Use currently set source control provider to mark a file for add. Does nothing (and returns true) if the file is already under SC
	 * @note	Blocks until action is complete.
	 *
	 * @param	InFile		The file to add - can be either fully qualified path, relative path, long package name, asset path or export text path (often stored on clipboard)
	 * @param	bSilent		if false (default) then write out any error info to the Log. Any error text can be retrieved by LastErrorMsg() regardless.
	 * @return	true if succeeded, false if failed and can call LastErrorMsg() for more info.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API bool MarkFileForAdd(const FString& InFile, bool bSilent = false);

	/**
	 * Use currently set source control provider to mark files for add. Does nothing (and returns true) for any file that is already under SC
	 * @note	Blocks until action is complete.
	 *
	 * @param	InFiles		Files to check out - can be either fully qualified path, relative path, long package name, asset path or export text path (often stored on clipboard)
	 * @param	bSilent		if false (default) then write out any error info to the Log. Any error text can be retrieved by LastErrorMsg() regardless.
	 * @return	true if succeeded, false if failed and can call LastErrorMsg() for more info.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API bool MarkFilesForAdd(const TArray<FString>& InFiles, bool bSilent = false);

	/**
	 * Use currently set source control provider to remove file from source control and
	 * delete the file.
	 * @note	Blocks until action is complete.
	 *
	 * @param	InFile		The file to delete - can be either fully qualified path, relative path, long package name, asset path or export text path (often stored on clipboard)
	 * @param	bSilent		if false (default) then write out any error info to the Log. Any error text can be retrieved by LastErrorMsg() regardless.
	 * @return	true if succeeded, false if failed and can call LastErrorMsg() for more info.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API bool MarkFileForDelete(const FString& InFile, bool bSilent = false);

	/**
	 * Use currently set source control provider to remove files from source control and delete the files.
	 * @note	Blocks until action is complete.
	 *
	 * @param	InFile		The file to delete - can be either fully qualified path, relative path, long package name, asset path or export text path (often stored on clipboard)
	 * @param	bSilent		if false (default) then write out any error info to the Log. Any error text can be retrieved by LastErrorMsg() regardless.
	 * @return	true if succeeded, false if failed and can call LastErrorMsg() for more info.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API bool MarkFilesForDelete(const TArray<FString>& InFiles, bool bSilent = false);

	/**
	 * Use currently set source control provider to revert a file regardless whether any changes will be lost or not.
	 * @note	Blocks until action is complete.
	 *
	 * @param	InFile	The file to revert - can be either fully qualified path, relative path, long package name, asset path or export text path (often stored on clipboard)
	 * @param	bSilent	if false (default) then write out any error info to the Log. Any error text can be retrieved by LastErrorMsg() regardless.
	 * @return	true if succeeded, false if failed and can call LastErrorMsg() for more info.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API bool RevertFile(const FString& InFile, bool bSilent = false);

#if WITH_EDITOR

	/**
	 * Applies the provided function and optionally reloads the world
	 * @param	InPackagesToApplyOperation			The files/packages to apply the operation
	 * @param	InOperation							The function to apply
	 * @param	bReloadWorld						Reload the world
	 * @param	bInteractive						Whether to prompt user when discarding changes
	 * @return true if succeeded.
	 */
	static UE_API bool ApplyOperationAndReloadPackages(const TArray<FString>& InPackagesToApplyOperation, 
		const TFunctionRef<bool(const TArray<FString>&)>& InOperation, bool bReloadWorld = false, bool bInteractive = true);

	/**
     * Reverts the provided files then reloads packages.
	 * @param	InPackagesToRevert					The packages to revert
	 * @param	bRevertAll							Whether to revert all files
	 * @param	bReloadWorld						Reload the world
     * @return true if succeeded.
     */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API bool RevertAndReloadPackages(const TArray<FString>& InPackagesToRevert, bool bRevertAll = false, bool bReloadWorld = false);

	/**
	 * Reverts all changes and then reloads the world.
	 * @return true if succeeded.
	 */
	static UE_API bool RevertAllChangesAndReloadWorld();

#endif // !WITH_EDITOR

	/**
	 * Use currently set source control provider to revert files regardless whether any changes will be lost or not.
	 * @note	Blocks until action is complete.
	 *
	 * @param	InFiles	Files to revert - can be either fully qualified path, relative path, long package name, asset path or export text path (often stored on clipboard)
	 * @param	bSilent	if false (default) then write out any error info to the Log. Any error text can be retrieved by LastErrorMsg() regardless.
	 * @return	true if succeeded, false if failed and can call LastErrorMsg() for more info.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API bool RevertFiles(const TArray<FString>& InFiles, bool bSilent = false);

	/**
	 * Use currently set source control provider to revert a file provided no changes have been made.
	 * @note	Blocks until action is complete.
	 *
	 * @param	InFile	File to check out - can be either fully qualified path, relative path, long package name, asset path or export text path (often stored on clipboard)
	 * @param	bSilent	if false (default) then write out any error info to the Log. Any error text can be retrieved by LastErrorMsg() regardless.
	 * @return	true if succeeded, false if failed and can call LastErrorMsg() for more info.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API bool RevertUnchangedFile(const FString& InFile, bool bSilent = false);

	/**
	 * Use currently set source control provider to revert files provided no changes have been made.
	 * @note	Blocks until action is complete.
	 *
	 * @param	InFiles	Files to check out - can be either fully qualified path, relative path, long package name, asset path or export text path (often stored on clipboard)
	 * @param	bSilent	if false (default) then write out any error info to the Log. Any error text can be retrieved by LastErrorMsg() regardless.
	 * @return	true if succeeded, false if failed and can call LastErrorMsg() for more info.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API bool RevertUnchangedFiles(const TArray<FString>& InFiles, bool bSilent = false);

	/**
	 * Helper function to get a list of files that are unchanged & revert them. This runs synchronous commands.
	 * @note	Older C++ only version of RevertFiles(Files, false).
	 * @see		RevertFiles()
	 *
	 * @param	InProvider	The provider to use
	 * @param	InFiles		The files to operate on
	 */
	static UE_API void RevertUnchangedFiles(ISourceControlProvider& InProvider, const TArray<FString>& InFiles);

	/**
	 * Use currently set source control provider to check in a file.
	 * @note	Blocks until action is complete.
	 *
	 * @param	InFile			The file to check in - can be either fully qualified path, relative path, long package name, asset path or export text path (often stored on clipboard)
	 * @param	InDescription	Description for check in
	 * @param	bSilent			if false (default) then write out any error info to the Log. Any error text can be retrieved by LastErrorMsg() regardless.
	 * @param	bKeepCheckedOut Keep files checked-out after checking in. This is helpful for maintaining "ownership" of files if further operations are needed.
	 * @return	true if succeeded, false if failed and can call LastErrorMsg() for more info.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API bool CheckInFile(const FString& InFile, const FString& InDescription, bool bSilent = false, bool bKeepCheckedOut = false);

	/**
	 * Use currently set source control provider to check in specified files.
	 * @note	Blocks until action is complete. To submit a pending changelist after validating it, use SubmitChangelist.
	 *
	 * @param	InFiles			Files to check out - can be either fully qualified path, relative path, long package name, asset path or export text path (often stored on clipboard)
	 * @param	InDescription	Description for check in
	 * @param	bSilent			if false (default) then write out any error info to the Log. Any error text can be retrieved by LastErrorMsg() regardless.
	 * @param	bKeepCheckedOut Keep files checked-out after checking in. This is helpful for maintaining "ownership" of files if further operations are needed.
	 * @return	true if succeeded, false if failed and can call LastErrorMsg() for more info.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API bool CheckInFiles(const TArray<FString>& InFiles, const FString& InDescription, bool bSilent = false, bool bKeepCheckedOut = false);

	/**
	 * Use currently set source control provider to copy a file.
	 * @note	Blocks until action is complete.
	 *
	 * @param	InSourceFile	Source file string to copy from - can be either fully qualified path, relative path, long package name, asset path or export text path (often stored on clipboard)
	 * @param	InDestFile		Source file string to copy to - can be either fully qualified path, relative path, long package name, asset path or export text path (often stored on clipboard). If package, then uses same extension as source file.
	 * @param	bSilent			if false (default) then write out any error info to the Log. Any error text can be retrieved by LastErrorMsg() regardless.
	 * @return	true if succeeded, false if failed and can call LastErrorMsg() for more info.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API bool CopyFile(const FString& InSourceFile, const FString& InDestFile, bool bSilent = false);

	/**
	 * Helper function to copy a file into our 'source controlled' directories, handling checkout/add etc.
	 * @note	Blocks until action is complete. Older C++ only version of CopyFile().
	 *
	 * @param	InDestFile			The path to the destination file
	 * @param	InSourceFile		The path to the source file
	 * @param	InFileDescription	Description of the file to display to the user, e.g. "Text" or "Image"
	 * @param	OutFailReason		Text describing why the operation failed
	 * @return	Success or failure of the operation
	 */
	static UE_API bool CopyFileUnderSourceControl(const FString& InDestFile, const FString& InSourceFile, const FText& InFileDescription, FText& OutFailReason);

	/**
	 * Use currently set source control provider to query a file's source control state.
	 * @note	Blocks until action is complete.
	 *
	 * @param	InFile			The file to query - can be either fully qualified path, relative path, long package name, asset path or export text path (often stored on clipboard)
	 * @param	bSilent			if false (default) then write out any error info to the Log. Any error text can be retrieved by LastErrorMsg() regardless.
	 * @return	Source control state - see USourceControlState. It will have bIsValid set to false if
	 *			it could not have its values set.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API FSourceControlState QueryFileState(const FString& InFile, bool bSilent = false, bool bUseSourceControlStateCache = false);

	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API TArray<FSourceControlState> QueryFileStates(TArray<FString> InFiles, bool bSilent = false, bool bUseSourceControlStateCache = false);

	//Delegate to broadcast FileState upon AsyncQueryFileState completion
	DECLARE_DYNAMIC_DELEGATE_OneParam(FQueryFileStateDelegate, FSourceControlState, FileStateOut);
	/**
	* Query the source control state of the specified file, asynchronously.
	*
	* @param	FileStateCallback Source control state - see USourceControlState. It will have bIsValid set to false if it could not have its values set.
	* @param	InFile			  The file to query - can be either fully qualified path, relative path, long package name, asset path or export text path (often stored on clipboard)
	* @param	bSilent			  if false (default) then write out any error info to the Log. Any error text can be retrieved by LastErrorMsg() regardless.
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API void AsyncQueryFileState(FQueryFileStateDelegate FileStateCallback, const FString& InFile, bool bSilent = false);
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API void AsyncQueryFileStates(FQueryFileStateDelegate FileStateCallback, TArray<FString> InFiles, bool bSilent = false);

	/**
	 * Use currently set source control provider to gather the history of the specified files, keeping only revisions submitted within a date range.
	 * @note	Blocks until action is complete.
	 * @note	Only the history the provider fetches is searched; e.g. Perforce fetches the last 100 revisions of each file.
	 * @note	If a file was branched from another file, the history of the branch source up to the branch point is included as well.
	 *
	 * @param	InFiles			Files to query - can be either fully qualified path, relative path, long package name, asset path or export text path (often stored on clipboard)
	 * @param	InStartDate		Earliest revision date to include (UTC, inclusive)
	 * @param	InEndDate		Latest revision date to include (UTC, inclusive)
	 * @param	OutRevisions	Revisions of all queried files submitted within the date range, ordered as returned by the provider for each file
	 * @param	bSilent			if false (default) then write out any error info to the Log. Any error text can be retrieved by LastErrorMsg() regardless.
	 * @return	true if succeeded, false if failed and can call LastErrorMsg() for more info.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Editor Revision Control Helpers", meta = (Keywords = "Source Control"))
	static UE_API bool GetFileHistoryInDateRange(const TArray<FString>& InFiles, const FDateTime& InStartDate, const FDateTime& InEndDate, TArray<FSourceControlFileRevision>& OutRevisions, bool bSilent = false);

	/**
	 * Use currently set source control provider to gather the history of the specified files, keeping only revisions submitted within a date range.
	 * @note	Blocks until action is complete. C++ only version of GetFileHistoryInDateRange() providing access to the full revisions.
	 * @see		GetFileHistoryInDateRange()
	 *
	 * @param	InFiles			Files to query - can be either fully qualified path, relative path, long package name, asset path or export text path (often stored on clipboard)
	 * @param	InStartDate		Earliest revision date to include (UTC, inclusive)
	 * @param	InEndDate		Latest revision date to include (UTC, inclusive)
	 * @param	OutRevisions	Map of each queried file (as a fully qualified path) to its revisions submitted within the date range, including those of its branch sources
	 * @param	bSilent			if false (default) then write out any error info to the Log. Any error text can be retrieved by LastErrorMsg() regardless.
	 * @return	true if succeeded, false if failed and can call LastErrorMsg() for more info.
	 */
	static UE_API bool GetFileHistoryInDateRange(const TArray<FString>& InFiles, const FDateTime& InStartDate, const FDateTime& InEndDate, TMap<FString, TArray<TSharedRef<ISourceControlRevision, ESPMode::ThreadSafe>>>& OutRevisions, bool bSilent = false);

	/**
	 * Returns the source-control state for an asset. Blocks until the provider answers. Does not write to the message log.
	 * Raises when the asset does not exist or when the state cannot be read, for example when source control is disabled or unavailable.
	 * A file that is not tracked by source control is not an error: bIsSourceControlled is false.
	 *
	 * @param AssetPath Content path of the asset.
	 * @return The asset's source-control state.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API FSourceControlAssetState GetAssetSourceControlState(const FString& AssetPath);

	/**
	 * Returns the source-control revision history for an asset, newest first. Async: await the result.
	 *
	 * @param AssetPath Content path of the asset (e.g. "/Game/Foo/MyAsset").
	 * @return Awaits the revision history in newest-first order. Fails when the asset does not exist, source control is unavailable or the asset has no checked-in version.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API UAsyncFunctionResultSourceControlRevisions* ListAssetRevisions(const FString& AssetPath);

	/**
	 * Returns the content paths of all assets you currently have open in source control
	 * (checked out, marked for add, or marked for delete).
	 *
	 * Non-content files (source, config, etc.) and anything that doesn't map to a mounted
	 * content root are omitted. Files marked for delete are still listed.
	 * Raises when source control is not enabled or the status refresh fails.
	 *
	 * @return Content paths of the opened assets. Empty when none are open.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FString> GetCheckedOutAssets();

	/**
	 * Lists the pending changelists, including the default changelist.
	 * Raises when source control is unavailable, the provider does not use changelists or the refresh fails.
	 *
	 * @return The pending changelists.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FSourceControlChangelistInfo> ListChangelists();

	/**
	 * Lists the files in a pending changelist, including files that are not content.
	 * Raises when source control is unavailable or the changelist does not exist.
	 *
	 * @param ChangelistId The identifier of a pending changelist.
	 * @return The files in the changelist. Empty for an empty changelist.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FSourceControlChangelistFileInfo> GetChangelistFiles(const FString& ChangelistId);

	/**
	 * Creates a new pending changelist and moves the specified files into it. Async: await the result.
	 *
	 * @param AssetPaths Files to move into the new changelist, as content paths or absolute local file
	 *        paths. Each must have something pending. May be empty to create an empty changelist.
	 * @param Description Description for the changelist. Must not be empty.
	 * @return Awaits the provider-specific identifier for the new changelist (e.g. the Perforce changelist number as a string). Fails when an argument is invalid or an operation fails.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAsyncFunctionResultString* CreateChangelist(const TArray<FString>& AssetPaths, const FString& Description);

	/**
	 * Moves files into an existing pending changelist. Async: await the result.
	 *
	 * @param ChangelistId The identifier of the changelist to move the files into.
	 * @param Files Files to move, as content paths or absolute local file paths. Each must have something pending. Must not be empty.
	 * @return Awaits no value. Fails when an argument is invalid or the move fails.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAsyncFunctionResultVoid* MoveFilesToChangelist(const FString& ChangelistId, const TArray<FString>& Files);

	/**
	 * Replaces the description of a pending changelist. Async: await the result.
	 * The default changelist's description cannot be edited; to give its files a description, create
	 * a changelist with CreateChangelist and move the files into it with MoveFilesToChangelist.
	 *
	 * @param ChangelistId The identifier of a pending changelist.
	 * @param Description The new description. Must not be empty.
	 * @return Awaits no value. Fails when an argument is invalid or the edit fails.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAsyncFunctionResultVoid* EditChangelistDescription(const FString& ChangelistId, const FString& Description);

	/**
	 * Validates a pending changelist the way the submit check does: the registered validators run on the changelist and on its assets.
	 * Waits for the asset registry to finish scanning first. Async: await the result.
	 *
	 * @param ChangelistId The identifier of a pending changelist.
	 * @return Awaits the verdict with the errors and warnings found. An Invalid verdict is a normal value. Only a Valid verdict passes SubmitChangelist; NotValidated does not. Fails only when validation cannot run, for example when no validator is registered.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API UAsyncFunctionResultSourceControlChangelistValidation* ValidateChangelist(const FString& ChangelistId);

#if WITH_EDITOR
	/**
	 * Lists submitted changelists, one page at a time, in the order the provider reports them, typically newest first. Async: await the result.
	 * To get the next page, pass the last identifier of a page as Revision.
	 *
	 * @param Revision The revision or changelist to start the page from. Empty starts from the latest submitted one.
	 * @param Length The most identifiers to return. Must be positive.
	 * @param Repository The root directory of the repository. Empty uses the repository of the project.
	 * @return Awaits the identifiers of the submitted changelists: revision ids for Lore, changelist numbers for Perforce. Fails when source control is unavailable, the repository does not exist or the provider fails the operation.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API UAsyncFunctionResultStringArray* ListSubmittedChangelists(const FString& Revision = TEXT(""), int32 Length = 100, const FString& Repository = TEXT(""));

	/**
	 * Gets the details of a submitted changelist, such as its description, author and date. Async: await the result.
	 *
	 * @param Revision The identifier of the submitted changelist, as returned by ListSubmittedChangelists. Must not be empty.
	 * @param Repository The root directory of the repository. Empty uses the repository of the project.
	 * @return Awaits the provider-specific details by key. Fails when source control is unavailable, the repository does not exist, the provider reports no details or fails the operation.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API UAsyncFunctionResultSourceControlStringMap* QueryChangelistDetails(const FString& Revision, const FString& Repository = TEXT(""));

	/**
	 * Adds files to source control; they are added on the next submit. Async: await the result.
	 * The provider decides which files it accepts; a file it refuses, for example one that is already tracked, fails the call with its reason.
	 *
	 * @param Files Files to add, as absolute or relative file paths, or content paths. Must not be empty.
	 * @return Awaits no value. Fails when a file cannot be resolved or the provider fails the operation.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAsyncFunctionResultVoid* Add(const TArray<FString>& Files);

	/**
	 * Checks files out, so they can be edited and submitted. Async: await the result.
	 * The provider decides which files it accepts; a file it refuses, for example one that is not tracked or is checked out exclusively by another user, fails the call with its reason.
	 *
	 * @param Files Files to check out, as absolute or relative file paths, or content paths. Must not be empty.
	 * @return Awaits no value. Fails when a file cannot be resolved or the provider fails the operation.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAsyncFunctionResultVoid* CheckOut(const TArray<FString>& Files);

	/**
	 * Marks conflicted mergeable files, such as text or Verse files, resolved once their conflict markers have been removed
	 * from the files on disk. Edit and save the files first. Async: await the result.
	 * Does not change the files. For files that are not mergeable, use ResolveMine or ResolveTheirs instead.
	 * The provider decides which files it accepts; a file it refuses, for example one that still has conflict markers, fails the call with its reason.
	 *
	 * @param Files Conflicted files, as absolute or relative file paths, or content paths. Must not be empty.
	 * @return Awaits no value. Fails when a file cannot be resolved or the provider fails the operation.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAsyncFunctionResultVoid* Resolve(const TArray<FString>& Files);

	/**
	 * Completes the resolution of conflicts, once every conflicted file has been resolved with Resolve, ResolveMine or ResolveTheirs. Async: await the result.
	 * Providers may record the resolved files locally, for example by committing them to a personal branch.
	 * The provider decides when it accepts this; for example it fails while conflicts remain or when the repository is not resolving conflicts.
	 *
	 * @param Files The files that were conflicted, as absolute or relative file paths, or content paths; they identify the repositories to complete. Must not be empty.
	 * @return Awaits no value. Fails when source control is unavailable, a file cannot be resolved or the provider fails the operation.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAsyncFunctionResultVoid* ResolveComplete(const TArray<FString>& Files);

	/**
	 * Creates a branch off the current branch. Async: await the result.
	 * Does not change local files. Providers may refuse while there are pending changes, and may push the new branch to the server.
	 *
	 * @param BranchName The name of the new branch. Must not be empty.
	 * @param Repository The root directory of the repository to create the branch in. Empty uses the repository of the project.
	 * @return Awaits no value. Fails when source control is unavailable, the repository does not exist or the provider fails the operation.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAsyncFunctionResultVoid* CreateBranch(const FString& BranchName, const FString& Repository = TEXT(""));

	/**
	 * Deletes a branch for every user. Providers that keep history may archive it instead. Async: await the result.
	 * Does not change local files. The provider decides which branches it accepts, for example it may refuse the current branch.
	 *
	 * @param Branch The name or id of the branch to delete. Must not be empty.
	 * @param Repository The root directory of the repository the branch belongs to. Empty uses the repository of the project.
	 * @return Awaits no value. Fails when source control is unavailable, the repository does not exist or the provider fails the operation.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"))
	static UE_API UAsyncFunctionResultVoid* DeleteBranch(const FString& Branch, const FString& Repository = TEXT(""));

	/**
	 * Restores a branch removed by DeleteBranch. Async: await the result.
	 * Does not change local files. The provider decides which branches it can restore.
	 *
	 * @param Branch The name or id of the branch to restore. Must not be empty.
	 * @param Repository The root directory of the repository the branch belongs to. Empty uses the repository of the project.
	 * @return Awaits no value. Fails when source control is unavailable, the repository does not exist or the provider fails the operation.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAsyncFunctionResultVoid* RestoreBranch(const FString& Branch, const FString& Repository = TEXT(""));

	/**
	 * Pushes a branch to the server. Async: await the result.
	 * Does not change local files.
	 *
	 * @param Branch The name or id of the branch to push. Empty pushes the current branch.
	 * @param Repository The root directory of the repository the branch belongs to. Empty lets the provider choose: some providers, such as Lore, then push every repository of the workspace.
	 * @return Awaits no value. Fails when source control is unavailable, the repository does not exist or the provider fails the operation.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAsyncFunctionResultVoid* PushBranch(const FString& Branch, const FString& Repository = TEXT(""));

	/**
	 * Lists the branches of a repository. Async: await the result.
	 *
	 * @param Repository The root directory of the repository. Empty uses the repository of the project.
	 * @return Awaits the branch names by branch id. Pass either to the other branch functions. Fails when source control is unavailable, the repository does not exist or the provider fails the operation.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API UAsyncFunctionResultSourceControlStringMap* ListBranches(const FString& Repository = TEXT(""));

	/**
	 * Gets the details of a branch. Async: await the result.
	 *
	 * @param Branch The name or id of the branch. Empty queries the branch the workspace is on.
	 * @param Repository The root directory of the repository the branch belongs to. Empty uses the repository of the project.
	 * @return Awaits the provider-specific details of the branch by key. Fails when the repository does not exist or the provider fails the operation.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API UAsyncFunctionResultSourceControlStringMap* QueryBranch(const FString& Branch = TEXT(""), const FString& Repository = TEXT(""));

	/**
	 * Gets the current source control states of files, refreshing them from the provider first. Async: await the result.
	 * A file that is not tracked is not an error: its state reports bIsSourceControlled as false.
	 *
	 * @param Files Files to query, as absolute or relative file paths, or content paths. Must not be empty.
	 * @return Awaits one state per file, with its absolute file path and flags such as bIsCheckedOut, bIsConflicted and bIsCurrent. Fails when a file cannot be resolved or the provider fails the operation.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API UAsyncFunctionResultSourceControlStates* QueryStates(const TArray<FString>& Files);

	/**
	 * Gets the status the provider reports for a repository, for example the current branch, user and workspace. Async: await the result.
	 *
	 * @param Repository The root directory of the repository. Empty uses the status the provider reports for the project.
	 * @return Awaits the status values by key: Enabled, Connected, Port, User, Client, Repository, Remote, Branch, Email, ScmVersion, PluginVersion, Workspace, WorkspacePath or Changeset. Only the keys the provider reports are present. Fails when the repository does not exist.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API UAsyncFunctionResultSourceControlStringMap* QueryProvider(const FString& Repository = TEXT(""));

	/**
	 * Lists the files that changed between two revisions, for example as listed by ListSubmittedChangelists. Async: await the result.
	 * A move is reported as the old file being deleted and the new file being added.
	 *
	 * @param Files Files and directories to consider, as absolute or relative paths, or content paths. Empty considers the whole workspace.
	 * @param BaseRevision The revision to compare from. Must be older than TargetRevision.
	 * @param TargetRevision The revision to compare to.
	 * @return Awaits how each file changed by absolute file path: add, edit or delete, as in the action of a revision or changelist file. Fails when a file cannot be resolved, a revision is unknown, BaseRevision is not older than TargetRevision or the provider fails the operation.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API UAsyncFunctionResultSourceControlStringMap* QueryChangedFiles(const TArray<FString>& Files, const FString& BaseRevision, const FString& TargetRevision);

	/**
	 * Gets where files are in revision control: their path on the revision control server. Async: await the result.
	 * A provider without a separate remote form reports the absolute local path. The files don't need to be tracked, or even exist.
	 *
	 * @param Files Files to locate, as absolute or relative file paths, or content paths. Must not be empty.
	 * @return Awaits the remote path of each file by its absolute local path. Fails when a file cannot be resolved, is not in a repository, or the provider fails the operation.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API UAsyncFunctionResultSourceControlStringMap* QueryFileLocations(const TArray<FString>& Files);

	/**
	 * Gets the revision the workspace is synced to, for example to pass to QueryChangedFiles. Async: await the result.
	 * The revision is opaque: don't assume anything about its format. This can be slow for providers that look at every synced file.
	 *
	 * @param Repository The root directory of the repository. Empty uses the repository of the project.
	 * @return Awaits the revision, empty when nothing is synced. Fails when source control is unavailable, the repository does not exist or the provider fails the operation.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API UAsyncFunctionResultString* QueryWorkspaceRevision(const FString& Repository = TEXT(""));

	/**
	 * Compares two revisions to know which one is older. Async: await the result.
	 * Revisions are passed to the provider as-is, so any form it understands works, not just the identifiers other functions return.
	 *
	 * @param Revision The revision to compare. Must not be empty.
	 * @param OtherRevision The revision to compare it to. Must not be empty.
	 * @param Repository The root directory of the repository. Empty uses the repository of the project.
	 * @return Awaits how Revision compares to OtherRevision: older, same or newer. Fails when source control is unavailable, the repository does not exist, a revision is unknown or the provider fails the operation.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API UAsyncFunctionResultString* QueryRevisionOrder(const FString& Revision, const FString& OtherRevision, const FString& Repository = TEXT(""));

	/**
	 * Gets the revision history of any file, such as a Verse file, a project file or an asset, newest first. Async: await the result.
	 *
	 * @param File The file, as an absolute or relative file path, or a content path. Must not be empty.
	 * @return Awaits the revisions, newest first. Pass a Revision value to Download to get that version of the file. Empty when the file has no history, for example when it is not tracked. Fails when the file cannot be resolved or the provider fails the operation.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API UAsyncFunctionResultSourceControlRevisions* QueryHistory(const FString& File);

	/**
	 * Downloads a revision of a file to a local path, without changing the workspace. Async: await the result.
	 * Refreshes the history of the file first.
	 *
	 * @param File The file, as an absolute or relative file path, or a content path. Must not be empty.
	 * @param Revision The revision to download, for example a Revision value from the history. Empty downloads the latest revision.
	 * @param Destination The file path to write the revision to; it must not exist yet, and its directory is created when missing. Empty writes to a temporary file.
	 * @return Awaits the absolute path, with forward slashes, of the downloaded file. Fails when the file cannot be resolved, the destination already exists, the revision is not in its history or the download fails.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAsyncFunctionResultString* Download(const FString& File, const FString& Revision = TEXT(""), const FString& Destination = TEXT(""));

	/**
	 * Validates every pending change under the source control locations, without a changelist, the way the check-in dialog does.
	 * Collects the same files SubmitChanges submits, and runs the registered files validator on them.
	 * Waits for the asset registry to finish scanning first. Async: await the result.
	 *
	 * @return Awaits the verdict with the errors and warnings found. An Invalid verdict is a normal value. Fails only when validation cannot run, for example when there is nothing to validate or no validator is registered.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API UAsyncFunctionResultSourceControlChangelistValidation* ValidateChanges();

	/**
	 * Submits every pending change under the source control locations, without a changelist. Blocks until the submit completes. Game thread only.
	 * Refreshes the status of the source control locations, then submits every file there that can be checked in.
	 * Invokes the Submit Tool when one is available, as SubmitChangelist does; the user completes the submit there,
	 * so the changes are not yet submitted when this returns. Otherwise checks the files in directly, after
	 * virtualizing payloads when virtualization is enabled, which may append tags to the description.
	 * Does not save, sync or validate first, and does not add files that are not tracked.
	 * Raises when the description is empty.
	 * Raises when source control is unavailable.
	 * Raises when there is nothing to submit.
	 * Raises when the Submit Tool fails to start.
	 * Raises when the provider fails an operation; the error has its reason.
	 *
	 * @param Description The submit description. Must not be empty.
	 * @return A message that starts with "Submitted the changes" when they were submitted, or with "Invoked the Submit Tool" when the Submit Tool was started and the user must finish the submit there.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"))
	static UE_API FString SubmitChanges(const FString& Description);

	/**
	 * Submits a pending changelist after validating it, and fails with the validation errors if it
	 * does not pass. Waits for the asset registry to finish scanning first. Invokes the Submit Tool
	 * when one is available, as the Submit action in the Changelists window does; the user completes
	 * the submit there, so the changelist is not yet submitted when the result completes.
	 * Otherwise submits it directly. Async: await the result. Use this rather than submitting by
	 * any other route.
	 *
	 * @param ChangelistId The identifier of a pending changelist.
	 * @return Awaits a message that starts with "Submitted changelist" when the changelist was submitted, or with "Invoked the Submit Tool" when the Submit Tool was started and the user must finish the submit there. Fails when validation does not pass or the submit fails.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"))
	static UE_API UAsyncFunctionResultString* SubmitChangelist(const FString& ChangelistId);

	/**
	 * Syncs to a revision and reloads the loaded packages the sync changes, including the open level when its
	 * map or external packages change. Blocks until the sync and the reload complete. Game thread only.
	 * Previews the sync first to find the affected files.
	 * Raises when source control is unavailable.
	 * Raises when the repository does not exist.
	 * Raises, without syncing, when a loaded package the sync changes has unsaved changes: save or revert it first.
	 * Raises when the provider fails an operation; the error has its reason.
	 *
	 * @param Revision The revision to sync to. Empty syncs to the latest revision.
	 * @param Repository The root directory of the repository to sync. Empty syncs every repository of the workspace.
	 * @return The absolute paths, with forward slashes, of the files the sync changed.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API TArray<FString> Sync(const FString& Revision = TEXT(""), const FString& Repository = TEXT(""));

	/**
	 * Reverts files, discarding their local changes and any unsaved changes in their loaded packages, and reloads
	 * those packages, including the open level when its map or external packages change. Blocks until the revert
	 * and the reload complete. Game thread only.
	 * Raises when no files are given.
	 * Raises when source control is unavailable.
	 * Raises when a file cannot be resolved.
	 * Raises when the provider refuses a file, for example one that is not checked out; the error has its reason.
	 *
	 * @param Files Files to revert, as absolute or relative file paths, or content paths. Must not be empty.
	 * @return The absolute paths, with forward slashes, of the reverted files.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"))
	static UE_API TArray<FString> Revert(const TArray<FString>& Files);

	/**
	 * Releases the checkout of the given files that are checked out but not modified, so other users can check them out.
	 * Refreshes the modified state of the files first. Does not change the files on disk, so their loaded packages are
	 * not reloaded. Files that are not checked out or are modified are left alone. Blocks until the revert completes.
	 * Game thread only.
	 * Raises when no files are given.
	 * Raises when source control is unavailable.
	 * Raises when a file cannot be resolved.
	 * Raises when the provider fails an operation; the error has its reason.
	 *
	 * @param Files Files to consider, as absolute or relative file paths, or content paths. Must not be empty.
	 * @return The absolute paths, with forward slashes, of the files whose checkout was released. Empty when none was unchanged.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API TArray<FString> RevertUnchanged(const TArray<FString>& Files);

	/**
	 * Resolves conflicted files by keeping the local version, and reloads their loaded packages, including the open
	 * level when its map or external packages change. Blocks until the resolve and the reload complete. Game thread only.
	 * Raises when no files are given.
	 * Raises when source control is unavailable.
	 * Raises when a file cannot be resolved.
	 * Raises, without resolving, when a loaded package of the files has unsaved changes: save or revert it first.
	 * Raises when the provider refuses a file, for example one that is not conflicted; the error has its reason.
	 *
	 * @param Files Conflicted files, as absolute or relative file paths, or content paths. Must not be empty.
	 * @return The absolute paths, with forward slashes, of the resolved files.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API TArray<FString> ResolveMine(const TArray<FString>& Files);

	/**
	 * Resolves conflicted files by taking the incoming version, discarding their local changes, and reloads their
	 * loaded packages, including the open level when its map or external packages change. Blocks until the resolve
	 * and the reload complete. Game thread only.
	 * Raises when no files are given.
	 * Raises when source control is unavailable.
	 * Raises when a file cannot be resolved.
	 * Raises, without resolving, when a loaded package of the files has unsaved changes: save or revert it first.
	 * Raises when the provider refuses a file, for example one that is not conflicted; the error has its reason.
	 *
	 * @param Files Conflicted files, as absolute or relative file paths, or content paths. Must not be empty.
	 * @return The absolute paths, with forward slashes, of the resolved files.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"))
	static UE_API TArray<FString> ResolveTheirs(const TArray<FString>& Files);

	/**
	 * Marks files for delete and removes them from disk, discarding any unsaved changes in their loaded packages.
	 * Unloads the assets of the deleted files and reloads the open level when its map or external packages change,
	 * so a deleted actor of a level that stores its actors in separate files disappears from that level.
	 * Blocks until the delete and the reload complete. Game thread only.
	 * Raises when no files are given.
	 * Raises when source control is unavailable.
	 * Raises when a file cannot be resolved.
	 * Raises when the provider refuses a file, for example one that is not tracked; the error has its reason.
	 *
	 * @param Files Files to delete, as absolute or relative file paths, or content paths. Must not be empty.
	 * @return The absolute paths, with forward slashes, of the deleted files.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"))
	static UE_API TArray<FString> Delete(const TArray<FString>& Files);

	/**
	 * Switches to the head of another branch and reloads the loaded packages the switch changes, including the open
	 * level when its map or external packages change. Blocks until the switch and the reload complete. Game thread only.
	 * Previews the switch first to find the affected files.
	 * Raises when the branch is empty.
	 * Raises when source control is unavailable.
	 * Raises when the repository does not exist.
	 * Raises, without switching, when a loaded package the switch changes has unsaved changes: save or revert it first.
	 * Raises when the provider fails an operation; the error has its reason.
	 *
	 * @param Branch The name or id of the branch to switch to. Must not be empty.
	 * @param Repository The root directory of the repository to switch. Empty switches the repository of the project.
	 * @return The absolute paths, with forward slashes, of the files the switch changed.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"))
	static UE_API TArray<FString> SwitchBranch(const FString& Branch, const FString& Repository = TEXT(""));

	/**
	 * Merges the head of another branch into the current branch and reloads the loaded packages the merge changes,
	 * including the open level when its map or external packages change. Blocks until the merge and the reload
	 * complete. Game thread only.
	 * Previews the merge first to find the affected files. Files changed on both branches may become conflicted:
	 * resolve them before submitting. Providers may push the merge result to the server.
	 * Raises when the branch is empty.
	 * Raises when source control is unavailable.
	 * Raises when the repository does not exist.
	 * Raises, without merging, when a loaded package the merge changes has unsaved changes: save or revert it first.
	 * Raises when the provider fails an operation; the error has its reason.
	 *
	 * @param Branch The name or id of the branch to merge. Must not be empty.
	 * @param Repository The root directory of the repository to merge into. Empty merges into the repository of the project.
	 * @return The absolute paths, with forward slashes, of the files the merge changed.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"))
	static UE_API TArray<FString> MergeBranch(const FString& Branch, const FString& Repository = TEXT(""));

	/**
	 * Makes the synced revision the latest revision of the current branch again, by submitting a new revision with its content.
	 * Blocks until the provider completes. Game thread only.
	 * Raises when the description is empty.
	 * Raises when source control is unavailable.
	 * Raises when the repository does not exist.
	 * Raises when the branch moved on since the last sync.
	 * Raises when files the restore changes are checked out by other users; the error lists them.
	 * Raises when the provider fails the operation; the error has its reason.
	 *
	 * @param Description The description of the new revision. Must not be empty.
	 * @param Repository The root directory of the repository. Empty uses the repository of the project.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"))
	static UE_API void RestoreAsLatest(const FString& Description, const FString& Repository = TEXT(""));

	/**
	 * Loads a historical revision of an asset alongside the currently loaded one. Async: await the result.
	 * Treat the loaded package as read-only. It stays in memory until garbage collection runs.
	 *
	 * @param AssetPath Content path of the asset, such as "/Game/Foo/MyAsset".
	 * @param Revision The value of the revision field of an entry returned by ListAssetRevisions. Empty loads the latest checked-in revision.
	 * @return Awaits the object path of the asset inside a temporary package, not the content path of the asset. Pass it to load_object to get the object. Fails when the asset or revision does not exist or the load fails.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API UAsyncFunctionResultString* LoadAssetRevision(const FString& AssetPath, const FString& Revision = TEXT(""));
#endif
	
	/**
	 * Use currently set source control provider to query the list of files in the depot under a certain path.
	 * @note	Blocks until action is complete.
	 *
	 * @param	Path				The path which we want to query the list of files from.
	 * @param	OutFilesList		An array containing the list of files under the queried path.
	 * @param	bIncludeDeleted		Include files that have been deleted from the depot.
	 * @param	bSilent				If false (default) then write out any error info to the Log. Any error text can be retrieved by LastErrorMsg() regardless.
	 * @param	bIsFileRegexSearch	If false, it is a folder search. If true, it is a file regex search
	 * @return	Success or failure of the operation
	 */
	static UE_API bool GetFilesInDepotAtPath(const FString& Path, TArray<FString>& OutFilesList, bool bIncludeDeleted = false, bool bSilent = false, bool bIsFileRegexSearch = false);

	/**
	 * Use currently set source control provider to query the list of files in the depot under a list of paths.
	 * @note	Blocks until action is complete.
	 *
	 * @param	Paths				The paths which we want to query the list of files from.
	 * @param	OutFilesList		An array containing the list of files under the queried path.
	 * @param	bIncludeDeleted		Include files that have been deleted from the depot.
	 * @param	bSilent				If false (default) then write out any error info to the Log. Any error text can be retrieved by LastErrorMsg() regardless.
	 * @param	bIsFileRegexSearch	If false, it is a folder search. If true, it is a file regex search
	 * @return	Success or failure of the operation
	 */
	static UE_API bool GetFilesInDepotAtPaths(const TArray<FString>& Paths, TArray<FString>& OutFilesList, bool bIncludeDeleted = false, bool bSilent = false, bool bIsFileRegexSearch = false);

	/**
	 * Helper function to get a filename for a package name.
	 * @param	InPackageName	The package name to get the filename for
	 * @return the filename
	 */
	static UE_API FString PackageFilename(const FString& InPackageName);

	/**
	 * Helper function to get a filename for a package.
	 * @param	InPackage	The package to get the filename for
	 * @return the filename
	 */
	static UE_API FString PackageFilename(const UPackage* InPackage);

	/**
	 * Helper function to convert package name array into a filename array.
	 * @param	InPackageNames	The package name array
	 * @return an array of filenames
	 */
	static UE_API TArray<FString> PackageFilenames(const TArray<FString>& InPackageNames);

	/**
	 * Helper function to convert package array into filename array.
	 * @param	InPackages	The package array
	 * @return an array of filenames
	 */
	static UE_API TArray<FString> PackageFilenames(const TArray<UPackage*>& InPackages);

	/**
	 * Helper function to convert a filename array to absolute paths.
	 * @param	InFileNames	The filename array
	 * @return an array of filenames, transformed into absolute paths
	 */
	static UE_API TArray<FString> AbsoluteFilenames(const TArray<FString>& InFileNames);

	/**
	 * Helper function to annotate a file using a label
	 * @param	InProvider	The provider to use
	 * @param	InLabel		The label to use to retrieve the file
	 * @param	InFile		The file to annotate
	 * @param	OutLines	Output array of annotated lines
	 * @returns true if successful
	 */
	static UE_API bool AnnotateFile(ISourceControlProvider& InProvider, const FString& InLabel, const FString& InFile, TArray<FAnnotationLine>& OutLines);

	/**
	 * Helper function to annotate a file using a changelist/checkin identifier
	 * @param	InProvider				The provider to use
	 * @param	InCheckInIdentifier		The changelist/checkin identifier to use to retrieve the file
	 * @param	InFile					The file to annotate
	 * @param	OutLines				Output array of annotated lines
	 * @returns true if successful
	 */
	static UE_API bool AnnotateFile(ISourceControlProvider& InProvider, int32 InCheckInIdentifier, const FString& InFile, TArray<FAnnotationLine>& OutLines);

	/**
	 * Helper function to branch/integrate packages from one location to another maintaining
	 * a relationship between the files in source control (when possible)
	 * @param	DestPackage			The destination package
	 * @param	SourcePackage		The source package
	 * @Param	StateCacheUsage		Whether to use the source control state cache
	 * @return true if the file packages were successfully branched.
	 */
	static UE_API bool BranchPackage(UPackage* DestPackage, UPackage* SourcePackage, EStateCacheUsage::Type StateCacheUsage = EStateCacheUsage::ForceUpdate);

	/**
	 * Helper function to copy a package from one location to another
	 * @param	DestPackage             The destination package
	 * @param	SourcePackage           The source package
	 * @Param	StateCacheUsage         Whether to use the source control state cache
	 * @return true if the file packages were successfully branched.
	 */
	static UE_API bool CopyPackage(UPackage* DestPackage, UPackage* SourcePackage, EStateCacheUsage::Type StateCacheUsage = EStateCacheUsage::ForceUpdate);

	/**
	 * Helper function to get the ini filename for storing source control settings
	 * @return the filename
	 */
	static UE_API const FString& GetSettingsIni();

	/**
	 * Helper function to get the ini filename for storing global source control settings
	 * @return the filename
	 */
	static UE_API const FString& GetGlobalSettingsIni();

	/**
	* Helper function to retrieve the FAssetData associated with a given file
	* @return Whether the asset data could be retrieved or not
	*/
	static UE_API bool GetAssetData(const FString& InFileName, const FString& InPackageName, TArray<FAssetData>& OutAssets, TArray<FName>* OutDependencies = nullptr);

	/**
	 * Helper function to retrieve the FAssetData associated with a given file
	 * @return Whether the asset data could be retrieved or not
	 */
	static UE_API bool GetAssetData(const FString& InFileName, TArray<FAssetData>& OutAssets, TArray<FName>* OutDependencies = nullptr);

	/**
	* Helper function to retrieve the FAssetData associated with a given package name
	* @return Whether the asset data could be retrieved or not
	*/
	static UE_API bool GetAssetDataFromPackage(const FString& InPackageName, TArray<FAssetData>& OutAssets, TArray<FName>* OutDependencies = nullptr);

	/**
	 * Helper function to get the asset data from a file's history
	 * Note: will not query history to prevent recursion
	 */
	static UE_API bool GetAssetDataFromFileHistory(const FString& InFileName, TArray<FAssetData>& OutAssets, TArray<FName>* OutDependencies = nullptr, int64 MaxFetchSize = -1);

	/**
	 * Helper function to get the asset data from a file's history
	 * Note: will not query history to prevent recursion
	 */
	static UE_API bool GetAssetDataFromFileHistory(FSourceControlStatePtr InSourceControlState, TArray<FAssetData>& OutAssets, TArray<FName>* OutDependencies = nullptr, int64 MaxFetchSize = -1);

	/**
	 * Find packages that can be reverted in Source Control locations
	 */
	static UE_API bool ListRevertablePackages(TArray<FString>& OutRevertablePackageNames);

	/**
	 * Get the list of files and directories that source control should check when looking for changes.
	 *
	 * @param	bContentOnly	True to only include content directories.
	 */
	static UE_API TArray<FString> GetSourceControlLocations(const bool bContentOnly = false);

	/**
	 * Runs the steps the Changelists window performs before it submits the given files: notifies the pre-submit finalize
	 * listeners and virtualizes payloads. Virtualization may append description tags to InOutDescription.
	 * Does nothing and succeeds when virtualization is disabled. Game thread only.
	 *
	 * @param FileStates The states of the files about to be submitted.
	 * @param InOutDescription The submit description; updated with the tags virtualization adds.
	 * @param OutFailureMsg Set to the reason when this returns false.
	 * @return false when the submit must not go ahead.
	 */
	static UE_API bool RunPreSubmitSteps(const TArray<FSourceControlStateRef>& FileStates, FText& InOutDescription, FText& OutFailureMsg);

	/** Same as above for files named by path; looks up their states first and fails when that lookup fails. */
	static UE_API bool RunPreSubmitSteps(const TArray<FString>& FilesToSubmit, FText& InOutDescription, FText& OutFailureMsg);

#if WITH_EDITOR
	/**
	 * Loads a package that is a temporary copy of a file revision, for diffing or inspection. A package that is
	 * not temporary is loaded normally. The load is instanced so it does not collide with the live package.
	 *
	 * @param InTempPackagePath Path of the file to load.
	 * @param InOriginalPackagePath Path of the live package the file is a revision of. Empty when there is none.
	 * @return The loaded package, or null when the load fails.
	 */
	static UE_API UPackage* LoadPackageForDiff(const FPackagePath& InTempPackagePath, const FPackagePath& InOriginalPackagePath);

	/**
	 * Fetches a revision to a temporary file and loads it as in the overload above.
	 *
	 * @return The loaded package, or null when Revision is null, cannot be fetched or fails to load.
	 */
	static UE_API UPackage* LoadPackageForDiff(TSharedPtr<ISourceControlRevision> Revision);
#endif

};  // USourceControlHelpers


/** 
 * Helper class that ensures FSourceControl is properly initialized and shutdown by calling Init/Close in
 * its constructor/destructor respectively.
 */
class FScopedSourceControl
{
public:
	/** Constructor; Initializes Source Control Provider */
	UE_API FScopedSourceControl();

	/** Destructor; Closes Source Control Provider */
	UE_API ~FScopedSourceControl();

	/** Get the provider we are using */
	UE_API ISourceControlProvider& GetProvider();

private:
	bool bInitSourceControl = false;
};

#undef UE_API
