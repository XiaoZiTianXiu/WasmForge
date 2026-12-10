// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterMonitorEditorSubsystem.h"

#include "Algo/Sort.h"
#include "Core/ClusterMonitorController.h"
#include "Core/IClusterObservable.h"
#include "Core/IClusterResidence.h"
#include "DCMonitorEditorLog.h"
#include "DisplayClusterMonitorEditorStreams.h"
#include "DisplayClusterMonitorTypes.h"
#include "DisplayClusterScriptErrors.h"

namespace UE::DisplayCluster::MonitorEditor::Private
{
	/** Stream name used when StartStreamSession gets no stream */
	static const TCHAR* const DefaultStreamName = TEXT("Backbuffer");

	int32 FindUniqueStream(TConstArrayView<FStreamEntry> Streams, const FString& NodeId, const FString& StreamName, FString& OutError)
	{
		int32 FoundIndex = INDEX_NONE;
		TArray<FString> Matches;
		for (int32 Index = 0; Index < Streams.Num(); ++Index)
		{
			if (Streams[Index].Name == StreamName)
			{
				FoundIndex = Index;
				Matches.Add(Streams[Index].Description);
			}
		}

		if (Matches.IsEmpty())
		{
			OutError = FString::Printf(TEXT("node '%s' has no stream '%s'"), *NodeId, *StreamName);
			return INDEX_NONE;
		}

		if (Matches.Num() > 1)
		{
			OutError = FString::Printf(TEXT("node '%s' has %d streams named '%s' (%s), so the name can't pick one; rename one of them in the nDisplay config"),
				*NodeId, Matches.Num(), *StreamName, *FString::Join(Matches, TEXT(", ")));
			return INDEX_NONE;
		}

		return FoundIndex;
	}
}

TSharedRef<IClusterMonitorController> UDisplayClusterMonitorEditorSubsystem::GetController()
{
	if (!Controller.IsValid())
	{
		Controller = MakeShared<FClusterMonitorController>();
	}

	return Controller.ToSharedRef();
}

void UDisplayClusterMonitorEditorSubsystem::AcquireMonitoring(const void* Client)
{
	MonitoringClients.Add(Client);

	const TSharedRef<IClusterMonitorController> MonitorController = GetController();
	if (!MonitorController->IsCommunicating())
	{
		MonitorController->StartCommunication();
	}
}

void UDisplayClusterMonitorEditorSubsystem::ReleaseMonitoring(const void* Client)
{
	MonitoringClients.Remove(Client);

	if (MonitoringClients.IsEmpty() && Controller.IsValid())
	{
		Controller->RequestAllSessionsStop();
		Controller->StopCommunication();
	}
}

void UDisplayClusterMonitorEditorSubsystem::Deinitialize()
{
	MonitoringClients.Empty();

	if (Controller.IsValid())
	{
		Controller->RequestAllSessionsStop();
		Controller->StopCommunication();
		Controller.Reset();
	}

	Super::Deinitialize();
}

void UDisplayClusterMonitorEditorSubsystem::StartMonitoring()
{
	AcquireMonitoring(this);

	if (!GetController()->IsCommunicating())
	{
		MonitoringClients.Remove(this);
		UE::DisplayCluster::Script::RaiseError(TEXT("StartMonitoring: the nDisplay Monitor couldn't start its MessageBus endpoint (see the log)"));
	}
}

void UDisplayClusterMonitorEditorSubsystem::StopMonitoring()
{
	ReleaseMonitoring(this);
}

bool UDisplayClusterMonitorEditorSubsystem::IsMonitoring()
{
	return Controller.IsValid() && Controller->IsCommunicating();
}

void UDisplayClusterMonitorEditorSubsystem::Rescan()
{
	if (!CheckMonitoring(TEXT("Rescan")))
	{
		return;
	}

	Controller->Rescan();
}

