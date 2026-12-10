// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAF/AnimNodeCore/UAFAnimNodeInterfaceId.h"

namespace UE::PoseSearch
{
	struct IPoseHistory;
}

namespace UE::UAF
{
	// Reports the pose history a node collects, so a node below it can search against it. The anim node
	// counterpart of the scoped IPoseHistory trait interface.
	//
	// Anim nodes have no scoped interface lookup, so a reader walks the parent chain and Casts each
	// ancestor: the collector is a modifier, which StopAtNonModifier would step over, and a modifier answers
	// an unhandled query by offering its child, so FindInterface would come straight back down.
	struct IUAFAnimNodePoseHistory
	{
		static constexpr FUAFAnimNodeInterfaceId InterfaceId = FUAFAnimNodeInterfaceId::MakeFromString(TEXT("IUAFAnimNodePoseHistory"));

		virtual ~IUAFAnimNodePoseHistory() = default;

		// The history collected so far, or nullptr until the node has a child to collect from
		virtual const UE::PoseSearch::IPoseHistory* GetPoseHistory() const = 0;
	};
}
