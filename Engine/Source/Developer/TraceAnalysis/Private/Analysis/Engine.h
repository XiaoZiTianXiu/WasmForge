// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainersFwd.h"
#include "Trace/Analysis.h"

class FMessageLog;

namespace UE {
namespace Trace {

class IAnalyzer;
class FStreamReader;

////////////////////////////////////////////////////////////////////////////////
class FAnalysisEngine
{
public:
						FAnalysisEngine(TArray<IAnalyzer*>&& Analyzers, FMessageDelegate&& InMessage);
						~FAnalysisEngine();
	void				Begin();
	void				End();
	bool				OnData(FStreamReader& Reader);

private:
	class FImpl;
						FAnalysisEngine(const FAnalysisEngine&) = delete;
						FAnalysisEngine(const FAnalysisEngine&&) = delete;
	FAnalysisEngine		operator = (const FAnalysisEngine&) = delete;
	FAnalysisEngine		operator = (const FAnalysisEngine&&) = delete;
	FImpl*				Impl;
};

} // namespace Trace
} // namespace UE
