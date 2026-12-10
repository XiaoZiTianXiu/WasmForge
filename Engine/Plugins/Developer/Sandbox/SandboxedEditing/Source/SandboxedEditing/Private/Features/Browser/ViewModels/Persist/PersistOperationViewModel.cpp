// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PersistOperationViewModel.h"

#include "Algo/AllOf.h"
#include "Algo/AnyOf.h"
#include "PersistSandboxWorkflow.h"

namespace UE::SandboxedEditing
{
FPersistOperationViewModel::FPersistOperationViewModel(FPersistSandboxWorkflow& InWorkflow)
	: Workflow(InWorkflow)
	, FilesMarkedForPersist(true, Workflow.GetPersistableFiles().NonSandboxPaths.Num())
{}

void FPersistOperationViewModel::ConfirmPersist() const
{
	TArray<FString> FilesToPersist;
	const TArray<FString>& NonSandboxPaths = GetPersistableFiles().NonSandboxPaths;
	for (int32 Index = 0; Index < NonSandboxPaths.Num(); ++Index)
	{
		if (IsFileMarkedForPersist(Index))
		{
			FilesToPersist.Add(NonSandboxPaths[Index]);
		}
	}
	
	Workflow.ConfirmPersist(
		MoveTemp(FilesToPersist)
		);
}

void FPersistOperationViewModel::CancelPersist() const
{
	Workflow.CancelPersist();
}

void FPersistOperationViewModel::SetFilePersisted(int32 InIndex, bool bShouldPersist)
{
	FilesMarkedForPersist[InIndex] = bShouldPersist;
}

bool FPersistOperationViewModel::IsFileMarkedForPersist(int32 InIndex) const
{
	return FilesMarkedForPersist[InIndex];
}

void FPersistOperationViewModel::SetAllFilesPersisted(bool bAllFiles)
{
	FilesMarkedForPersist = TBitArray(bAllFiles, Workflow.GetPersistableFiles().NonSandboxPaths.Num());
}

bool FPersistOperationViewModel::AreAllFilesMarkedForPersist() const
{
	return Algo::AllOf(FilesMarkedForPersist);
}

bool FPersistOperationViewModel::AreAnyFilesMarkedForPersist() const
{
	return Algo::AnyOf(FilesMarkedForPersist);
}

const FileSandboxCore::FGatheredFileChanges& FPersistOperationViewModel::GetPersistableFiles() const
{
	return Workflow.GetPersistableFiles();
}
}
