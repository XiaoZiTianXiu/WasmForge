// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Diagnostics.CodeAnalysis;
using System.IO;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using EpicGames.Core;
using EpicGames.Horde;
using EpicGames.Horde.Agents;
using EpicGames.Horde.Agents.Leases;
using EpicGames.Horde.Agents.Metrics;
using EpicGames.Horde.Agents.Sessions;
using HordeAgent.Leases;
using HordeAgent.Services;
using HordeAgent.Tests.Services;
using HordeCommon.Rpc;
using HordeCommon.Rpc.Messages;
using HordeCommon.Rpc.Tasks;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using OpenTelemetry.Trace;

namespace HordeAgent.Tests.Leases;

public class FakeCapabilitiesService : ICapabilitiesService
{
	public RpcAgentCapabilities Capabilities { get; set; } = new ();
	public Task<RpcAgentCapabilities> GetCapabilitiesAsync(DirectoryReference? workingDir)
	{
		return Task.FromResult(Capabilities);
	}
}

public class FakeSystemMetrics : ISystemMetrics
{
	public long DiskFreeSpace { get; set; } = 1000;

	/// <summary>
	/// When set, <see cref="GetCpuTime"/> throws. GetCpuTime is invoked from LeaseHandler.HandleLeaseAsync
	/// outside its try block, so this makes the lease task itself fault (rather than returning a Failed result),
	/// which is the path the LeaseManager completion callback must survive.
	/// </summary>
	public bool ThrowOnGetCpuTime { get; set; }

	public CpuMetrics? GetCpu() => null;
	public CpuTimeMetrics? GetCpuTime() => ThrowOnGetCpuTime ? throw new InvalidOperationException("Injected GetCpuTime failure") : null;
	public MemoryMetrics? GetMemory() => null;
	public DiskMetrics? GetWorkingDisk() => new() { FreeSpace = DiskFreeSpace, TotalSize = 10000 };
	public DiskMetrics? GetSystemDisk() => null;
}

public class SessionStub(AgentId agentId, SessionId sessionId, DirectoryReference workingDir, IHordeClient hordeClient) : ISession
{
	public AgentId AgentId { get; } = agentId;
	public SessionId SessionId { get; } = sessionId;
	public DirectoryReference WorkingDir { get; } = workingDir;
	public IHordeClient HordeClient { get; } = hordeClient;
	
	public async ValueTask DisposeAsync()
	{
		if (HordeClient is IAsyncDisposable disposableClient)
		{
			await disposableClient.DisposeAsync();
		}
		GC.SuppressFinalize(this);
	}
}

internal class TestHandlerFactory : LeaseHandlerFactory<TestTask>
{
	private readonly LeaseResult _result = new((byte[]?)null);
	
	public TestHandlerFactory(LeaseResult? leaseResult = null)
	{
		_result = leaseResult ?? _result;
	}
	
	public override LeaseHandler<TestTask> CreateHandler(RpcLease lease)
	{
		return new Handler(lease, _result);
	}
	
	private class Handler(RpcLease rpcLease, LeaseResult leaseResult) : LeaseHandler<TestTask>(rpcLease)
	{
		protected override Task<LeaseResult> ExecuteAsync(ISession session, LeaseId leaseId, TestTask message, Tracer tracer, ILogger logger, CancellationToken cancellationToken)
		{
			logger.LogInformation("Executed TestTask");
			return Task.FromResult(leaseResult);
		}
	}
}

/// <summary>
/// Lease handler that blocks until its cancellation token fires, then propagates the cancellation. Used to
/// exercise the LeaseManager wall-clock cap, which cancels a long-running lease via Cancel(TimedOut).
/// </summary>
internal class BlockingTestHandlerFactory : LeaseHandlerFactory<TestTask>
{
	public override LeaseHandler<TestTask> CreateHandler(RpcLease lease) => new Handler(lease);

	private class Handler(RpcLease rpcLease) : LeaseHandler<TestTask>(rpcLease)
	{
		protected override async Task<LeaseResult> ExecuteAsync(ISession session, LeaseId leaseId, TestTask message, Tracer tracer, ILogger logger, CancellationToken cancellationToken)
		{
			await Task.Delay(Timeout.Infinite, cancellationToken);
			return LeaseResult.Success;
		}
	}
}

