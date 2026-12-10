// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Concurrent;
using System.Diagnostics;
using System.Diagnostics.CodeAnalysis;
using System.Diagnostics.Metrics;
using System.Globalization;
using System.Text;
using EpicGames.Core;
using EpicGames.Horde.Agents;
using EpicGames.Horde.Agents.Leases;
using EpicGames.Horde.Agents.Pools;
using EpicGames.Horde.Common;
using EpicGames.Horde.Jobs;
using EpicGames.Horde.Jobs.Graphs;
using EpicGames.Horde.Logs;
using EpicGames.Horde.Streams;
using EpicGames.Horde.Ugs;
using HordeCommon.Rpc.Messages;
using HordeCommon.Rpc.Tasks;
using HordeServer.Acls;
using HordeServer.Agents;
using HordeServer.Agents.Pools;
using HordeServer.Jobs.Bisect;
using HordeServer.Jobs.Graphs;
using HordeServer.Logs;
using HordeServer.VersionControl.Perforce;
using HordeServer.Streams;
using HordeServer.Tasks;
using HordeServer.Ugs;
using HordeServer.Utilities;
using Microsoft.Extensions.Hosting;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Options;
using OpenTelemetry.Trace;

namespace HordeServer.Jobs
{
	/// <summary>
	/// Background service to dispatch pending work to agents in priority order.
	/// </summary>
	public sealed class JobTaskSource : TaskSourceBase<ExecuteJobTask>, IHostedService, IAsyncDisposable
	{
		/// <inheritdoc/>
		public override string Type => "Job";

		/// <inheritdoc/>
		public override TaskSourceFlags Flags => TaskSourceFlags.None;

		/// <summary>
		/// An item in the queue to be executed
		/// </summary>
		[DebuggerDisplay("{_job.Id}:{Batch.Id} ({_poolId})")]
		internal class QueueItem
		{
			/// <summary>
			/// The job instance
			/// </summary>
			public IJob _job;

			/// <summary>
			/// Index of the batch within this job to be executed
			/// </summary>
			public int _batchIdx;

			/// <summary>
			/// The pool of machines to allocate from
			/// </summary>
			public PoolId _poolId;

			/// <summary>
			/// The type of workspace that this item should run in
			/// </summary>
			public AgentWorkspaceInfo _workspace;

			/// <summary>
			/// Whether or not to use the AutoSDK.
			/// </summary>
			public bool _useAutoSdk;

			/// <summary>
			/// Task for creating a lease and assigning to a waiter
			/// </summary>
			public Task? _assignTask;

			/// <summary>
			/// Time at which the item was first enqueued (used to compute ready_to_assign_ms)
			/// </summary>
			public DateTime _enqueuedAt;

			/// <summary>
			/// Captured Activity.Id at the time of enqueue so the downstream lease assignment can link
			/// back to the activity that enqueued it.
			/// </summary>
			public string? _enqueueActivityId;

			/// <summary>
			/// Accessor for the batch referenced by this item
			/// </summary>
			public IJobStepBatch Batch => _job.Batches[_batchIdx];

			/// <summary>
			/// Returns an identifier describing this unique batch
			/// </summary>
			public (JobId, JobStepBatchId) Id => (_job.Id, Batch.Id);

			/// <summary>
			/// Whether the item has been removed from the list
			/// </summary>
			public bool _removed;

			/// <summary>
			/// Constructor
			/// </summary>
			/// <param name="job">The job instance</param>
			/// <param name="batchIdx">The batch index to execute</param>
			/// <param name="poolId">Unique id of the pool of machines to allocate from</param>
			/// <param name="workspace">The workspace that this job should run in</param>
			/// <param name="useAutoSdk">Whether or not to use the AutoSDK</param>
			public QueueItem(IJob job, int batchIdx, PoolId poolId, AgentWorkspaceInfo workspace, bool useAutoSdk)
			{
				_job = job;
				_batchIdx = batchIdx;
				_poolId = poolId;
				_workspace = workspace;
				_useAutoSdk = useAutoSdk;
			}
		}

		/// <summary>
		/// Comparer for items in the queue
		/// </summary>
		class QueueItemComparer : IComparer<QueueItem>
		{
			/// <summary>
			/// Compare two items
			/// </summary>
			/// <param name="x">First item to compare</param>
			/// <param name="y">Second item to compare</param>
			/// <returns>Negative value if X is a higher priority than Y</returns>
			public int Compare([AllowNull] QueueItem x, [AllowNull] QueueItem y)
			{
				if (x == null)
				{
					return (y == null) ? 0 : -1;
				}
				else if (y == null)
				{
					return 1;
				}

				int delta = y.Batch.SchedulePriority - x.Batch.SchedulePriority;
				if (delta == 0)
				{
					delta = x._job.Id.Id.CompareTo(y._job.Id.Id);
					if (delta == 0)
					{
						delta = (int)x.Batch.Id.SubResourceId.Value - (int)y.Batch.Id.SubResourceId.Value;
					}
				}
				return delta;
			}
		}

		/// <summary>
		/// Information about an agent waiting for work
		/// </summary>
		class QueueWaiter
		{
			/// <summary>
			/// The agent performing the wait
			/// </summary>
			public IAgent Agent { get; }

			/// <summary>
			/// Task to wait for a lease to be assigned
			/// </summary>
			public Task<CreateLeaseOptions?> Task => LeaseSource.Task;

			/// <summary>
			/// Completion source for the waiting agent. If a new queue item becomes available, the result will be passed through 
			/// </summary>
			public TaskCompletionSource<CreateLeaseOptions?> LeaseSource { get; } = new TaskCompletionSource<CreateLeaseOptions?>(TaskCreationOptions.RunContinuationsAsynchronously);

			/// <summary>
			/// Ignore the waiting agent when trying to assign a new queue item
			/// </summary>
			public bool Skip { get; set; }

			/// <summary>
			/// Constructor
			/// </summary>
			/// <param name="agent">The agent waiting for a task</param>
			public QueueWaiter(IAgent agent)
			{
				Agent = agent;
			}
		}

		/// <summary>
		/// Use lazy initialization of agent service to prevent circular dependency as AgentService depend on this class
		/// </summary>
		readonly Lazy<AgentService> _agentService;

		readonly IAclService _aclService;
		readonly IStreamCollection _streamCollection;
		readonly ILogCollection _logCollection;
		readonly IJobCollection _jobs;
		readonly IJobStepRefCollection _jobStepRefs;
		readonly IGraphCollection _graphs;
		readonly IPoolCollection _poolCollection;
		readonly IBisectTaskCollection _bisectTasks;
		readonly PoolService _poolService;
		readonly IUgsMetadataCollection _ugsMetadataCollection;
		readonly PerforceLoadBalancer _perforceLoadBalancer;
		readonly IClock _clock;
		readonly IServerInfo _serverInfo;
		readonly IOptionsMonitor<BuildServerConfig> _settings;
		readonly IOptionsMonitor<BuildConfig> _buildConfig;
		readonly ILogger<JobTaskSource> _logger;
		readonly Tracer _tracer;
		readonly ITicker _ticker;
		readonly IEnumerable<IWorkspaceMessageEnricher> _workspaceEnrichers;

		// Object used for ensuring mutual exclusion to the queues
		readonly object _lockObject = new object();

		// List of items waiting to be executed
		SortedSet<QueueItem> _queue = new SortedSet<QueueItem>(new QueueItemComparer());

		// Map from batch id to the corresponding queue item
		Dictionary<(JobId, JobStepBatchId), QueueItem> _batchIdToQueueItem = new Dictionary<(JobId, JobStepBatchId), QueueItem>();

		// Set of long-poll tasks waiting to be satisfied
		readonly HashSet<QueueWaiter> _waiters = new HashSet<QueueWaiter>();

		// Batches for which OnJobScheduled has already been fired (prevents re-firing on every queue refresh)
		readonly HashSet<(JobId, JobStepBatchId)> _scheduledNotificationFired = new HashSet<(JobId, JobStepBatchId)>();

		// During a background queue refresh operation, any updated batches are added to this dictionary for merging into the updated queue.
		List<QueueItem>? _newQueueItemsDuringUpdate;

		// Last time TickAsync started (used to derive tickIntervalMs). Only ever read/written from
		// TickAsync, which the ticker invokes single-threaded, so the unguarded DateTime? is safe.
		DateTime? _lastTickStartedAt;

		// Cached PoolId -> IsAutoScaled, refreshed each TickAsync, used as a metric tag at lease-record time.
		Dictionary<PoolId, bool> _autoScaledByPool = new Dictionary<PoolId, bool>();

		// In-flight lease assignments, keyed by a unique id per assignment task (not by QueueItem).
		// Keying outside the QueueItem lifecycle is deliberate: TickAsync rebuilds every QueueItem each
		// interval, so a per-item timer would reset every tick and could never observe an assignment that
		// hangs across ticks. RunAssignTaskAsync removes the entry in a finally, so a hung task leaves its
		// entry (with a growing age) for the assigntask_held_seconds gauge and the stuck-assign watchdog.
		readonly ConcurrentDictionary<long, (DateTime StartedAt, QueueItem Item)> _inFlightAssigns = new();
		long _nextAssignId;

		// Metrics. All emitted per-process - the Horde server may be horizontally scaled across
		// multiple instances, so the OTel resource tags (service.instance.id, host) distinguish them.
		// Notes:
		// - queue_size is per-process but every process pulls the same DB-backed dispatch queue,
		//   so the same value is roughly emitted by every instance. Filter to a single instance
		//   when interpreting; don't sum across them.
		// - waiter_count is genuinely per-process (each agent's streaming gRPC session terminates
		//   on a single instance), so summing across instances gives the fleet-wide waiter count.
		// - pool_skip_no_agents is incremented in TickAsync, which runs on every instance. A single
		//   "no agents in pool" event therefore increments the counter ~N times (one per instance)
		//   before the next tick sees the batch skipped. Useful for trend detection only.
		readonly Histogram<double> _readyToAssignMsHistogram;
		readonly Histogram<double> _waiterLifetimeSecondsHistogram;
		readonly Counter<int> _itemsDroppedDuringTickCounter;
		readonly Counter<int> _longPollOutcomeCounter;
		readonly Counter<int> _assignAttemptCounter;
		readonly Counter<int> _poolSkipNoAgentsCounter;
		readonly Counter<int> _tryAssignItemRaceCounter;

