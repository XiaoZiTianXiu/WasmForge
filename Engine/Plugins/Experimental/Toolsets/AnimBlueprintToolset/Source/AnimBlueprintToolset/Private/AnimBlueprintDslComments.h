// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimBlueprintDslShared.h"
#include "GraphDsl/DslForm.h"

class UEdGraph;
class UEdGraphNode;

namespace UE::GraphDsl::AnimBlueprintDsl
{
	/** Spells the comment boxes of Graph as (comment "Text" Member... :!pos [x y] :`Width` w :`Height` h :`Property` value...). A member is a node the
	 *  box encloses, named by NameOf; a node NameOf gives no name is not a member. Boxes are listed top to bottom, then left to right. */
	void RaiseComments(UEdGraph* Graph, TFunctionRef<FString(const UEdGraphNode*)> NameOf, TArray<FDslForm>& OutForms, FDiagnostics& Diagnostics);

	/** Whether Form is a (comment ...) form. */
	bool IsCommentForm(const FDslForm& Form);

	/** Makes the comment boxes of Graph the ones Forms spell. A box takes the first existing box of the same text; boxes the text does not
	 *  spell are removed and boxes it adds are created. A box with no :!pos takes its place from its members, which FindMember names. */
	[[nodiscard]] bool LowerComments(UEdGraph* Graph, const TArray<const FDslForm*>& Forms, TFunctionRef<UEdGraphNode*(const FString&)> FindMember,
		TFunctionRef<FString(const UEdGraphNode*)> NameOf, FDiagnostics& Diagnostics, const FString& Context);
}