TArray<FDisplayClusterMonitorNodeInfo> UDisplayClusterMonitorEditorSubsystem::GetObservedNodes()
{
	TArray<FDisplayClusterMonitorNodeInfo> Nodes;
	if (!CheckMonitoring(TEXT("GetObservedNodes")))
	{
		return Nodes;
	}

	for (const TSharedRef<IClusterResidence>& Residence : Controller->GetResidences())
	{
		FDisplayClusterMonitorNodeInfo& Node = Nodes.AddDefaulted_GetRef();
		Node.NodeId = Residence->GetNodeName();
		Node.ClusterName = Residence->GetClusterName();
		Node.Host = Residence->GetHostname();
		Node.bOffscreen = Residence->IsNodeOffscreen();
		Node.bResponsive = Residence->GetConnectionState() == IClusterResidence::EConnectionState::Online;

		for (const TSharedRef<IClusterObservable>& Observable : GetNodeObservables(Residence))
		{
			const FString StreamName = GetStreamName(*Observable);
			Node.Streams.Add(StreamName);
			if (Observable->IsSessionRunning())
			{
				Node.ActiveStreams.Add(StreamName);
			}
		}

		Node.bStreaming = !Node.ActiveStreams.IsEmpty();
	}

	Algo::Sort(Nodes, [](const FDisplayClusterMonitorNodeInfo& A, const FDisplayClusterMonitorNodeInfo& B)
	{
		return A.ClusterName != B.ClusterName ? A.ClusterName < B.ClusterName : A.NodeId < B.NodeId;
	});

	return Nodes;
}

void UDisplayClusterMonitorEditorSubsystem::StartStreamSession(const FString& NodeId, const FString& Stream)
{
	const TSharedPtr<IClusterResidence> Residence = FindNodeOrRaise(NodeId, TEXT("StartStreamSession"));
	if (!Residence.IsValid())
	{
		return;
	}

	using namespace UE::DisplayCluster::MonitorEditor::Private;

	const FString StreamName = Stream.IsEmpty() ? FString(DefaultStreamName) : Stream;
	const TArray<TSharedRef<IClusterObservable>> Observables = GetNodeObservables(Residence.ToSharedRef());

	TArray<FStreamEntry> Streams;
	Streams.Reserve(Observables.Num());
	for (const TSharedRef<IClusterObservable>& Observable : Observables)
	{
		const FIntPoint Resolution = Observable->GetResolution();
		Streams.Add({ GetStreamName(*Observable), FString::Printf(TEXT("%s %dx%d"), *StaticEnum<EDCObservableType>()->GetNameStringByValue(static_cast<int64>(Observable->GetType())), Resolution.X, Resolution.Y) });
	}

	FString Error;
	const int32 StreamIndex = FindUniqueStream(Streams, NodeId, StreamName, Error);
	if (StreamIndex == INDEX_NONE)
	{
		UE::DisplayCluster::Script::RaiseError(TEXT("StartStreamSession: ") + Error);
		return;
	}

	Controller->RequestSessionStart(Observables[StreamIndex]->GetId());
}

void UDisplayClusterMonitorEditorSubsystem::StopStreamSession(const FString& NodeId, const FString& Stream)
{
	const TSharedPtr<IClusterResidence> Residence = FindNodeOrRaise(NodeId, TEXT("StopStreamSession"));
	if (!Residence.IsValid())
	{
		return;
	}

	bool bFound = false;
	for (const TSharedRef<IClusterObservable>& Observable : GetNodeObservables(Residence.ToSharedRef()))
	{
		if (Stream.IsEmpty() || GetStreamName(*Observable) == Stream)
		{
			Controller->RequestSessionStop(Observable->GetId());
			bFound = true;
		}
	}

	if (!bFound && !Stream.IsEmpty())
	{
		UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("StopStreamSession: node '%s' has no stream '%s'"), *NodeId, *Stream));
	}
}