		/// <summary>
		/// Delegate for job schedule events
		/// </summary>
		public delegate void JobScheduleEvent(IPoolConfig pool, bool hasAgentsOnline, IJob job, IGraph graph, JobStepBatchId batchId);

		/// <summary>
		/// Event triggered when a job is scheduled
		/// </summary>
		public event JobScheduleEvent? OnJobScheduled;

		// Interval between querying the database for jobs to execute
		static readonly TimeSpan s_refreshInterval = TimeSpan.FromSeconds(5.0);

		// Threshold beyond which an in-flight assignment is considered stuck
		static readonly TimeSpan s_assignTaskStuckThreshold = TimeSpan.FromSeconds(30.0);

		// Metric/span/log dimension vocabulary. Centralized so the names emitted across the
		// call sites (and the dashboards that query them) cannot drift apart through typos.

		// Tag keys shared by the metrics and spans below.
		static class Tags
		{
			public const string Outcome = "outcome";
			public const string Result = "result";
			public const string Caller = "caller";
			public const string Pool = "pool";
			public const string Stream = "stream";
			public const string AutoScaled = "auto_scaled";
			public const string PoolHint = "pool_hint";
			public const string Reason = "reason";
		}

		// long_poll_outcome counter / AssignLeaseAsync+WaitForLeaseAsync span "outcome" values.
		static class Outcomes
		{
			public const string WorkstationSkip = "workstation_skip";
			public const string AssignedInline = "assigned_inline";
			public const string AssignedWaiting = "assigned_waiting";
			public const string SkippedConform = "skipped_conform";
			public const string GaveUp = "gave_up";
			public const string ForceWoken = "force_woken";
		}

		// assign_attempt counter "result" values.
		static class AssignResults
		{
			public const string Matched = "matched";
			public const string NoMatch = "no_match";
			public const string ConformRequested = "conform_requested";
			public const string NoWorkspaceMsg = "no_workspace_msg";
			public const string Success = "success";
			public const string Cancelled = "cancelled";
			public const string DbConflict = "db_conflict";
		}

		// assign_attempt counter "caller" values, identifying the call site that drove the attempt.
		static class AssignCallers
		{
			public const string InsertQueueItem = "InsertQueueItem";
			public const string TryCreateLeaseConform = "TryCreateLeaseAsync.conform";
			public const string TryCreateLeaseRetry = "TryCreateLeaseAsync.retry";
		}

		// items_dropped_during_tick counter "reason" values.
		static class DropReasons
		{
			public const string OverwrittenDuringRebuild = "overwritten_during_rebuild";
		}

		/// <summary>
		/// Constructor
		/// </summary>
		public JobTaskSource(IAclService aclService, Lazy<AgentService> agentService, IJobCollection jobs, IJobStepRefCollection jobStepRefs, IBisectTaskCollection bisectTasks, IGraphCollection graphs, IPoolCollection pools, PoolService poolService, IUgsMetadataCollection ugsMetadataCollection, IStreamCollection streamCollection, ILogCollection logCollection, PerforceLoadBalancer perforceLoadBalancer, IClock clock, IServerInfo serverInfo, IOptionsMonitor<BuildServerConfig> settings, IOptionsMonitor<BuildConfig> buildConfig, Tracer tracer, Meter meter, ILogger<JobTaskSource> logger, IEnumerable<IWorkspaceMessageEnricher> workspaceEnrichers)
		{
			_aclService = aclService;
			_agentService = agentService;
			_jobs = jobs;
			_jobStepRefs = jobStepRefs;
			_bisectTasks = bisectTasks;
			_graphs = graphs;
			_poolCollection = pools;
			_poolService = poolService;
			_ugsMetadataCollection = ugsMetadataCollection;
			_streamCollection = streamCollection;
			_logCollection = logCollection;
			_perforceLoadBalancer = perforceLoadBalancer;
			_clock = clock;
			_ticker = clock.AddTicker<JobTaskSource>(s_refreshInterval, TickAsync, logger);
			_serverInfo = serverInfo;
			_buildConfig = buildConfig;
			_settings = settings;
			_tracer = tracer;
			_logger = logger;
			_workspaceEnrichers = workspaceEnrichers;

			_readyToAssignMsHistogram = meter.CreateHistogram<double>("horde.jobtasksource.ready_to_assign_ms", "ms");
			_waiterLifetimeSecondsHistogram = meter.CreateHistogram<double>("horde.jobtasksource.waiter_lifetime_seconds", "s");
			_itemsDroppedDuringTickCounter = meter.CreateCounter<int>("horde.jobtasksource.items_dropped_during_tick");
			_longPollOutcomeCounter = meter.CreateCounter<int>("horde.jobtasksource.long_poll_outcome");
			_assignAttemptCounter = meter.CreateCounter<int>("horde.jobtasksource.assign_attempt");
			_poolSkipNoAgentsCounter = meter.CreateCounter<int>("horde.jobtasksource.pool_skip_no_agents");
			_tryAssignItemRaceCounter = meter.CreateCounter<int>("horde.jobtasksource.try_assign_item_to_waiter.race");

			meter.CreateObservableGauge("horde.jobtasksource.queue_size", () =>
			{
				lock (_lockObject)
				{
					return _queue.Count;
				}
			});
			meter.CreateObservableGauge("horde.jobtasksource.waiter_count", () =>
			{
				lock (_lockObject)
				{
					return _waiters.Count;
				}
			});
			meter.CreateObservableGauge<double>("horde.jobtasksource.assigntask_held_seconds", () =>
			{
				double maxHeldSeconds = 0.0;
				DateTime now = _clock.UtcNow;
				foreach (KeyValuePair<long, (DateTime StartedAt, QueueItem Item)> kvp in _inFlightAssigns)
				{
					double heldSeconds = (now - kvp.Value.StartedAt).TotalSeconds;
					if (heldSeconds > maxHeldSeconds)
					{
						maxHeldSeconds = heldSeconds;
					}
				}
				return maxHeldSeconds;
			}, unit: "s");

			OnLeaseStartedProperties.Add(nameof(ExecuteJobTask.JobId), x => JobId.Parse(x.JobId)).Add(nameof(ExecuteJobTask.BatchId), x => JobStepBatchId.Parse(x.BatchId)).Add(nameof(ExecuteJobTask.LogId), x => LogId.Parse(x.LogId));
		}

		/// <inheritdoc/>
		public Task StartAsync(CancellationToken cancellationToken) => _ticker.StartAsync();

		/// <inheritdoc/>
		public Task StopAsync(CancellationToken cancellationToken) => _ticker.StopAsync();

		/// <inheritdoc/>
		public async ValueTask DisposeAsync() => await _ticker.DisposeAsync();

		/// <summary>
		/// Gets an object containing the stats of the queue for diagnostic purposes.
		/// </summary>
		/// <returns>Status object</returns>
		public object GetStatus()
		{
			lock (_lockObject)
			{
				List<object> outputItems = new List<object>();
				foreach (QueueItem queueItem in _queue)
				{
					outputItems.Add(new { JobId = queueItem._job.Id.ToString(), BatchId = queueItem.Batch.Id.ToString(), PoolId = queueItem._poolId.ToString(), Workspace = queueItem._workspace });
				}

				List<object> outputWaiters = new List<object>();
				foreach (QueueWaiter waiter in _waiters)
				{
					outputWaiters.Add(new { Id = waiter.Agent.Id.ToString(), Pools = waiter.Agent.Pools.Select(x => x.ToString()).ToList(), waiter.Agent.Workspaces });
				}

				return new { Items = outputItems, Waiters = outputWaiters };
			}
		}

		/// <summary>
		/// Cancel any pending wait for an agent, allowing it to cycle its session state immediately
		/// </summary>
		/// <param name="agentId">The agent id</param>
		public void CancelLongPollForAgent(AgentId agentId)
		{
			QueueWaiter? waiter;
			lock (_lockObject)
			{
				waiter = _waiters.FirstOrDefault(x => x.Agent.Id == agentId);
			}
			if (waiter != null)
			{
				waiter.LeaseSource.TrySetCanceled(CancellationToken.None);
			}
		}

		internal class PoolStatus
		{
			public readonly IPoolConfig Pool;
			public readonly bool HasAgents;
			public readonly bool HasEnabledAgents;
			public readonly bool HasOnlineAgents;
			public bool IsAutoScaled => Pool.EnableAutoscaling;

			public PoolStatus(IPoolConfig pool, bool hasAgents, bool hasEnabledAgents, bool hasOnlineAgents)
			{
				Pool = pool;
				HasAgents = hasAgents;
				HasEnabledAgents = hasEnabledAgents;
				HasOnlineAgents = hasOnlineAgents;
			}
		}

		/// <summary>
		/// Calculate status of agents for a pool
		/// </summary>
		/// <param name="utcNow">Current time</param>
		/// <param name="pools">List of all available pools</param>
		/// <param name="agents">List of all available agents</param>
		/// <param name="tracer">Tracer used to emit the timing span for this CPU-bound computation</param>
		/// <returns></returns>
		internal static Dictionary<PoolId, PoolStatus> GetPoolStatus(DateTime utcNow, IReadOnlyList<IPoolConfig> pools, IReadOnlyList<IAgent> agents, Tracer tracer)
		{
			using TelemetrySpan span = tracer.StartActiveSpan($"{nameof(JobTaskSource)}.{nameof(TickAsync)}.{nameof(GetPoolStatus)}");
			span.SetAttribute("numPools", pools.Count);
			span.SetAttribute("numAgents", agents.Count);

			Dictionary<PoolId, PoolStatus> poolStatus = new();

			foreach (IPoolConfig pool in pools)
			{
				Condition poolCondition = pool.Condition ?? Condition.Parse("false");
				List<IAgent> poolAgents = agents.Where(x => x.ExplicitPools.Contains(pool.Id) || x.SatisfiesCondition(poolCondition)).ToList();

				bool hasAgents = poolAgents.Count > 0;
				bool hasEnabledAgents = poolAgents.Any(x => x.Enabled);
				bool hasOnlineAgents = poolAgents.Any(x => x.Enabled && x.IsSessionValid(utcNow));

				poolStatus[pool.Id] = new PoolStatus(pool, hasAgents, hasEnabledAgents, hasOnlineAgents);
			}

			return poolStatus;
		}

