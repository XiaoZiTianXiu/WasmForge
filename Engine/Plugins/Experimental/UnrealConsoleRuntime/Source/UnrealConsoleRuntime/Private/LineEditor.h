// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"

// Reusable console line editing system to allow for cursor movement, history, and tab completion
// Can be moved to the engine if other things could use it
//
// NOTE: Currently Windows only until Mac/Linux support is added and tested (very differnt code)
namespace UE::LineEditor
{
	class FHistory
	{
	public:
		void Append(const FString& Line);
		int32 Num() const { return Entries.Num(); }
		const FString& Get(int32 Index) const
		{
			if (!Entries.IsValidIndex(Index))
			{
				static const FString EmptyEntry;
				return EmptyEntry;
			}
			return Entries[Index];
		}

		// load/save to ini file
		void Load(const FString& IniPath);
		void Save(const FString& IniPath) const;

	private:
		TArray<FString> Entries;
		static constexpr int32 MaxEntries = 1000;
	};

	// delegate type for consumer code to supply completions on tab keypress
	// Receives the current buffer truncated to the cursor, returns candidate
	// full-token replacements (the library splits the trailing whitespace-
	// delimited token, replaces it with the chosen candidate, and handles
	// longest-common-prefix advancement on ambiguous matches).
	using FCompletionCallback = TFunctionRef<TArray<FString>(const FString& BufferToCursor)>;

	// Return true if the console is interactive (ie stdin not piped from a file)
	bool IsInteractiveConsole();

	// get a line of text, with optional cursor, etc handling if supported
	bool ReadLine(FString& OutLine, const FString& Prompt, FHistory& History, FCompletionCallback CompleteFn);

	// scoped class to enable raw console mode for when we want cursor, tab, etc
	class FRawModeScope
	{
	public:
		FRawModeScope();
		~FRawModeScope();
		FRawModeScope(const FRawModeScope&) = delete;
		FRawModeScope& operator=(const FRawModeScope&) = delete;

	private:
		// opaque platform state — HANDLE on Windows, unused elsewhere
		void* InHandle = nullptr;
		void* OutHandle = nullptr;
		uint32 OriginalInMode = 0;
		uint32 OriginalOutMode = 0;
		bool bConsole = false;
		bool bOutModeChanged = false;
	};
}
