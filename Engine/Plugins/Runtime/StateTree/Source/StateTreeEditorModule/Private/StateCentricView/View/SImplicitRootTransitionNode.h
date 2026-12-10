// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "StateCentricView/View/SFakeTransitionInfoNode.h"

namespace UE::StateTree::Editor::StateCentricView
{


/**
 * Experimental. Node used to show the implicit transtion to root on complete.
 */
class SImplicitRootTransitionNode : public SFakeTransitionInfoNode
{

public:

	static const FName NodeID;

public:

	//~ Begin SExtendableNode Interface
	virtual FName GetNodeName() const override;
	//~ End SExtendableNode Interface

protected:

	//~ Begin SFakeTransitionInfoNode Interface
	virtual EStateTransitionDirection GetTransitionDirection() const override;
	virtual const UStateTreeState* GetFakeTranstionInfoState() const override;
	virtual const FSlateBrush* GetFakeTranstionInfoBrush() const override;
	virtual FText GetFakeTranstionInfoText() const override;
	virtual FText GetFakeTranstionInfoToolTipText() const override;
	//~ End SFakeTransitionInfoNode Interface

};


} // namespace UE::StateTree::Editor::StateCentricView