		/// <summary>
		/// Background task
		/// </summary>
		/// <param name="cancellationToken">Token that indicates that the service should shut down</param>
		/// <returns>Async task</returns>
		internal async ValueTask TickAsync(CancellationToken cancellationToken)
		{
			using TelemetrySpan span = _tracer.StartActiveSpan($"{nameof(JobTaskSource)}.{nameof(TickAsync)}");

			DateTime tickStartedAt = _clock.UtcNow;
			double? tickIntervalMs = _lastTickStartedAt is { } prev ? (tickStartedAt - prev).TotalMilliseconds : null;
			_lastTickStartedAt = tickStartedAt;

			// Snapshot the existing queue keys before we begin, so we can detect items that
			// concurrent UpdateQueuedJob calls insert while we're rebuilding (these would
			// otherwise be silently dropped by the swap below since _newQueueItemsDuringUpdate
			// is never populated). Also capture the EnqueuedAt / ActivityId for each pre-tick
			// item so the rebuild can preserve them for matched items without re-locking.
			Dictionary<(JobId, JobStepBatchId), (DateTime EnqueuedAt, string? ActivityId)> preTickEnqueueInfo;
			lock (_lockObject)
			{
				_newQueueItemsDuringUpdate = new List<QueueItem>();
				preTickEnqueueInfo = new Dictionary<(JobId, JobStepBatchId), (DateTime, string?)>(_batchIdToQueueItem.Count);
				foreach (KeyValuePair<(JobId, JobStepBatchId), QueueItem> kvp in _batchIdToQueueItem)
				{
					preTickEnqueueInfo[kvp.Key] = (kvp.Value._enqueuedAt, kvp.Value._enqueueActivityId);
				}
			}

			BuildConfig buildConfig = _buildConfig.CurrentValue;

			// Query all the current streams (the FindAsync call emits its own span)
			IReadOnlyList<IStream> streamsList = await _streamCollection.FindAsync(buildConfig.Streams.Select(x => x.Id).ToList(), cancellationToken);
			Dictionary<StreamId, IStream> streams = streamsList.ToDictionary(x => x.Id, x => x);

			// Fetch the cached agent list (background-refreshed snapshot), pool configs, and the
			// CPU-bound per-pool agent status (GetPoolStatus emits its own span).
			IReadOnlyList<IAgent> agents = await _agentService.Value.GetCachedAgentsAsync(cancellationToken: cancellationToken);
			IReadOnlyList<IPoolConfig> pools = await _poolCollection.GetConfigsAsync(cancellationToken);
			Dictionary<PoolId, PoolStatus> poolStatus = GetPoolStatus(_clock.UtcNow, pools, agents, _tracer);

			Dictionary<PoolId, bool> newAutoScaledByPool = new Dictionary<PoolId, bool>(poolStatus.Count);
			foreach (KeyValuePair<PoolId, PoolStatus> kvp in poolStatus)
			{
				newAutoScaledByPool[kvp.Key] = kvp.Value.IsAutoScaled;
			}
			Volatile.Write(ref _autoScaledByPool, newAutoScaledByPool);

			// New list of queue items
			SortedSet<QueueItem> newQueue = new SortedSet<QueueItem>(_queue.Comparer);
			Dictionary<(JobId, JobStepBatchId), QueueItem> newBatchIdToQueueItem = new Dictionary<(JobId, JobStepBatchId), QueueItem>();

			// Query for a new list of jobs for the queue
			IReadOnlyList<IJob> newJobs = await _jobs.GetDispatchQueueAsync(cancellationToken);

			span.SetAttribute("numNewJobs", newJobs.Count);
			span.SetAttribute("numAgents", agents.Count);
			span.SetAttribute("numPools", pools.Count);
			span.SetAttribute("numStreams", streamsList.Count);
			span.SetAttribute("numItemsBefore", preTickEnqueueInfo.Count);
			if (tickIntervalMs != null)
			{
				span.SetAttribute("tickIntervalMs", (long)tickIntervalMs.Value);
			}

			using TelemetrySpan batchLoopSpan = _tracer.StartActiveSpan($"{nameof(JobTaskSource)}.{nameof(TickAsync)}.BatchLoop");

			for (int idx = 0; idx < newJobs.Count; idx++)
			{
				IJob? newJob = newJobs[idx];
				using TelemetrySpan newJobSpan = _tracer.StartActiveSpan($"{nameof(JobTaskSource)}.{nameof(TickAsync)}.NewJob");
				newJobSpan.SetAttribute("jobId", newJob.Id.ToString());

				if (newJob.GraphHash == null)
				{
					_logger.LogError("Job {JobId} has a null graph hash and can't be started.", newJob.Id);
					await newJob.TryRemoveFromDispatchQueueAsync(cancellationToken);
					continue;
				}
				if (newJob.AbortedByUserId != null)
				{
					_logger.LogError("Job {JobId} was aborted but not removed from dispatch queue", newJob.Id);
					await newJob.TryRemoveFromDispatchQueueAsync(cancellationToken);
					continue;
				}

				// Get the graph for this job
				IGraph graph = await _graphs.GetAsync(newJob.GraphHash, cancellationToken);

				// Get the stream. If it fails, skip the whole job.
				IStream? stream;
				if (!streams.TryGetValue(newJob.StreamId, out stream))
				{
					newJob = await newJob.SkipAllBatchesAsync(JobStepBatchError.UnknownStream, cancellationToken);
					continue;
				}

				// Update all the batches
				HashSet<JobStepBatchId> checkedBatchIds = new HashSet<JobStepBatchId>();
				while (newJob != null)
				{
					// Find the next batch within this job that is ready
					int batchIdx = newJob.Batches.FindIndex(x => x.State == JobStepBatchState.Ready && checkedBatchIds.Add(x.Id));
					if (batchIdx == -1)
					{
						break;
					}

					// Validate the agent type and workspace settings
					IJobStepBatch batch = newJob.Batches[batchIdx];
					if (!stream.AgentTypes.TryGetValue(graph.Groups[batch.GroupIdx].AgentType, out IAgentType? agentType))
					{
						newJob = await SkipBatchAsync(newJob, batch.Id, graph, JobStepBatchError.UnknownAgentType, cancellationToken);
					}
					else if (!poolStatus.ContainsKey(agentType.Pool))
					{
						newJob = await SkipBatchAsync(newJob, batch.Id, graph, JobStepBatchError.UnknownPool, cancellationToken);
					}
					else if (!poolStatus[agentType.Pool].HasAgents)
					{
						// Trend-only counter: incremented before SkipBatchAsync runs, so it ticks even if the skip throws or returns null.
						// Also over-counts by ~N (one per server instance per tick) until one instance wins the DB write.
						_poolSkipNoAgentsCounter.Add(1, new KeyValuePair<string, object?>(Tags.Pool, agentType.Pool.ToString()));
						newJob = await SkipBatchAsync(newJob, batch.Id, graph, JobStepBatchError.NoAgentsInPool, cancellationToken);
					}
					else if (!buildConfig.TryGetStream(stream.Id, out StreamConfig? streamConfig) || !streamConfig.TryGetAgentWorkspace(agentType, out AgentWorkspaceInfo? workspace, out AutoSdkConfig? autoSdkConfig))
					{
						newJob = await SkipBatchAsync(newJob, batch.Id, graph, JobStepBatchError.UnknownWorkspace, cancellationToken);
					}
					else
					{
						ITemplateRef? templateRef;
						if (stream.Templates.TryGetValue(newJob.TemplateId, out templateRef))
						{
							if (templateRef.StepStates != null)
							{
								for (int i = 0; i < templateRef.StepStates.Count; i++)
								{
									ITemplateStep state = templateRef.StepStates[i];

									IJobStep? step = batch.Steps.FirstOrDefault(x => graph.Groups[batch.GroupIdx].Nodes[x.NodeIdx].Name.Equals(state.Name, StringComparison.Ordinal));
									if (step != null)
									{
										JobId jobId = newJob.Id;
										newJob = await newJob.TryUpdateStepAsync(batch.Id, step.Id, JobStepState.Skipped, newError: JobStepError.Paused, cancellationToken: cancellationToken);
										if (newJob == null)
										{
											_logger.LogError("Job {JobId} failed to update step {StepName} pause state", jobId, state.Name);
											break;
										}
										else
										{
											_logger.LogInformation("Job {JobId} step {StepName} has been skipped due to being paused", jobId, state.Name);
										}
									}
								}
							}
						}

						if (newJob != null)
						{
							QueueItem newQueueItem = new QueueItem(newJob, batchIdx, agentType.Pool, workspace, autoSdkConfig != null);

							// Preserve EnqueuedAt and ActivityId from the pre-tick instance if we're rebuilding an
							// item that was already in the queue, so the ready_to_assign_ms timer measures the
							// original ready-state transition rather than restarting on every tick.
							if (preTickEnqueueInfo.TryGetValue((newJob.Id, batch.Id), out (DateTime EnqueuedAt, string? ActivityId) preTickInfo) && preTickInfo.EnqueuedAt != default)
							{
								newQueueItem._enqueuedAt = preTickInfo.EnqueuedAt;
								newQueueItem._enqueueActivityId = preTickInfo.ActivityId;
							}
							else
							{
								newQueueItem._enqueuedAt = _clock.UtcNow;
								newQueueItem._enqueueActivityId = Activity.Current?.Id;
							}

							newQueue.Add(newQueueItem);
							newBatchIdToQueueItem[(newJob.Id, batch.Id)] = newQueueItem;

							IPoolConfig? newJobPool = pools.FirstOrDefault(p => p.Id == agentType.Pool);
							if (newJobPool != null && _scheduledNotificationFired.Add((newJob.Id, batch.Id)))
							{
								OnJobScheduled?.Invoke(newJobPool, poolStatus[agentType.Pool].HasOnlineAgents, newJob, graph, batch.Id);
							}
						}
					}
				}

				if (newJob != null)
				{
					if (!newJob.Batches.Any(batch => batch.State == JobStepBatchState.Ready || batch.State == JobStepBatchState.Starting || batch.State == JobStepBatchState.Running || batch.State == JobStepBatchState.Stopping))
					{
						_logger.LogError("Job {JobId} is in dispatch queue but not currently executing", newJob.Id);
						await newJob.TryRemoveFromDispatchQueueAsync(cancellationToken);
					}
				}
			}

			batchLoopSpan.End();

			// Update the queue
			using TelemetrySpan rebuildSwapSpan = _tracer.StartActiveSpan($"{nameof(JobTaskSource)}.{nameof(TickAsync)}.RebuildSwap");
			int numStuckAssignTasks = 0;
			int numItemsAfter;
			int numAdded;
			int numReplaced;
			int numDropped;
			int numDroppedSilently;
			int numNewDuringUpdate;
			List<(JobId, JobStepBatchId, PoolId, double)>? stuckWarnings = null;
			Stopwatch lockWaitStopwatch = Stopwatch.StartNew();
			lock (_lockObject)
			{
				lockWaitStopwatch.Stop();
				rebuildSwapSpan.SetAttribute("lockWaitMs", (long)lockWaitStopwatch.Elapsed.TotalMilliseconds);

				// Items present in _batchIdToQueueItem right before the swap that don't show up in
				// the rebuilt newBatchIdToQueueItem. Cross-reference against _newQueueItemsDuringUpdate
				// (currently always empty) and the pre-tick snapshot to identify concurrent inserts
				// that are about to be silently dropped by the swap.
				HashSet<(JobId, JobStepBatchId)> newDuringUpdateKeys = new HashSet<(JobId, JobStepBatchId)>(_newQueueItemsDuringUpdate!.Select(x => x.Id));
				numNewDuringUpdate = newDuringUpdateKeys.Count;
				numDropped = 0;
				numDroppedSilently = 0;
				foreach ((JobId, JobStepBatchId) key in _batchIdToQueueItem.Keys)
				{
					if (!newBatchIdToQueueItem.ContainsKey(key))
					{
						numDropped++;
						if (!newDuringUpdateKeys.Contains(key) && !preTickEnqueueInfo.ContainsKey(key))
						{
							numDroppedSilently++;
							_itemsDroppedDuringTickCounter.Add(1, new KeyValuePair<string, object?>(Tags.Reason, DropReasons.OverwrittenDuringRebuild));
						}
					}
				}

				// numAdded / numReplaced reflect the rebuilt queue only
				// Items merged in below from _newQueueItemsDuringUpdate are not included (today that buffer is always empty).
				numAdded = 0;
				numReplaced = 0;
				foreach (KeyValuePair<(JobId, JobStepBatchId), QueueItem> kvp in newBatchIdToQueueItem)
				{
					if (_batchIdToQueueItem.ContainsKey(kvp.Key))
					{
						numReplaced++;
					}
					else
					{
						numAdded++;
					}
				}

				_queue = newQueue;
				_batchIdToQueueItem = newBatchIdToQueueItem;

				// Merge the new queue items with the queue
				foreach (QueueItem newQueueItem in _newQueueItemsDuringUpdate)
				{
					QueueItem? existingQueueItem;
					if (!newBatchIdToQueueItem.TryGetValue((newQueueItem._job.Id, newQueueItem.Batch.Id), out existingQueueItem))
					{
						// Always just add this item
						_queue.Add(newQueueItem);
						_batchIdToQueueItem[newQueueItem.Id] = newQueueItem;
					}
					else if (newQueueItem._job.UpdateIndex > existingQueueItem._job.UpdateIndex)
					{
						// Replace the existing item
						_queue.Remove(existingQueueItem);
						_queue.Add(newQueueItem);
						_batchIdToQueueItem[newQueueItem.Id] = newQueueItem;
					}
				}

				// Clear out the list to capture queue items during an update
				_newQueueItemsDuringUpdate = null;

				// Prune notification tracking to only batches still in the queue
				_scheduledNotificationFired.IntersectWith(_batchIdToQueueItem.Keys);

				numItemsAfter = _batchIdToQueueItem.Count;

				// Stuck-assignment probe (H2) - any in-flight assignment outstanding longer than the
				// threshold gets logged once per tick it remains stuck. _inFlightAssigns is keyed per
				// assignment (not per QueueItem), so unlike a per-item timer it survives the rebuild
				// above and can observe an assignment that hangs across ticks. Collect under the lock so
				// the item's job/batch are read consistently with UpdateQueuedJob; emit the warnings
				// after release so the log formatter doesn't run with _lockObject held.
				DateTime now = _clock.UtcNow;
				foreach (KeyValuePair<long, (DateTime StartedAt, QueueItem Item)> kvp in _inFlightAssigns)
				{
					TimeSpan age = now - kvp.Value.StartedAt;
					if (age >= s_assignTaskStuckThreshold)
					{
						numStuckAssignTasks++;
						QueueItem item = kvp.Value.Item;
						stuckWarnings ??= new List<(JobId, JobStepBatchId, PoolId, double)>();
						stuckWarnings.Add((item._job.Id, item.Batch.Id, item._poolId, age.TotalSeconds));
					}
				}
			}

			if (stuckWarnings != null)
			{
				foreach ((JobId jobId, JobStepBatchId batchId, PoolId poolId, double ageSeconds) in stuckWarnings)
				{
					_logger.LogWarning("Queue item {JobId}:{BatchId} has held _assignTask for {AgeSeconds:F1}s (pool={PoolId})", jobId, batchId, ageSeconds, poolId);
				}
			}
			rebuildSwapSpan.SetAttribute("numNewDuringUpdate", numNewDuringUpdate);
			rebuildSwapSpan.SetAttribute("numReplaced", numReplaced);
			rebuildSwapSpan.SetAttribute("numAdded", numAdded);
			rebuildSwapSpan.SetAttribute("numDropped", numDropped);
			rebuildSwapSpan.SetAttribute("numDroppedSilently", numDroppedSilently);
			rebuildSwapSpan.End();

			span.SetAttribute("numItemsAfter", numItemsAfter);
			span.SetAttribute("numItemsDropped", numDropped);
			span.SetAttribute("numItemsNewDuringUpdate", numNewDuringUpdate);

			long totalDurationMs = (long)(_clock.UtcNow - tickStartedAt).TotalMilliseconds;
			// numDropped alone is normal queue churn: a batch that was Ready last tick and has since
			// been assigned a lease (now Starting/Running) leaves the dispatch queue every tick on a
			// busy server, so it must not gate the Information log or the line would fire on nearly
			// every tick. Only the genuinely anomalous signals promote: numDroppedSilently (H1 - a
			// concurrent insert lost across the swap) and numStuckAssignTasks (H2).
			LogLevel tickLogLevel = (numDroppedSilently > 0 || numStuckAssignTasks > 0) ? LogLevel.Information : LogLevel.Debug;
			_logger.Log(tickLogLevel, "JobTaskSource tick complete: numQueueItems={NumQueueItems} numAdded={NumAdded} numReplaced={NumReplaced} numDropped={NumDropped} numDroppedSilently={NumDroppedSilently} numStuckAssignTasks={NumStuckAssignTasks} durationMs={DurationMs}", numItemsAfter, numAdded, numReplaced, numDropped, numDroppedSilently, numStuckAssignTasks, totalDurationMs);
		}

