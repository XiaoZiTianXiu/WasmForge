// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SourceControlOperationBase.h"

/** Source control operation for cloning a project repository into a directory */
class FLoreClone : public FSourceControlOperationBase
{
public:
	// ISourceControlOperation interface
	virtual FName GetName() const override
	{
		return "Clone";
	}

	const FString& GetProjectUrl() const
	{
		return ProjectUrl;
	}

	void SetProjectUrl(const FString& InProjectUrl)
	{
		ProjectUrl = InProjectUrl;
	}

	const FString& GetProjectId() const
	{
		return ProjectId;
	}

	void SetProjectId(const FString& InProjectId)
	{
		ProjectId = InProjectId;
	}

	const FString& GetRevision() const
	{
		return Revision;
	}

	void SetRevision(const FString& InRevision)
	{
		Revision = InRevision;
	}

	const FString& GetView() const
	{
		return View;
	}

	void SetView(const FString& InView)
	{
		View = InView;
	}

	bool IsBare() const
	{
		return bBare;
	}

	void SetBare(const bool bInBare)
	{
		bBare = bInBare;
	}

protected:
	/** Project url */
	FString ProjectUrl;

	/** Project id */
	FString ProjectId;

	/** Revision to clone; empty clones head */
	FString Revision;

	/** Path to a file holding the client side view filter to clone through; empty clones everything */
	FString View;

	/** Whether to clone the repository data only, without a working copy */
	bool bBare = false;
};

using FLoreProjectInit UE_DEPRECATED(5.9, "Use FLoreClone instead.") = FLoreClone;

/** Source control operation for preparing an already cloned project repository for use at a given branch and revision */
class FLorePrepare : public FSourceControlOperationBase
{
public:
	// ISourceControlOperation interface
	virtual FName GetName() const override
	{
		return "Prepare";
	}

	const FString& GetBranch() const
	{
		return Branch;
	}

	void SetBranch(const FString& InBranch)
	{
		Branch = InBranch;
	}

	const FString& GetRevision() const
	{
		return Revision;
	}

	void SetRevision(const FString& InRevision)
	{
		Revision = InRevision;
	}

	bool IsReset() const
	{
		return bReset;
	}

	void SetReset(const bool bInReset)
	{
		bReset = bInReset;
	}

protected:
	/** Branch to prepare; empty prepares the default branch */
	FString Branch;

	/** Revision to prepare; empty prepares head */
	FString Revision;

	/** Whether to reset the repository data */
	bool bReset = false;
};

/** Source control operation for releasing locks held by other users */
class FLoreUnlock : public FSourceControlOperationBase
{
public:
	// ISourceControlOperation interface
	virtual FName GetName() const override
	{
		return "Unlock";
	}

	void SetUnlockAll(const bool bInUnlockAll)
	{
		bUnlockAll = bInUnlockAll;
	}

	bool IsUnlockAll() const
	{
		return bUnlockAll;
	}

protected:
	/** Users who have to get all their locks released are identified by an input file */
	bool bUnlockAll = false;
};
