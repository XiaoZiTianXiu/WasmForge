// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Templates/UnrealTemplate.h"
#include "Delegates/Delegate.h"
#include "UObject/WeakObjectPtr.h"

class UTickableConstraint;

namespace UE::ControlRigEditor
{
/** Knows which constraints should be visualized, but not how that set is decided. */
class FConstraintVisualizationModel : public FNoncopyable
{
public:

	/** Broadcast whenever the set of highlighted constraints changes. */
	DECLARE_MULTICAST_DELEGATE(FOnHighlightedItemsChanged);

	void AddVisualizedConstraint(UTickableConstraint* InConstraint);
	void RemoveVisualizedConstraint(UTickableConstraint* InConstraint);
	void ClearVisualizedConstraints();

	const TArray<TWeakObjectPtr<UTickableConstraint>>& GetVisualizedConstraints() const { return VisualizedConstraints; }

	void SetConstraintHighlighted(UTickableConstraint* InConstraint, bool bHighlighted);
	bool IsConstraintHighlighted(UTickableConstraint* InConstraint) const;
	void ClearHighlightedConstraints();

	const TArray<TWeakObjectPtr<UTickableConstraint>>& GetHighlightedConstraints() const { return HighlightedConstraints; }

	/** Broadcast whenever the set of highlighted constraints changes. */
	FOnHighlightedItemsChanged& OnHighlightedItemsChanged() { return OnHighlightedItemsChangedDelegate; }

private:

	TArray<TWeakObjectPtr<UTickableConstraint>> VisualizedConstraints;
	TArray<TWeakObjectPtr<UTickableConstraint>> HighlightedConstraints;

	FOnHighlightedItemsChanged OnHighlightedItemsChangedDelegate;
};
}