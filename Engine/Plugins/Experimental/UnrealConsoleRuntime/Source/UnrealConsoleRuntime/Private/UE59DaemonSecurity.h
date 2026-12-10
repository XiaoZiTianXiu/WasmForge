// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// UE 5.9: access control and input limits for the Unreal Console daemon and the
// file-writing tools. 5.9-only file; UE6 has no equivalent yet.

#pragma once

#include "CoreMinimal.h"

class FSocket;

namespace UE::UnrealConsole::Security
{
	/** 32 bytes from the OS cryptographic generator, as 64 lowercase hex characters. Empty if the generator failed. */
	FString GenerateSessionToken();

	/** Writes Text (UTF-8) to Path so that only the current user can read it (owner-only DACL on Windows, 0600 elsewhere). */
	bool WriteOwnerOnlyFile(const FString& Path, const FString& Text);

	/** Constant-time comparison (no early exit on the first differing character). */
	bool TokenEquals(const FString& A, const FString& B);

	/**
	 * Splits "<token> <request>" and checks the token. On success OutRequest holds the rest of the line, trimmed.
	 */
	bool CheckRequestToken(const FString& Line, const FString& Token, FString& OutRequest);

	/**
	 * Reads one newline-terminated UTF-8 line. Fails (returns false) on a socket error, EOF, a line longer than MaxBytes,
	 * or when the whole line has not arrived DeadlineSeconds after the call.
	 */
	bool ReadLineWithDeadline(FSocket* Sock, FString& OutLine, double DeadlineSeconds, int32 MaxBytes);

	/** Plugin names a client may ask to mount: [A-Za-z0-9_-], 1-128 characters, not a reserved mount root (Engine, Game, Script, Temp, Memory, Config). */
	bool IsAllowedPluginName(const FString& PluginName, FString* OutReason = nullptr);

	/**
	 * Resolves a client-supplied output path under the project's Saved directory (relative paths are taken relative to
	 * it). Fails, with a reason, for a path that leaves Saved after normalization.
	 */
	bool ResolveOutputPathUnderSaved(const FString& RequestedPath, FString& OutAbsolutePath, FString* OutReason = nullptr);
}