[TestClass]
public sealed class LeaseManagerTests
{
	private readonly FakeHordeRpcServer _hordeServer;
	private readonly LeaseManager _leaseManager;
	
	public LeaseManagerTests()
	{
		_hordeServer = new FakeHordeRpcServer(CreateConsoleLogger<FakeHordeRpcServer>());
		_leaseManager = CreateLeaseManager(_hordeServer.GetHordeClient());
	}
	
	[TestMethod]
	public async Task Run_SingleLease_FinishesSuccessfullyAsync()
	{
		using CancellationTokenSource cts = new(5000);
		_hordeServer.ScheduleTestLease();
		Task<SessionResult> runTask = _leaseManager.RunAsync(cts.Token);
		_leaseManager.OnLeaseFinished += (lease, result) =>
		{
			Assert.AreEqual(RpcAgentStatus.Ok, _hordeServer.LastReportedStatus);
			_hordeServer.SetAgentStatus(RpcAgentStatus.Stopped);
		};
		
		Assert.AreEqual(new SessionResult(SessionOutcome.BackOff, SessionReason.Completed), await runTask);
	}
	
	[TestMethod]
	public async Task Run_LeaseExceedsMaxDuration_CancelledAsTimedOutAsync()
	{
		using CancellationTokenSource cts = new(10000);
		AgentSettings settings = new() { WriteStepOutputToLogger = true, MaxLeaseDuration = TimeSpan.FromMilliseconds(1) };
		LeaseManager leaseManager = CreateLeaseManager(_hordeServer.GetHordeClient(), handlerFactory: new BlockingTestHandlerFactory(), settings: settings);

		RpcLease? finishedLease = null;
		leaseManager.OnLeaseFinished += (lease, result) =>
		{
			finishedLease = lease;
			_hordeServer.SetAgentStatus(RpcAgentStatus.Stopped);
		};

		_hordeServer.ScheduleTestLease();
		await leaseManager.RunAsync(cts.Token);

		// The blocking lease ran past MaxLeaseDuration, so the manager must have cancelled it with a TimedOut
		// reason and reported the handler's terminal lease (State=Cancelled), not the stale Active lease.
		Assert.IsNotNull(finishedLease);
		Assert.AreEqual(RpcLeaseState.Cancelled, finishedLease.State);
		Assert.Contains(RpcLeaseOutcomeReason.TimedOut, finishedLease.OutcomeReasons);
	}

	[TestMethod]
	public async Task Run_LeaseTaskFaults_ManagerStillTerminatesAsync()
	{
		// A faulted lease task (here, infrastructure failing outside the handler's own try block) must not break
		// the completion callback: its finally block always wakes the heartbeat loop and the manager keeps running.
		// Note: the fake server answers every long-poll immediately, so this exercises the faulted-task branch but
		// cannot observe the long-poll stall that the fix specifically prevents in production.
		using CancellationTokenSource cts = new(10000);
		FakeSystemMetrics faultingMetrics = new() { ThrowOnGetCpuTime = true };
		LeaseManager leaseManager = CreateLeaseManager(_hordeServer.GetHordeClient(), systemMetrics: faultingMetrics);

		leaseManager.OnLeaseStarted += (lease, result) => _hordeServer.SetAgentStatus(RpcAgentStatus.Stopped);

		_hordeServer.ScheduleTestLease();
		SessionResult result = await leaseManager.RunAsync(cts.Token);

		Assert.IsFalse(cts.IsCancellationRequested);
		Assert.AreEqual(SessionOutcome.BackOff, result.Outcome);
	}

	[TestMethod]
	public async Task UpdateSession_SendsCapabilitiesInFinalUpdate_WhenSessionTerminates_Async()
	{
		using CancellationTokenSource cts = new(5000);
		LeaseResult leaseResult = new (new SessionResult((_, _) => Task.CompletedTask));
		RpcAgentCapabilities fooCaps = new();
		fooCaps.Properties.Add("foo");
		FakeCapabilitiesService capsService = new () { Capabilities = fooCaps };
		
		LeaseManager leaseManager = CreateLeaseManager(_hordeServer.GetHordeClient(), capsService, leaseResult);
		_hordeServer.ScheduleTestLease();
		SessionResult sessionResult = await leaseManager.RunAsync(cts.Token);
		_hordeServer.UpdateSessionRequests.Writer.Complete();
		
		List<RpcUpdateSessionRequest> requests = await _hordeServer.UpdateSessionRequests.Reader.ReadAllAsync(cts.Token).ToListAsync(cts.Token);
		Assert.AreEqual(3, requests.Count);
		Assert.IsTrue(requests[2].Capabilities.Properties.Contains("foo"));
		Assert.AreEqual(new SessionResult(SessionOutcome.RunCallback, SessionReason.Completed), sessionResult);
	}
	
