// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITORONLY_DATA

namespace UE::UAF
{
	/**
	 * IUAFAnimNodeDescValidationSink
	 *
	 * Where a descriptor reports what is wrong with its own settings, from FUAFAnimNodeDesc::Validate.
	 *
	 * The anim tree compiler supplies one that writes to the compile log and badges the node that holds
	 * the descriptor. This carries no editor type, because a descriptor lives in a Runtime module.
	 *
	 * Write "@@" in a message where the node's name belongs. The compiler turns it into a link to the
	 * node, and into "This node" on the badge it leaves there. A message without one still reaches the
	 * log and still badges the node.
	 */
	struct IUAFAnimNodeDescValidationSink
	{
		virtual ~IUAFAnimNodeDescValidationSink() = default;

		// Reports a problem that fails the compile. The compile continues after an error, so one pass reports
		// the problems of every node it reaches
		virtual void AddError(const FText& Message) = 0;

		// Reports a problem that leaves the graph usable
		virtual void AddWarning(const FText& Message) = 0;
	};
}

#endif // WITH_EDITORONLY_DATA
