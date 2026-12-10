// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFAnimNodeSnapshotFile.h"

#include "AnimNextExecuteContext.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "UAF/AnimNodeCore/UAFAnimNodeSerialization.h"
#include "UAFLogging.h"

namespace UE::UAF
{
	namespace Private
	{
		// The working directory is wherever the process launched from, so a relative path is taken as
		// relative to the project's Saved directory
		static FString ResolveSnapshotFilePath(const FString& InFilePath)
		{
			return FPaths::IsRelative(InFilePath) ? FPaths::Combine(FPaths::ProjectSavedDir(), InFilePath) : InFilePath;
		}

		static void WriteSnapshotBytes(FArchive& Ar, const TArray<uint8>& InBytes)
		{
			int32 NumBytes = InBytes.Num();
			Ar << NumBytes;
			Ar.Serialize(const_cast<uint8*>(InBytes.GetData()), NumBytes);
		}

		// Reads what WriteSnapshotBytes wrote. The length comes out of the file, so it is checked against
		// what is left of it before it sizes anything.
		static bool ReadSnapshotBytes(FArchive& Ar, TArray<uint8>& OutBytes)
		{
			int32 NumBytes = 0;
			Ar << NumBytes;

			if (Ar.IsError() || !IsPlausibleSnapshotCount(Ar, NumBytes))
			{
				return false;
			}

			OutBytes.SetNumUninitialized(NumBytes);
			Ar.Serialize(OutBytes.GetData(), NumBytes);
			return !Ar.IsError();
		}
	}

	bool SaveAnimNodeSnapshotToFile(FAnimNextExecuteContext& ExecuteContext, const FUAFAnimNodeStateSnapshot& InSnapshot, const FString& InFilePath)
	{
		if (InFilePath.IsEmpty())
		{
			UAF_RIGUNIT_LOG(Warning, TEXT("Asked to save an anim node state snapshot to a file without being given a file path."));
			return false;
		}

		TArray<uint8> FileData;
		FMemoryWriter Writer(FileData);
		Private::WriteSnapshotBytes(Writer, InSnapshot.NodeData);

		const FString ResolvedFilePath = Private::ResolveSnapshotFilePath(InFilePath);
		if (!FFileHelper::SaveArrayToFile(FileData, *ResolvedFilePath))
		{
			UAF_RIGUNIT_LOG(Warning, TEXT("Could not write an anim node state snapshot to '%s'."), *ResolvedFilePath);
			return false;
		}

		return true;
	}

	bool LoadAnimNodeSnapshotFromFile(FAnimNextExecuteContext& ExecuteContext, const FString& InFilePath, FUAFAnimNodeStateSnapshot& OutSnapshot)
	{
		if (InFilePath.IsEmpty())
		{
			UAF_RIGUNIT_LOG(Warning, TEXT("Asked to load an anim node state snapshot from a file without being given a file path."));
			return false;
		}

		const FString ResolvedFilePath = Private::ResolveSnapshotFilePath(InFilePath);

		TArray<uint8> FileData;
		if (!FFileHelper::LoadFileToArray(FileData, *ResolvedFilePath))
		{
			UAF_RIGUNIT_LOG(Warning, TEXT("Could not read an anim node state snapshot from '%s'."), *ResolvedFilePath);
			return false;
		}

		// Anything left over means the file was not written by SaveAnimNodeSnapshotToFile
		FMemoryReader Reader(FileData);
		if (!Private::ReadSnapshotBytes(Reader, OutSnapshot.NodeData) || !Reader.AtEnd())
		{
			UAF_RIGUNIT_LOG(Warning, TEXT("'%s' does not hold an anim node state snapshot this build can read."), *ResolvedFilePath);
			return false;
		}

		return true;
	}
}
