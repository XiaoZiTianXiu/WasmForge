// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimTree/View/SUAFAnimTreePosePin.h"

#include "Styling/AppStyle.h"

namespace UE::UAF::AnimNodeEditor
{
	void SUAFAnimTreePosePin::Construct(const FArguments& InArgs, UEdGraphPin* InPin)
	{
		SGraphPin::Construct(SGraphPin::FArguments(), InPin);

		CachedImg_Pin_Connected = FAppStyle::GetBrush(TEXT("Graph.PosePin.Connected"));
		CachedImg_Pin_Disconnected = FAppStyle::GetBrush(TEXT("Graph.PosePin.Disconnected"));
		CachedImg_Pin_ConnectedHovered = FAppStyle::GetBrush(TEXT("Graph.PosePin.ConnectedHovered"));
		CachedImg_Pin_DisconnectedHovered = FAppStyle::GetBrush(TEXT("Graph.PosePin.DisconnectedHovered"));
	}

	const FSlateBrush* SUAFAnimTreePosePin::GetPinIcon() const
	{
		if (IsConnected())
		{
			return IsHovered() ? CachedImg_Pin_ConnectedHovered : CachedImg_Pin_Connected;
		}

		return IsHovered() ? CachedImg_Pin_DisconnectedHovered : CachedImg_Pin_Disconnected;
	}
}
