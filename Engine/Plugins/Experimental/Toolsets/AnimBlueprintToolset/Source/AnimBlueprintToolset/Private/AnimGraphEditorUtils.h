// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class UAnimGraphNode_Base;
class UEdGraphPin;
struct FAnimGraphNodePropertyBinding;

/**
 * Reaches the parts of an Animation Blueprint node that only its friends see.
 * AnimGraph names this class as a friend of UAnimGraphNode_Base, UAnimGraphNode_CustomProperty and UAnimGraphNodeBinding_Base.
 */
class FAnimGraphEditorUtils
{
public:
	/** Whether a pure expression can feed the named input pin: a data pin (never pose or exec) that is shown, or hidden but can be shown. */
	static bool CanFeedWithExpression(const UAnimGraphNode_Base& Node, FName PinName);

	/** Shows the named input pin so an expression can feed it, and returns it. Returns null when CanFeedWithExpression is false. The caller owns the transaction. */
	static UEdGraphPin* ShowExpressionInputPin(UAnimGraphNode_Base& Node, FName PinName);

	/** Adds the output pins that expressions read by name, like the parameters of a function. Only the input pose node of a layer has any. */
	static void GetExpressionParameterPins(const UAnimGraphNode_Base& Node, TArray<UEdGraphPin*>& OutPins);

	/** Gets the binding of the named pin (an array element pin is found by its numbered name). Returns false when there is none. */
	static bool GetPropertyBinding(const UAnimGraphNode_Base& Node, FName PinName, FAnimGraphNodePropertyBinding& OutBinding);

	/**
	 * Binds the named pin to a property or function path of the node's Animation Blueprint, as the details panel does.
	 * The path has one name per segment, for example { "Movement", "Speed" }, and ContextId is the call site the access runs at.
	 * Breaks the links on the pin and shows it if hidden. Modifies the node and its binding for undo. The caller owns the transaction.
	 * Returns false, with the reason in OutError, when the pin cannot be bound.
	 */
	static bool SetPropertyBinding(UAnimGraphNode_Base& Node, FName PinName, const TArray<FString>& Path, FName ContextId, FString& OutError);

	/** Removes the binding of the named pin only, leaving the bindings of the other elements of the same array, and marks the Blueprint modified. Returns false when there was none. */
	static bool ClearPropertyBinding(UAnimGraphNode_Base& Node, FName PinName);
};
