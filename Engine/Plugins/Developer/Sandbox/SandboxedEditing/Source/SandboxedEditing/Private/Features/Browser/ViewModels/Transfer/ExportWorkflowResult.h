// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "Templates/UnrealTemplate.h"

namespace UE::SandboxedEditing
{
/** Gives an indication of the workflow's result. */
enum class EExportWorkflowResult : uint8
{
	Success,
	SomeErrors,
	Cancelled,
	
	Count
};

/** Describes the result of a finished export workflow. */
struct FExportWorkflowResult
{
	/** Gives an indication of the workflow's result. */
	EExportWorkflowResult ExportResult;
	
	/** Sandboxes that failed to be exported. */
	TArray<FString> SandboxesWithErrors;
};
}
