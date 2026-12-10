// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AbstractSkeleton/ActionableDragDropOp.h"
#include "UAF/AbstractSkeleton/SetReference.h"

namespace UE::UAF::Editor
{
	class FSetDragDropOp : public FActionableDragDropOp
	{
	public:
		DRAG_DROP_OPERATOR_TYPE(FSetDragDropOp, FActionableDragDropOp)

		static TSharedRef<FSetDragDropOp> New(TArray<FUAFSetReference>&& InSets);

		virtual TSharedRef<SWidget> GetNonActionDecorator() const override;

		TArray<FUAFSetReference> Sets;
		FText SetsText;
		bool bIsOverInvalidTarget = false;
	};
}