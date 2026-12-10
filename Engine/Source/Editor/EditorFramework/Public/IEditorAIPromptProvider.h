// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Internationalization/Text.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Textures/SlateIcon.h"
#include "UObject/NameTypes.h"

#define UE_API EDITORFRAMEWORK_API

class UToolMenu;
struct FToolMenuContext;

/** The question the AI assistant is asked when a prompt entry runs */
struct FEditorAIPromptRequest
{
	/** What the user sees in the conversation */
	FText VisiblePrompt;

	/** Extra context the assistant gets that the user does not see */
	FString HiddenContext;
};

/**
 * One menu entry that asks the AI assistant about the item used to open the menu.
 * Every member takes the context of the open menu, so an entry can describe the right-clicked item
 */
class IEditorAIPromptEntry
{
public:
	/** Name of the menu entry, unique within the menu. An unnamed entry still shows, and code cannot find it by name */
	virtual FName GetName() const = 0;

	/** Label of the menu entry */
	virtual FText GetLabel(const FToolMenuContext& InContext) const = 0;

	/** Tool tip of the menu entry */
	virtual FText GetToolTip(const FToolMenuContext& InContext) const = 0;

	/** Icon of the menu entry. The entry has no icon when the returned icon is not set */
	virtual FSlateIcon GetIcon(const FToolMenuContext& InContext) const = 0;

	/** Whether this context can build a request */
	virtual bool CanExecute(const FToolMenuContext& InContext) const = 0;

	/** Builds the request. The entry sends nothing when the visible prompt is blank */
	virtual FEditorAIPromptRequest BuildRequest(const FToolMenuContext& InContext) const = 0;

protected:
	~IEditorAIPromptEntry() = default;
};

/**
 * An IEditorAIPromptEntry whose label, tool tip and icon are fixed, and whose question comes from OnBuildRequest.
 */
struct FEditorAIPromptEntry : public IEditorAIPromptEntry
{
	using FCanExecuteEditorAIPrompt = TFunction<bool(const FToolMenuContext&)>;
	using FBuildEditorAIPromptRequest = TFunction<FEditorAIPromptRequest(const FToolMenuContext&)>;

	virtual ~FEditorAIPromptEntry() = default;

	/** Name of the menu entry, unique within the menu. An unnamed entry still shows, and code cannot find it by name */
	FName Name;
	/** Label of the menu entry */
	FText Label;
	/** Tool tip of the menu entry */
	FText ToolTip;
	/** Icon of the menu entry. The entry has no icon when this is not set */
	FSlateIcon Icon;
	/** Decides whether the entry is enabled. The entry is always enabled while this is unset */
	FCanExecuteEditorAIPrompt OnCanExecute;
	/** Builds the question. The entry sends nothing while this is unset */
	FBuildEditorAIPromptRequest OnBuildRequest;

	//~ Begin IEditorAIPromptEntry interface
	virtual FName GetName() const override
	{
		return Name;
	}

	virtual FText GetLabel(const FToolMenuContext& InContext) const override
	{
		return Label;
	}

	virtual FText GetToolTip(const FToolMenuContext& InContext) const override
	{
		return ToolTip;
	}

	virtual FSlateIcon GetIcon(const FToolMenuContext& InContext) const override
	{
		return Icon;
	}

	virtual bool CanExecute(const FToolMenuContext& InContext) const override
	{
		return OnBuildRequest && (!OnCanExecute || OnCanExecute(InContext));
	}

	virtual FEditorAIPromptRequest BuildRequest(const FToolMenuContext& InContext) const override
	{
		return OnBuildRequest ? OnBuildRequest(InContext) : FEditorAIPromptRequest();
	}
	//~ End IEditorAIPromptEntry interface
};

/**
 * Narrow interface that lets editor code offer an AI assistant menu entry without taking a hard dependency on the
 * AI assistant plugin. The plugin registers an implementation on startup.
 */
class IEditorAIPromptProvider
{
public:
	/** Register the given provider if none is already registered */
	static UE_API void Register(IEditorAIPromptProvider* InProvider);

	/** Unregister the given provider if it is the one registered */
	static UE_API void Unregister(IEditorAIPromptProvider* InProvider);

	/** Returns the registered AI prompt provider, or nullptr if the AI assistant plugin is not loaded */
	static UE_API IEditorAIPromptProvider* Get();

	/**
	 * Adds the given entry to the AI Prompt Provider's own section of the given menu. The provider owns the name, the
	 * label and the position of that section.
	 *
	 * @param InMenu The menu to extend
	 * @param InEntry The entry to offer. An unnamed entry still shows, but nothing can address it
	 */
	virtual void AddMenuEntry(UToolMenu& InMenu, const TSharedRef<IEditorAIPromptEntry>& InEntry) = 0;

protected:
	~IEditorAIPromptProvider() = default;

private:
	static IEditorAIPromptProvider* RegisteredProvider;
};

#undef UE_API
