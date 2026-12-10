// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "NiagaraTypes.h"
#include "Widgets/SCompoundWidget.h"

/**
 * 
 */
class SNiagaraHierarchyAssignment : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SNiagaraHierarchyAssignment)
	{
	}

	SLATE_END_ARGS()

	/** Constructs this widget with InArgs */
	NIAGARAEDITOR_API void Construct(const FArguments& InArgs, class UNiagaraNodeAssignment& InAssignmentNode);
};
