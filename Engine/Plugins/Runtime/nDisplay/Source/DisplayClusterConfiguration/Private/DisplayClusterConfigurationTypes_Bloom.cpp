// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterConfigurationTypes_Bloom.h"

#include "Math/UnrealMathUtility.h"
#include "MediaSource.h"


namespace UE::DisplayClusterConfiguration::Bloom
{
	static bool ContainsNode(const FDisplayClusterConfigurationClusterItemReferenceList& InNodes, const FString& InClusterNodeId)
	{
		return InNodes.ItemNames.ContainsByPredicate([&InClusterNodeId](const FString& Item)
			{
				return Item.Equals(InClusterNodeId, ESearchCase::IgnoreCase);
			});
	}

	static int32 GetFaceSize(const int32 InSize, const int32 InMinSize, const int32 InMaxSize)
	{
		return static_cast<int32>(FMath::RoundUpToPowerOfTwo(static_cast<uint32>(FMath::Clamp(InSize, InMinSize, InMaxSize))));
	}

	static TArray<FDisplayClusterConfigurationMediaOutputGroup> GetNodeMediaOutputGroups(const TArray<FDisplayClusterConfigurationMediaOutputGroup>& InGroups, const FString& InClusterNodeId)
	{
		TArray<FDisplayClusterConfigurationMediaOutputGroup> Result;
		for (const FDisplayClusterConfigurationMediaOutputGroup& Group : InGroups)
		{
			if (IsValid(Group.MediaOutput) && ContainsNode(Group.ClusterNodes, InClusterNodeId))
			{
				Result.Add(Group);
			}
		}

		return Result;
	}

	static UMediaSource* GetNodeMediaSource(const TArray<FDisplayClusterConfigurationMediaInputGroup>& InGroups, const FString& InClusterNodeId)
	{
		for (const FDisplayClusterConfigurationMediaInputGroup& Group : InGroups)
		{
			if (IsValid(Group.MediaSource) && ContainsNode(Group.ClusterNodes, InClusterNodeId))
			{
				return Group.MediaSource;
			}
		}

		return nullptr;
	}

	// Transport Exposure's range, which keeps the transport scale a finite, non-zero float.
	static constexpr float MinTransportExposure = -20.f;
	static constexpr float MaxTransportExposure = 40.f;
}

TArray<FDisplayClusterConfigurationMediaOutputGroup> FDisplayClusterConfiguration_BloomCameraMap::GetMapMediaOutputGroups(const FString& InClusterNodeId) const
{
	return UE::DisplayClusterConfiguration::Bloom::GetNodeMediaOutputGroups(MediaOutputGroups, InClusterNodeId);
}

UMediaSource* FDisplayClusterConfiguration_BloomCameraMap::GetMapMediaSource(const FString& InClusterNodeId) const
{
	return UE::DisplayClusterConfiguration::Bloom::GetNodeMediaSource(MediaInputGroups, InClusterNodeId);
}

TArray<FDisplayClusterConfigurationMediaOutputGroup> FDisplayClusterConfiguration_BloomSettings::GetMapMediaOutputGroups(const FString& InClusterNodeId) const
{
	return UE::DisplayClusterConfiguration::Bloom::GetNodeMediaOutputGroups(MediaOutputGroups, InClusterNodeId);
}

UMediaSource* FDisplayClusterConfiguration_BloomSettings::GetMapMediaSource(const FString& InClusterNodeId) const
{
	return UE::DisplayClusterConfiguration::Bloom::GetNodeMediaSource(MediaInputGroups, InClusterNodeId);
}

int32 FDisplayClusterConfiguration_BloomSettings::GetMapSize() const
{
	return UE::DisplayClusterConfiguration::Bloom::GetFaceSize(MapSize, 16, 512);
}

int32 FDisplayClusterConfiguration_BloomSettings::GetCaptureSize() const
{
	return UE::DisplayClusterConfiguration::Bloom::GetFaceSize(CaptureSize, GetMapSize(), 2048);
}

int32 FDisplayClusterConfiguration_BloomSettings::GetTemporalFrames() const
{
	return bTemporalAntiAliasing ? FMath::Clamp(TemporalFrames, 2, 32) : 1;
}

float FDisplayClusterConfiguration_BloomSettings::GetTransportScale() const
{
	using namespace UE::DisplayClusterConfiguration::Bloom;

	// Inverse of the luminance a camera at that EV100 maps to an exposed value of 1.
	return 1.f / (1.2f * FMath::Pow(2.f, FMath::Clamp(TransportExposure, MinTransportExposure, MaxTransportExposure)));
}
