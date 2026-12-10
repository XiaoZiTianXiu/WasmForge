// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/ScopedTestTransactionBuffer.h"

#include "CoreGlobals.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Internationalization/Internationalization.h"
#include "UObject/UObjectGlobals.h"

FScopedTestTransactionBuffer::FScopedTestTransactionBuffer()
{
	checkf(GEditor && GEditor->Trans, TEXT("FScopedTestTransactionBuffer needs the editor and its transaction buffer."));
	// an open transaction would end on the private buffer, and CreateTrans replaces the undo/redo context an undo in progress still uses;
	// the buffer is asked too because GUndo is cleared inside some open transactions, e.g. construction-script reruns
	if (GUndo || GEditor->Trans->IsActive() || GIsTransacting)
	{
		return;
	}
	EditorBuffer.Reset(GEditor->Trans.Get());
	TestBuffer.Reset(GEditor->CreateTrans());
	GEditor->Trans = TestBuffer.Get();
}

FScopedTestTransactionBuffer::~FScopedTestTransactionBuffer()
{
	Release();
}

void FScopedTestTransactionBuffer::Release()
{
	if (!IsActive())
	{
		return;
	}
	checkf(GEditor && GEditor->Trans == TestBuffer.Get()
		, TEXT("Another transaction buffer replaced this scope's and outlived it; scopes must be released in reverse order."));
	checkf(!GUndo && !TestBuffer->IsActive(), TEXT("A transaction open on the private buffer would end on the restored one, which never began it."));
	checkf(!GIsTransacting, TEXT("Resetting the private buffer while one of its transactions is being applied is unsupported."));
	GEditor->Trans = EditorBuffer.Get();
	TestBuffer->Reset(NSLOCTEXT("ScopedTestTransactionBuffer", "Discard", "Test transactions discarded"));
	// UTransBuffer::Initialize binds the buffer to OnObjectsReinstanced
	FCoreUObjectDelegates::OnObjectsReinstanced.RemoveAll(TestBuffer.Get());
	TestBuffer.Reset();
	EditorBuffer.Reset();
}

bool FScopedTestTransactionBuffer::IsActive() const
{
	return TestBuffer.IsValid();
}

UTransactor& FScopedTestTransactionBuffer::GetBuffer() const
{
	checkf(IsActive(), TEXT("FScopedTestTransactionBuffer::GetBuffer called on a scope that never installed its buffer or was released."));
	return *TestBuffer;
}
