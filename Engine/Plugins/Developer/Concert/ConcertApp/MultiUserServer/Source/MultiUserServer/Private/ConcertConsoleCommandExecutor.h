// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/IConsoleManager.h"

struct FInputChord;

namespace UE::MultiUserServer
{
	/** Executes commands put into the output log */
	class FConcertConsoleCommandExecutor : public IConsoleCommandExecutor
	{
	public:
	
		static FName StaticName();

		//~ Begin IConsoleCommandExecutor Interface
		virtual FName GetName() const override;
		virtual FText GetDisplayName() const override;
		virtual FText GetDescription() const override;
		virtual FText GetHintText() const override;
		virtual void GetSuggestedCompletions(const TCHAR* Input, TArray<FConsoleSuggestion>& Out) override;
		virtual void GetExecHistory(TArray<FString>& Out) override;
		virtual bool Exec(const TCHAR* Input) override;
		virtual bool AllowHotKeyClose() const override;
		virtual bool AllowMultiLine() const override;
		virtual FInputChord GetHotKey() const override;
		virtual FInputChord GetIterateExecutorHotKey() const override;
		//~ End IConsoleCommandExecutor Interface
	};
}