		private async Task<IJob?> SkipBatchAsync(IJob job, JobStepBatchId batchId, IGraph graph, JobStepBatchError reason, CancellationToken cancellationToken)
		{
			_logger.LogInformation("Skipping batch {BatchId} for job {JobId} (reason: {Reason})", batchId, job.Id, reason);

			IReadOnlyList<(LabelState, LabelOutcome)> oldLabelStates = job.GetLabelStates(graph);
			IJob? newJob = await job.SkipBatchAsync(batchId, reason, cancellationToken);
			if (newJob != null)
			{
				IReadOnlyList<(LabelState, LabelOutcome)> newLabelStates = newJob.GetLabelStates(graph);
				await UpdateUgsBadgesAsync(newJob, graph, oldLabelStates, newLabelStates, cancellationToken);
			}
			return newJob;
		}

		/// <summary>
		/// Get the queue, for internal testing only
		/// </summary>
		/// <returns>A copy of the queue</returns>
		internal SortedSet<QueueItem> GetQueueForTesting()
		{
			lock (_lockObject)
			{
				return new SortedSet<QueueItem>(_queue);
			}
		}

		// Caller must hold _lockObject - the iteration of _batchIdToQueueItem.Values relies on it.
		void AssignAnyQueueItemToWaiter(QueueWaiter waiter)
		{
			using TelemetrySpan span = _tracer.StartActiveSpan($"{nameof(JobTaskSource)}.{nameof(AssignAnyQueueItemToWaiter)}");
			span.SetAttribute("agentId", waiter.Agent.Id.ToString());

			int numScanned = 0;
			bool debugEnabled = _logger.IsEnabled(LogLevel.Debug);
			HashSet<string>? queueItemPools = debugEnabled ? new HashSet<string>() : null;
			lock (_waiters)
			{
				foreach (QueueItem item in _batchIdToQueueItem.Values)
				{
					numScanned++;
					if (TryAssignItemToWaiter(item, waiter))
					{
						span.SetAttribute("numQueueItemsScanned", numScanned);
						span.SetAttribute("matched", true);
						return;
					}
					queueItemPools?.Add(item._poolId.ToString());
				}
			}
			span.SetAttribute("numQueueItemsScanned", numScanned);
			span.SetAttribute("matched", false);

			// Iterated all items without finding a match - log a pool/workspace mismatch hint at Debug
			if (queueItemPools != null)
			{
				_logger.LogDebug("AssignAnyQueueItemToWaiter found no match for agent {AgentId} (agentPools=[{AgentPools}], queueItemPools=[{QueueItemPools}])", waiter.Agent.Id, String.Join(",", waiter.Agent.Pools), String.Join(",", queueItemPools));
			}
		}

