// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/IConsoleManager.h"

class UGameEngine;

class FEngineConsoleCommandExecutor final : public IConsoleCommandExecutor
{
public:
	explicit FEngineConsoleCommandExecutor(UGameEngine* GameEngine);
	~FEngineConsoleCommandExecutor();

	static FName StaticName();

	FName GetName() const final;
	FText GetDisplayName() const final;
	FText GetDescription() const final;
	FText GetHintText() const final;

	void GetSuggestedCompletions(const TCHAR* Input, TArray<FConsoleSuggestion>& Out) final;
	void GetExecHistory(TArray<FString>& Out) final;
	bool Exec(const TCHAR* Input) final;

	bool AllowHotKeyClose() const final;
	bool AllowMultiLine() const final;
	FInputChord GetHotKey() const final;
	FInputChord GetIterateExecutorHotKey() const final;

private:
	bool ExecInternal(const TCHAR* Input) const;

	UGameEngine* GameEngine;
};
