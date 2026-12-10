// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "CADData.h"
#include "CADOptions.h"

namespace DatasmithDispatcher
{
using ETaskState = CADLibrary::ECADParsingResult;

struct FTask
{
	FTask() = default;

	FTask(const CADLibrary::FFileDescriptor& InFile, const CADLibrary::EMesher InMesher)
		: FileDescription(InFile)
		, Mesher(InMesher)
		, State(ETaskState::UnTreated)
	{
	}

	CADLibrary::FFileDescriptor FileDescription;
	CADLibrary::EMesher Mesher;
	int32 Index = -1;
	ETaskState State = ETaskState::Unknown;

};

} // NS DatasmithDispatcher
