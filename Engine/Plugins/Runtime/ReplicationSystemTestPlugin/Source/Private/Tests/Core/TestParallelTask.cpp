// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NetworkAutomationTest.h"
#include "NetworkAutomationTestMacros.h"
#include "Tests/ReplicationSystem/ReplicationSystemServerClientTestFixture.h"
#include "Iris/ReplicationSystem/ReplicationSystemInternal.h"
#include "Iris/ReplicationSystem/Polling/ObjectPoller.h"
#include "Async/TaskGraphInterfaces.h"

namespace UE::Net::Private
{

class FTestParallelTaskFixture : public FReplicationSystemServerClientTestFixture
{
protected:
	virtual void SetUp() override
	{
		ServerParamsOverride.bAllowParallelTasks = true;

		FReplicationSystemServerClientTestFixture::SetUp();

		// Add a client
		Client = CreateClient();
	}
	
	FReplicationSystemTestClient* Client = nullptr;
};

UE_NET_TEST_FIXTURE(FTestParallelTaskFixture, PollTask)
{	
	//This test is designed to make sure that we're polling the correct number of objects when running Parallel Tasks
	
	const uint32 NumReplicatedTestObjects = 2048;// We need enough objects that several tasks have work do
	for (uint32 i = 0; i < NumReplicatedTestObjects; ++i)
	{
		UReplicatedTestObject* ServerObject = Server->CreateObject(0, 0);
	}
	
	Server->NetUpdate();

	const FNetRefHandleManager& NetRefHandleManager = Server->GetReplicationSystem()->GetReplicationSystemInternal()->GetNetRefHandleManager();
	FNetBitArrayView ObjectsConsideredForPolling = NetRefHandleManager.GetAssignedInternalIndicesView();
	ensure(ObjectsConsideredForPolling.IsAnyBitSet());


	//Set up object poller and track number of objects polled
	FObjectPoller::FInitParams PollerInitParams;
	PollerInitParams.ObjectReplicationBridge = Server->GetReplicationBridge();
	PollerInitParams.ReplicationSystemInternal = Server->GetReplicationSystem()->GetReplicationSystemInternal();

	FObjectPoller Poller(PollerInitParams);
	Poller.PollAndCopyObjects(ObjectsConsideredForPolling);
	
	FObjectPoller::FPreUpdateAndPollStats PollStats = Poller.GetPollStats();

	UE_NET_ASSERT_EQ(NumReplicatedTestObjects, PollStats.PolledObjectCount);

	Server->PostSendUpdate();
}

// Called in parallel for each TestClient on a TestServer in order to simulate the per-Connection 
// Multithreading logic in UNetDriver::TickFlush
class FTestParallelSendTask
{
public:
	FTestParallelSendTask(FReplicationSystemTestClient* InClient, FReplicationSystemTestServer* InServer)
		: Client(InClient)
		, Server(InServer)
	{
	}

	FORCENOINLINE void DoSendToClientTask() const
	{
		bool SentData = false;

		do
		{
			SentData = Server->SendTo(Client);
		} while (SentData);
	}

protected:
	FReplicationSystemTestClient* Client = nullptr;
	FReplicationSystemTestServer* Server = nullptr;
};

//This test is designed to make sure that the ReplicationWriter logic runs correctly with multiple client connections running in parallel
UE_NET_TEST_FIXTURE(FTestParallelTaskFixture, ConnectionTickTaskParallelClientSend)
{
	// Set up multiple test clients
	TArray<FReplicationSystemTestClient*> ClientList;
	const uint32 NumClients = 10;
	for (uint32 i = 0; i < NumClients; i++)
	{
		ClientList.Add(CreateClient());
	}

	UReplicatedTestObjectBridge* ReplicationBridge = Server->GetReplicationBridge();
	UE_NET_ASSERT_NE(ReplicationBridge, nullptr);
	if(!ReplicationBridge)
	{
		return;
	}

	// Set up a significant amount of objects so there's plenty to write out to each connection
	const uint32 NumReplicatedTestObjects = 2048;
	TArray<UReplicatedTestObject*> ServerObjectList;
	for (uint32 i = 0; i < NumReplicatedTestObjects; ++i)
	{
		UReplicatedTestObject* NewTestObject = Server->CreateObject();
		ServerObjectList.Add(NewTestObject);
		ReplicationBridge->BeginReplication(NewTestObject);
	}

	// Deliver as much as possible. We stop when no more packets are written.
	const FReplicationSystemTestNode::FConnectionInfo& ConnectionInfo = Server->GetConnectionInfo(Client->ConnectionIdOnServer);
	Server->NetUpdate();

	//We need to mimic the Start->DoTask->Stop flow as it is in NetDriver because the ReplicationSystemTest doesn't simulate that logic
	Server->GetReplicationSystem()->StartParallelPhase();

	TArray<UE::Tasks::TTask<void>> TasksToComplete;
	for (FReplicationSystemTestClient* SpecificClient : ClientList)
	{
		TasksToComplete.Add(UE::Tasks::Launch(UE_SOURCE_LOCATION, [this, SpecificClient]()
			{
				UE::Net::Private::FTestParallelSendTask NewTask = UE::Net::Private::FTestParallelSendTask(SpecificClient, this->Server);
				NewTask.DoSendToClientTask();
			}
		));
	}
	
	// Block until all tick tasks are done
	UE::Tasks::Wait(TasksToComplete);

	Server->GetReplicationSystem()->StopParallelPhase();

	// Now that all clients' connections have had the packets written to, deliver them so we have something to verify later
	for (FReplicationSystemTestClient* SpecificClient : ClientList)
	{
		const FReplicationSystemTestNode::FConnectionInfo& Connection = Server->GetConnectionInfo(SpecificClient->ConnectionIdOnServer);
		do 
		{
			Server->DeliverTo(SpecificClient, true);
		} while (!Connection.WrittenPackets.IsEmpty());
	}

	Server->PostSendUpdate();

	// Verify the objects were created on all clients
	for (UReplicatedTestObject* ServerTestObject : ServerObjectList)
	{
		FNetRefHandle RefHandleOnServer = Server->GetReplicationBridge()->GetReplicatedRefHandle(ServerTestObject);

		for (uint32 i = 0; i < NumClients; i++)
		{
			UE_NET_ASSERT_NE(ClientList[i]->GetReplicationBridge()->GetReplicatedObject(RefHandleOnServer), nullptr);
		}
	}
}

} // end namespace UE::Net::Private