	[TestMethod]
	public async Task TerminateGracefully_LeaseIsActive_Async()
	{
		using CancellationTokenSource cts = new(5000);
		_leaseManager.TerminateSessionAfterLease = true;
		_hordeServer.ScheduleTestLease();
		Assert.AreEqual(new SessionResult(SessionOutcome.Terminate, SessionReason.Completed), await _leaseManager.RunAsync(cts.Token));
		Assert.AreEqual(RpcAgentStatus.Stopped, _hordeServer.AgentStatus);
	}
	
	[TestMethod]
	public async Task TerminateGracefully_NoLeaseActive_Async()
	{
		using CancellationTokenSource cts = new(5000);
		_leaseManager.TerminateSessionAfterLease = true;
		Assert.AreEqual(new SessionResult(SessionOutcome.Terminate, SessionReason.Completed), await _leaseManager.RunAsync(cts.Token));
		Assert.AreEqual(RpcAgentStatus.Stopped, _hordeServer.AgentStatus);
	}

	[TestMethod]
	public async Task UpdateSession_SendsDiskFreeSpaceInCapabilitiesAsync()
	{
		using CancellationTokenSource cts = new(5000);
		const long DiskFreeBytes = 8L << 30;
		FakeSystemMetrics fakeMetrics = new() { DiskFreeSpace = DiskFreeBytes };
		FakeHordeRpcServer server = new(CreateConsoleLogger<FakeHordeRpcServer>());
		LeaseManager leaseManager = CreateLeaseManager(server.GetHordeClient(), systemMetrics: fakeMetrics);
		leaseManager.TerminateSessionAfterLease = true;

		await leaseManager.RunAsync(cts.Token);
		server.UpdateSessionRequests.Writer.Complete();

		List<RpcUpdateSessionRequest> requests = await server.UpdateSessionRequests.Reader.ReadAllAsync(cts.Token).ToListAsync(cts.Token);
		RpcUpdateSessionRequest request = requests.Last();
		Assert.Contains(KnownPropertyNames.FormatDiskFreeSpace(KnownPropertyNames.WorkingDiskFreeSpace, DiskFreeBytes), request.CapabilityOverrides.Properties, StringComparer.Ordinal);
	}

	[TestMethod]
	public async Task UpdateSession_SendsDiskFreeSpaceInCapabilityOverridesAsync()
	{
		using CancellationTokenSource cts = new(5000);
		const long CapabilitiesBytes = 4L << 30;
		const long OverrideBytes = 8L << 30;
		FakeSystemMetrics fakeMetrics = new() { DiskFreeSpace = OverrideBytes };
		FakeCapabilitiesService capsService = new()
		{
			Capabilities = new RpcAgentCapabilities { Properties = { KnownPropertyNames.FormatDiskFreeSpace(KnownPropertyNames.WorkingDiskFreeSpace, CapabilitiesBytes) } }
		};

		FakeHordeRpcServer server = new(CreateConsoleLogger<FakeHordeRpcServer>());
		LeaseManager leaseManager = CreateLeaseManager(server.GetHordeClient(), capsService, systemMetrics: fakeMetrics);
		leaseManager.TerminateSessionAfterLease = true;

		await leaseManager.RunAsync(cts.Token);
		server.UpdateSessionRequests.Writer.Complete();

		List<RpcUpdateSessionRequest> requests = await server.UpdateSessionRequests.Reader.ReadAllAsync(cts.Token).ToListAsync(cts.Token);
		RpcUpdateSessionRequest request = requests.Last();
		Assert.Contains(KnownPropertyNames.FormatDiskFreeSpace(KnownPropertyNames.WorkingDiskFreeSpace, CapabilitiesBytes), request.Capabilities.Properties, StringComparer.Ordinal);
		Assert.Contains(KnownPropertyNames.FormatDiskFreeSpace(KnownPropertyNames.WorkingDiskFreeSpace, OverrideBytes), request.CapabilityOverrides.Properties, StringComparer.Ordinal);
	}

