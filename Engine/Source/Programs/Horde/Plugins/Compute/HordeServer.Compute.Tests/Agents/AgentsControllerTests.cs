// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Security.Claims;
using EpicGames.Horde.Agents;
using EpicGames.Horde.Agents.Leases;
using Google.Protobuf.WellKnownTypes;
using HordeCommon.Rpc.Messages;
using HordeServer.Agents;
using HordeServer.Utilities;
using Microsoft.AspNetCore.Http;
using Microsoft.AspNetCore.Mvc;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.Extensions.Options;

namespace HordeServer.Tests.Agents;

[TestClass]
public class AgentsControllerTests : ComputeTestSetup
{
	private class OptionsSnapshotStub<T>(T value) : IOptionsSnapshot<T> where T : class
	{
		public T Value { get; } = value;
		public T Get(string? name)
		{
			return Value;
		}
	}
	
	[TestMethod]
	public async Task FindAgents_Simple_Async()
	{
		// Arrange
		List<string> properties = ["foo=1", "bar=2"];
		AgentsController controller = CreateAgentsController();
		await CreateAgentAsync("myAgent1", properties);
		
		// Act
		ActionResult<List<object>> result = await controller.FindAgentsAsync();
		
		// Assert
		Assert.IsNotNull(result.Value);
		List<GetAgentResponse> getAgentResponses = result.Value!.Cast<GetAgentResponse>().ToList();
		Assert.AreEqual(1, getAgentResponses.Count);
		CollectionAssert.AreEquivalent(properties, getAgentResponses[0].Properties);
	}
	
	[TestMethod]
	public async Task FindAgents_Filter_Async()
	{
		// Arrange
		List<string> properties = ["foo=1", "bar=2"];
		AgentsController controller = CreateAgentsController();
		await CreateAgentAsync("myAgent1", properties);
		
		// Act
		ActionResult<List<object>> result = await controller.FindAgentsAsync(filter: PropertyFilter.Parse("id,name,enabled"));
		
		// Assert
		Assert.IsNotNull(result.Value);
		List<Dictionary<string, object>> getAgentResponses = result.Value!.Cast<Dictionary<string, object>>().ToList();
		Assert.AreEqual(1, getAgentResponses.Count);
		Assert.AreEqual(3, getAgentResponses[0].Count);
		Assert.AreEqual(new AgentId("MYAGENT1"), getAgentResponses[0]["id"]);
		Assert.AreEqual("MYAGENT1", getAgentResponses[0]["name"]);
		Assert.AreEqual(true, getAgentResponses[0]["enabled"]);
	}
	
	[TestMethod]
	public async Task FindAgents_FilterProps_Async()
	{
		// Arrange
		List<string> properties = ["foo=1", "bar=2", "baz=3"];
		AgentsController controller = CreateAgentsController();
		await CreateAgentAsync("myAgent1", properties);
		
		// Act
		ActionResult<List<object>> result = await controller.FindAgentsAsync(filter: PropertyFilter.Parse("id,name,enabled,properties"), propsFilter: "foo,baz");
		
		// Assert
		Assert.IsNotNull(result.Value);
		List<Dictionary<string, object>> getAgentResponses = result.Value!.Cast<Dictionary<string, object>>().ToList();
		Assert.AreEqual(1, getAgentResponses.Count);
		Assert.AreEqual(4, getAgentResponses[0].Count);
		Assert.AreEqual(new AgentId("MYAGENT1"), getAgentResponses[0]["id"]);
		Assert.AreEqual("MYAGENT1", getAgentResponses[0]["name"]);
		Assert.AreEqual(true, getAgentResponses[0]["enabled"]);
		object o = getAgentResponses[0]["properties"];
		
		List<string> actualProps = [..(IEnumerable<string>)o];
		CollectionAssert.AreEquivalent(new List<string>() { "foo=1", "baz=3"  }, actualProps);
	}

	private AgentsController CreateAgentsController()
	{
		ComputeConfig computeConfig = GlobalConfig.CurrentValue.Plugins.GetComputeConfig();
		IOptionsSnapshot<ComputeConfig> configOptions = new OptionsSnapshotStub<ComputeConfig>(computeConfig);
		AgentsController controller = new (AgentService, null!, LeaseCollection, configOptions, Tracer, NullLogger<AgentsController>.Instance)
		{
			ControllerContext = new ControllerContext()
			{
				HttpContext = new DefaultHttpContext()
				{
					User = new ClaimsPrincipal(new ClaimsIdentity([HordeClaims.AdminClaim.ToClaim()]))
				}
			}
		};
		return controller;
	}
	
