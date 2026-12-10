// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IEditorAIPromptProvider.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/NameTypes.h"

class UToolMenu;



namespace UE::AIAssistant
{

/**
 * Builds the "AI Assistant" menu section for any editor code that offers a prompt entry.
 *
 * FToolMenuPrompts owns the section, names it, and places it. Every entry therefore looks the same.
 */
class FToolMenuPrompts : public IEditorAIPromptProvider
{
public:
	FToolMenuPrompts() = default;
	UE_NONCOPYABLE(FToolMenuPrompts)

	/** Name of the AI Assistant menu section */
	static const FName SectionName;

	/** Make the name of the Dynamic Section used to store the menu entry. Returns None if the entry has no name */
	static FName MakeDynamicSectionName(const FName InEntryName);

	void Register();
	void Unregister();

	//~ Begin IEditorAIPromptProvider interface
	virtual void AddMenuEntry(UToolMenu& InMenu, const TSharedRef<IEditorAIPromptEntry>& InEntry) override;
	//~ End IEditorAIPromptProvider interface

private:
	/** Adds InEntry to the "AI Assistant" section of InMenu, and creates that section when it has none */
	static void BuildSection(UToolMenu& InMenu, const TSharedRef<IEditorAIPromptEntry>& InEntry);

	static void SendPrompt(const FName InEntryName, const FEditorAIPromptRequest& InRequest);
};

} // namespace UE::AIAssistant