		/// <summary>
		/// Attempt to find a waiter that can handle the given queue item
		/// </summary>
		/// <param name="item">The queue item</param>
		/// <param name="caller">Tag identifying the call site, used as a metric dimension</param>
		[SuppressMessage("Maintainability", "CA1508:Avoid dead conditional code", Justification = "Outer check is a lock-free fast path; the re-check under _waiters is required because another thread may set _assignTask between them.")]
		void AssignQueueItemToAnyWaiter(QueueItem item, string caller)
		{
			if (item._assignTask == null && item.Batch.SessionId == null)
			{
				lock (_waiters)
				{
					if (item._assignTask == null && item.Batch.SessionId == null)
					{
						foreach (QueueWaiter waiter in _waiters)
						{
							if (TryAssignItemToWaiter(item, waiter))
							{
								_assignAttemptCounter.Add(1, new KeyValuePair<string, object?>(Tags.Result, AssignResults.Matched), new KeyValuePair<string, object?>(Tags.Caller, caller));
								return;
							}
						}
					}
				}
			}
			_assignAttemptCounter.Add(1, new KeyValuePair<string, object?>(Tags.Result, AssignResults.NoMatch), new KeyValuePair<string, object?>(Tags.Caller, caller));
		}

		/// <summary>
		/// Attempts to assign a queue item to an agent waiting for work
		/// </summary>
		/// <param name="item"></param>
		/// <param name="waiter"></param>
		/// <returns></returns>
		bool TryAssignItemToWaiter(QueueItem item, QueueWaiter waiter)
		{
			if (item._assignTask == null && item.Batch.SessionId == null && waiter.Agent.Enabled && waiter.Agent.Leases.Count == 0 && waiter.Agent.IsInPool(item._poolId) && !waiter.Skip)
			{
				long assignId = Interlocked.Increment(ref _nextAssignId);
				Task startTask = new Task<Task>(() => RunAssignTaskAsync(assignId, item, waiter));
				Task executeTask = startTask.ContinueWith(task => task, TaskScheduler.Default);

				if (Interlocked.CompareExchange(ref item._assignTask, executeTask, null) == null)
				{
					_inFlightAssigns[assignId] = (_clock.UtcNow, item);
					startTask.Start(TaskScheduler.Default);
					return true;
				}
				_tryAssignItemRaceCounter.Add(1);
			}
			return false;
		}

		// Wraps TryCreateLeaseAsync so the _inFlightAssigns entry is always removed when the assignment
		// completes (or faults). A task that hangs never reaches the finally, so its entry persists and
		// its age keeps growing - which is exactly what the stuck-assignment gauge and watchdog report.
		async Task<CreateLeaseOptions?> RunAssignTaskAsync(long assignId, QueueItem item, QueueWaiter waiter)
		{
			try
			{
				return await TryCreateLeaseAsync(item, waiter, CancellationToken.None);
			}
			finally
			{
				_inFlightAssigns.TryRemove(assignId, out _);
			}
		}

		/// <summary>
		/// Updates the current state of a job
		/// </summary>
		/// <param name="job">The job that has been updated</param>
		/// <param name="graph">Graph for the job</param>
		public void UpdateQueuedJob(IJob job, IGraph graph)
		{
			StreamConfig? streamConfig;
			_buildConfig.CurrentValue.TryGetStream(job.StreamId, out streamConfig);

			List<TaskCompletionSource<bool>> completeWaiters = new List<TaskCompletionSource<bool>>();
			List<Action>? pendingDebugLogs = null;
			lock (_lockObject)
			{
				for (int batchIdx = 0; batchIdx < job.Batches.Count; batchIdx++)
				{
					IJobStepBatch batch = job.Batches[batchIdx];
					if (batch.State == JobStepBatchState.Ready && streamConfig != null && batch.AgentId == null)
					{
						// Check if this item is already in the list.
						QueueItem? existingItem;
						if (_batchIdToQueueItem.TryGetValue((job.Id, batch.Id), out existingItem))
						{
							// Make sure this is a newer version of the job. There's no guarantee that this is the latest revision.
							if (job.UpdateIndex > existingItem._job.UpdateIndex)
							{
								if (batch.SchedulePriority == existingItem.Batch.SchedulePriority)
								{
									_logger.LogInformation("Updating job in queue for {JobId}:{BatchId} to {UpdateIndex})", job.Id, batch.Id, job.UpdateIndex);
									existingItem._job = job;
									existingItem._batchIdx = batchIdx;
								}
								else
								{
									_logger.LogInformation("Updating job in queue for {JobId}:{BatchId} to {UpdateIndex}) (insert/replace)", job.Id, batch.Id, job.UpdateIndex);
									RemoveQueueItem(existingItem, ref pendingDebugLogs);
									InsertQueueItem(job, batchIdx, existingItem._poolId, existingItem._workspace, existingItem._useAutoSdk, ref pendingDebugLogs);
								}
							}
							continue;
						}

						// Get the group being executed by this batch
						INodeGroup group = graph.Groups[batch.GroupIdx];

						// Get the requirements for the new queue item
						AgentConfig? agentType;
						if (streamConfig.AgentTypes.TryGetValue(group.AgentType, out agentType))
						{
							if (streamConfig.TryGetAgentWorkspace(agentType, out AgentWorkspaceInfo? agentWorkspace, out AutoSdkConfig? autoSdkConfig))
							{
								InsertQueueItem(job, batchIdx, agentType.Pool, agentWorkspace, autoSdkConfig != null, ref pendingDebugLogs);
							}
						}
					}
					else
					{
						// Check if this item is already in the list. Remove it if it is.
						QueueItem? existingItem;
						if (_batchIdToQueueItem.TryGetValue((job.Id, batch.Id), out existingItem))
						{
							if (job.UpdateIndex > existingItem._job.UpdateIndex)
							{
								RemoveQueueItem(existingItem, ref pendingDebugLogs);
							}
							else
							{
								_logger.LogInformation("Ignoring update for {JobId}:{BatchId} - existing update index is newer ({ExistingUpdateIndex} vs {NewUpdateIndex})", job.Id, batch.Id, existingItem._job.UpdateIndex, job.UpdateIndex);
							}
						}
					}
				}

				List<QueueItem> removeItems = _queue.Where(x => x._job.Id == job.Id && x._job.UpdateIndex < job.UpdateIndex).ToList();
				foreach (QueueItem removeItem in removeItems)
				{
					_logger.LogInformation("Removing stale job queue entry {JobId}:{BatchId}", removeItem.Id.Item1, removeItem.Id.Item2);
					RemoveQueueItem(removeItem, ref pendingDebugLogs);
				}
			}

			// Emit deferred Debug logs outside the lock (see Insert/RemoveQueueItem).
			if (pendingDebugLogs != null)
			{
				foreach (Action log in pendingDebugLogs)
				{
					log();
				}
			}

			// Awake all the threads that have been assigned new work items. Has do be done outside the lock to prevent continuations running within it (see Waiter.CompletionSource for more info).
			foreach (TaskCompletionSource<bool> completeWaiter in completeWaiters)
			{
				completeWaiter.TrySetResult(true);
			}
		}

		/// <inheritdoc/>
		public override Task<Task<CreateLeaseOptions?>> AssignLeaseAsync(IAgent agent, CancellationToken cancellationToken)
		{
			using TelemetrySpan span = _tracer.StartActiveSpan($"{nameof(JobTaskSource)}.{nameof(AssignLeaseAsync)}");
			span.SetAttribute("agentId", agent.Id.ToString());

			if (agent.Mode == AgentMode.Workstation)
			{
				span.SetAttribute(Tags.Outcome, Outcomes.WorkstationSkip);
				_longPollOutcomeCounter.Add(1, new KeyValuePair<string, object?>(Tags.Outcome, Outcomes.WorkstationSkip));
				return Task.FromResult(SkipAsync(cancellationToken));
			}

			QueueWaiter waiter = new QueueWaiter(agent);
			lock (_lockObject)
			{
				AssignAnyQueueItemToWaiter(waiter);
				if (waiter.LeaseSource.Task.TryGetResult(out CreateLeaseOptions? result))
				{
					if (result == null)
					{
						span.SetAttribute("inlineMatch", true);
						span.SetAttribute(Tags.Outcome, Outcomes.SkippedConform);
						_longPollOutcomeCounter.Add(1, new KeyValuePair<string, object?>(Tags.Outcome, Outcomes.SkippedConform));
						return Task.FromResult(SkipAsync(cancellationToken));
					}
					span.SetAttribute("inlineMatch", true);
					span.SetAttribute(Tags.Outcome, Outcomes.AssignedInline);
					_longPollOutcomeCounter.Add(1, new KeyValuePair<string, object?>(Tags.Outcome, Outcomes.AssignedInline));
					return Task.FromResult(LeaseAsync(result));
				}
				_waiters.Add(waiter);
			}
			span.SetAttribute("inlineMatch", false);
			return Task.FromResult(WaitForLeaseAsync(waiter, cancellationToken));
		}

