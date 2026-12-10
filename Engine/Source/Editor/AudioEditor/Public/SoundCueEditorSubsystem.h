// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorSubsystem.h"
#include "Math/Color.h"
#include "Math/IntPoint.h"
#include "Templates/SubclassOf.h"

#include "SoundCueEditorSubsystem.generated.h"

#define UE_API AUDIOEDITOR_API

class UEdGraphNode_Comment;
class UEdGraphPin;
class USoundCue;
class USoundNode;

USTRUCT(meta = (PythonType))
struct FSoundCueNodeDescription
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	TObjectPtr<USoundNode> Node;

	UPROPERTY(meta = (PythonReadOnly))
	FText Title;

	UPROPERTY(meta = (PythonReadOnly))
	int32 MinChildren = 0;

	UPROPERTY(meta = (PythonReadOnly))
	int32 MaxChildren = 0;

	UPROPERTY(meta = (PythonReadOnly))
	FIntPoint Position = FIntPoint::ZeroValue;

	/** Text of the comment bubble above the node. */
	UPROPERTY(meta = (PythonReadOnly))
	FString NodeComment;

	/** Whether the comment bubble shows. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bCommentVisible = false;

	/** One entry per input, in order. Unconnected inputs are null. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<TObjectPtr<USoundNode>> Children;

	/** Readable editable properties, exported as text. */
	UPROPERTY(meta = (PythonReadOnly))
	TMap<FName, FString> Properties;
};

