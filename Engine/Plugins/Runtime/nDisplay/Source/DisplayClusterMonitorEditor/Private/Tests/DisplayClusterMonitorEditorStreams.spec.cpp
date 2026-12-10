// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterMonitorEditorStreams.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FDisplayClusterMonitorEditorStreamsSpec, "DisplayCluster.Script.Monitoring.StreamNames", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FDisplayClusterMonitorEditorStreamsSpec)

void FDisplayClusterMonitorEditorStreamsSpec::Define()
{
	using namespace UE::DisplayCluster::MonitorEditor::Private;

	const TArray<FStreamEntry> Streams = {
		{ TEXT("Backbuffer"), TEXT("Backbuffer 1920x1080") },
		{ TEXT("VP_0"), TEXT("Viewport 1920x1080") },
		{ TEXT("VP_0"), TEXT("ICVFXCamera 2560x1440") },
		{ TEXT("VP_1"), TEXT("Viewport 1280x720") },
	};

	It("picks the only stream with the name", [this, Streams]()
	{
		FString Error;
		TestEqual(TEXT("VP_1 is the fourth stream"), FindUniqueStream(Streams, TEXT("Node_0"), TEXT("VP_1"), Error), 3);
		TestTrue(TEXT("No error"), Error.IsEmpty());
	});

	It("reports a name no stream has", [this, Streams]()
	{
		FString Error;
		TestEqual(TEXT("No index"), FindUniqueStream(Streams, TEXT("Node_0"), TEXT("VP_9"), Error), INDEX_NONE);
		TestTrue(FString::Printf(TEXT("'%s' says the node has no such stream"), *Error), Error.Contains(TEXT("node 'Node_0' has no stream 'VP_9'")));
	});

	It("refuses a name several streams share, and lists them", [this, Streams]()
	{
		FString Error;
		TestEqual(TEXT("No index"), FindUniqueStream(Streams, TEXT("Node_0"), TEXT("VP_0"), Error), INDEX_NONE);
		TestTrue(FString::Printf(TEXT("'%s' counts the streams named VP_0"), *Error), Error.Contains(TEXT("has 2 streams named 'VP_0'")));
		TestTrue(FString::Printf(TEXT("'%s' lists both"), *Error), Error.Contains(TEXT("Viewport 1920x1080")) && Error.Contains(TEXT("ICVFXCamera 2560x1440")));
	});
}

#endif
