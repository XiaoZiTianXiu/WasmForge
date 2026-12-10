// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointerFwd.h"
#include "Logging/TokenizedMessage.h"

namespace UE::Dataflow
{
	class FContext;
}

class UDataflowEdNode;

/**
* FDataflowSEditorInterface
* 
*/
class FDataflowSEditorInterface
{
public:
	/** Dataflow editor content accessors */
	virtual TSharedPtr<UE::Dataflow::FContext> GetDataflowContext() const = 0;

	virtual bool NodesHaveToggleWidget() const
	{
		return true;
	}

	virtual bool NodesHaveFreezeWidget() const
	{
		return true;
	}

	virtual void OnRenderToggleChanged(UDataflowEdNode* UpdatedEdNode) const
	{
	}

	virtual FText GetMessageText(const UDataflowEdNode& Node) const
	{
		return FText();
	}

	virtual EMessageSeverity::Type GetMessageMaxSeverity(const UDataflowEdNode& Node) const
	{
		return EMessageSeverity::Info;
	}

protected:
	FDataflowSEditorInterface() = default;
};
