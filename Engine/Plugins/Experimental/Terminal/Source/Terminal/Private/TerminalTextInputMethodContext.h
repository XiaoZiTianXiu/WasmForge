// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/UnrealString.h"
#include "GenericPlatform/ITextInputMethodSystem.h"
#include "Layout/Geometry.h"
#include "Math/Vector2D.h"
#include "Templates/SharedPointer.h"

class FGenericWindow;
class STerminal;
class SWindow;

/** Platform IME text-input context that routes OS input-method composition into an STerminal's shell session. */
class FTerminalTextInputMethodContext : public ITextInputMethodContext
{
public:
	/** InOwner must call KillContext before it is destroyed. */
	explicit FTerminalTextInputMethodContext(STerminal* InOwner);

	/** Sever the link to the owning widget so no further IME callback touches a destroyed widget. */
	void KillContext();

	/** Cache the Slate window containing the terminal so GetWindow() can return its native window. */
	void CacheWindow();

	/** Update the cached geometry (used to place the IME candidate window). Returns true if it changed. */
	bool UpdateCachedGeometry(const FGeometry& InGeometry);

	/** Drop text that compositions already committed to the shell from the document the IME sees, and tell the IME.
	 *  Call only outside IME callbacks (e.g. from the widget tick): the IME holds the document lock during them. */
	TERMINAL_API void FlushCommittedText(ITextInputMethodChangeNotifier* Notifier);

	//~ Begin ITextInputMethodContext interface
	virtual bool IsComposing() override;
	virtual bool IsReadOnly() override;
	virtual uint32 GetTextLength() override;
	virtual void GetSelectionRange(uint32& OutBegin, uint32& OutLength, ECaretPosition& OutCaret) override;
	virtual void SetSelectionRange(const uint32 InBegin, const uint32 InLength, const ECaretPosition InCaret) override;
	virtual void GetTextInRange(const uint32 InBegin, const uint32 InLength, FString& OutString) override;
	virtual void SetTextInRange(const uint32 InBegin, const uint32 InLength, const FString& InString) override;
	virtual int32 GetCharacterIndexFromPoint(const FVector2D& Point) override;
	virtual bool GetTextBounds(const uint32 InBegin, const uint32 InLength, FVector2D& OutPosition, FVector2D& OutSize) override;
	virtual void GetScreenBounds(FVector2D& OutPosition, FVector2D& OutSize) override;
	virtual TSharedPtr<FGenericWindow> GetWindow() override;
	virtual void BeginComposition() override;
	virtual void UpdateCompositionRange(const int32 InBegin, const uint32 InLength) override;
	virtual void EndComposition() override;
	//~ End ITextInputMethodContext interface

private:
	/** Widget whose composition state this context edits; not owned, cleared by KillContext before the widget is destroyed. */
	STerminal* Owner;
	/** Window containing Owner, cached by CacheWindow; GetWindow returns its native window. */
	TWeakPtr<SWindow> CachedParentWindow;
	/** Owner's geometry from UpdateCachedGeometry; maps cursor cells to screen space for the IME. */
	FGeometry CachedGeometry;
	/** Text committed by ended compositions, already sent to the shell. It stays at the start of the document the IME
	 *  sees until FlushCommittedText, so an IME that ends one composition and starts the next in the same edit (Korean
	 *  moving a final consonant into the next syllable) still finds the committed syllable before the caret. */
	FString CommittedText;
};
