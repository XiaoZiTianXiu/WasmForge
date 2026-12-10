// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GaussianSplatRenderStats.h"

#include "GaussianSplatCommon.h"

#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RenderingThread.h"
#include "SystemTextures.h"
#include "ProfilingDebugging/CsvProfiler.h"

DECLARE_DWORD_COUNTER_STAT(TEXT("Proxies"), STAT_GaussianSplat_Proxies, STATGROUP_GaussianSplat);
DECLARE_DWORD_COUNTER_STAT(TEXT("Clusters Submitted"), STAT_GaussianSplat_ClustersSubmitted, STATGROUP_GaussianSplat);
DECLARE_DWORD_COUNTER_STAT(TEXT("Splats Submitted"), STAT_GaussianSplat_SplatsSubmitted, STATGROUP_GaussianSplat);
DECLARE_DWORD_COUNTER_STAT(TEXT("Splats Shaded"), STAT_GaussianSplat_SplatsShaded, STATGROUP_GaussianSplat);

DECLARE_DWORD_COUNTER_STAT(TEXT("Overflow Tiles"), STAT_GaussianSplat_OverflowTiles, STATGROUP_GaussianSplat);

CSV_DEFINE_CATEGORY(GaussianSplat, false);

namespace GaussianSplat
{
	void FRenderStats::UpdateRegistration()
	{
		const bool bWantSocket = LastFrameWithProxies != 0 && GFrameCounterRenderThread <= LastFrameWithProxies + 1;
		if (bWantSocket == StatsFeedbackSocket.GetMessageId().IsValid())
		{
			return;
		}

		if (bWantSocket)
		{
			StatsFeedbackSocket = GPUMessage::RegisterHandler(TEXT("GaussianSplat.StatsFeedback"),
				[this](GPUMessage::FReader Message)
			{
				HandleMessage(Message);
			});
		}
		else
		{
			StatsFeedbackSocket.Reset();
			Totals = FTotals();
			Publish(Totals);
		}
	}

	void FRenderStats::SetShaderParameters(
		FRDGBuilder& GraphBuilder,
		uint32 NumProxies,
		uint32 NumClustersSubmitted,
		uint32 NumSplatsSubmitted,
		FGaussianSplatStatsParameters& OutParameters)
	{
		LastFrameWithProxies = GFrameCounterRenderThread;

		if (StatsFeedbackSocket.GetMessageId().IsValid())
		{
			OutParameters.GPUMessageParams = GPUMessage::GetShaderParameters(GraphBuilder);
			OutParameters.StatsMessageId = StatsFeedbackSocket.GetMessageId().GetIndex();
		}
		else
		{
			FRDGBufferRef DummyMessageBuffer = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), 1), TEXT("GaussianSplat.DummyMessageBuffer"));
			OutParameters.GPUMessageParams.GPUMessageDataBuffer = GraphBuilder.CreateUAV(DummyMessageBuffer);
			AddClearUAVPass(GraphBuilder, OutParameters.GPUMessageParams.GPUMessageDataBuffer, 0u);
			OutParameters.GPUMessageParams.GPUMessageDataBufferSize = 0;
			OutParameters.StatsMessageId = 0;
		}
		OutParameters.StatsNumProxies = NumProxies;
		OutParameters.StatsFrameNumber = uint32(GFrameCounterRenderThread);
		OutParameters.StatsNumClustersSubmitted = NumClustersSubmitted;
		OutParameters.StatsNumSplatsSubmitted = NumSplatsSubmitted;
	}

	void FRenderStats::HandleMessage(GPUMessage::FReader Message)
	{
		const uint32 MessageFrameNumber = Message.Read<uint32>(0);
		bool bPublishCompletedFrame = MessageFrameNumber != FrameNumber;
		if (bPublishCompletedFrame)
		{
			Publish(Totals);
			FrameNumber = MessageFrameNumber;
			Totals = FTotals();
		}

		Totals.NumProxies += Message.Read<uint32>(0);
		Totals.NumClustersSubmitted += Message.Read<uint32>(0);
		Totals.NumSplatsSubmitted += Message.Read<uint32>(0);
		Totals.NumSplatsShaded += Message.Read<uint32>(0);
		const uint32 Overflow = Message.Read<uint32>(0);
		Totals.NumOverflowTiles += Overflow != 0 ? 1u : 0u;
		if (Overflow != 0 && !bReportedOverflow)
		{
			UE_LOGF(LogGaussianSplat, Warning, "Splat capacity exceeded. Excess clusters were rejected; increase the splat budget or subdivision. Adaptive recovery is not enabled.");
			bReportedOverflow = true;
		}
	}

	void FRenderStats::Publish(const FTotals& InTotals)
	{
		SET_DWORD_STAT(STAT_GaussianSplat_OverflowTiles, InTotals.NumOverflowTiles);
		SET_DWORD_STAT(STAT_GaussianSplat_Proxies, InTotals.NumProxies);
		SET_DWORD_STAT(STAT_GaussianSplat_ClustersSubmitted, InTotals.NumClustersSubmitted);
		SET_DWORD_STAT(STAT_GaussianSplat_SplatsSubmitted, InTotals.NumSplatsSubmitted);
		SET_DWORD_STAT(STAT_GaussianSplat_SplatsShaded, InTotals.NumSplatsShaded);

		CSV_CUSTOM_STAT(GaussianSplat, OverflowTiles, int32(InTotals.NumOverflowTiles), ECsvCustomStatOp::Set);
		CSV_CUSTOM_STAT(GaussianSplat, Proxies, int32(InTotals.NumProxies), ECsvCustomStatOp::Set);
		CSV_CUSTOM_STAT(GaussianSplat, ClustersSubmitted, int32(InTotals.NumClustersSubmitted), ECsvCustomStatOp::Set);
		CSV_CUSTOM_STAT(GaussianSplat, SplatsSubmitted, int32(InTotals.NumSplatsSubmitted), ECsvCustomStatOp::Set);
		CSV_CUSTOM_STAT(GaussianSplat, SplatsShaded, int32(InTotals.NumSplatsShaded), ECsvCustomStatOp::Set);
	}
}