USTRUCT(meta = (PythonType))
struct FSoundCueCommentDescription
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	TObjectPtr<UEdGraphNode_Comment> Comment;

	UPROPERTY(meta = (PythonReadOnly))
	FString Text;

	/** Top-left corner, in graph units. */
	UPROPERTY(meta = (PythonReadOnly))
	FIntPoint Position = FIntPoint::ZeroValue;

	UPROPERTY(meta = (PythonReadOnly))
	FIntPoint Size = FIntPoint::ZeroValue;

	UPROPERTY(meta = (PythonReadOnly))
	FLinearColor Color = FLinearColor::White;

	/** Nodes that overlap the box, using the node sizes AddCommentBoxAroundNodes estimates. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<TObjectPtr<USoundNode>> Nodes;
};

USTRUCT(meta = (PythonType))
struct FSoundCueDescription
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	FString Asset;

	UPROPERTY(meta = (PythonReadOnly))
	TObjectPtr<USoundNode> Root;

	UPROPERTY(meta = (PythonReadOnly))
	float VolumeMultiplier = 1.0f;

	UPROPERTY(meta = (PythonReadOnly))
	float PitchMultiplier = 1.0f;

	UPROPERTY(meta = (PythonReadOnly))
	float Duration = 0.0f;

	UPROPERTY(meta = (PythonReadOnly))
	TArray<FSoundCueNodeDescription> Nodes;

	UPROPERTY(meta = (PythonReadOnly))
	TArray<FSoundCueCommentDescription> Comments;
};

/** Scriptable Sound Cue graph authoring. Edits go through the Sound Cue graph schema, the same path the Sound Cue editor uses. Prefer MetaSounds for new sounds. */
UCLASS(MinimalAPI)
class USoundCueEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	/** Creates a new, empty Sound Cue asset at PackagePath/AssetName. PackagePath may be an internal or virtual path. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCue")
	UE_API USoundCue* CreateSoundCue(const FString& PackagePath, const FString& AssetName);

	/** Returns every concrete sound node class that can be added to a Sound Cue. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCue")
	UE_API TArray<UClass*> GetSoundNodeClasses();

	/** Returns every node in the Sound Cue, connected or not. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCue")
	UE_API TArray<USoundNode*> GetNodes(USoundCue* SoundCue);

	/** Adds an unconnected node of NodeClass to the Sound Cue. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCue")
	UE_API USoundNode* AddNode(USoundCue* SoundCue, TSubclassOf<USoundNode> NodeClass);

	/** Removes a node from the Sound Cue, breaking all of its connections. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCue")
	UE_API void RemoveNode(USoundCue* SoundCue, USoundNode* Node);

	/** Connects Node to the Sound Cue output, replacing any existing root connection. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCue")
	UE_API void SetRootNode(USoundCue* SoundCue, USoundNode* Node);

	/** Connects ChildNode into ParentNode's input at ChildIndex, adding inputs up to the parent's maximum if needed. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCue")
	UE_API void ConnectNodes(USoundCue* SoundCue, USoundNode* ParentNode, USoundNode* ChildNode, int32 ChildIndex);

	/** Breaks the connection into ParentNode's input at ChildIndex. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCue")
	UE_API void DisconnectChild(USoundCue* SoundCue, USoundNode* ParentNode, int32 ChildIndex);

	/** Arranges the graph right to left from the output, stacking each node's inputs vertically. Overwrites existing node positions. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCue")
	UE_API void LayoutSoundCue(USoundCue* SoundCue);

	/**
	 * Moves Node so its top-left corner is at Position, in graph units and not snapped to the grid. Coordinates must lie within a
	 * million units of the origin.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCue")
	UE_API void SetNodePosition(USoundCue* SoundCue, USoundNode* Node, FIntPoint Position);

	/** Sets the comment bubble above Node and whether it shows. Empty text removes the comment and hides the bubble. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCue")
	UE_API void SetNodeComment(USoundCue* SoundCue, USoundNode* Node, const FString& Text, bool bVisible = true);

	/** Adds an empty input to Node, up to the node's maximum number of children. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCue")
	UE_API void AddNodeInput(USoundCue* SoundCue, USoundNode* Node);

	/** Removes Node's input at InputIndex, and any connection to it, down to the node's minimum number of children. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCue")
	UE_API void RemoveNodeInput(USoundCue* SoundCue, USoundNode* Node, int32 InputIndex);

	/**
	 * Adds a comment box with Text whose top-left corner is Position and whose size is Size, in graph units and not snapped to
	 * the grid. Coordinates must lie within a million units of the origin.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCue")
	UE_API UEdGraphNode_Comment* AddCommentBox(USoundCue* SoundCue, const FString& Text, FIntPoint Position, FIntPoint Size);

	/**
	 * Adds a comment box with Text around Nodes, as Create Comment from Selection does. Node sizes are estimated the way
	 * LayoutSoundCue does, so a box around large nodes may need resizing with SetCommentBoxBounds.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCue")
	UE_API UEdGraphNode_Comment* AddCommentBoxAroundNodes(USoundCue* SoundCue, const FString& Text, const TArray<USoundNode*>& Nodes);

	/** Returns every comment box in the Sound Cue graph. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCue")
	UE_API TArray<UEdGraphNode_Comment*> GetCommentBoxes(USoundCue* SoundCue);

	/** Renames a comment box. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCue")
	UE_API void SetCommentBoxText(USoundCue* SoundCue, UEdGraphNode_Comment* Comment, const FString& Text);

	/** Moves and resizes a comment box, with the same coordinates as AddCommentBox. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCue")
	UE_API void SetCommentBoxBounds(USoundCue* SoundCue, UEdGraphNode_Comment* Comment, FIntPoint Position, FIntPoint Size);

	/** Sets the color of a comment box's title bar and fill. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCue")
	UE_API void SetCommentBoxColor(USoundCue* SoundCue, UEdGraphNode_Comment* Comment, FLinearColor Color);

	/** Removes a comment box. The nodes inside it are kept. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCue")
	UE_API void RemoveCommentBox(USoundCue* SoundCue, UEdGraphNode_Comment* Comment);

	/** Describes the Sound Cue graph: root, nodes, child connections, readable editable properties and comment boxes. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCue")
	UE_API FSoundCueDescription DescribeSoundCue(USoundCue* SoundCue);

private:
	enum class EAssetAccess : uint8
	{
		Read,
		Write
	};

	bool ValidateSoundCue(const TCHAR* FunctionName, const USoundCue* SoundCue, EAssetAccess Access) const;
	bool ValidateNodeInSoundCue(const TCHAR* FunctionName, const USoundCue* SoundCue, const USoundNode* Node) const;
	bool ValidateCommentInSoundCue(const TCHAR* FunctionName, const USoundCue* SoundCue, const UEdGraphNode_Comment* Comment, EAssetAccess Access) const;
	bool ValidateCommentBounds(const TCHAR* FunctionName, const FIntPoint& Position, const FIntPoint& Size) const;
	UEdGraphNode_Comment* SpawnCommentBox(USoundCue* SoundCue, const FString& Text, const FIntPoint& Position, const FIntPoint& Size) const;
	bool ValidateChildIndex(const TCHAR* FunctionName, const USoundNode* ParentNode, int32 ChildIndex) const;
	UEdGraphPin* FindOrAddInputPin(USoundNode* ParentNode, int32 ChildIndex) const;
	void FinishEdit(USoundCue* SoundCue) const;

	/** Finishes an edit to how the graph looks, such as a comment, which doesn't change the sound. */
	void FinishGraphOnlyEdit(USoundCue* SoundCue) const;
};

#undef UE_API
