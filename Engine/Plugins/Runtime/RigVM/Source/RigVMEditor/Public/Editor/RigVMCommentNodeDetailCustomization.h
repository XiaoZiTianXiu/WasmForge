// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IDetailCustomization.h"
#include "UObject/WeakObjectPtr.h"
#include "Types/SlateEnums.h"

#define UE_API RIGVMEDITOR_API

class UEdGraphNode_Comment;

/**
 * Provides the Comment Text row for a comment node's details panel. All of the
 * remaining comment settings (color, font size, bubble, move mode, details) are
 * built by the property system from UEdGraphNode_Comment's reflection data.
 */
class FRigVMCommentNodeDetailCustomization : public IDetailCustomization
{
	FRigVMCommentNodeDetailCustomization()
	{}


public:

	// Makes a new instance of this detail layout class for a specific detail view requesting it
	static TSharedRef<IDetailCustomization> MakeInstance()
	{
		return MakeShareable(new FRigVMCommentNodeDetailCustomization);
	}

	/** IDetailCustomization interface */
	UE_API virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;

private:

	mutable TArray<TWeakObjectPtr<UEdGraphNode_Comment>> ObjectsBeingCustomized;

	UE_API void CleanupInvalidObjects() const;

	/** Returns false if there's nothing selected or the selected nodes don't all share the same comment text. */
	UE_API bool GetSharedText(FString& OutText) const;

	UE_API FText GetText() const;
	UE_API void SetText(const FText& InNewText, ETextCommit::Type InCommitType);

	UE_API void OnCopyText() const;
	UE_API bool CanCopyText() const;
	UE_API void OnPasteText();
	UE_API bool CanPasteText() const;
};



#undef UE_API