void UDisplayClusterMonitorEditorSubsystem::ExecuteConsoleCommand(const FString& Command, const TArray<FString>& NodeIds, const FString& Executor)
{
	if (!CheckMonitoring(TEXT("ExecuteConsoleCommand")))
	{
		return;
	}

	if (Command.IsEmpty())
	{
		UE::DisplayCluster::Script::RaiseError(TEXT("ExecuteConsoleCommand: Command is empty"));
		return;
	}

	TArray<FGuid> ResidenceIds;
	for (const FString& NodeId : NodeIds)
	{
		const TSharedPtr<IClusterResidence> Residence = FindNodeOrRaise(NodeId, TEXT("ExecuteConsoleCommand"));
		if (!Residence.IsValid())
		{
			return;
		}

		// A timed-out node has no endpoint to send to anymore
		if (Residence->GetConnectionState() != IClusterResidence::EConnectionState::Online)
		{
			UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("ExecuteConsoleCommand: node '%s' isn't responding"), *NodeId));
			return;
		}

		ResidenceIds.AddUnique(Residence->GetNodeId());
	}

	Controller->ExecuteConsoleCommand(Executor, Command, ResidenceIds);
}

bool UDisplayClusterMonitorEditorSubsystem::CheckMonitoring(const TCHAR* FunctionName)
{
	if (!IsMonitoring())
	{
		UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("%s: the nDisplay Monitor isn't monitoring; call start_monitoring() or open the nDisplay Monitor panel first"), FunctionName));
		return false;
	}

	return true;
}

TSharedPtr<IClusterResidence> UDisplayClusterMonitorEditorSubsystem::FindNodeOrRaise(const FString& NodeId, const TCHAR* FunctionName)
{
	if (!CheckMonitoring(FunctionName))
	{
		return nullptr;
	}

	TArray<TSharedRef<IClusterResidence>> Matches = Controller->GetResidences().FilterByPredicate([&NodeId](const TSharedRef<IClusterResidence>& Residence)
	{
		return Residence->GetNodeName() == NodeId;
	});

	if (Matches.IsEmpty())
	{
		UE::DisplayCluster::Script::RaiseError(FString::Printf(TEXT("%s: the nDisplay Monitor hasn't found a node '%s' (see get_observed_nodes())"), FunctionName, *NodeId));
		return nullptr;
	}

	// Deterministic choice between clusters that share a node id
	Algo::SortBy(Matches, [](const TSharedRef<IClusterResidence>& Residence) { return Residence->GetClusterName(); });
	if (Matches.Num() > 1)
	{
		UE_LOGF(LogClusterMonitorEditor, Warning, "%ls: %d observed clusters have a node '%ls'; using the one in cluster '%ls'",
			FunctionName, Matches.Num(), *NodeId, *Matches[0]->GetClusterName());
	}

	return Matches[0].ToSharedPtr();
}

TArray<TSharedRef<IClusterObservable>> UDisplayClusterMonitorEditorSubsystem::GetNodeObservables(const TSharedRef<IClusterResidence>& Residence)
{
	TArray<TSharedRef<IClusterObservable>> Result;
	if (!Controller.IsValid())
	{
		return Result;
	}

	const FGuid ResidenceId = Residence->GetNodeId();
	Result = Controller->GetObservables().FilterByPredicate([&ResidenceId](const TSharedRef<IClusterObservable>& Observable)
	{
		return Observable->GetResidence()->GetNodeId() == ResidenceId;
	});

	Algo::SortBy(Result, [](const TSharedRef<IClusterObservable>& Observable) { return GetStreamName(*Observable); });
	return Result;
}

FString UDisplayClusterMonitorEditorSubsystem::GetStreamName(const IClusterObservable& Observable)
{
	const TOptional<FString> ParentName = Observable.GetParentName();
	if (Observable.IsTile() && ParentName.IsSet())
	{
		return FString::Printf(TEXT("%s/%s"), *ParentName.GetValue(), *Observable.GetName());
	}

	return Observable.GetName();
}