		private async Task<CreateLeaseOptions?> WaitForLeaseAsync(QueueWaiter waiter, CancellationToken cancellationToken)
		{
			using TelemetrySpan span = _tracer.StartActiveSpan($"{nameof(JobTaskSource)}.{nameof(WaitForLeaseAsync)}");
			span.SetAttribute("agentId", waiter.Agent.Id.ToString());

			DateTime waitStartedAt = _clock.UtcNow;
			string outcome = Outcomes.GaveUp;
			try
			{
				using (cancellationToken.Register(() => waiter.LeaseSource.TrySetResult(null)))
				{
					CreateLeaseOptions? result = await waiter.Task;
					// Check the success path first - a lease landing concurrently with a cancellation
					// should still be labelled as a successful assignment.
					if (result != null)
					{
						outcome = Outcomes.AssignedWaiting;
					}
					else if (waiter.Skip)
					{
						outcome = Outcomes.SkippedConform;
					}
					else
					{
						// A genuine poll-deadline timeout and an external cancel (client reconnect, agent
						// update, shutdown) both arrive as a cancellation of this token, which the
						// registration above converts into a null result; they cannot be told apart here,
						// so both are recorded as gave_up. This is the outcome the empty-long-poll H1 scan
						// runs on - slice it by waitMs to separate genuine give-ups from short cancels.
						outcome = Outcomes.GaveUp;
					}
					return result;
				}
			}
			catch (OperationCanceledException)
			{
				// CancelLongPollForAgent force-cancelled the waiter - distinct from the token-cancel
				// give-up above, which yields a null result rather than throwing. Not a lost wakeup, so
				// the H1 scan below is skipped.
				outcome = Outcomes.ForceWoken;
				throw;
			}
			finally
			{
				TimeSpan waitDuration = _clock.UtcNow - waitStartedAt;

				// The empty-long-poll diagnostic is the only consumer of the queue scan, so skip it
				// unless the agent gave up empty. Other outcomes only need to remove the waiter.
				bool scanQueue = outcome == Outcomes.GaveUp;
				int numQueueItems = 0;
				int numMatchingItems = 0;
				int numItemsWithAssignTask = 0;
				lock (_lockObject)
				{
					_waiters.Remove(waiter);
					if (scanQueue)
					{
						numQueueItems = _batchIdToQueueItem.Count;
						foreach (QueueItem item in _batchIdToQueueItem.Values)
						{
							if (waiter.Agent.IsInPool(item._poolId))
							{
								numMatchingItems++;
							}
							if (item._assignTask != null)
							{
								numItemsWithAssignTask++;
							}
						}
					}
				}

				span.SetAttribute("waitMs", (long)waitDuration.TotalMilliseconds);
				span.SetAttribute(Tags.Outcome, outcome);
				if (scanQueue)
				{
					span.SetAttribute("numQueueItems", numQueueItems);
					span.SetAttribute("numMatchingItems", numMatchingItems);
				}

				string poolHint = waiter.Agent.Pools.Count > 0 ? waiter.Agent.Pools[0].ToString() : "<none>";
				_waiterLifetimeSecondsHistogram.Record(waitDuration.TotalSeconds, new KeyValuePair<string, object?>(Tags.PoolHint, poolHint), new KeyValuePair<string, object?>(Tags.Outcome, outcome));
				_longPollOutcomeCounter.Add(1, new KeyValuePair<string, object?>(Tags.Outcome, outcome));

				if (scanQueue && numMatchingItems > 0)
				{
					_logger.LogInformation("Long poll returned no work for agent {AgentId} despite {NumMatchingItems} matching item(s) (agentPools=[{AgentPools}], numQueueItems={NumQueueItems}, numItemsWithAssignTask={NumItemsWithAssignTask})", waiter.Agent.Id, numMatchingItems, String.Join(",", waiter.Agent.Pools), numQueueItems, numItemsWithAssignTask);
				}
			}
		}

		/// <inheritdoc/>
		public override Task CancelLeaseAsync(IAgent agent, LeaseId leaseId, ExecuteJobTask task, CancellationToken cancellationToken)
		{
			return CancelLeaseAsync(agent, JobId.Parse(task.JobId), JobStepBatchId.Parse(task.BatchId), cancellationToken);
		}

		private async Task<bool> AutoConformAgentAsync(IAgent agent, CancellationToken cancellationToken)
		{
			if (!_buildConfig.CurrentValue.EnableJobTaskConformCheck)
			{
				return false;
			}

			if (!(_settings.CurrentValue.EnableConformTasks && _buildConfig.CurrentValue.EnableConformTasks))
			{
				return false;
			}

			if (agent.ConformAttemptCount is null or 0 && agent.RequestFullConform)
			{
				_logger.LogInformation("Skipping assigning lease to {AgentId}, as a conform is already pending", agent.Id);
				return true;
			}

			return await ConformUtilities.AutoConformAgentAsync(agent, _poolService, _buildConfig.CurrentValue, _logger, cancellationToken);
		}

		/// <summary>
		/// Assign a new batch to be executed by the given agent
		/// </summary>
		/// <param name="item">The item to create a lease for</param>
		/// <param name="waiter">The agent waiting for work</param>
		/// <param name="cancellationToken">Cancellation token for the operation</param>
		/// <returns>New work to execute</returns>
		private async Task<CreateLeaseOptions?> TryCreateLeaseAsync(QueueItem item, QueueWaiter waiter, CancellationToken cancellationToken)
		{
			IJob job = item._job;
			IJobStepBatch batch = item.Batch;
			IAgent agent = waiter.Agent;
			LeaseId leaseId = new(BinaryIdUtils.CreateNew()); // Generate a new unique id for the lease

			using TelemetrySpan span = _tracer.StartActiveSpan($"{nameof(JobTaskSource)}.{nameof(TryCreateLeaseAsync)}");
			span.SetAttribute("jobId", job.Id.ToString());
			span.SetAttribute("batchId", batch.Id.ToString());
			span.SetAttribute("agentId", agent.Id.ToString());
			span.SetAttribute("poolId", item._poolId.ToString());
			if (item._enqueueActivityId != null)
			{
				span.SetAttribute("enqueueActivityId", item._enqueueActivityId);
			}

			using IDisposable? logScope = _logger
				.WithProperty("JobId", job.Id.ToString())
				.WithProperty("BatchId", batch.Id.ToString())
				.WithProperty("AgentId", agent.Id.ToString())
				.WithProperty("LeaseId", leaseId.ToString())
				.BeginScope();

			string streamId = job.StreamId.ToString();
			string poolId = item._poolId.ToString();

			bool conformRequested = await AutoConformAgentAsync(waiter.Agent, cancellationToken);
			if (conformRequested)
			{
				// Won't be assigning a lease to this waiter
				if (waiter.LeaseSource.TrySetResult(null))
				{
					_logger.LogInformation("Skipping assigning lease to {AgentId} (conform requested), conformAttemptCount={ConformAttemptCount}, requestFullConform={RequestFullConform}", agent.Id, agent.ConformAttemptCount, agent.RequestFullConform);

					// Don't try to assign another item to this waiter to avoid duplicating a conform request
					waiter.Skip = true;

					_assignAttemptCounter.Add(1, new KeyValuePair<string, object?>(Tags.Result, AssignResults.ConformRequested));
					span.SetAttribute(Tags.Result, AssignResults.ConformRequested);

					// Clear out the assignment for this item, and try to reassign it. RunAssignTaskAsync
					// removes the _inFlightAssigns entry when this task returns.
					item._assignTask = null;
					if (!item._removed)
					{
						AssignQueueItemToAnyWaiter(item, caller: AssignCallers.TryCreateLeaseConform);
					}
					return null;
				}
			}

			_logger.LogInformation("Assigning job to waiter");

			// Allocate a log ID but hold off creating the actual log file until the lease has been accepted
			LogId logId = LogIdUtils.GenerateNewId();

			// Try to update the job with this agent id
			Stopwatch assignDbStopwatch = Stopwatch.StartNew();
			IJob? newJob = await item._job.TryAssignLeaseAsync(item._batchIdx, item._poolId, agent.Id, agent.SessionId!.Value, leaseId, logId, cancellationToken);
			assignDbStopwatch.Stop();
			span.SetAttribute("assignDbDurationMs", (long)assignDbStopwatch.Elapsed.TotalMilliseconds);

			if (newJob != null)
			{
				job = newJob;

				StreamConfig? streamConfig;
				if (!_buildConfig.CurrentValue.TryGetStream(newJob.StreamId, out streamConfig))
				{
					_assignAttemptCounter.Add(1, new KeyValuePair<string, object?>(Tags.Result, AssignResults.NoWorkspaceMsg));
					span.SetAttribute(Tags.Result, AssignResults.NoWorkspaceMsg);
					return null;
				}

				// Get the lease name
				StringBuilder leaseName = new StringBuilder($"{streamConfig.Name} - ");
				if (job.PreflightCommitId != null)
				{
					leaseName.Append($"Preflight CL {job.PreflightCommitId} against CL {job.CommitId}");
				}
				else
				{
					leaseName.Append($"CL {job.CommitId}");
				}
				leaseName.Append(CultureInfo.InvariantCulture, $" - {job.Name}");

				// Get the autosdk workspace
				AgentWorkspaceInfo? autoSdkWorkspace = null;
				if (item._useAutoSdk)
				{
					PerforceCluster cluster = _buildConfig.CurrentValue.FindPerforceCluster(streamConfig.ClusterName)!;
					autoSdkWorkspace = await _poolService.GetAutoSdkWorkspaceAsync(agent, cluster, DateTime.UtcNow - TimeSpan.FromSeconds(10.0), cancellationToken);
				}

				// Encode the payload
				ExecuteJobTask? task = await CreateExecuteJobTaskAsync(leaseId, streamConfig, job, batch, agent, item._workspace, autoSdkWorkspace, logId, cancellationToken);
				if (task != null)
				{
					// Create the lease and try to set it on the waiter. If this fails, the waiter has already moved on, and the lease can be cancelled.
					CreateLeaseOptions lease = new CreateLeaseOptions(leaseId, null, leaseName.ToString(), job.StreamId, item._poolId, logId, null, true, task);
					if (waiter.LeaseSource.TrySetResult(lease))
					{
						_logger.LogInformation("Assigned lease to agent");
						await _logCollection.AddAsync(job.Id, leaseId, agent.SessionId, LogType.Json, logId, streamConfig.Acl.ScopeName, cancellationToken);

						if (item._enqueuedAt != default)
						{
							double readyToAssignMs = (_clock.UtcNow - item._enqueuedAt).TotalMilliseconds;
							Dictionary<PoolId, bool> autoScaledByPool = Volatile.Read(ref _autoScaledByPool);
							bool autoScaled = autoScaledByPool.TryGetValue(item._poolId, out bool isAutoScaled) && isAutoScaled;
							_readyToAssignMsHistogram.Record(readyToAssignMs,
								new KeyValuePair<string, object?>(Tags.Pool, poolId),
								new KeyValuePair<string, object?>(Tags.Stream, streamId),
								new KeyValuePair<string, object?>(Tags.AutoScaled, autoScaled));
							span.SetAttribute("readyToAssignMs", (long)readyToAssignMs);
						}

						_assignAttemptCounter.Add(1, new KeyValuePair<string, object?>(Tags.Result, AssignResults.Success));
						span.SetAttribute(Tags.Result, AssignResults.Success);
						return lease;
					}
				}

				// Cancel the lease
				_logger.LogInformation("Unable to assign lease, cancelling");
				await CancelLeaseAsync(waiter.Agent, job.Id, batch.Id, cancellationToken);
				_assignAttemptCounter.Add(1, new KeyValuePair<string, object?>(Tags.Result, AssignResults.Cancelled));
				span.SetAttribute(Tags.Result, AssignResults.Cancelled);
			}
			else
			{
				// Unable to assign job
				_logger.LogInformation("Failed to assign job/batch to agent. Refreshing queue entries");
				_assignAttemptCounter.Add(1, new KeyValuePair<string, object?>(Tags.Result, AssignResults.DbConflict));
				span.SetAttribute(Tags.Result, AssignResults.DbConflict);

				// Get the new copy of the job
				newJob = await _jobs.GetAsync(job.Id, cancellationToken);
				if (newJob == null)
				{
					List<Action>? pendingDebugLogs = null;
					lock (_lockObject)
					{
						List<QueueItem> removeItems = _queue.Where(x => x._job == job).ToList();
						foreach (QueueItem removeItem in removeItems)
						{
							RemoveQueueItem(removeItem, ref pendingDebugLogs);
						}
					}
					if (pendingDebugLogs != null)
					{
						foreach (Action log in pendingDebugLogs)
						{
							log();
						}
					}
				}
				else
				{
					_logger.LogInformation("Updating job {JobId} in queue from {OldUpdateIndex} -> {NewUpdateIndex}", job.Id, job.UpdateIndex, newJob.UpdateIndex);
					IGraph graph = await _graphs.GetAsync(newJob.GraphHash, cancellationToken);
					UpdateQueuedJob(newJob, graph);
				}
			}

			// Clear out the assignment for this item, and try to reassign it. RunAssignTaskAsync removes
			// the _inFlightAssigns entry when this task returns.
			item._assignTask = null;
			if (!item._removed)
			{
				AssignQueueItemToAnyWaiter(item, caller: AssignCallers.TryCreateLeaseRetry);
			}
			return null;
		}

