// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IDetailCustomization.h"
#include "Input/Reply.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "EditorUndoClient.h"

class IDetailLayoutBuilder;
class UBlendSpace;
class UBlendSpaceController;
class UAnimGraphNode_BlendSpaceGraphBase;
enum class EBlendSpaceNotifyType : uint8;
struct FBlendSpaceNotifyPayload;

class FBlendSpaceDetails : public IDetailCustomization, public FEditorUndoClient
{
public:
	FBlendSpaceDetails();
	~FBlendSpaceDetails();

	static TSharedRef<IDetailCustomization> MakeInstance()
	{
		return MakeShareable( new FBlendSpaceDetails() );
	}

	// IDetailCustomization interface
	virtual void CustomizeDetails(class IDetailLayoutBuilder& DetailBuilder) override;

	// FEditorUndoClient interface
	virtual void PostUndo(bool bSuccess) override;
	virtual void PostRedo(bool bSuccess) override { PostUndo(bSuccess); }
	// End of FEditorUndoClient interface.

private:
	FReply HandleClearSamples();
	FReply HandleAnalyzeSamples();
	void HandleAnalysisFunctionChanged(int32 AxisIndex, TSharedPtr<FString> NewItem);
	void HandleBlendSpaceModified(UBlendSpace* InBlendSpace, EBlendSpaceNotifyType NotifyType, const FBlendSpaceNotifyPayload& Payload);
	void RefreshDetails() const;
	UBlendSpaceController& GetController() const;

	IDetailLayoutBuilder* Builder;
	UBlendSpace* BlendSpace;
	TWeakObjectPtr<UBlendSpaceController> Controller;
	TWeakObjectPtr<UAnimGraphNode_BlendSpaceGraphBase> BlendSpaceNode;
	TArray<TSharedPtr<FString>> AnalysisFunctionNames[3];
};
