// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::FileSandboxCore
{
enum class EDeleteSandboxErrorCode : uint8
{
	/** Sandbox was deleted successfully. */
	Success,

	/** Given sandbox name could not be resolved to any sandbox. */
	InvalidName,

	/** Given directory does not contain any sandbox. */
	InvalidDirectory,

	/** An I/O error occured, e.g. the directory could not be deleted. */
	IOError,
	
	/**
	 * Failed to leave the sandbox. Most likely because the sandbox is locked.
	 * If you need more info consider calling LeaveSandbox explicitly before.
	 */
	CannotLeaveSandbox,
};

/** Describes the result of the delete operation, with a reason of why it failed. */
struct FDeleteSandboxResult
{
	/** Describes the result of the delete operation, with a reason of why it failed. */
	EDeleteSandboxErrorCode ErrorCode = EDeleteSandboxErrorCode::Success;

	FDeleteSandboxResult() = default;
	FDeleteSandboxResult(EDeleteSandboxErrorCode InErrorCode) : ErrorCode(InErrorCode) {}

	/** @return Whether the sandbox was successfully deleted. */
	bool IsSuccess() const { return ErrorCode == EDeleteSandboxErrorCode::Success; }
};
}