		async Task<ExecuteJobTask?> CreateExecuteJobTaskAsync(LeaseId leaseId, StreamConfig streamConfig, IJob job, IJobStepBatch batch, IAgent agent, AgentWorkspaceInfo workspace, AgentWorkspaceInfo? autoSdkWorkspace, LogId logId, CancellationToken cancellationToken)
		{
			// Get the lease name
			StringBuilder leaseName = new StringBuilder($"{streamConfig.Name} - ");
			if (job.PreflightCommitId != null)
			{
				leaseName.Append($"Preflight CL {job.PreflightCommitId} against CL {job.CommitId}");
			}
			else
			{
				leaseName.Append($"CL {job.CommitId}");
			}
			leaseName.Append(CultureInfo.InvariantCulture, $" - {job.Name}");

			// Get the global settings
			BuildConfig buildConfig = _buildConfig.CurrentValue;

			// Create a bearer token for the job executor
			List<AclClaimConfig> claims = new List<AclClaimConfig>();
			claims.Add(HordeClaims.AgentDedicatedRoleClaim);
			claims.Add(new AclClaimConfig(HordeClaimTypes.Lease, leaseId.ToString()));
			claims.Add(new AclClaimConfig(HordeClaimTypes.LeaseStream, streamConfig.Id.ToString()));
			claims.Add(new AclClaimConfig(HordeClaimTypes.LeaseProject, streamConfig.ProjectConfig.Id.ToString()));
			claims.Add(new AclClaimConfig(HordeClaimTypes.LeaseTemplate, job.TemplateId.ToString()));

			// Copy job claims, except for expiration as we do not want that forwarded to the job executor token
			claims.AddRange(job.Claims.Where(x => x.Type != "exp").ToList().ConvertAll(x => new AclClaimConfig(x.Type, x.Value)));

			// Encode the payload
			ExecuteJobTask task = new ExecuteJobTask();
			task.JobId = job.Id.ToString();
			task.BatchId = batch.Id.ToString();
			task.LogId = logId.ToString();
			task.JobName = leaseName.ToString();
			task.JobOptions = (job.JobOptions != null) ? GetRpcJobOptions(job.JobOptions) : null;
			task.Token = await _aclService.IssueBearerTokenAsync(claims, null, cancellationToken);

			List<RpcAgentWorkspace> workspaces = new();

			PerforceCluster? cluster = buildConfig.FindPerforceCluster(workspace.Cluster);
			if (cluster == null)
			{
				return null;
			}

			if (autoSdkWorkspace != null)
			{
				autoSdkWorkspace.Method = workspace.Method;

				if (!await agent.TryAddWorkspaceMessageAsync(autoSdkWorkspace, cluster, _perforceLoadBalancer, workspaces, cancellationToken))
				{
					return null;
				}

				task.AutoSdkWorkspace = workspaces.Last();
			}

			if (!await agent.TryAddWorkspaceMessageAsync(workspace, cluster, _perforceLoadBalancer, workspaces, cancellationToken))
			{
				return null;
			}

			task.Workspace = workspaces.Last();

			// For hash-based version control systems, set the revision hash on the workspace
			if (job.CommitId.TryGetPerforceChange() == null)
			{
				task.Workspace.RevisionHash = job.CommitId.ToString();
			}

			// Allow plugins to enrich workspace messages (e.g., add VCS-specific credentials)
			foreach (IWorkspaceMessageEnricher enricher in _workspaceEnrichers)
			{
				try
				{
					if (task.AutoSdkWorkspace != null && autoSdkWorkspace != null)
					{
						await enricher.EnrichAsync(task.AutoSdkWorkspace, autoSdkWorkspace, agent, job, cancellationToken);
					}
					await enricher.EnrichAsync(task.Workspace, workspace, agent, job, cancellationToken);
				}
				catch (Exception ex)
				{
					_logger.LogError(ex, "Workspace enricher {Enricher} threw an exception for job {JobId}", enricher.GetType().Name, job.Id);
				}
			}

			return task;
		}

		static RpcJobOptions GetRpcJobOptions(JobOptions options)
		{
			RpcJobOptions rpcOptions = new RpcJobOptions();
			rpcOptions.Executor = options.Executor;
			rpcOptions.UseWine = options.UseWine;
			rpcOptions.RunInSeparateProcess = options.RunInSeparateProcess;
			rpcOptions.WorkspaceMaterializer = options.WorkspaceMaterializer;
			if (options.Container != null)
			{
				rpcOptions.Container = GetRpcJobContainerOptions(options.Container);
			}
			rpcOptions.Driver = options.Driver;
			return rpcOptions;
		}

		static RpcJobContainerOptions GetRpcJobContainerOptions(JobContainerOptions options)
		{
			RpcJobContainerOptions rpcContainerOptions = new RpcJobContainerOptions();
			rpcContainerOptions.Enabled = options.Enabled;
			rpcContainerOptions.ImageUrl = options.ImageUrl;
			rpcContainerOptions.ContainerEngineExecutable = options.ContainerEngineExecutable;
			rpcContainerOptions.ExtraArguments = options.ExtraArguments;
			return rpcContainerOptions;
		}

		/// <summary>
		/// Send any badge updates for this job
		/// </summary>
		/// <param name="job">The job being updated</param>
		/// <param name="graph">Graph for the job</param>
		/// <param name="oldLabelStates">Previous badge states for the job</param>
		/// <param name="cancellationToken">Cancellation token for the operation</param>
		/// <returns>Async task</returns>
		public async Task UpdateUgsBadgesAsync(IJob job, IGraph graph, IReadOnlyList<(LabelState, LabelOutcome)> oldLabelStates, CancellationToken cancellationToken)
		{
			await UpdateUgsBadgesAsync(job, graph, oldLabelStates, job.GetLabelStates(graph), cancellationToken);
		}

