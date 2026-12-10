// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/StrongObjectPtr.h"

class UTransactor;

/**
 * RAII scope for editor tests that transact.
 * For its lifetime, GEditor's transactions go to a private buffer made by UEditorEngine::CreateTrans, so the editor's undo hooks still fire.
 * On destruction the buffer it replaced is restored and the private one discarded, so the objects its transactions referenced can be collected.
 * Use it instead of GEditor->ResetTransaction, which also wipes the undo history of a user running tests in an interactive editor.
 *
 * Constructed while a transaction is open or being applied, it installs nothing and IsActive returns false; the caller should then fail the test.
 * Release or destroy an active scope with no transaction open or being applied. Scopes nest, and must be released in reverse order of construction.
 *
 * The user's history, pending redo included, comes back as it was unless the test does one of the following while the scope lives:
 * - Destroys or loads an editor world, deletes assets through ObjectTools, or reloads packages.
 *   The engine's own GEditor->ResetTransaction then resets only the private buffer,
 *   while the user's buffer, still held by the scope, keeps its references.
 *   A world it references leaks, which Editor.CheckForWorldGCLeaksAreFatal (on by default) makes fatal;
 *   an asset delete sees it as an external referencer.
 *   Before such a step, release every live scope, innermost first, until GEditor->Trans is the editor's own buffer again.
 * - Starts or ends PIE: its undo barrier is pushed and popped on whichever buffer is installed, so a barrier can outlive the session.
 * - Ticks the editor (a latent test) while the user edits, moves keyboard focus off an uncommitted text edit,
 *   or opens or closes UI bound to GEditor->Trans, such as the Undo History panel.
 *   The user's edits go to the private buffer and are discarded with it, and a listener bound to one buffer and unbound from the other dangles.
 * Listeners bound to the replaced buffer before the scope, such as the Undo History panel or Sequencer, do not see the test's transactions.
 */
class FScopedTestTransactionBuffer
{
public:
	UNREALED_API FScopedTestTransactionBuffer();
	UNREALED_API ~FScopedTestTransactionBuffer();

	FScopedTestTransactionBuffer(const FScopedTestTransactionBuffer&) = delete;
	FScopedTestTransactionBuffer& operator=(const FScopedTestTransactionBuffer&) = delete;

	/**
	 * Restores the buffer this scope replaced and discards the private one before the scope ends, e.g. to release test assets first.
	 * Later calls, and the destructor, then do nothing.
	 */
	UNREALED_API void Release();

	/** @return Whether the scope installed its buffer and has not been released; a nested scope may have replaced the buffer since. */
	UNREALED_API bool IsActive() const;

	/** @return The private buffer this scope made; the scope must be active. */
	UNREALED_API UTransactor& GetBuffer() const;

private:
	TStrongObjectPtr<UTransactor> EditorBuffer;
	TStrongObjectPtr<UTransactor> TestBuffer;
};
