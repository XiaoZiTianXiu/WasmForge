// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ParticleExtraData/ChaosVDParticleExtraDataExtension.h"

#include "Trace/DataProcessors/ChaosVDParticleExtraDataProcessor.h"
#include "Trace/ChaosVDTraceProvider.h"

FChaosVDParticleExtraDataExtension::FChaosVDParticleExtraDataExtension()
{
	ExtensionName = FName(TEXT("FChaosVDParticleExtraDataExtension"));
}

void FChaosVDParticleExtraDataExtension::RegisterDataProcessorsInstancesForProvider(const TSharedRef<FChaosVDTraceProvider>& InTraceProvider)
{
	FChaosVDExtension::RegisterDataProcessorsInstancesForProvider(InTraceProvider);

	TSharedPtr<FChaosVDParticleExtraDataProcessor> Processor = MakeShared<FChaosVDParticleExtraDataProcessor>();
	Processor->SetTraceProvider(InTraceProvider);
	InTraceProvider->RegisterDataProcessor(Processor);
}