	private async Task<IAgent> CreateAgentAsync(string name, List<string> properties)
	{
		IAgent agent = await AgentService.CreateAgentAsync(new CreateAgentOptions(new AgentId(name), AgentMode.Dedicated, false, ""));
		agent = await AgentService.CreateSessionAsync(agent, new RpcAgentCapabilities(properties), null);
		return agent;
	}

	[TestMethod]
	public async Task FindAgentsV2_BasicShape_Async()
	{
		AgentsController controller = CreateAgentsController();
		await CreateAgentAsync("agent1", ["CPU=Xeon", "RAM=64", "Custom=hide-me"]);
		await AgentService.RefreshCachedAgentsAsync();

		ActionResult<List<GetAgentSummaryResponse>> result = await controller.GetAgentSummariesAsync();

		Assert.IsNotNull(result.Value);
		Assert.AreEqual(1, result.Value.Count);
		GetAgentSummaryResponse a = result.Value[0];
		Assert.AreEqual(new AgentId("AGENT1"), a.Id);
		Assert.IsTrue(a.Enabled);
		Assert.IsFalse(a.Deleted);
		Assert.AreEqual(0, a.Leases.Count);
	}

	[TestMethod]
	public async Task FindAgentsV2_PropertyAllowlist_Async()
	{
		AgentsController controller = CreateAgentsController();
		await CreateAgentAsync("agent1", ["CPU=Xeon", "RAM=64", "OSFamily=Linux", "Custom=hide-me", "Trusted=true"]);
		await AgentService.RefreshCachedAgentsAsync();

		ActionResult<List<GetAgentSummaryResponse>> result = await controller.GetAgentSummariesAsync();

		Assert.IsNotNull(result.Value);
		GetAgentSummaryResponse a = result.Value[0];
		CollectionAssert.AreEquivalent(new List<string> { "CPU=Xeon", "RAM=64", "OSFamily=Linux" }, a.Properties.ToList());
	}

	[TestMethod]
	public async Task FindAgentsV2_ExcludesDeleted_Async()
	{
		// The agent cache (used by the controller) is rebuilt with includeDeleted=false, so deleted agents
		// also disappear from the cache after the next refresh. This test only covers the default-filter path.
		AgentsController controller = CreateAgentsController();
		IAgent agent1 = await CreateAgentAsync("agent1", []);
		IAgent agent2 = await CreateAgentAsync("agent2", []);
		await agent2.TryDeleteAsync();
		await AgentService.RefreshCachedAgentsAsync();

		ActionResult<List<GetAgentSummaryResponse>> excluded = await controller.GetAgentSummariesAsync();
		Assert.IsNotNull(excluded.Value);
		Assert.AreEqual(1, excluded.Value.Count);
		Assert.AreEqual(agent1.Id, excluded.Value[0].Id);
	}

	[TestMethod]
	public async Task FindAgentsV2_LeaseSummaries_Async()
	{
		AgentsController controller = CreateAgentsController();
		IAgent agent = await CreateAgentAsync("agent1", []);
		LeaseId leaseId = LeaseId.Parse("aaaaaaaaaaaaaaaaaaaaaaaa");
		IAgent? withLease = await agent.TryCreateLeaseAsync(new CreateLeaseOptions(leaseId, null, "build-job", null, null, null, null, false, new Empty()));
		Assert.IsNotNull(withLease);
		await AgentService.RefreshCachedAgentsAsync();

		ActionResult<List<GetAgentSummaryResponse>> result = await controller.GetAgentSummariesAsync();

		Assert.IsNotNull(result.Value);
		Assert.AreEqual(1, result.Value.Count);
		Assert.AreEqual(1, result.Value[0].Leases.Count);
		GetAgentLeaseSummaryResponse summary = result.Value[0].Leases[0];
		Assert.AreEqual(leaseId, summary.Id);
		Assert.AreEqual("build-job", summary.Name);
		Assert.IsNull(summary.FinishTime);
	}

	[TestMethod]
	public async Task FindAgentsV2_Forbidden_Async()
	{
		ComputeConfig computeConfig = GlobalConfig.CurrentValue.Plugins.GetComputeConfig();
		IOptionsSnapshot<ComputeConfig> configOptions = new OptionsSnapshotStub<ComputeConfig>(computeConfig);
		AgentsController controller = new (AgentService, null!, LeaseCollection, configOptions, Tracer, NullLogger<AgentsController>.Instance)
		{
			ControllerContext = new ControllerContext()
			{
				HttpContext = new DefaultHttpContext()
				{
					User = new ClaimsPrincipal(new ClaimsIdentity())
				}
			}
		};

		ActionResult<List<GetAgentSummaryResponse>> result = await controller.GetAgentSummariesAsync();
		ObjectResult? objectResult = result.Result as ObjectResult;
		Assert.IsNotNull(objectResult);
		Assert.AreEqual(StatusCodes.Status403Forbidden, objectResult.StatusCode);
	}
}