	[TestMethod]
	public async Task UpdateSession_NoDiskMetrics_NoCapabilityOverridesAsync()
	{
		using CancellationTokenSource cts = new(5000);
		FakeHordeRpcServer server = new(CreateConsoleLogger<FakeHordeRpcServer>());
		LeaseManager leaseManager = CreateLeaseManager(server.GetHordeClient());
		leaseManager.TerminateSessionAfterLease = true;

		await leaseManager.RunAsync(cts.Token);
		server.UpdateSessionRequests.Writer.Complete();

		List<RpcUpdateSessionRequest> requests = await server.UpdateSessionRequests.Reader.ReadAllAsync(cts.Token).ToListAsync(cts.Token);
		RpcUpdateSessionRequest request = requests.Last();
		Assert.IsNull(request.CapabilityOverrides);
	}

	[TestMethod]
	public async Task UpdateSession_SuccessfulUpdate_UpdatesLastHeartbeatAsync()
	{
		using CancellationTokenSource cts = new(5000);
		FakeHordeRpcServer server = new(CreateConsoleLogger<FakeHordeRpcServer>());
		LeaseManager leaseManager = CreateLeaseManager(server.GetHordeClient());
		leaseManager.TerminateSessionAfterLease = true;

		// Seeded at construction; capture a reference point strictly after the seed so we can prove the
		// timestamp is advanced by a real heartbeat rather than merely the constructor seed. The delay
		// comfortably exceeds the ~15ms system clock resolution so seed and heartbeat land in distinct ticks.
		DateTime? seeded = leaseManager.LastUpdateSessionSuccessUtc;
		await Task.Delay(50, cts.Token);
		DateTime beforeRun = DateTime.UtcNow;

		await leaseManager.RunAsync(cts.Token);

		DateTime? afterRun = leaseManager.LastUpdateSessionSuccessUtc;
		Assert.IsNotNull(seeded);
		Assert.IsNotNull(afterRun);
		Assert.IsTrue(afterRun.Value >= beforeRun);
		Assert.IsTrue(afterRun.Value > seeded.Value);
	}

	/// <summary>
	/// Create a console logger for tests
	/// </summary>
	/// <typeparam name="T">Type to instantiate</typeparam>
	/// <returns>A logger</returns>
	private static ILogger<T> CreateConsoleLogger<T>()
	{
		using ILoggerFactory loggerFactory = LoggerFactory.Create(builder =>
		{
			builder.SetMinimumLevel(LogLevel.Debug);
			builder.AddSimpleConsole(options => { options.SingleLine = true; });
		});
		
		return loggerFactory.CreateLogger<T>();
	}
	
	[SuppressMessage("Reliability", "CA2000:Dispose objects before losing scope")]
	private static LeaseManager CreateLeaseManager(IHordeClient hordeClient, FakeCapabilitiesService? capsService = null, LeaseResult? leaseResult = null, ISystemMetrics? systemMetrics = null, LeaseHandlerFactory? handlerFactory = null, AgentSettings? settings = null)
	{
		DirectoryReference tempWorkingDir = new(Path.Join(Path.GetTempPath(), Path.GetRandomFileName()));
		settings ??= new AgentSettings { WriteStepOutputToLogger = true };
		ISession session = new SessionStub(new AgentId("testAgent"), SessionId.Parse("aaaaaaaaaaaaaaaaaaaaaaaa"), tempWorkingDir, hordeClient);
		TestOptionsMonitor<AgentSettings> settingsOptions = new (settings);
		StatusService statusService = new(settingsOptions, NullLogger<StatusService>.Instance);

		return new LeaseManager(
			session,
			capsService ?? new FakeCapabilitiesService(),
			statusService,
			systemMetrics ?? new DefaultSystemMetrics(),
			new List<LeaseHandlerFactory>() { handlerFactory ?? new TestHandlerFactory(leaseResult) },
			new LeaseLoggerFactory(settingsOptions, CreateConsoleLogger<LeaseLoggerFactory>()),
			settingsOptions,
			TracerProvider.Default.GetTracer("TestTracer"),
			CreateConsoleLogger<LeaseManager>());
	}
}
