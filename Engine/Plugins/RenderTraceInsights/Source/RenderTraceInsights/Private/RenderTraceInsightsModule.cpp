// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RenderTraceInsightsModule.h"
#include "Modules/ModuleManager.h"
#include "Features/IModularFeatures.h"


namespace UE
{
namespace RenderTraceInsights
{

FRenderTraceInsightsModule& FRenderTraceInsightsModule::Get()
{
	return FModuleManager::LoadModuleChecked<FRenderTraceInsightsModule>("RenderTraceInsights");
}

void FRenderTraceInsightsModule::StartupModule()
{
	IModularFeatures::Get().RegisterModularFeature(TraceServices::ModuleFeatureName, &TraceModule);
	IModularFeatures::Get().RegisterModularFeature(UE::Insights::Timing::TimingViewExtenderFeatureName, &TimingViewExtender);
}

void FRenderTraceInsightsModule::ShutdownModule()
{
	IModularFeatures::Get().UnregisterModularFeature(TraceServices::ModuleFeatureName, &TraceModule);
	IModularFeatures::Get().UnregisterModularFeature(UE::Insights::Timing::TimingViewExtenderFeatureName, &TimingViewExtender);
}

} //namespace RenderTraceInsights
} //namespace UE

IMPLEMENT_MODULE(UE::RenderTraceInsights::FRenderTraceInsightsModule, RenderTraceInsights);
