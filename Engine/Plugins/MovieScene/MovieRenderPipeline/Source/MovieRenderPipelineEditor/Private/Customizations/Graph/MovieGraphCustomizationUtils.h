// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "DetailCategoryBuilder.h"

class UMovieJobVariableAssignmentContainer;

namespace UE::MovieRenderPipelineEditor::Private
{
	/**
	 * Adds InVariableAssignments to the given InCategory. For each graph that is used within InVariableAssignments, a dedicated sub-category (named
	 * the name of the graph) is added under the given category.
	 */
	void AddVariableAssignments(TArray<TObjectPtr<UMovieJobVariableAssignmentContainer>>& InVariableAssignments, IDetailCategoryBuilder& InCategory, IDetailLayoutBuilder* InDetailBuilder);

	/** Adds the Naming Tokens token autocomplete widget to the given property row. */
	void AddTokenAutocompleteToPropertyRow(IDetailPropertyRow* InPropertyRow);
}
