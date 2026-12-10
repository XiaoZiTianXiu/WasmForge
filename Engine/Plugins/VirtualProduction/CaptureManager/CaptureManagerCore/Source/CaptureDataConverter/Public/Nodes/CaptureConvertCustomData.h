// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CaptureManagerPipelineNode.h"
#include "Nodes/CaptureConvertParams.h"

class FCaptureConvertCustomData :
	public FCaptureManagerPipelineNode,
	public FCaptureConvertParams 
{
public:

	using FCaptureManagerPipelineNode::FCaptureManagerPipelineNode;
};