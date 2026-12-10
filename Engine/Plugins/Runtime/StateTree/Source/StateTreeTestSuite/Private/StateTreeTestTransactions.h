// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::StateTree::Tests
{

/**
 * Swaps in an empty undo buffer for the scope of a test, so the transactions its scripted edits open stay out of the editor's undo
 * history (opening one there would also discard the user's redo history). Requires GEditor.
 * While a transaction is open the buffer is left alone, since swapping it would strand that transaction; the edits then join it.
 */
struct FScopedTestTransactionBuffer
{
	FScopedTestTransactionBuffer()
		: Original(GEditor->Trans.Get())
	{
		if (GIsTransacting || (Original && Original->IsActive()))
		{
			return;
		}

		Test.Reset(NewObject<UTransBuffer>());
		Test->Initialize(8 * 1024 * 1024);
		GEditor->Trans = Test.Get();
	}

	~FScopedTestTransactionBuffer()
	{
		if (Test)
		{
			GEditor->Trans = Original.Get();
		}
	}

	FScopedTestTransactionBuffer(const FScopedTestTransactionBuffer&) = delete;
	FScopedTestTransactionBuffer& operator=(const FScopedTestTransactionBuffer&) = delete;

	TStrongObjectPtr<UTransactor> Original;
	TStrongObjectPtr<UTransBuffer> Test;
};

} // namespace UE::StateTree::Tests