		/// <summary>
		/// Send any badge updates for this job
		/// </summary>
		/// <param name="job">The job being updated</param>
		/// <param name="graph">Graph for the job</param>
		/// <param name="oldLabelStates">Previous badge states for the job</param>
		/// <param name="newLabelStates">The new badge states for the job</param>
		/// <param name="cancellationToken">Cancellation token for the operation</param>
		/// <returns>Async task</returns>
		public async Task UpdateUgsBadgesAsync(IJob job, IGraph graph, IReadOnlyList<(LabelState, LabelOutcome)> oldLabelStates, IReadOnlyList<(LabelState, LabelOutcome)> newLabelStates, CancellationToken cancellationToken)
		{
			if (!job.ShowUgsBadges || job.PreflightCommitId != null)
			{
				return;
			}

			IReadOnlyDictionary<int, UgsBadgeState> oldStates = job.GetUgsBadgeStates(graph, oldLabelStates);
			IReadOnlyDictionary<int, UgsBadgeState> newStates = job.GetUgsBadgeStates(graph, newLabelStates);

			// Figure out a list of all the badges that have been modified
			List<int> updateLabels = new List<int>();
			foreach (KeyValuePair<int, UgsBadgeState> pair in oldStates)
			{
				if (!newStates.ContainsKey(pair.Key))
				{
					updateLabels.Add(pair.Key);
				}
			}
			foreach (KeyValuePair<int, UgsBadgeState> pair in newStates)
			{
				if (!oldStates.TryGetValue(pair.Key, out UgsBadgeState prevState) || prevState != pair.Value)
				{
					updateLabels.Add(pair.Key);
				}
			}

			// Cached stream for this job
			StreamConfig? streamConfig = null;

			// Send all the updates
			Dictionary<int, IUgsMetadata> metadataCache = new Dictionary<int, IUgsMetadata>();
			foreach (int labelIdx in updateLabels)
			{
				ILabel label = graph.Labels[labelIdx];

				// Skip if this label has no UGS name.
				if (label.UgsName == null)
				{
					continue;
				}

				// Get the new state
				if (!newStates.TryGetValue(labelIdx, out UgsBadgeState newState))
				{
					newState = UgsBadgeState.Skipped;
				}

				// Get the stream
				if (streamConfig == null)
				{
					if (!_buildConfig.CurrentValue.TryGetStream(job.StreamId, out streamConfig))
					{
						_logger.LogError("Unable to fetch definition for stream {StreamId}", job.StreamId);
						break;
					}
				}

				// The changelist number to display the badge for
				int change;
				if (label.Change == LabelChange.Code)
				{
					change = job.CodeCommitId?.GetPerforceChange() ?? 0;
				}
				else
				{
					change = job.CommitId.GetPerforceChange();
				}

				// Get the current metadata state
				IUgsMetadata? metadata;
				if (!metadataCache.TryGetValue(change, out metadata))
				{
					metadata = await _ugsMetadataCollection.FindOrAddAsync(streamConfig.Name, change, label.UgsProject, cancellationToken);
					metadataCache[change] = metadata;
				}

				// Try/catch UpdateBadgeAsync call as DocumentDB has sporadically been throwing write exceptions related to this call
				// Rather than failing the upstream request, which usually are UpdateStep or UpdateGraph gRPC calls, the error is logged
				try
				{
					// Apply the update
					Uri labelUrl = new Uri(_serverInfo.DashboardUrl, $"job/{job.Id}?label={labelIdx}");
					_logger.LogInformation("Updating state of badge {BadgeName} at {Change} to {NewState} ({LabelUrl})", label.UgsName, change, newState, labelUrl);
					metadata = await _ugsMetadataCollection.UpdateBadgeAsync(metadata, label.UgsName!, labelUrl, newState, cancellationToken);
					metadataCache[change] = metadata;
				}
				catch (Exception e)
				{
					_logger.LogError(e, "Failed updating UGS metadata badge!");
				}
			}
		}

		/// <inheritdoc/>
		public override async Task OnLeaseFinishedAsync(IAgent agent, LeaseId leaseId, ExecuteJobTask task, LeaseOutcome outcome, ReadOnlyMemory<byte> output, ILogger logger, CancellationToken cancellationToken)
		{
			await base.OnLeaseFinishedAsync(agent, leaseId, task, outcome, output, logger, cancellationToken);

			if (outcome != LeaseOutcome.Success)
			{
				AgentId agentId = agent.Id;
				JobId jobId = JobId.Parse(task.JobId);
				JobStepBatchId batchId = JobStepBatchId.Parse(task.BatchId);

				// Update the batch
				for (; ; )
				{
					IJob? job = await _jobs.GetAsync(jobId, cancellationToken);
					if (job == null)
					{
						break;
					}

					int batchIdx = job.Batches.FindIndex(x => x.Id == batchId);
					if (batchIdx == -1)
					{
						break;
					}

					IJobStepBatch batch = job.Batches[batchIdx];
					if (batch.AgentId != agentId)
					{
						break;
					}

					int runningStepIdx = batch.Steps.FindIndex(x => x.State == JobStepState.Running);

					JobStepBatchError error;
					if (outcome == LeaseOutcome.Cancelled)
					{
						error = JobStepBatchError.Cancelled;
					}
					else
					{
						error = JobStepBatchError.ExecutionError;
					}

					IGraph graph = await _graphs.GetAsync(job.GraphHash, cancellationToken);
					job = await job.TryFailBatchAsync(batchIdx, error, cancellationToken);

					if (job != null)
					{
						IJobStepBatch? newBatch;
						if (job.TryGetBatch(batch.Id, out newBatch))
						{
							batch = newBatch;
						}
						else
						{
							logger.LogInformation("New job is missing failed batch {JobId}:{BatchId}", job.Id, batch.Id);
						}

						if (batch.Error != JobStepBatchError.None)
						{
							logger.LogInformation("Failed lease {LeaseId}, job {JobId}, batch {BatchId} with error {Error}", leaseId, job.Id, batch.Id, batch.Error);
						}
						if (runningStepIdx != -1)
						{
							await _jobStepRefs.UpdateAsync(job, batch, batch.Steps[runningStepIdx], graph, logger);
							await _bisectTasks.UpdateAsync(job, batch, batch.Steps[runningStepIdx], graph, logger, cancellationToken);
						}
						break;
					}
				}
			}
		}

		/// <summary>
		/// 
		/// </summary>
		/// <param name="agent"></param>
		/// <param name="jobId"></param>
		/// <param name="batchId"></param>
		/// <param name="cancellationToken">Cancellation token for the operation</param>
		/// <returns></returns>
		async Task CancelLeaseAsync(IAgent agent, JobId jobId, JobStepBatchId batchId, CancellationToken cancellationToken)
		{
			_logger.LogInformation("Cancelling lease for job {JobId}, batch {BatchId}", jobId, batchId);

			// Update the batch
			for (; ; )
			{
				IJob? job = await _jobs.GetAsync(jobId, cancellationToken);
				if (job == null)
				{
					break;
				}

				int batchIdx = job.Batches.FindIndex(x => x.Id == batchId);
				if (batchIdx == -1)
				{
					break;
				}

				IJobStepBatch batch = job.Batches[batchIdx];
				if (batch.AgentId != agent.Id)
				{
					break;
				}

				IJob? newJob = await job.TryCancelLeaseAsync(batchIdx, cancellationToken);
				if (newJob != null)
				{
					break;
				}
			}
		}

		/// <summary>
		/// Inserts an item into the queue
		/// </summary>
		/// <param name="job"></param>
		/// <param name="batchIdx"></param>
		/// <param name="poolId">The pool to use</param>
		/// <param name="workspace">The workspace for this item to run in</param>
		/// <param name="useAutoSdk"></param>
		/// <param name="pendingDebugLogs">List of deferred log actions to drain outside the lock</param>
		/// <returns></returns>
		void InsertQueueItem(IJob job, int batchIdx, PoolId poolId, AgentWorkspaceInfo workspace, bool useAutoSdk, ref List<Action>? pendingDebugLogs)
		{
			QueueItem newItem = new QueueItem(job, batchIdx, poolId, workspace, useAutoSdk)
			{
				_enqueuedAt = _clock.UtcNow,
				_enqueueActivityId = Activity.Current?.Id,
			};
			_batchIdToQueueItem[newItem.Id] = newItem;
			_queue.Add(newItem);

			// Compute waiter counts under the lock (callers hold _lockObject) but defer the LogDebug
			// emission so the structured-log work doesn't run inside the hot lock. Caller drains.
			if (_logger.IsEnabled(LogLevel.Debug))
			{
				int numWaiters = _waiters.Count;
				int numMatchingWaiters = 0;
				foreach (QueueWaiter waiter in _waiters)
				{
					if (waiter.Agent.IsInPool(poolId))
					{
						numMatchingWaiters++;
					}
				}
				JobId jobId = job.Id;
				JobStepBatchId batchId = job.Batches[batchIdx].Id;
				string workspaceId = workspace.Identifier;
				pendingDebugLogs ??= new List<Action>();
				pendingDebugLogs.Add(() => _logger.LogDebug("Enqueued job {JobId}:{BatchId} (pool={Pool} workspace={Workspace} autoSdk={AutoSdk} numWaiters={NumWaiters} numMatchingWaiters={NumMatchingWaiters})", jobId, batchId, poolId, workspaceId, useAutoSdk, numWaiters, numMatchingWaiters));
			}

			AssignQueueItemToAnyWaiter(newItem, caller: AssignCallers.InsertQueueItem);
		}

		/// <summary>
		/// Removes an item from the queue
		/// </summary>
		/// <param name="item">Item to remove</param>
		/// <param name="pendingDebugLogs">Buffer to append deferred Debug logs to; caller drains after releasing _lockObject</param>
		void RemoveQueueItem(QueueItem item, ref List<Action>? pendingDebugLogs)
		{
			if (_logger.IsEnabled(LogLevel.Debug))
			{
				int numWaiters = _waiters.Count;
				int numMatchingWaiters = 0;
				foreach (QueueWaiter waiter in _waiters)
				{
					if (waiter.Agent.IsInPool(item._poolId))
					{
						numMatchingWaiters++;
					}
				}
				JobId jobId = item._job.Id;
				JobStepBatchId batchId = item.Batch.Id;
				PoolId poolId = item._poolId;
				pendingDebugLogs ??= new List<Action>();
				pendingDebugLogs.Add(() => _logger.LogDebug("Dequeued job {JobId}:{BatchId} (pool={Pool} numWaiters={NumWaiters} numMatchingWaiters={NumMatchingWaiters})", jobId, batchId, poolId, numWaiters, numMatchingWaiters));
			}

			_queue.Remove(item);
			_batchIdToQueueItem.Remove(item.Id);

			item._removed = true;
		}
	}
}
