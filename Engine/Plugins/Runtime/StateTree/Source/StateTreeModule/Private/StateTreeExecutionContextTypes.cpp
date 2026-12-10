// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeExecutionContextTypes.h"

namespace UE::StateTree::ExecutionContext
{
	const FStateTreeExecutionFrame* FindExecutionFrame(FActiveFrameID InFrameID,
		TConstArrayView<FStateTreeExecutionFrame> InActiveFrames, TConstArrayView<FStateTreeExecutionFrame> InTemporaryFrames)
	{
		const FStateTreeExecutionFrame* Frame = InActiveFrames.FindByPredicate(
			[InFrameID](const FStateTreeExecutionFrame& Frame)
			{
				return Frame.FrameID == InFrameID;
			});
		if (Frame)
		{
			return Frame;
		}
	
		return InTemporaryFrames.FindByPredicate(
			[InFrameID](const FStateTreeExecutionFrame& Frame)
			{
				return Frame.FrameID == InFrameID;
			});
	
	}
}
