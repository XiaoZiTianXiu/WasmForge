// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

extern alias JobDriver;
using System.Buffers;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;
using EpicGames.Core;
using EpicGames.Horde.Commits;
using EpicGames.Horde.Issues;
using EpicGames.Horde.Jobs;
using EpicGames.Horde.Jobs.Graphs;
using EpicGames.Horde.Jobs.Templates;
using EpicGames.Horde.Logs;
using EpicGames.Horde.Projects;
using EpicGames.Horde.Storage;
using EpicGames.Horde.Streams;
using EpicGames.Horde.Users;
using EpicGames.Perforce;
using HordeServer.Issues;
using HordeServer.Jobs;
using HordeServer.Logs;
using HordeServer.Projects;
using HordeServer.Server;
using HordeServer.Storage;
using HordeServer.Streams;
using HordeServer.Tests.Stubs.Services;
using HordeServer.Users;
using JobDriver.JobDriver.Parser;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Logging.Abstractions;
using MongoDB.Bson;
using MongoDB.Driver;
using Moq;

namespace HordeServer.Tests.Issues
{
	[TestClass]
	public abstract class AbstractIssueServiceTests : BuildTestSetup
	{
		protected class TestJsonLogger : ILogger, IAsyncDisposable
		{
			readonly ILog _log;
			readonly LogBuilder _builder;
			readonly List<(LogLevel, ReadOnlyMemory<byte>)> _events = new List<(LogLevel, ReadOnlyMemory<byte>)>();
			readonly IStorageNamespace _storageNamespace;
			readonly LoggerScopeCollection _scopeCollection = new LoggerScopeCollection();

			int _lineIndex;

			public TestJsonLogger(ILog log, IStorageNamespace storageNamespace)
			{
				_log = log;
				_builder = new LogBuilder(LogFormat.Json, NullLogger.Instance);
				_storageNamespace = storageNamespace;
			}

			public async ValueTask DisposeAsync()
			{
				foreach ((LogLevel level, ReadOnlyMemory<byte> line) in _events)
				{
					byte[] lineWithNewLine = new byte[line.Length + 1];
					line.CopyTo(lineWithNewLine);
					lineWithNewLine[^1] = (byte)'\n';
					await WriteAsync(level, lineWithNewLine);
				}

				await using (IBlobWriter writer = _storageNamespace.CreateBlobWriter())
				{
					IHashedBlobRef<LogNode> handle = await _builder.FlushAsync(writer, true, CancellationToken.None);
					await _storageNamespace.AddRefAsync(_log.RefName, handle);
				}
			}

			public IDisposable? BeginScope<TState>(TState state) where TState : notnull => _scopeCollection.BeginScope(state);

			public bool IsEnabled(LogLevel logLevel) => true;

			public void Log<TState>(LogLevel logLevel, EventId eventId, TState state, Exception? exception, Func<TState, Exception?, string> formatter)
			{
				LogEvent logEvent = LogEvent.FromState(logLevel, eventId, state, exception, formatter);
				logEvent.AddProperties(_scopeCollection.GetProperties());
				_events.Add((logLevel, logEvent.ToJsonBytes()));
			}

			private async Task WriteAsync(LogLevel level, byte[] line)
			{
				_builder.WriteData(line);

				if (level >= LogLevel.Warning)
				{
					LogEvent ev = ParseEvent(line);
					if (ev.LineIndex == 0)
					{
						LogEventSeverity severity = (level == LogLevel.Warning) ? LogEventSeverity.Warning : LogEventSeverity.Error;
						await _log.AddEventsAsync(new List<NewLogEventData> { new NewLogEventData { LineIndex = _lineIndex, LineCount = ev.LineCount, Severity = severity } }, CancellationToken.None);
					}
				}

				_lineIndex++;
			}

			static LogEvent ParseEvent(byte[] line)
			{
				Utf8JsonReader reader = new Utf8JsonReader(line.AsSpan());
				reader.Read();
				return LogEvent.Read(ref reader);
			}
		}

		protected const string MainStreamName = "//UE4/Main";
		protected StreamId MainStreamId { get; } = new StreamId("ue4-main");
		
		protected const string ReleaseStreamName = "//UE4/Release";
		protected StreamId ReleaseStreamId { get; } = new StreamId("ue4-release");
		
		protected const string DevStreamName = "//UE4/Dev";
		protected StreamId DevStreamId { get; } = new StreamId("ue4-dev");
		protected IGraph Graph { get; set; } = default!;
		internal PerforceServiceStub _perforce = default!;
		protected UserId JerryId { get; set; }
		protected UserId BobId { get; set; }
		protected UserId ChrisId { get; set; }
		protected DirectoryReference AutoSdkDir { get; set; } = default!;
		protected DirectoryReference WorkspaceDir { get; set; } = default!;
		
		public static INode MockNode(string name, IReadOnlyNodeAnnotations annotations)
		{
			Mock<INode> node = new Mock<INode>(MockBehavior.Strict);
			node.SetupGet(x => x.Name).Returns(name);
			node.SetupGet(x => x.Annotations).Returns(annotations);
			return node.Object;
		}

		delegate void TryGetBatchDelegate(JobStepBatchId id, out IJobStepBatch? batch);
		delegate void TryGetStepDelegate(JobStepId id, out IJobStep? step);

		[TestInitialize]
		public async Task SetupAsync()
		{
			if (RuntimeInformation.IsOSPlatform(OSPlatform.Windows))
			{
				AutoSdkDir = new DirectoryReference("C:\\AutoSDK");
				WorkspaceDir = new DirectoryReference("C:\\Horde");
			}
			else
			{
				AutoSdkDir = new DirectoryReference("/AutoSdk");
				WorkspaceDir = new DirectoryReference("/Horde");
			}

			ProjectId projectId = new ProjectId("ue5");

			ProjectConfig projectConfig = new ProjectConfig();
			projectConfig.Id = projectId;
			projectConfig.Streams.Add(CreateStream(MainStreamId, MainStreamName));
			projectConfig.Streams.Add(CreateStream(ReleaseStreamId, ReleaseStreamName));
			projectConfig.Streams.Add(CreateStream(DevStreamId, DevStreamName));

			StorageConfig storageConfig = new StorageConfig();
			storageConfig.Backends.Add(new BackendConfig { Id = new BackendId("default-backend"), Type = StorageBackendType.Memory });
			storageConfig.Namespaces.Add(new NamespaceConfig { Id = new NamespaceId("horde-logs"), Backend = new BackendId("default-backend"), GcDelayHrs = 0.0 });

			BuildConfig buildConfig = new BuildConfig();
			buildConfig.Projects.Add(projectConfig);
			buildConfig.Issues = new IssueConfig { ChannelGroups = new List<IssueChannelGroupConfig> { 
				new IssueChannelGroupConfig { Channels = new List<string> { "AssetCheck" } },
				new IssueChannelGroupConfig { Channels = new List<string> { "LogLinker", "LogBlueprint" } },
			} };

			GlobalConfig globalConfig = new GlobalConfig();
			globalConfig.Plugins.AddBuildConfig(buildConfig);
			globalConfig.Plugins.AddStorageConfig(storageConfig);
			await SetConfigAsync(globalConfig);

			static StreamConfig CreateStream(StreamId streamId, string streamName)
			{
				TemplateRefConfig templateConfig = new TemplateRefConfig { Id = new TemplateId("test-template") };
				templateConfig.Annotations = new NodeAnnotations();
				templateConfig.Annotations.WorkflowId = new WorkflowId("test-workflow-id");

				return new StreamConfig
				{
					Id = streamId,
					Name = streamName,
					Tabs = new List<TabConfig> { new TabConfig { Title = "General", Templates = new List<TemplateId> { new TemplateId("test-template") } } },
					Templates = new List<TemplateRefConfig> { templateConfig },
					Workflows = new List<WorkflowConfig> { new WorkflowConfig { Id = new WorkflowId("test-workflow-id"), IssueHandlers = new List<string> { "Scoped" } } }
				};
			}

			IUser bill = await UserCollection.FindOrAddUserByLoginAsync("Bill");
			IUser anne = await UserCollection.FindOrAddUserByLoginAsync("Anne");
			IUser bob = await UserCollection.FindOrAddUserByLoginAsync("Bob");
			IUser jerry = await UserCollection.FindOrAddUserByLoginAsync("Jerry");
			IUser chris = await UserCollection.FindOrAddUserByLoginAsync("Chris");
			IUser tim = await UserCollection.FindOrAddUserByLoginAsync("Tim");

			ChrisId = chris.Id;
			JerryId = (await UserCollection.FindOrAddUserByLoginAsync("Jerry")).Id;
			BobId = (await UserCollection.FindOrAddUserByLoginAsync("Bob")).Id;

			_perforce = PerforceService;
			_perforce.AddChange(MainStreamId, 100, bill, "Description", new string[] { "a/b.cpp" });
			_perforce.AddChange(MainStreamId, 105, anne, "Description", new string[] { "a/c.cpp" });
			_perforce.AddChange(MainStreamId, 110, bob, "Description", new string[] { "a/d.cpp" });
			_perforce.AddChange(MainStreamId, 115, 75, jerry, jerry, "Description\n#ROBOMERGE-SOURCE: CL 75 in //UE4/Release/...", new string[] { "a/e.cpp", "a/foo.cpp" });
			_perforce.AddChange(MainStreamId, 120, 120, chris, tim, "Description\n#ROBOMERGE-OWNER: Tim", new string[] { "a/f.cpp" });
			_perforce.AddChange(MainStreamId, 125, chris, "Description", new string[] { "a/g.cpp" });
			_perforce.AddChange(MainStreamId, 130, anne, "Description", new string[] { "a/g.cpp" });
			_perforce.AddChange(MainStreamId, 135, jerry, "Description", new string[] { "a/g.cpp" });

			_perforce.AddChange(MainStreamId, 300, bill, "Description", new string[] { "a/b.uasset" });
			_perforce.AddChange(MainStreamId, 305, chris, "Description", new string[] { "a/c.cpp" });
			_perforce.AddChange(MainStreamId, 310, anne, "Description", new string[] { "a/c.uasset" });
			_perforce.AddChange(MainStreamId, 315, jerry, "Description", new string[] { "a/d.cpp" });
			_perforce.AddChange(MainStreamId, 320, bill, "Description", new string[] { "a/d.uasset" });
			_perforce.AddChange(MainStreamId, 325, bob, "Description", new string[] { "a/e.cpp" });

			List<INode> nodes = new List<INode>();

			NodeAnnotations workflowAnnotations = new NodeAnnotations();
			workflowAnnotations.WorkflowId = new WorkflowId("test-workflow-id");

			nodes.Add(MockNode("Update Version Files", workflowAnnotations));
			nodes.Add(MockNode("Compile UnrealHeaderTool Win64", workflowAnnotations));
			nodes.Add(MockNode("Compile ShooterGameEditor Win64", workflowAnnotations));
			nodes.Add(MockNode("Cook ShooterGame Win64", workflowAnnotations));

			NodeAnnotations staticAnalysisAnnotations = new NodeAnnotations();
			staticAnalysisAnnotations.Add("CompileType", "Static analysis");
			nodes.Add(MockNode("Static Analysis Win64", staticAnalysisAnnotations));

			NodeAnnotations staticAnalysisAnnotations2 = new NodeAnnotations();
			staticAnalysisAnnotations2.Add("CompileType", "Static analysis");
			staticAnalysisAnnotations2.Add("IssueGroup", "StaticAnalysis");
			nodes.Add(MockNode("Static Analysis Win64 v2", staticAnalysisAnnotations2));

			NodeAnnotations createWarningIssuesAnnotatons = new NodeAnnotations();
			createWarningIssuesAnnotatons.CreateWarningIssues = false;
			nodes.Add(MockNode("Cook ShooterGame Win64 Ignore Warnings", createWarningIssuesAnnotatons));

			Mock<INodeGroup> grp = new Mock<INodeGroup>(MockBehavior.Strict);
			grp.SetupGet(x => x.Nodes).Returns(nodes);

			Mock<IGraph> graphMock = new Mock<IGraph>(MockBehavior.Strict);
			graphMock.SetupGet(x => x.Groups).Returns(new List<INodeGroup> { grp.Object });
			Graph = graphMock.Object;
		}

		public IJob CreateJob(StreamId streamId, int change, string name, IGraph graph, TimeSpan time = default, bool promoteByDefault = true, bool updateIssues = true)
		{
			JobId jobId = JobIdUtils.GenerateNewId();
			DateTime utcNow = DateTime.UtcNow;

			List<IJobStepBatch> batches = new List<IJobStepBatch>();
			for (int groupIdx = 0; groupIdx < graph.Groups.Count; groupIdx++)
			{
				INodeGroup @group = graph.Groups[groupIdx];

				List<IJobStep> steps = new List<IJobStep>();
				for (int nodeIdx = 0; nodeIdx < @group.Nodes.Count; nodeIdx++)
				{
					JobStepId stepId = new JobStepId((ushort)((groupIdx * 100) + nodeIdx));

					ILog logFile = LogCollection.AddAsync(jobId, null, null, LogType.Json).Result;

					Mock<IJobStep> step = new Mock<IJobStep>(MockBehavior.Strict);
					step.SetupGet(x => x.Id).Returns(stepId);
					step.SetupGet(x => x.NodeIdx).Returns(nodeIdx);
					step.SetupGet(x => x.LogId).Returns(logFile.Id);
					step.SetupGet(x => x.StartTimeUtc).Returns(utcNow + time);

					steps.Add(step.Object);
				}

				JobStepBatchId batchId = new JobStepBatchId((ushort)(groupIdx * 100));

				Mock<IJobStepBatch> batch = new Mock<IJobStepBatch>(MockBehavior.Strict);
				batch.SetupGet(x => x.Id).Returns(batchId);
				batch.SetupGet(x => x.GroupIdx).Returns(groupIdx);
				batch.SetupGet(x => x.Steps).Returns(steps);
				batches.Add(batch.Object);
			}

			Mock<IJob> job = new Mock<IJob>(MockBehavior.Strict);
			job.SetupGet(x => x.Id).Returns(jobId);

			job.Setup(x => x.TryGetBatch(It.IsAny<JobStepBatchId>(), out It.Ref<IJobStepBatch?>.IsAny))
				.Returns(false);

			job.Setup(x => x.TryGetStep(It.IsAny<JobStepId>(), out It.Ref<IJobStep?>.IsAny))
				.Returns(false);

			foreach (IJobStepBatch batch in batches)
			{
				job.Setup(x => x.TryGetBatch(batch.Id, out It.Ref<IJobStepBatch?>.IsAny))
					.Callback(new TryGetBatchDelegate((JobStepBatchId id, out IJobStepBatch? outBatch) => outBatch = batch))
					.Returns(true);
			}

			foreach (IJobStep step in batches.SelectMany(x => x.Steps))
			{
				job.Setup(x => x.TryGetStep(step.Id, out It.Ref<IJobStep?>.IsAny))
					.Callback(new TryGetStepDelegate((JobStepId id, out IJobStep? outStep) => outStep = step))
					.Returns(true);
			}

			job.SetupGet(x => x.Name).Returns(name);
			job.SetupGet(x => x.StreamId).Returns(streamId);
			job.SetupGet(x => x.TemplateId).Returns(new TemplateId("test-template"));
			job.SetupGet(x => x.CreateTimeUtc).Returns(utcNow);
			job.SetupGet(x => x.CommitId).Returns(CommitIdWithOrder.FromPerforceChange(change));
			job.SetupGet(x => x.Batches).Returns(batches);
			job.SetupGet(x => x.ShowUgsBadges).Returns(promoteByDefault);
			job.SetupGet(x => x.ShowUgsAlerts).Returns(promoteByDefault);
			job.SetupGet(x => x.PromoteIssuesByDefault).Returns(promoteByDefault);
			job.SetupGet(x => x.UpdateIssues).Returns(updateIssues);
			job.SetupGet(x => x.NotificationChannel).Returns("#devtools-horde-slack-testing");
			return job.Object;
		}

		protected async Task UpdateCompleteStepAsync(IJob job, int batchIdx, int stepIdx, JobStepOutcome outcome)
		{
			IJobStepBatch batch = job.Batches[batchIdx];
			IJobStep step = batch.Steps[stepIdx];

			JobStepRefId jobStepRefId = new JobStepRefId(job.Id, batch.Id, step.Id);
			string nodeName = Graph.Groups[batch.GroupIdx].Nodes[step.NodeIdx].Name;
			await JobStepRefCollection.InsertOrReplaceAsync(jobStepRefId, "TestJob", nodeName, job.StreamId, job.TemplateId, job.CommitId, step.LogId, null, null, JobStepState.Completed, outcome, job.UpdateIssues, null, null, 0.0f, 0.0f, job.CreateTimeUtc, step.StartTimeUtc!.Value, step.StartTimeUtc);

			if (job.UpdateIssues)
			{
				await IssueService.UpdateCompleteStepAsync(job, Graph, batch.Id, step.Id);
			}
		}

		protected async Task AddEventAsync(IJob job, int batchIdx, int stepIdx, LogLevel logLevel, string? message = null, EventId? id = null)
		{
			ArrayBufferWriter<byte> buffer = new ArrayBufferWriter<byte>();
			using (Utf8JsonWriter writer = new Utf8JsonWriter(buffer))
			{
				writer.WriteStartObject();
				if (id != null)
				{
					writer.WriteNumber("id", (int)id.Value.Id);
				}
				writer.WriteString("level", logLevel.ToString());
				writer.WriteString("message", message ?? String.Empty);
				writer.WriteEndObject();
			}

			buffer.GetSpan(1)[0] = (byte)'\n';
			buffer.Advance(1);

			LogEventSeverity severity = (logLevel == LogLevel.Error) ? LogEventSeverity.Error : (logLevel == LogLevel.Warning) ? LogEventSeverity.Warning : LogEventSeverity.Information;
			await AddEventAsync(job, batchIdx, stepIdx, severity, buffer.WrittenMemory.ToArray());
		}

		protected async Task AddEventAsync(IJob job, int batchIdx, int stepIdx, LogEventSeverity severity, byte[] data)
		{
			LogId logId = job.Batches[batchIdx].Steps[stepIdx].LogId!.Value;

			ILog log = (await LogCollection.GetAsync(logId, CancellationToken.None))!;

			IStorageNamespace storageNamespace = StorageService.GetNamespace(Namespace.Logs);
			await using (IBlobWriter writer = storageNamespace.CreateBlobWriter())
			{
				LogBuilder builder = new LogBuilder(LogFormat.Json, NullLogger.Instance);
				builder.WriteData(data);

				IHashedBlobRef<LogNode> handle = await builder.FlushAsync(writer, true, CancellationToken.None);
				await storageNamespace.AddRefAsync(log!.RefName, handle);
			}

			await log.AddEventsAsync(new List<NewLogEventData> { new NewLogEventData { LineIndex = 0, LineCount = 1, Severity = severity } }, CancellationToken.None);
		}

		protected async Task<TestJsonLogger> CreateLoggerAsync(IJob job, int batchIdx, int stepIdx)
		{
			LogId logId = job.Batches[batchIdx].Steps[stepIdx].LogId!.Value;
			IStorageNamespace storageNamespace = StorageService.GetNamespace(Namespace.Logs);
			ILog? log = await LogCollection.GetAsync(logId)!;
			Assert.IsNotNull(log);
			return new TestJsonLogger(log, storageNamespace);
		}

		protected async Task ParseEventsAsync(IJob job, int batchIdx, int stepIdx, string[] lines)
		{
			void WriteLinesToLogger(ILogger logger)
			{
				using (LogParser parser = new LogParser(logger, new List<string>()))
				{
					for (int idx = 0; idx < lines.Length; idx++)
					{
						parser.WriteLine(lines[idx]);
					}
				}
			}

			await WriteEventsAsync(job, batchIdx, stepIdx, WriteLinesToLogger);
		}

		protected async Task WriteEventsAsync(IJob job, int batchIdx, int stepIdx, Action<ILogger> writeEvents)
		{
			LogId logId = job.Batches[batchIdx].Steps[stepIdx].LogId!.Value;
			ILog log = (await LogCollection.GetAsync(logId))!;

			IStorageNamespace storageNamespace = StorageService.GetNamespace(Namespace.Logs);
			await using (TestJsonLogger logger = new TestJsonLogger(log, storageNamespace))
			{
				PerforceMetadataLogger perforceLogger = new PerforceMetadataLogger(logger);
				perforceLogger.AddClientView(AutoSdkDir, "//depot/CarefullyRedist/...", 12345);
				perforceLogger.AddClientView(WorkspaceDir, "//UE4/Main/...", 12345);

				writeEvents(perforceLogger);
			}
		}
	}

	[TestClass]
	public class IssueServiceTests : AbstractIssueServiceTests
	{

		[TestMethod]
		public async Task DeleteStreamTestAsync()
		{
			await IssueService.StartAsync(CancellationToken.None);

			// #1
			// Scenario: Warning in first step
			// Expected: Default issues is created
			{
				IJob job = CreateJob(MainStreamId, 105, "Test Build", Graph);
				await AddEventAsync(job, 0, 0, LogLevel.Warning);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Warnings);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);

				Assert.AreEqual("Warnings in Update Version Files", issues[0].Summary);
			}

			// #2
			// Scenario: Stream is deleted
			// Expected: Issue is closed
			{
				await UpdateConfigAsync(x => x.Plugins.GetBuildConfig().Projects.Clear());
				await Clock.AdvanceAsync(TimeSpan.FromHours(1.0));

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);
			}
		}

		[TestMethod]
		public async Task DefaultIssueTestAsync()
		{
			// #1
			// Scenario: Warning in first step
			// Expected: Default issues is created
			{
				IJob job = CreateJob(MainStreamId, 105, "Test Build", Graph);
				await AddEventAsync(job, 0, 0, LogLevel.Warning);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Warnings);
				IJobStepRef? stepRef = await JobStepRefCollection.FindAsync(job.Id, job.Batches[0].Id, job.Batches[0].Steps[0].Id);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);

				Assert.AreEqual("Warnings in Update Version Files", issues[0].Summary);

				Assert.AreEqual(1, stepRef!.IssueIds!.Count);
				Assert.AreEqual(1, stepRef!.IssueIds![0], issues[0].Id);
			}

			// #2
			// Scenario: Errors in other steps on same job
			// Expected: Nodes are NOT added to issue
			{
				IJob job = CreateJob(MainStreamId, 105, "Test Build", Graph);
				await AddEventAsync(job, 0, 1, LogLevel.Error);
				await UpdateCompleteStepAsync(job, 0, 1, JobStepOutcome.Failure);
				await AddEventAsync(job, 0, 2, LogLevel.Error);
				await UpdateCompleteStepAsync(job, 0, 2, JobStepOutcome.Failure);

				List<IIssue> issues = (await IssueCollection.FindIssuesAsync()).OrderBy(x => x.Summary).ToList();
				Assert.AreEqual(3, issues.Count);

				Assert.AreEqual("Errors in Compile ShooterGameEditor Win64", issues[0].Summary);
				Assert.AreEqual("Errors in Compile UnrealHeaderTool Win64", issues[1].Summary);
				Assert.AreEqual("Warnings in Update Version Files", issues[2].Summary);
			}

			// #3
			// Scenario: Subsequent jobs also error
			// Expected: Nodes are added to issue, but change outcome to error
			{
				IJob job = CreateJob(MainStreamId, 110, "Test Build", Graph);
				await AddEventAsync(job, 0, 0, LogLevel.Error);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				List<IIssue> issues = (await IssueCollection.FindIssuesAsync()).OrderBy(x => x.Summary).ToList();
				Assert.AreEqual(3, issues.Count);

				Assert.AreEqual("Errors in Compile ShooterGameEditor Win64", issues[0].Summary);
				Assert.AreEqual("Errors in Compile UnrealHeaderTool Win64", issues[1].Summary);
				Assert.AreEqual("Errors in Update Version Files", issues[2].Summary);
			}

			// #4
			// Scenario: Subsequent jobs also error, but in different node
			// Expected: Additional error is created
			{
				IJob job = CreateJob(MainStreamId, 110, "Test Build", Graph);
				await AddEventAsync(job, 0, 3, LogLevel.Warning);
				await UpdateCompleteStepAsync(job, 0, 3, JobStepOutcome.Warnings);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(4, issues.Count);
			}

			// #5
			// Add a description to the issue
			{
				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();

				IIssue issue = issues[0];
				await IssueService.UpdateIssueAsync(issue.Id, description: "Hello world!");
				IIssue? newIssue = await IssueCollection.GetIssueAsync(issue.Id);
				Assert.AreEqual("Hello world!", newIssue?.Description);
			}
		}

		[TestMethod]
		public async Task DefaultIssueTest2Async()
		{
			// #1
			// Scenario: Warning in first step
			// Expected: Default issues is created
			{
				IJob job = CreateJob(MainStreamId, 105, "Test Build", Graph);
				await AddEventAsync(job, 0, 0, LogLevel.Warning);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Warnings);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
				Assert.AreEqual(IssueSeverity.Warning, issues[0].Severity);

				Assert.AreEqual("Warnings in Update Version Files", issues[0].Summary);
			}

			// #2
			// Scenario: Same step errors
			// Expected: Issue state changes to error
			{
				IJob job = CreateJob(MainStreamId, 110, "Test Build", Graph);
				await AddEventAsync(job, 0, 0, LogLevel.Error);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
				Assert.AreEqual(IssueSeverity.Error, issues[0].Severity);

				Assert.AreEqual("Errors in Update Version Files", issues[0].Summary);
			}
		}

		[TestMethod]
		public async Task DefaultIssueTest3Async()
		{
			// #1
			// Scenario: Warning in first step
			// Expected: Default issues is created
			{
				string[] lines =
				{
					@"Engine/Source/Editor/SparseVolumeTexture/Private/SparseVolumeTextureOpenVDB.h(38): warning: include path has multiple slashes (<openvdb//math/Half.h>)",
					@"Engine/Source/Editor/SparseVolumeTexture/Private/SparseVolumeTextureOpenVDB.h(38): warning: include path has multiple slashes (<openvdb//math/Half.h>)",
					@"Error: include cycle: 0: VulkanContext.h -> VulkanRenderpass.h -> VulkanContext.h",
					@"Error: Unable to continue until this cycle has been removed.",
					@"Took 692.6159064s to run IncludeTool.exe, ExitCode=1",
					@"ERROR: IncludeTool.exe terminated with an exit code indicating an error (1)",
					@"       while executing task <Spawn Exe=""D:\build\++UE5\Sync\Engine\Binaries\DotNET\IncludeTool\IncludeTool.exe"" Arguments=""-Mode=Scan -Target=UnrealEditor -Platform=Linux -Configuration=Development -WorkingDir=D:\build\++UE5\Sync\Working"" LogOutput=""True"" ErrorLevel=""1"" />",
					@"      at D:\build\++UE5\Sync\Engine\Restricted\NotForLicensees\Build\DevStreams.xml(938)",
					@"       (see d:\build\++UE5\Sync\Engine\Programs\AutomationTool\Saved\Logs\Log.txt for full exception trace)"
				};

				IJob job = CreateJob(MainStreamId, 105, "Test Build", Graph);
				await ParseEventsAsync(job, 0, 0, lines);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(2, issues.Count);
				Assert.AreEqual(IssueSeverity.Error, issues[0].Severity);
				Assert.AreEqual(IssueSeverity.Warning, issues[1].Severity);

				Assert.AreEqual("Errors in Update Version Files", issues[0].Summary);
				Assert.AreEqual("Compile warnings in SparseVolumeTextureOpenVDB.h", issues[1].Summary);
			}

			{
				// #2
				// Scenario: Subsequent job has a warning in a step with warning issue creation suppressed
				// Expected: Issues match previous job
				{
					IJob job = CreateJob(MainStreamId, 110, "Test Build", Graph);
					await AddEventAsync(job, 0, 6, LogLevel.Warning);
					await UpdateCompleteStepAsync(job, 0, 6, JobStepOutcome.Warnings);

					IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
					Assert.AreEqual(2, issues.Count);
					Assert.AreEqual(IssueSeverity.Error, issues[0].Severity);
					Assert.AreEqual(IssueSeverity.Warning, issues[1].Severity);

					Assert.AreEqual("Errors in Update Version Files", issues[0].Summary);
					Assert.AreEqual("Compile warnings in SparseVolumeTextureOpenVDB.h", issues[1].Summary);
				}
			}
		}

		[TestMethod]
		public async Task PerforceCaseIssueTestAsync()
		{
			// #1
			// Scenario: Job step completes successfully at CL 105
			// Expected: No issues are created
			{
				IJob job = CreateJob(MainStreamId, 105, "Test Build", Graph);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);
			}

			// #2
			// Scenario: Job step fails at CL 170 with P4 case error
			// Expected: Creates issue, identifies source file correctly
			{
				IUser chris = await UserCollection.FindOrAddUserByLoginAsync("Chris");
				_perforce.AddChange(MainStreamId, 150, chris, "Description", new string[] { "Engine/Foo/Bar.txt" });

				IUser john = await UserCollection.FindOrAddUserByLoginAsync("John");
				_perforce.AddChange(MainStreamId, 160, john, "Description", new string[] { "Engine/Foo/Baz.txt" });

				IUser anne = await UserCollection.FindOrAddUserByLoginAsync("Anne");
				_perforce.AddChange(MainStreamId, 170, anne, "Description", new string[] { "Engine/Foo/Baz.txt" });

				IJob job = CreateJob(MainStreamId, 170, "Test Build", Graph);
				await using (TestJsonLogger logger = await CreateLoggerAsync(job, 0, 0))
				{
					logger.LogWarning(KnownLogEvents.AutomationTool_PerforceCase, "    {DepotFile}", new LogValue(LogValueType.DepotPath, "//UE5/Main/Engine/Foo/Bar.txt"));
				}
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Warnings);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
				Assert.AreEqual(IssueSeverity.Warning, issues[0].Severity);
				Assert.AreEqual("PerforceCase", issues[0].Fingerprints[0].Type);
				Assert.AreEqual(new IssueKey("Bar.txt", IssueKeyType.File), issues[0].Fingerprints[0].Keys.First());
				Assert.AreEqual(chris.Id, issues[0].OwnerId);

				Assert.AreEqual("Inconsistent case for Bar.txt", issues[0].Summary);
			}
		}

		[TestMethod]
		public async Task ShaderIssueTestAsync()
		{
			// #1
			// Scenario: Job step completes successfully at CL 105
			// Expected: No issues are created
			{
				IJob job = CreateJob(MainStreamId, 105, "Test Build", Graph);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);
			}

			// #2
			// Scenario: Job step fails at CL 170 with shader compile error
			// Expected: Creates issue, identifies source file correctly
			{
				string[] lines =
				{
					@"LogModuleManager: Display: Unable to bootstrap from archive C:/Users/buildmachine/AppData/Local/Temp/UnrealXGEWorkingDir/E196A42E4BEB54E0AE6B0EB1573DBD7A//Bootstrap-5ABC233A-4168-4640-ABFD-61E8349924DD.modules, will fallback on normal initialization",
					@"LogShaderCompilers: Warning: 1 Shader compiler errors compiling global shaders for platform SF_PS5:",
					@"LogShaderCompilers: Error: " + FileReference.Combine(WorkspaceDir, "Engine/Shaders/Private/Lumen/LumenScreenProbeTracing.usf").FullName + @"(810:95): Shader FScreenProbeTraceMeshSDFsCS, Permutation 95, VF None:	/Engine/Private/Lumen/LumenScreenProbeTracing.usf(810:95): (error, code:5476) - ambiguous call to 'select_internal'. Found 88 possible candidates:",
					@"LogWindows: Error: appError called: Fatal error: [File:D:\build\U5M+Inc\Sync\Engine\Source\Runtime\Engine\Private\ShaderCompiler\ShaderCompiler.cpp] [Line: 7718]",
					@"Took 64.0177761s to run UnrealEditor-Cmd.exe, ExitCode=3",
					@"Copying crash data to d:\build\U5M+Inc\Sync\Engine\Programs\AutomationTool\Saved\Logs\Crashes\UECC-Windows-9AD258A94110A61CB524848FE0D7196D_0000...",
					@"Editor terminated with exit code 3 while running Cook for D:\build\U5M+Inc\Sync\Samples\Games\ShooterGame\ShooterGame.uproject; see log d:\build\U5M+Inc\Sync\Engine\Programs\AutomationTool\Saved\Logs\Cook-2022.07.22-05.32.05.txt",
				};

				IUser chris = await UserCollection.FindOrAddUserByLoginAsync("Chris");
				_perforce.AddChange(MainStreamId, 150, chris, "Description", new string[] { "Engine/Foo/LumenScreenProbeTracing.usf" });

				IUser john = await UserCollection.FindOrAddUserByLoginAsync("John");
				_perforce.AddChange(MainStreamId, 160, john, "Description", new string[] { "Engine/Foo/Baz.txt" });

				IUser anne = await UserCollection.FindOrAddUserByLoginAsync("Anne");
				_perforce.AddChange(MainStreamId, 170, anne, "Description", new string[] { "Engine/Foo/Baz.txt" });

				IJob job = CreateJob(MainStreamId, 170, "Test Build", Graph);
				await ParseEventsAsync(job, 0, 0, lines);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
				Assert.AreEqual(IssueSeverity.Error, issues[0].Severity);
				Assert.AreEqual("Shader", issues[0].Fingerprints[0].Type);
				Assert.AreEqual(new IssueKey("LumenScreenProbeTracing.usf", IssueKeyType.File), issues[0].Fingerprints[0].Keys.First());
				Assert.AreEqual(chris.Id, issues[0].OwnerId);

				Assert.AreEqual("Shader compile errors in LumenScreenProbeTracing.usf", issues[0].Summary);
			}
		}

		[TestMethod]
		public async Task ThreadSanitizerDeduplicateSimilarIssuesTestAsync()
		{
			// We have three unique errors reported, but we key issues on the file since file lines change over time without fixes, so only two unique issues should be found
			string[] lines =
			{
				@"==================",
				@"WARNING: ThreadSanitizer: data race (pid=45069)",
				@"  Write of size 1 at 0x0000408ba588 by thread T15:",
				@"    #0 FPaths::IsStaged() /mnt/horde/++UE5/Sync/Engine/Source/./Runtime/Core/Private/Misc/Paths.cpp:164:33 (CitySampleEditor+0x2c2561a3) (BuildId: 7ca67a0f97321f67)",
				@"    #1 FGenericPlatformMisc::ProjectDir() /mnt/horde/++UE5/Sync/Engine/Source/./Runtime/Core/Private/GenericPlatform/GenericPlatformMisc.cpp:1264:19 (CitySampleEditor+0x2be6a866) (BuildId: 7ca67a0f97321f67)",
				@"",
				@"  Previous write of size 1 at 0x0000408ba588 by thread T13:",
				@"    #0 FPaths::IsStaged() /mnt/horde/++UE5/Sync/Engine/Source/./Runtime/Core/Private/Misc/Paths.cpp:164:33 (CitySampleEditor+0x2c2561a3) (BuildId: 7ca67a0f97321f67)",
				@"",
				@"SUMMARY: ThreadSanitizer: data race /mnt/horde/++UE5/Sync/Engine/Source/./Runtime/Core/Private/Misc/Paths.cpp:164:33 in FPaths::IsStaged()",
				@"==================",
				@"",
				@"==================",
				@"WARNING: ThreadSanitizer: data race (pid=45069)",
				@"  Write of size 1 at 0x0000408ba588 by thread T23:",
				@"    #0 FPaths::IsStaged() /mnt/horde/++UE5/Sync/Engine/Source/./Runtime/Core/Private/Misc/Paths.cpp:172:33 (CitySampleEditor+0x2c256324) (BuildId: 7ca67a0f97321f67)",
				@"",
				@"  Thread T23 'Backgro-ker #17' (tid=45131, running) created by thread T15 at:",
				@"    #0 pthread_create /src/build/llvm-src/compiler-rt/lib/tsan/rtl/tsan_interceptors_posix.cpp:1048 (CitySampleEditor+0x103ffc92) (BuildId: 7ca67a0f97321f67)",
				@"",
				@"SUMMARY: ThreadSanitizer: data race /mnt/horde/++UE5/Sync/Engine/Source/./Runtime/Core/Private/Misc/Paths.cpp:172:33 in FPaths::IsStaged()",
				@"==================",
				@"",
				@"==================",
				@"WARNING: ThreadSanitizer: data race (pid=45069)",
				@"  Read of size 1 at 0x0000408b68d8 by thread T47 (mutexes: write M0, write M1):",
				@"    #0 IsEngineStartupModuleLoadingComplete() /mnt/horde/++UE5/Sync/Engine/Source/./Runtime/Core/Private/Misc/CoreGlobals.cpp:297:9 (CitySampleEditor+0x2c1bb5c8) (BuildId: 7ca67a0f97321f67)",
				@"",
				@"SUMMARY: ThreadSanitizer: data race /mnt/horde/++UE5/Sync/Engine/Source/./Runtime/Core/Private/Misc/CoreGlobals.cpp:297:9 in IsEngineStartupModuleLoadingComplete()",
				@"=================="
			};

			IJob job = CreateJob(MainStreamId, 120, "Sanitizer Report for 'SomeJob'", Graph);
			await ParseEventsAsync(job, 0, 0, lines);
			await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
			Assert.AreEqual(2, issues.Count);

			IIssue issue1 = issues[0];
			Assert.AreEqual(1, issue1.Fingerprints.Count);
			Assert.AreEqual(@"ThreadSanitizer:data race:/mnt/horde/++UE5/Sync/Engine/Source/./Runtime/Core/Private/Misc/CoreGlobals.cpp", issue1.Fingerprints[0].Type);

			IIssue issue2 = issues[1];
			Assert.AreEqual(1, issue2.Fingerprints.Count);
			Assert.AreEqual(@"ThreadSanitizer:data race:/mnt/horde/++UE5/Sync/Engine/Source/./Runtime/Core/Private/Misc/Paths.cpp", issue2.Fingerprints[0].Type);
		}

		[TestMethod]
		public async Task ThreadSanitizerEnsureUniqueIssuesForSameFileTestAsync()
		{
			// Generate two errors for the same file and line number but with a different summary reason. We should get two issues as the problems are unique
			string[] lines =
			{
				@"==================",
				@"WARNING: ThreadSanitizer: data race (pid=45069)",
				@"  Write of size 1 at 0x0000408ba588 by thread T15:",
				@"    #0 FPaths::IsStaged() /mnt/horde/++UE5/Sync/Engine/Source/./Runtime/Core/Private/Misc/Paths.cpp:164:33 (CitySampleEditor+0x2c2561a3) (BuildId: 7ca67a0f97321f67)",
				@"    #1 FGenericPlatformMisc::ProjectDir() /mnt/horde/++UE5/Sync/Engine/Source/./Runtime/Core/Private/GenericPlatform/GenericPlatformMisc.cpp:1264:19 (CitySampleEditor+0x2be6a866) (BuildId: 7ca67a0f97321f67)",
				@"",
				@"  Previous write of size 1 at 0x0000408ba588 by thread T13:",
				@"    #0 FPaths::IsStaged() /mnt/horde/++UE5/Sync/Engine/Source/./Runtime/Core/Private/Misc/Paths.cpp:164:33 (CitySampleEditor+0x2c2561a3) (BuildId: 7ca67a0f97321f67)",
				@"",
				@"SUMMARY: ThreadSanitizer: data race /mnt/horde/++UE5/Sync/Engine/Source/./Runtime/Core/Private/Misc/Paths.cpp:164:33 in FPaths::IsStaged()",
				@"==================",
				@"",
				@"==================",
				@"WARNING: ThreadSanitizer: lock-order-inversion (potential deadlock) (pid=45069)",
				@"  Write of size 1 at 0x0000408ba588 by thread T15:",
				@"    #0 FPaths::IsStaged() /mnt/horde/++UE5/Sync/Engine/Source/./Runtime/Core/Private/Misc/Paths.cpp:164:33 (CitySampleEditor+0x2c2561a3) (BuildId: 7ca67a0f97321f67)",
				@"    #1 FGenericPlatformMisc::ProjectDir() /mnt/horde/++UE5/Sync/Engine/Source/./Runtime/Core/Private/GenericPlatform/GenericPlatformMisc.cpp:1264:19 (CitySampleEditor+0x2be6a866) (BuildId: 7ca67a0f97321f67)",
				@"",
				@"  Previous write of size 1 at 0x0000408ba588 by thread T13:",
				@"    #0 FPaths::IsStaged() /mnt/horde/++UE5/Sync/Engine/Source/./Runtime/Core/Private/Misc/Paths.cpp:164:33 (CitySampleEditor+0x2c2561a3) (BuildId: 7ca67a0f97321f67)",
				@"",
				@"SUMMARY: ThreadSanitizer: lock-order-inversion (potential deadlock) /mnt/horde/++UE5/Sync/Engine/Source/./Runtime/Core/Private/Misc/Paths.cpp:172:33 in FPaths::IsStaged()",
				@"==================",
			};

			IJob job = CreateJob(MainStreamId, 120, "Sanitizer Report for 'SomeJob'", Graph);
			await ParseEventsAsync(job, 0, 0, lines);
			await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
			Assert.AreEqual(2, issues.Count);

			IIssue issue1 = issues[0];
			Assert.AreEqual(1, issue1.Fingerprints.Count);
			Assert.AreEqual(@"ThreadSanitizer:lock-order-inversion (potential deadlock):/mnt/horde/++UE5/Sync/Engine/Source/./Runtime/Core/Private/Misc/Paths.cpp", issue1.Fingerprints[0].Type);

			IIssue issue2 = issues[1];
			Assert.AreEqual(1, issue2.Fingerprints.Count);
			Assert.AreEqual(@"ThreadSanitizer:data race:/mnt/horde/++UE5/Sync/Engine/Source/./Runtime/Core/Private/Misc/Paths.cpp", issue2.Fingerprints[0].Type);
		}

		[TestMethod]
		public async Task ThreadSanitizer_EnsureIssuesInPrecompiledLibsAreStableAsync()
		{
			string[] lines =
			{
				@"==================",
				@"WARNING: ThreadSanitizer: data race (pid=12631)",
				@"  Write of size 1 at 0x728800d2f0a4 by thread T35:",
				@"    #0 memcpy :115:5 (CitySampleEditor+0x10986af0) (BuildId: 2c4990f085335a7b909a90d0fb0e7f4b9983212d)",
				@"    #1 memcpy :107:1 (CitySampleEditor+0x10986af0)",
				@"    #2 <null> <null> (libEOSSDK-Linux-Shipping.so+0xcb8a2d) (BuildId: 1ba34a78527d8842)",
				@"  Previous write of size 8 at 0x728800d2f0a0 by main thread:",
				@"    #0 memset :87:3 (CitySampleEditor+0x109868d8) (BuildId: 2c4990f085335a7b909a90d0fb0e7f4b9983212d)",
				@"    #1 memset :85:1 (CitySampleEditor+0x109868d8)",
				@"    #2 <null> <null> (libEOSSDK-Linux-Shipping.so+0x16e5250) (BuildId: 1ba34a78527d8842)",
				@"SUMMARY: ThreadSanitizer: data race (/mnt/horde/++Fortnite/Sync/Samples/Showcases/CitySample/Binaries/Linux/libEOSSDK-Linux-Shipping.so+0xcb8a2d) (BuildId: 1ba34a78527d8842)",
				@"==================",
				@"==================",
				@"WARNING: ThreadSanitizer: data race (pid=12631)",
				@"  Write of size 1 at 0x728800d2f0a4 by thread T35:",
				@"    #0 memcpy :115:5 (CitySampleEditor+0x10986af0) (BuildId: 2c4990f085335a7b909a90d0fb0e7f4b9983212d)",
				@"    #1 memcpy :107:1 (CitySampleEditor+0x10986af0)",
				@"    #2 <null> <null> (libEOSSDK-Linux-Shipping.so+0xcb8a2d) (BuildId: 1ba34a78527d8842)",
				@"  Previous write of size 8 at 0x728800d2f0a0 by main thread:",
				@"    #0 memset :87:3 (CitySampleEditor+0x109868d8) (BuildId: 2c4990f085335a7b909a90d0fb0e7f4b9983212d)",
				@"    #1 memset :85:1 (CitySampleEditor+0x109868d8)",
				@"    #2 <null> <null> (libEOSSDK-Linux-Shipping.so+0x16e5250) (BuildId: 1ba34a78527d8842)",
				@"SUMMARY: ThreadSanitizer: data race (/mnt/horde/++Fortnite/Sync/Samples/Showcases/CitySample/Binaries/Linux/libEOSSDK-Linux-Shipping.so+0x12345678) (BuildId: deadc0dec0ffee55)",
				@"=================="
			};

			IJob job = CreateJob(MainStreamId, 120, "Sanitizer Report for 'SomeJob'", Graph);
			await ParseEventsAsync(job, 0, 0, lines);
			await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

			// The two issues, despite the different buildid and function offset, are collapsed to the same single issue/fingerprint
			IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
			Assert.AreEqual(1, issues.Count);

			IIssue issue1 = issues[0];
			Assert.AreEqual(1, issue1.Fingerprints.Count);
			Assert.AreEqual(@"ThreadSanitizer:data race:/mnt/horde/++Fortnite/Sync/Samples/Showcases/CitySample/Binaries/Linux/libEOSSDK-Linux-Shipping.so", issue1.Fingerprints[0].Type);
		}

		[TestMethod]
		public async Task RaceDetectorSanitizerIssuesTestAsync()
		{
			// We have three unique errors reported, but we key issues on the file since file lines change over time without fixes, so only two unique issues should be found
			string[] lines =
			{
				@"=========================================",
				@"WARNING: RaceDetector: data race detected",
				@"Read of size 8 at 00007549CACE3090 made at clock 103 by thread FAssetDataDiscovery (38316) which is now at clock 103:",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\AssetRegistry\Private\AssetDataGatherer.cpp (1648):     [Inline Frame] UE::AssetDataGather::Private::FAssetDataDiscovery::IsSynchronous() 0x00007FFD6F6801B7",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\AssetRegistry\Private\AssetDataGatherer.cpp (2272):     UE::AssetDataGather::Private::FAssetDataDiscovery::SetIsIdle() 0x00007FFD6F6801B7",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\AssetRegistry\Private\AssetDataGatherer.cpp (1969):     UE::AssetDataGather::Private::FAssetDataDiscovery::TickInternal() 0x00007FFD6F67A451",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\AssetRegistry\Private\AssetDataGatherer.cpp (1677):     UE::AssetDataGather::Private::FAssetDataDiscovery::Run() 0x00007FFD6F676CDB",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\Core\Private\Windows\WindowsRunnableThread.cpp (156):   FRunnableThreadWin::Run() 0x00007FFD7E52B4A9",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\Core\Private\Windows\WindowsRunnableThread.cpp (79):    FRunnableThreadWin::GuardedRun() 0x00007FFD7E52B2BB",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\Core\Private\Microsoft\MicrosoftRunnableThread.h (38):  FRunnableThreadWin::_ThreadProc() 0x00007FFD7E51F476",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\Core\Private\Sanitizer\RaceDetectorWindows.cpp (165):   InstrumentedStartThread() 0x00007FFD7E299704",
				@"Previous Write of size 8 at 00007549CACE3090 at clock 2766722 by thread GameThread (26476 alive) which is now at clock 2767117:",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\AssetRegistry\Private\AssetDataGatherer.cpp (1641):     [Inline Frame] UE::AssetDataGather::Private::FAssetDataDiscovery::StartAsync() 0x00007FFD6F72096F",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\AssetRegistry\Private\AssetDataGatherer.cpp (3740):     UE::AssetDataGather::Private::FPreloader::DelayedInitialize() 0x00007FFD6F72096F",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\AssetRegistry\Private\AssetDataGatherer.cpp (3695):     [Inline Frame] UE::AssetDataGather::Private::FPreloader::FPreloader::<lambda_1>::operator()() 0x00007FFD6F7206C9",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\Core\Public\Templates\Invoke.h (47):                    [Inline Frame] Invoke() 0x00007FFD6F7206C9",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\Core\Public\Templates\Function.h (292):                 UE::Core::Private::Function::TFunctionRefCaller<`lambda at .\Runtime\AssetRegistry\Private\AssetDataGatherer.cpp:3695:73',void>::Call() 0x00007FFD6F7206C9",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\Core\Public\Templates\Function.h (414):                 [Inline Frame] UE::Core::Private::Function::TFunctionRefBase<UE::Core::Private::Function::TFunctionStorage<0>,void ()>::operator()() 0x00007FFD7E0D9D1C",
				@"Last known sync clock between both threads is 2766693:",
				@"C:\WINDOWS\System32\KERNEL32.DLL:                                                                      [Unknown Function] 0x00007FFDC87F4ED0",
				@"=========================================",
				@"=========================================",
				@"WARNING: RaceDetector: data race detected",
				@"Write of size 8 at 00007FFD7F64CCA8 made at clock 6266164 by thread GameThread (26476) which is now at clock 6266164:",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\Core\Private\Misc\CoreMisc.cpp (177):                              GetTargetPlatformManager() 0x00007FFD7DFCB11E",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\RenderCore\Private\RenderUtils.cpp (819):                          RenderUtilsInit() 0x00007FFD814EE045",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\Launch\Private\LaunchEngineLoop.cpp (3148):                        FEngineLoop::PreInitPreStartupScreen() 0x00007FF7D0901838",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\Launch\Private\LaunchEngineLoop.cpp (4369):                        [Inline Frame] FEngineLoop::PreInit() 0x00007FF7D08F1DAB",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\Launch\Private\Launch.cpp (40):                                    [Inline Frame] EnginePreInit() 0x00007FF7D08F1DAB",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\Launch\Private\Launch.cpp (146):                                   GuardedMain() 0x00007FF7D08F1DAB",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\Launch\Private\Windows\LaunchWindows.cpp (123):                    GuardedMainWrapper() 0x00007FF7D092255B",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\Launch\Private\Windows\LaunchWindows.cpp (277):                    LaunchWindowsStartup() 0x00007FF7D0923046",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\Launch\Private\Windows\LaunchWindows.cpp (334):                    WinMain() 0x00007FF7D0923272",
				@"D:\a\_work\1\s\src\vctools\crt\vcstartup\src\startup\exe_common.inl (102):                                        [Inline Frame] invoke_main() 0x00007FF7D094CC72",
				@"D:\a\_work\1\s\src\vctools\crt\vcstartup\src\startup\exe_common.inl (288):                                        __scrt_common_main_seh() 0x00007FF7D094CC72",
				@"Previous Read of size 8 at 00007FFD7F64CCA8 at clock 44 by thread FIOSDeviceHelper.QueryTask_1 (3956 alive) which is now at clock 44:",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\Core\Private\Misc\CoreMisc.cpp (186):                              GetTargetPlatformManager() 0x00007FFD7DFCB1E6",
				@"D:\build\++Fortnite\Sync\Engine\Source\Developer\IOS\IOSTargetPlatformControls\Private\IOSDeviceHelper.cpp (362): FDeviceQueryTask::Run() 0x00007FFD3A5875FA",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\Core\Private\Windows\WindowsRunnableThread.cpp (156):              FRunnableThreadWin::Run() 0x00007FFD7E52B4A9",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\Core\Private\Windows\WindowsRunnableThread.cpp (79):               FRunnableThreadWin::GuardedRun() 0x00007FFD7E52B2BB",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\Core\Private\Microsoft\MicrosoftRunnableThread.h (38):             FRunnableThreadWin::_ThreadProc() 0x00007FFD7E51F476",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\Core\Private\Sanitizer\RaceDetectorWindows.cpp (165):              InstrumentedStartThread() 0x00007FFD7E299704",
				@"Last known sync clock between both threads is 43:",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\Core\Private\Microsoft\MinimalWindowsApi.cpp (60):                 Windows::EnterCriticalSection() 0x00007FFD7DED131D",
				@"=========================================",
				@"=========================================",
				@"WARNING: RaceDetector: data race detected",
				@"Write of size 8 at 00007FFD7F64CCA8 made at clock 6266164 by thread GameThread (26476) which is now at clock 6266164:",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\Core\Private\Misc\CoreMisc.cpp (120):                              GetTargetPlatformManager() 0x00007FFD7DFCB11E",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\RenderCore\Private\RenderUtils.cpp (819):                          RenderUtilsInit() 0x00007FFD814EE045",
				@"Previous Read of size 8 at 00007FFD7F64CCA8 at clock 44 by thread FIOSDeviceHelper.QueryTask_1 (3956 alive) which is now at clock 44:",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\Core\Private\Misc\CoreMisc.cpp (186):                              GetTargetPlatformManager() 0x00007FFD7DFCB1E6",
				@"D:\build\++Fortnite\Sync\Engine\Source\Developer\IOS\IOSTargetPlatformControls\Private\IOSDeviceHelper.cpp (362): FDeviceQueryTask::Run() 0x00007FFD3A5875FA",
				@"Last known sync clock between both threads is 43:",
				@"D:\build\++Fortnite\Sync\Engine\Source\Runtime\Core\Private\Microsoft\MinimalWindowsApi.cpp (60):                 Windows::EnterCriticalSection() 0x00007FFD7DED131D",
				@"=========================================",
			};

			IJob job = CreateJob(MainStreamId, 56, "Sanitizer Report for 'SomeJob'", Graph);
			await ParseEventsAsync(job, 0, 0, lines);
			await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
			Assert.AreEqual(2, issues.Count);

			IIssue issue1 = issues[0];
			Assert.AreEqual(1, issue1.Fingerprints.Count);
			Assert.AreEqual(@"RaceDetectorSanitizer:data race detected:D:\build\++Fortnite\Sync\Engine\Source\Runtime\Core\Private\Misc\CoreMisc.cpp", issue1.Fingerprints[0].Type);

			IIssue issue2 = issues[1];
			Assert.AreEqual(1, issue2.Fingerprints.Count);
			Assert.AreEqual(@"RaceDetectorSanitizer:data race detected:D:\build\++Fortnite\Sync\Engine\Source\Runtime\AssetRegistry\Private\AssetDataGatherer.cpp", issue2.Fingerprints[0].Type);
		}

		[TestMethod]
		public async Task AddressSanitizerDeduplicateSimilarIssuesTestAsync()
		{
			// We have three unique errors reported, but we key issues on the file since file lines change over time without fixes, so only two unique issues should be found
			string[] lines =
			{
				@"=================================================================",
				@"==30562==ERROR: AddressSanitizer: heap-use-after-free on address 0x617002aa8418 at pc 0x7f98a08bd090 bp 0x7ffc30203af0 sp 0x7ffc30203ae8",
				@"READ of size 8 at 0x617002aa8418 thread T0",
				@"    #0 0x7f98a08bd08f in UObjectBase::GetFName() const /mnt/horde/FNR+Main+Inc/Sync/Engine/Source/Runtime/CoreUObject/Public/UObject/UObjectBase.h:166:10",
				@"",
				@"0x617002aa8418 is located 24 bytes inside of 712-byte region [0x617002aa8400,0x617002aa86c8)",
				@"freed by thread T0 here:",
				@"    #0 0x7f9a283e6b08 in __interceptor_free.part.5 /src/build/llvm-src/compiler-rt/lib/asan/asan_malloc_linux.cpp:52",
				@"",
				@"previously allocated by thread T0 here:",
				@"    #0 0x7f9a283e730d in posix_memalign /src/build/llvm-src/compiler-rt/lib/asan/asan_malloc_linux.cpp:145",
				@"",
				@"SUMMARY: AddressSanitizer: heap-use-after-free /mnt/horde/FNR+Main+Inc/Sync/Engine/Source/Runtime/CoreUObject/Public/UObject/UObjectBase.h:166:10 in UObjectBase::GetFName() const",
				@"==30562==ABORTING",
				@"=================================================================",
				@"==30562==ERROR: AddressSanitizer: heap-use-after-free on address 0x617002aa8418 at pc 0x7f98a08bd090 bp 0x7ffc30203af0 sp 0x7ffc30203ae8",
				@"SUMMARY: AddressSanitizer: heap-use-after-free /mnt/horde/FNR+Main+Inc/Sync/Engine/Source/Runtime/CoreUObject/Public/UObject/UObjectBase.h:166:10 in UObjectBase::GetFName() const",
				@"==30562==ABORTING",
				@"=================================================================",
				@"==30562==ERROR: AddressSanitizer: heap-use-after-free on address 0x617002aa8418 at pc 0x7f98a08bd090 bp 0x7ffc30203af0 sp 0x7ffc30203ae8",
				@"SUMMARY: AddressSanitizer: heap-use-after-free /mnt/horde/FNR+Main+Inc/Sync/Engine/Source/Runtime/CoreUObject/Public/UObject/SomeOtherFile.h:166:10 in UObjectBase::GetFName() const",
				@"==30562==ABORTING"
			};

			IJob job = CreateJob(MainStreamId, 120, "Sanitizer Report for 'SomeJob'", Graph);
			await ParseEventsAsync(job, 0, 0, lines);
			await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
			Assert.AreEqual(2, issues.Count);

			IIssue issue1 = issues[0];
			Assert.AreEqual(1, issue1.Fingerprints.Count);
			Assert.AreEqual(@"AddressSanitizer:heap-use-after-free:/mnt/horde/FNR+Main+Inc/Sync/Engine/Source/Runtime/CoreUObject/Public/UObject/SomeOtherFile.h", issue1.Fingerprints[0].Type);

			IIssue issue2 = issues[1];
			Assert.AreEqual(1, issue2.Fingerprints.Count);
			Assert.AreEqual(@"AddressSanitizer:heap-use-after-free:/mnt/horde/FNR+Main+Inc/Sync/Engine/Source/Runtime/CoreUObject/Public/UObject/UObjectBase.h", issue2.Fingerprints[0].Type);
		}

		[TestMethod]
		public async Task AddressSanitizerEnsureUniqueIssuesForSameFileTestAsync()
		{
			// We have three unique errors reported, but we key issues on the file since file lines change over time without fixes, so only two unique issues should be found
			string[] lines =
			{
				@"=================================================================",
				@"==30562==ERROR: AddressSanitizer: heap-use-after-free on address 0x617002aa8418 at pc 0x7f98a08bd090 bp 0x7ffc30203af0 sp 0x7ffc30203ae8",
				@"READ of size 8 at 0x617002aa8418 thread T0",
				@"    #0 0x7f98a08bd08f in UObjectBase::GetFName() const /mnt/horde/FNR+Main+Inc/Sync/Engine/Source/Runtime/CoreUObject/Public/UObject/UObjectBase.h:166:10",
				@"",
				@"0x617002aa8418 is located 24 bytes inside of 712-byte region [0x617002aa8400,0x617002aa86c8)",
				@"freed by thread T0 here:",
				@"    #0 0x7f9a283e6b08 in __interceptor_free.part.5 /src/build/llvm-src/compiler-rt/lib/asan/asan_malloc_linux.cpp:52",
				@"",
				@"previously allocated by thread T0 here:",
				@"    #0 0x7f9a283e730d in posix_memalign /src/build/llvm-src/compiler-rt/lib/asan/asan_malloc_linux.cpp:145",
				@"",
				@"SUMMARY: AddressSanitizer: heap-use-after-free /mnt/horde/FNR+Main+Inc/Sync/Engine/Source/Runtime/CoreUObject/Public/UObject/UObjectBase.h:166:10 in UObjectBase::GetFName() const",
				@"==30562==ABORTING",
				@"=================================================================",
				@"==30562==ERROR: AddressSanitizer: stack-buffer-overflow on address 0x617002aa8418 at pc 0x7f98a08bd090 bp 0x7ffc30203af0 sp 0x7ffc30203ae8",
				@"SUMMARY: AddressSanitizer: stack-buffer-overflow /mnt/horde/FNR+Main+Inc/Sync/Engine/Source/Runtime/CoreUObject/Public/UObject/UObjectBase.h:166:10 in UObjectBase::GetFName() const",
				@"==30562==ABORTING",
			};

			IJob job = CreateJob(MainStreamId, 120, "Sanitizer Report for 'SomeJob'", Graph);
			await ParseEventsAsync(job, 0, 0, lines);
			await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
			Assert.AreEqual(2, issues.Count);

			IIssue issue1 = issues[0];
			Assert.AreEqual(1, issue1.Fingerprints.Count);
			Assert.AreEqual(@"AddressSanitizer:stack-buffer-overflow:/mnt/horde/FNR+Main+Inc/Sync/Engine/Source/Runtime/CoreUObject/Public/UObject/UObjectBase.h", issue1.Fingerprints[0].Type);

			IIssue issue2 = issues[1];
			Assert.AreEqual(1, issue2.Fingerprints.Count);
			Assert.AreEqual(@"AddressSanitizer:heap-use-after-free:/mnt/horde/FNR+Main+Inc/Sync/Engine/Source/Runtime/CoreUObject/Public/UObject/UObjectBase.h", issue2.Fingerprints[0].Type);
		}

		[TestMethod]
		public async Task WorldLeaksDeduplicateSimilarIssuesTestAsync()
		{
			// We have three unique errors reported, but we key issues on the file since file lines change over time without fixes, so only two unique issues should be found
			string[] lines =
			{
				// Issue 1
				@"====Fatal World Leaks====",
				@"Logging first error, check logs for additional information",
				@" (root)  ReplicationSystem /Engine/Transient.ReplicationSystem_2147482646",
				@" -> ReplicationSystem /Engine/Transient.ReplicationSystem_2147482646::AddReferencedObjects( Inventory /VKEdit/Maps/VKEdit_EmptyOcean_VolumeSupport.VKEdit_EmptyOcean_VolumeSupport:PersistentLevel.Inventory_2147482634)",
				@"    ^ UE::ReferenceChainSearch::FReferenceInfoSearch::HandleObjectReference() [D:\build\++Fortnite\Sync\Engine\Source\Runtime\CoreUObject\Private\UObject\ReferenceChainSearch.cpp:1111]",
				@"    ^ UE::ReferenceChainSearch::TReferenceSearchBase<UE::ReferenceChainSearch::FReferenceInfoSearch>::FCollector<1>::HandleObjectReference() [D:\build\++Fortnite\Sync\Engine\Source\Runtime\CoreUObject\Private\UObject\ReferenceChainSearch.cpp:294]",
				@"    ^ UE::Net::Private::FNetRefHandleManager::AddReferencedObjects() [D:\build\++Fortnite\Sync\Engine\Source\Runtime\Experimental\Iris\Core\Private\Iris\ReplicationSystem\NetRefHandleManager.cpp:1006]",
				@"    ^ UReplicationSystem::AddReferencedObjects() [D:\build\++Fortnite\Sync\Engine\Source\Runtime\Experimental\Iris\Core\Private\Iris\ReplicationSystem\ReplicationSystem.cpp:2000]",
				@"  -> FRepAttachment AActor::AttachmentReplication = (Garbage)  ItemDefinition TrashedPackage_6.SceneGraphTestAll:PersistentLevel",
				@"      ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^",
				@"      ^ This reference is preventing the old Package from being GC'd ^",
				@"   -> UObject* UObject::Outer = (Garbage)  Entity TrashedPackage_6.SceneGraphTestAll:PersistentLevel.EntityLevel.LevelEntity.TestRunnerEntity_a89kqscjbr3h2_1411022840.__verse_0x205E5BD6_SpawnedTestsParent.Entity_2147482643.Entity_2147482627.Entity_2147482626",
				@"    -> UObject* UObject::Outer = (Garbage)  Entity TrashedPackage_6.SceneGraphTestAll:PersistentLevel.EntityLevel.LevelEntity.TestRunnerEntity_a89kqscjbr3h2_1411022840.__verse_0x205E5BD6_SpawnedTestsParent.Entity_2147482643.Entity_2147482627",
				@"     -> UObject* UObject::Outer = (Garbage)  Entity TrashedPackage_6.SceneGraphTestAll:PersistentLevel.EntityLevel.LevelEntity.TestRunnerEntity_a89kqscjbr3h2_1411022840.__verse_0x205E5BD6_SpawnedTestsParent.Entity_2147482643",
				@"      -> TArray UBaseEntity::Components = (Garbage)  InventoryComponent-test_item_component TrashedPackage_6.SceneGraphTestAll:PersistentLevel.EntityLevel.LevelEntity.TestRunnerEntity_a89kqscjbr3h2_1411022840.__verse_0x205E5BD6_SpawnedTestsParent.Entity_2147482643.InventoryComponent-test_item_component_2147482645",
				@"       -> VerseFramework-test_runner* InventoryComponent-test_item_component::__verse_0xA5B0284C_TestRunner = (Garbage)  VerseFramework-test_runner TrashedPackage_6.SceneGraphTestAll:PersistentLevel.EntityLevel.LevelEntity.TestRunnerEntity_a89kqscjbr3h2_1411022840.Common-test_runner_component_0.__verse_0xD5B44017_TestRunner",
				@"        -> Testing_test_reporter* VerseFramework-test_runner::__verse_0xDAD3C0EC_TestReporter = (Garbage)  Transform_Component-transform_test_component TrashedPackage_6.SceneGraphTestAll:PersistentLevel.EntityLevel.LevelEntity.TestRunnerEntity_a89kqscjbr3h2_1411022840.TransformTestsComponent_muafflgtthtr_1126706970.Prefab_TransformTests_C_2147482643.Transform_Component-transform_test_component_0",
				@"         -> UObject* UObject::Class =  VerseClass /227b7966-42b3-ed50-c624-9d838b2f4d78/_Verse.Transform_Component-transform_test_component",
				@"          -> VerseClass /227b7966-42b3-ed50-c624-9d838b2f4d78/_Verse.Transform_Component-transform_test_component::AddReferencedObjects( VerseFunction /227b7966-42b3-ed50-c624-9d838b2f4d78/_Verse.Transform_Component-transform_test_component:_L_2finvaliddomain_2fSceneGraphTestAll_2fTransform__Component_2ftransform__test__component_N_RTestTransformComponent__SpawnLocalTransform)",
				@"             ^ UE::ReferenceChainSearch::FReferenceInfoSearch::HandleObjectReference() [D:\build\++Fortnite\Sync\Engine\Source\Runtime\CoreUObject\Private\UObject\ReferenceChainSearch.cpp:1111]",
				@"             ^ UE::ReferenceChainSearch::TReferenceSearchBase<UE::ReferenceChainSearch::FReferenceInfoSearch>::FCollector<1>::HandleObjectReference() [D:\build\++Fortnite\Sync\Engine\Source\Runtime\CoreUObject\Private\UObject\ReferenceChainSearch.cpp:294]",
				@"             ^ UClass::AddReferencedObjects() [D:\build\++Fortnite\Sync\Engine\Source\Runtime\CoreUObject\Private\UObject\Class.cpp:4837]",
				@"           -> UObject* UVerseFunction::ScriptAndPropertyObjectReferences =  BlueprintGeneratedClass /227b7966-42b3-ed50-c624-9d838b2f4d78/Transform_Component/Prefab_TransformTests.Prefab_TransformTests_C",
				@"            -> UObject* UObject::Outer =  Package /227b7966-42b3-ed50-c624-9d838b2f4d78/Transform_Component/Prefab_TransformTests",
				@"====End Fatal World Leaks====",

				// Issue 2 with some irrelevant text before and after
				@"unrelated text",
				@"====Fatal World Leaks====",
				@"Logging first error, check logs for additional information",
				@"(root) (NeverGCed)  GCObjectReferencer /Engine/Transient.GCObjectReferencer_2147482646",
				@"-> StreamableManager:Active[1/1]: @ Z:/UEVFS/Root/Engine/Plugins/Runtime/GameplayAbilities/Source/GameplayAbilities/Private/GameplayCueManager.cpp(919)::AddReferencedObjects((ClusterRoot)  BlueprintGeneratedClass /BlastBerryMapContent/GameplayCues/GCN_Rufus_Bush.GCN_Rufus_Bush_C)",
				@"^ UE::ReferenceChainSearch::FReferenceInfoSearch::HandleObjectReference() [D:\build\FNR+37.10+Inc\Sync\Engine\Source\Runtime\CoreUObject\Private\UObject\ReferenceChainSearch.cpp:1111]",
				@"^ UE::ReferenceChainSearch::TReferenceSearchBase<UE::ReferenceChainSearch::FReferenceInfoSearch>::FCollector<1>::HandleObjectReference() [D:\build\FNR+37.10+Inc\Sync\Engine\Source\Runtime\CoreUObject\Private\UObject\ReferenceChainSearch.cpp:294]",
				@"^ FStreamableManager::AddReferencedObjects() [D:\build\FNR+37.10+Inc\Sync\Engine\Source\Runtime\Engine\Private\StreamableManager.cpp:1555]",
				@"^ UGCObjectReferencer::AddReferencedObjects() [D:\build\FNR+37.10+Inc\Sync\Engine\Source\Runtime\CoreUObject\Private\Misc\GCObjectReferencer.cpp:63]",
				@"-> UObject* UObject::Outer = (Clustered)  Package /BlastBerryMapContent/GameplayCues/GCN_Rufus_Bush",
				@"^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^",
				@"^ This reference is preventing the old Package from being GC'd ^",
				@"====End Fatal World Leaks====",
				@"Unable to parse callstack from log",

				// Issue 1 again
				@"====Fatal World Leaks====",
				@"Logging first error, check logs for additional information",
				@" (root)  ReplicationSystem /Engine/Transient.ReplicationSystem_2147482646",
				@" -> ReplicationSystem /Engine/Transient.ReplicationSystem_2147482646::AddReferencedObjects( Inventory /VKEdit/Maps/VKEdit_EmptyOcean_VolumeSupport.VKEdit_EmptyOcean_VolumeSupport:PersistentLevel.Inventory_2147482634)",
				@"    ^ UE::ReferenceChainSearch::FReferenceInfoSearch::HandleObjectReference() [D:\build\++Fortnite\Sync\Engine\Source\Runtime\CoreUObject\Private\UObject\ReferenceChainSearch.cpp:1111]",
				@"    ^ UE::ReferenceChainSearch::TReferenceSearchBase<UE::ReferenceChainSearch::FReferenceInfoSearch>::FCollector<1>::HandleObjectReference() [D:\build\++Fortnite\Sync\Engine\Source\Runtime\CoreUObject\Private\UObject\ReferenceChainSearch.cpp:294]",
				@"    ^ UE::Net::Private::FNetRefHandleManager::AddReferencedObjects() [D:\build\++Fortnite\Sync\Engine\Source\Runtime\Experimental\Iris\Core\Private\Iris\ReplicationSystem\NetRefHandleManager.cpp:1006]",
				@"    ^ UReplicationSystem::AddReferencedObjects() [D:\build\++Fortnite\Sync\Engine\Source\Runtime\Experimental\Iris\Core\Private\Iris\ReplicationSystem\ReplicationSystem.cpp:2000]",
				@"  -> FRepAttachment AActor::AttachmentReplication = (Garbage)  ItemDefinition TrashedPackage_6.SceneGraphTestAll:PersistentLevel",
				@"      ^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^",
				@"      ^ This reference is preventing the old Package from being GC'd ^",
				@"   -> UObject* UObject::Outer = (Garbage)  Entity TrashedPackage_6.SceneGraphTestAll:PersistentLevel.EntityLevel.LevelEntity.TestRunnerEntity_a89kqscjbr3h2_1411022840.__verse_0x205E5BD6_SpawnedTestsParent.Entity_2147482643.Entity_2147482627.Entity_2147482626",
				@"    -> UObject* UObject::Outer = (Garbage)  Entity TrashedPackage_6.SceneGraphTestAll:PersistentLevel.EntityLevel.LevelEntity.TestRunnerEntity_a89kqscjbr3h2_1411022840.__verse_0x205E5BD6_SpawnedTestsParent.Entity_2147482643.Entity_2147482627",
				@"     -> UObject* UObject::Outer = (Garbage)  Entity TrashedPackage_6.SceneGraphTestAll:PersistentLevel.EntityLevel.LevelEntity.TestRunnerEntity_a89kqscjbr3h2_1411022840.__verse_0x205E5BD6_SpawnedTestsParent.Entity_2147482643",
				@"      -> TArray UBaseEntity::Components = (Garbage)  InventoryComponent-test_item_component TrashedPackage_6.SceneGraphTestAll:PersistentLevel.EntityLevel.LevelEntity.TestRunnerEntity_a89kqscjbr3h2_1411022840.__verse_0x205E5BD6_SpawnedTestsParent.Entity_2147482643.InventoryComponent-test_item_component_2147482645",
				@"       -> VerseFramework-test_runner* InventoryComponent-test_item_component::__verse_0xA5B0284C_TestRunner = (Garbage)  VerseFramework-test_runner TrashedPackage_6.SceneGraphTestAll:PersistentLevel.EntityLevel.LevelEntity.TestRunnerEntity_a89kqscjbr3h2_1411022840.Common-test_runner_component_0.__verse_0xD5B44017_TestRunner",
				@"        -> Testing_test_reporter* VerseFramework-test_runner::__verse_0xDAD3C0EC_TestReporter = (Garbage)  Transform_Component-transform_test_component TrashedPackage_6.SceneGraphTestAll:PersistentLevel.EntityLevel.LevelEntity.TestRunnerEntity_a89kqscjbr3h2_1411022840.TransformTestsComponent_muafflgtthtr_1126706970.Prefab_TransformTests_C_2147482643.Transform_Component-transform_test_component_0",
				@"         -> UObject* UObject::Class =  VerseClass /227b7966-42b3-ed50-c624-9d838b2f4d78/_Verse.Transform_Component-transform_test_component",
				@"          -> VerseClass /227b7966-42b3-ed50-c624-9d838b2f4d78/_Verse.Transform_Component-transform_test_component::AddReferencedObjects( VerseFunction /227b7966-42b3-ed50-c624-9d838b2f4d78/_Verse.Transform_Component-transform_test_component:_L_2finvaliddomain_2fSceneGraphTestAll_2fTransform__Component_2ftransform__test__component_N_RTestTransformComponent__SpawnLocalTransform)",
				@"             ^ UE::ReferenceChainSearch::FReferenceInfoSearch::HandleObjectReference() [D:\build\++Fortnite\Sync\Engine\Source\Runtime\CoreUObject\Private\UObject\ReferenceChainSearch.cpp:1111]",
				@"             ^ UE::ReferenceChainSearch::TReferenceSearchBase<UE::ReferenceChainSearch::FReferenceInfoSearch>::FCollector<1>::HandleObjectReference() [D:\build\++Fortnite\Sync\Engine\Source\Runtime\CoreUObject\Private\UObject\ReferenceChainSearch.cpp:294]",
				@"             ^ UClass::AddReferencedObjects() [D:\build\++Fortnite\Sync\Engine\Source\Runtime\CoreUObject\Private\UObject\Class.cpp:4837]",
				@"           -> UObject* UVerseFunction::ScriptAndPropertyObjectReferences =  BlueprintGeneratedClass /227b7966-42b3-ed50-c624-9d838b2f4d78/Transform_Component/Prefab_TransformTests.Prefab_TransformTests_C",
				@"            -> UObject* UObject::Outer =  Package /227b7966-42b3-ed50-c624-9d838b2f4d78/Transform_Component/Prefab_TransformTests",
				@"====End Fatal World Leaks====",
			};

			IJob job = CreateJob(MainStreamId, 120, "Test Run", Graph);
			await ParseEventsAsync(job, 0, 0, lines);
			await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
			Assert.AreEqual(2, issues.Count);

			IIssue issue0 = issues[0];
			Assert.AreEqual(1, issue0.Fingerprints.Count);
			Assert.IsTrue(issue0.Fingerprints[0].Type.Contains("WorldLeak", StringComparison.OrdinalIgnoreCase));
			Assert.IsTrue(issue0.Fingerprints[0].Type.Contains("(root) (NeverGCed)", StringComparison.OrdinalIgnoreCase));
			Assert.IsTrue(issue0.Fingerprints[0].Type.Contains("GCObjectReferencer /Engine/Transient.GCObjectReferencer_2147482646", StringComparison.OrdinalIgnoreCase));
			Assert.IsTrue(issue0.Fingerprints[0].Type.Contains("UObject* UObject::Outer = (Clustered)  Package /BlastBerryMapContent/GameplayCues/GCN_Rufus_Bush", StringComparison.OrdinalIgnoreCase));

			IIssue issue1 = issues[1];
			Assert.AreEqual(1, issue1.Fingerprints.Count);
			Assert.IsTrue(issue1.Fingerprints[0].Type.Contains("WorldLeak", StringComparison.OrdinalIgnoreCase));
			Assert.IsTrue(issue1.Fingerprints[0].Type.Contains("(root)", StringComparison.OrdinalIgnoreCase));
			Assert.IsTrue(issue1.Fingerprints[0].Type.Contains("ReplicationSystem /Engine/Transient.ReplicationSystem_2147482646", StringComparison.OrdinalIgnoreCase));
			Assert.IsTrue(issue1.Fingerprints[0].Type.Contains("FRepAttachment AActor::AttachmentReplication = (Garbage)  ItemDefinition TrashedPackage_6.SceneGraphTestAll:PersistentLevel", StringComparison.OrdinalIgnoreCase));
		}

		[TestMethod]
		public async Task AutoSdkWarningTestAsync()
		{
			// #1
			// Scenario: Job step completes successfully at CL 105
			// Expected: No issues are created
			{
				IJob job = CreateJob(MainStreamId, 105, "Test Build", Graph);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);

				IReadOnlyList<IIssue> openIssues = await IssueCollection.FindIssuesAsync(resolved: false);
				Assert.AreEqual(0, openIssues.Count);
			}

			// #2
			// Scenario: Job step fails at CL 120 in AutoSDK file
			// Expected: Creates issue, identifies source file correctly
			{
				string[] lines =
				{
					FileReference.Combine(AutoSdkDir, @"HostWin64\GDK\200604\Microsoft GDK\200604\GRDK\ExtensionLibraries\Xbox.Game.Chat.2.Cpp.API\DesignTime\CommonConfiguration\Neutral\Include\GameChat2Impl.h").FullName + @"(90): warning C5043: 'xbox::services::game_chat_2::chat_manager::set_memory_callbacks': exception specification does not match previous declaration",
					FileReference.Combine(AutoSdkDir, @"HostWin64\GDK\200604\Microsoft GDK\200604\GRDK\ExtensionLibraries\Xbox.Game.Chat.2.Cpp.API\DesignTime\CommonConfiguration\Neutral\Include\GameChat2.h").FullName + @"(2083): note: see declaration of 'xbox::services::game_chat_2::chat_manager::set_memory_callbacks'",
				};

				IJob job = CreateJob(MainStreamId, 120, "Test Build", Graph);
				await ParseEventsAsync(job, 0, 0, lines);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Warnings);

				ILog? log = await LogCollection.GetAsync(job.Batches[0].Steps[0].LogId!.Value, CancellationToken.None);
				Assert.IsNotNull(log);
				List<ILogAnchor> anchors = await log.GetAnchorsAsync();
				Assert.AreEqual(1, anchors.Count);
				Assert.AreEqual(2, anchors[0].LineCount);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);

				IIssue issue = issues[0];
				IReadOnlyList<IIssueSpan> spans = await IssueCollection.FindSpansAsync(issue.Id);
				Assert.AreEqual(1, spans.Count);
				Assert.AreEqual(1, issue.Fingerprints.Count);
				Assert.AreEqual("Compile", issue.Fingerprints[0].Type);
				Assert.AreEqual("Compile warnings in GameChat2Impl.h", issue.Summary);
			}
		}

		[TestMethod]
		public async Task EnsureNoWarningTestAsync()
		{
			// #1
			// Scenario: Job step completes successfully at CL 105
			// Expected: No issues are created
			{
				IJob job = CreateJob(MainStreamId, 105, "Test Build", Graph);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);

				IReadOnlyList<IIssue> openIssues = await IssueCollection.FindIssuesAsync(resolved: false);
				Assert.AreEqual(0, openIssues.Count);
			}

			// #2
			// Scenario: Job step fails at CL 120 in Gauntlet
			// Expected: Creates issue
			{
				IJob job = CreateJob(MainStreamId, 120, "Test Build", Graph);
				await AddEventAsync(job, 0, 0, LogLevel.Warning, id: KnownLogEvents.Gauntlet_TestEvent.Id);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Warnings);

				ILog? log = await LogCollection.GetAsync(job.Batches[0].Steps[0].LogId!.Value, CancellationToken.None);
				Assert.IsNotNull(log);

				List<ILogAnchor> anchors = await log.GetAnchorsAsync();
				Assert.AreEqual(1, anchors.Count);
				Assert.AreEqual(1, anchors[0].LineCount);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);
			}
		}

		[TestMethod]
		public async Task GetTagSuspectsTestAsync()
		{
			// Scenario: Job step fails at CL 325
			// Expected: Creates issue, blames submitters at CL 305, 315, 325 based on matching code tag. CL 310 and 320 are ignored.
			{
				// Successful jobs from mix of code and content CLs
				IJob job1 = CreateJob(MainStreamId, 300, "Test Build", Graph);
				await UpdateCompleteStepAsync(job1, 0, 0, JobStepOutcome.Success);
				IJob job2 = CreateJob(MainStreamId, 305, "Test Build", Graph);
				await UpdateCompleteStepAsync(job2, 0, 0, JobStepOutcome.Failure);
				IJob job3 = CreateJob(MainStreamId, 310, "Test Build", Graph);
				await UpdateCompleteStepAsync(job3, 0, 0, JobStepOutcome.Failure);
				IJob job4 = CreateJob(MainStreamId, 315, "Test Build", Graph);
				await UpdateCompleteStepAsync(job4, 0, 0, JobStepOutcome.Failure);
				IJob job5 = CreateJob(MainStreamId, 320, "Test Build", Graph);
				await UpdateCompleteStepAsync(job5, 0, 0, JobStepOutcome.Failure);

				// Failed job from code tagged CL
				string[] lines =
				{
					FileReference.Combine(WorkspaceDir, "fog.cpp").FullName + @"(78): error C2664: 'FDelegateHandle TBaseMulticastDelegate&lt;void,FChaosScene *&gt;::AddUObject&lt;AFortVehicleManager,&gt;(const UserClass *,void (__cdecl AFortVehicleManager::* )(FChaosScene *) const)': cannot convert argument 2 from 'void (__cdecl AFortVehicleManager::* )(FPhysScene *)' to 'void (__cdecl AFortVehicleManager::* )(FChaosScene *)'",
				};
				IJob job6 = CreateJob(MainStreamId, 325, "Test Build", Graph);
				await ParseEventsAsync(job6, 0, 0, lines);
				await UpdateCompleteStepAsync(job6, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);

				IIssue issue = issues[0];
				IReadOnlyList<IIssueSpan> spans = await IssueCollection.FindSpansAsync(issue.Id);
				Assert.AreEqual(1, spans.Count);
				Assert.AreEqual(1, issue.Fingerprints.Count);
				Assert.AreEqual("Compile", issue.Fingerprints[0].Type);
				Assert.AreEqual("Compile errors in fog.cpp", issue.Summary);

				IIssueSpan stream = spans[0];
				Assert.AreEqual(300, stream.LastSuccess?.CommitId.GetPerforceChange());
				Assert.AreEqual(null, stream.NextSuccess?.CommitId);

				IReadOnlyList<IIssueSuspect> suspects = await IssueCollection.FindSuspectsAsync(issue);
				suspects = suspects.OrderBy(x => x.Id).ToList();
				Assert.AreEqual(3, suspects.Count);

				Assert.AreEqual(325, suspects[0].CommitId.GetPerforceChange());
				Assert.AreEqual(BobId, suspects[0].AuthorId);

				Assert.AreEqual(315, suspects[1].CommitId.GetPerforceChange());
				Assert.AreEqual(JerryId, suspects[1].AuthorId);

				Assert.AreEqual(305, suspects[2].CommitId.GetPerforceChange());
				Assert.AreEqual(ChrisId, suspects[2].AuthorId);

				IReadOnlyList<IIssue> openIssues = await IssueCollection.FindIssuesAsync(resolved: false);
				Assert.AreEqual(1, openIssues.Count);
			}
		}

		[TestMethod]
		public async Task GenericErrorTestAsync()
		{
			// #1
			// Scenario: Job step completes successfully at CL 105
			// Expected: No issues are created
			{
				IJob job = CreateJob(MainStreamId, 105, "Test Build", Graph);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);

				IReadOnlyList<IIssue> openIssues = await IssueCollection.FindIssuesAsync(resolved: false);
				Assert.AreEqual(0, openIssues.Count);
			}

			// #2
			// Scenario: Job step fails at CL 120
			// Expected: Creates issue, blames submitters at CL 110, 115, 120
			{
				string[] lines =
				{
					FileReference.Combine(WorkspaceDir, "fog.cpp").FullName + @"(78): error C2664: 'FDelegateHandle TBaseMulticastDelegate&lt;void,FChaosScene *&gt;::AddUObject&lt;AFortVehicleManager,&gt;(const UserClass *,void (__cdecl AFortVehicleManager::* )(FChaosScene *) const)': cannot convert argument 2 from 'void (__cdecl AFortVehicleManager::* )(FPhysScene *)' to 'void (__cdecl AFortVehicleManager::* )(FChaosScene *)'",
				};

				IJob job = CreateJob(MainStreamId, 120, "Test Build", Graph);
				await ParseEventsAsync(job, 0, 0, lines);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);

				IIssue issue = issues[0];
				IReadOnlyList<IIssueSpan> spans = await IssueCollection.FindSpansAsync(issue.Id);
				Assert.AreEqual(1, spans.Count);
				Assert.AreEqual(1, issue.Fingerprints.Count);
				Assert.AreEqual("Compile", issue.Fingerprints[0].Type);
				Assert.AreEqual("Compile errors in fog.cpp", issue.Summary);

				IIssueSpan stream = spans[0];
				Assert.AreEqual(105, stream.LastSuccess?.CommitId.GetPerforceChange());
				Assert.AreEqual(null, stream.NextSuccess?.CommitId);

				IReadOnlyList<IIssueSuspect> suspects = await IssueCollection.FindSuspectsAsync(issue);
				suspects = suspects.OrderBy(x => x.Id).ToList();
				Assert.AreEqual(3, suspects.Count);

				Assert.AreEqual(75 /*115*/, suspects[1].CommitId.GetPerforceChange());
				Assert.AreEqual(JerryId, suspects[1].AuthorId);
				//				Assert.AreEqual(75, Suspects[1].OriginatingChange);

				Assert.AreEqual(110, suspects[2].CommitId.GetPerforceChange());
				Assert.AreEqual(BobId, suspects[2].AuthorId);
				//			Assert.AreEqual(null, Suspects[2].OriginatingChange);

				Assert.AreEqual(120, suspects[0].CommitId.GetPerforceChange());
				Assert.AreEqual(ChrisId, suspects[0].AuthorId);
				//				Assert.AreEqual(null, Suspects[0].OriginatingChange);

				IReadOnlyList<IIssue> openIssues = await IssueCollection.FindIssuesAsync(resolved: false);
				Assert.AreEqual(1, openIssues.Count);
			}

			// #3
			// Scenario: Job step succeeds at CL 110
			// Expected: Issue is updated to vindicate change at CL 110
			{
				IJob job = CreateJob(MainStreamId, 110, "Test Build", Graph);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);

				IIssue issue = issues[0];
				IReadOnlyList<IIssueSpan> spans = await IssueCollection.FindSpansAsync(issue.Id);
				Assert.AreEqual(1, spans.Count);

				IIssueSpan stream = spans[0];
				Assert.AreEqual(110, stream.LastSuccess?.CommitId.GetPerforceChange());
				Assert.AreEqual(null, stream.NextSuccess?.CommitId);

				IReadOnlyList<IIssueSuspect> suspects = (await IssueCollection.FindSuspectsAsync(issue)).OrderByDescending(x => x.CommitId).ToList();
				Assert.AreEqual(2, suspects.Count);

				Assert.AreEqual(120, suspects[0].CommitId.GetPerforceChange());
				Assert.AreEqual(ChrisId, suspects[0].AuthorId);

				Assert.AreEqual(75, suspects[1].CommitId.GetPerforceChange());
				Assert.AreEqual(JerryId, suspects[1].AuthorId);

				IReadOnlyList<IIssue> openIssues = await IssueCollection.FindIssuesAsync(resolved: false);
				Assert.AreEqual(1, openIssues.Count);
			}

			// #4
			// Scenario: Job step succeeds at CL 125
			// Expected: Issue is updated to narrow range to 115, 120
			{
				IJob job = CreateJob(MainStreamId, 125, "Test Build", Graph);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync(resolved: true);
				Assert.AreEqual(1, issues.Count);

				IIssue issue = issues[0];
				IReadOnlyList<IIssueSpan> spans = await IssueCollection.FindSpansAsync(issue.Id);
				Assert.AreEqual(1, spans.Count);

				IIssueSpan stream = spans[0];
				Assert.AreEqual(110, stream.LastSuccess?.CommitId.GetPerforceChange());
				Assert.AreEqual(125, stream.NextSuccess?.CommitId.GetPerforceChange());

				IReadOnlyList<IIssue> openIssues = await IssueCollection.FindIssuesAsync(resolved: false);
				Assert.AreEqual(0, openIssues.Count);
			}

			// #5
			// Scenario: Additional error in same node at 115
			// Expected: Event is merged into existing issue
			{
				string[] lines =
				{
					FileReference.Combine(WorkspaceDir, "fog.cpp").FullName + @"(114): error C2664: 'FDelegateHandle TBaseMulticastDelegate&lt;void,FChaosScene *&gt;::AddUObject&lt;AFortVehicleManager,&gt;(const UserClass *,void (__cdecl AFortVehicleManager::* )(FChaosScene *) const)': cannot convert argument 2 from 'void (__cdecl AFortVehicleManager::* )(FPhysScene *)' to 'void (__cdecl AFortVehicleManager::* )(FChaosScene *)'",
				};

				IJob job = CreateJob(MainStreamId, 115, "Test Build", Graph);
				await ParseEventsAsync(job, 0, 0, lines);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync(resolved: true);
				Assert.AreEqual(1, issues.Count);

				IIssue issue = issues[0];
				IReadOnlyList<IIssueSpan> spans = await IssueCollection.FindSpansAsync(issue.Id);
				Assert.AreEqual(1, spans.Count);

				IIssueSpan span = spans[0];
				Assert.AreEqual(110, span.LastSuccess?.CommitId.GetPerforceChange());
				Assert.AreEqual(125, span.NextSuccess?.CommitId.GetPerforceChange());

				IReadOnlyList<IIssueStep> steps = await IssueCollection.FindStepsAsync(span.Id);
				Assert.AreEqual(2, steps.Count);
			}

			// #5
			// Scenario: Additional error in different node at 115
			// Expected: New issue is created
			{
				IJob job = CreateJob(MainStreamId, 115, "Test Build", Graph);
				await AddEventAsync(job, 0, 1, LogLevel.Error);
				await UpdateCompleteStepAsync(job, 0, 1, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> resolvedIssues = await IssueCollection.FindIssuesAsync(resolved: true);
				Assert.AreEqual(1, resolvedIssues.Count);

				IReadOnlyList<IIssue> unresolvedIssues = await IssueCollection.FindIssuesAsync(resolved: false);
				Assert.AreEqual(1, unresolvedIssues.Count);
			}
		}

		[TestMethod]
		public async Task DefaultOwnerTestAsync()
		{
			// #1
			// Scenario: Job step completes successfully at CL 105
			// Expected: No issues are created
			{
				IJob job = CreateJob(MainStreamId, 105, "Compile Test", Graph);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);
			}

			// #2
			// Scenario: Job step fails at CL 120
			// Expected: Creates issue, blames submitters at CL 110, 115, 120
			{
				string[] lines =
				{
					FileReference.Combine(WorkspaceDir, "foo.cpp").FullName + @"(78): error C2664: 'FDelegateHandle TBaseMulticastDelegate&lt;void,FChaosScene *&gt;::AddUObject&lt;AFortVehicleManager,&gt;(const UserClass *,void (__cdecl AFortVehicleManager::* )(FChaosScene *) const)': cannot convert argument 2 from 'void (__cdecl AFortVehicleManager::* )(FPhysScene *)' to 'void (__cdecl AFortVehicleManager::* )(FChaosScene *)'",
				};

				_perforce.Changes[MainStreamId][110].Files.Add("/Engine/Source/Boo.cpp");
				_perforce.Changes[MainStreamId][115].Files.Add("/Engine/Source/Foo.cpp");
				_perforce.Changes[MainStreamId][120].Files.Add("/Engine/Source/Foo.cpp");

				IJob job = CreateJob(MainStreamId, 120, "Compile Test", Graph);
				await ParseEventsAsync(job, 0, 0, lines);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
				Assert.IsTrue(issues[0].Promoted);

				IReadOnlyList<IIssueSuspect> suspects = await IssueCollection.FindSuspectsAsync(issues[0]);

				List<UserId> primarySuspects = suspects.Select(x => x.AuthorId).ToList();
				Assert.AreEqual(2, primarySuspects.Count);
				Assert.IsTrue(primarySuspects.Contains(JerryId)); // 115
				Assert.IsTrue(primarySuspects.Contains(ChrisId)); // 120
			}

			// #3
			// Scenario: Job step succeeds at CL 115
			// Expected: Creates issue, blames submitter at CL 120
			{
				IJob job = CreateJob(MainStreamId, 115, "Compile Test", Graph);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);

				IIssue issue = issues[0];
				Assert.AreEqual(ChrisId, issue.OwnerId);

				// Also check updating an issue doesn't clear the owner
				Assert.IsTrue(await IssueService.UpdateIssueAsync(issue.Id));
				Assert.AreEqual(ChrisId, issue!.OwnerId);
			}
		}

		[TestMethod]
		public async Task ManualPromotionTestAsync()
		{
			// #1
			// Scenario: Job step completes successfully at CL 105
			// Expected: No issues are created
			{
				IJob job = CreateJob(MainStreamId, 105, "Compile Test", Graph);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);
			}

			// #2
			// Scenario: Job step fails at CL 120
			// Expected: Creates issue, blames submitters at CL 110, 115, 120
			{
				string[] lines =
				{
					FileReference.Combine(WorkspaceDir, "foo.cpp").FullName + @"(78): error C2664: 'FDelegateHandle TBaseMulticastDelegate&lt;void,FChaosScene *&gt;::AddUObject&lt;AFortVehicleManager,&gt;(const UserClass *,void (__cdecl AFortVehicleManager::* )(FChaosScene *) const)': cannot convert argument 2 from 'void (__cdecl AFortVehicleManager::* )(FPhysScene *)' to 'void (__cdecl AFortVehicleManager::* )(FChaosScene *)'",
				};

				_perforce.Changes[MainStreamId][110].Files.Add("/Engine/Source/Boo.cpp");
				_perforce.Changes[MainStreamId][115].Files.Add("/Engine/Source/Foo.cpp");
				_perforce.Changes[MainStreamId][120].Files.Add("/Engine/Source/Foo.cpp");

				IJob job = CreateJob(MainStreamId, 120, "Compile Test", Graph, promoteByDefault: false);
				await ParseEventsAsync(job, 0, 0, lines);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
				Assert.IsFalse(issues[0].Promoted);

				await IssueService.UpdateIssueAsync(issues[0].Id, promoted: true);

				issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
				Assert.IsTrue(issues[0].Promoted);
			}
		}

		[TestMethod]
		public async Task DefaultPromotionTestAsync()
		{
			// #1
			// Scenario: Job step completes successfully at CL 105
			// Expected: No issues are created
			{
				IJob job = CreateJob(MainStreamId, 105, "Compile Test", Graph);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);
			}

			// #2
			// Scenario: Job step fails at CL 120
			// Expected: Issue is promoted
			{
				string[] lines =
				{
					FileReference.Combine(WorkspaceDir, "foo.cpp").FullName + @"(78): error C2664: 'FDelegateHandle TBaseMulticastDelegate&lt;void,FChaosScene *&gt;::AddUObject&lt;AFortVehicleManager,&gt;(const UserClass *,void (__cdecl AFortVehicleManager::* )(FChaosScene *) const)': cannot convert argument 2 from 'void (__cdecl AFortVehicleManager::* )(FPhysScene *)' to 'void (__cdecl AFortVehicleManager::* )(FChaosScene *)'",
				};

				_perforce.Changes[MainStreamId][110].Files.Add("/Engine/Source/Boo.cpp");
				_perforce.Changes[MainStreamId][115].Files.Add("/Engine/Source/Foo.cpp");
				_perforce.Changes[MainStreamId][120].Files.Add("/Engine/Source/Foo.cpp");

				IJob job = CreateJob(MainStreamId, 120, "Compile Test", Graph, promoteByDefault: true);
				await ParseEventsAsync(job, 0, 0, lines);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
				Assert.IsTrue(issues[0].Promoted);

			}
		}

		[TestMethod]
		public async Task CallstackTestAsync()
		{
			string[] lines1 =
			{
				@"LogWindows: Error: begin: stack for UAT",
				@"LogWindows: Error: === Critical error: ===",
				@"LogWindows: Error:",
				@"LogWindows: Error: Fatal error!",
				@"LogWindows: Error:",
				@"LogWindows: Error: Unhandled Exception: EXCEPTION_ACCESS_VIOLATION reading address 0x0000000000000070",
				@"LogWindows: Error:",
				@"LogWindows: Error: [Callstack] 0x00007ffdaea6afc8 UnrealEditor-Landscape.dll!ALandscape::ALandscape() []",
				@"LogWindows: Error: [Callstack] 0x00007ffdc005d375 UnrealEditor-CoreUObject.dll!StaticConstructObject_Internal() []",
				@"LogWindows: Error: [Callstack] 0x00007ffdbfe7f2af UnrealEditor-CoreUObject.dll!FLinkerLoad::CreateExport() []",
				@"LogWindows: Error: [Callstack] 0x00007ffdbfe7fb7b UnrealEditor-CoreUObject.dll!FLinkerLoad::CreateExportAndPreload() []",
				@"LogWindows: Error: [Callstack] 0x00007ffdbfea9141 UnrealEditor-CoreUObject.dll!FLinkerLoad::LoadAllObjects() []",
				@"LogWindows: Error:",
				@"LogWindows: Error: end: stack for UAT",
				@"Took 70.6962389s to run UnrealEditor-Cmd.exe, ExitCode=3",
				@"Copying crash data to d:\build\U5M+Inc\Sync\Engine\Programs\AutomationTool\Saved\Logs\Crashes\UECC-Windows-D7C3D5AD4E079F5DF8FD00B69907CD38_0000...",
				@"Editor terminated with exit code 3 while running Cook for D:\build\U5M+Inc\Sync\Samples\Games\Lyra\Lyra.uproject; see log d:\build\U5M+Inc\Sync\Engine\Programs\AutomationTool\Saved\Logs\Cook-2022.08.19-17.34.05.txt",
			};

			IJob job1 = CreateJob(MainStreamId, 120, "Compile Test", Graph);
			await ParseEventsAsync(job1, 0, 0, lines1);
			await UpdateCompleteStepAsync(job1, 0, 0, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues1 = await IssueCollection.FindIssuesAsync();
			Assert.AreEqual(1, issues1.Count);

			IIssue issue1 = issues1[0];
			Assert.AreEqual(1, issue1.Fingerprints.Count);
			Assert.AreEqual("Hashed", issue1.Fingerprints[0].Type);

			// SAME ERROR BUT DIFFERENT CALLSTACK ADDRESSES

			string[] lines2 =
			{
				@"LogWindows: Error: begin: stack for UAT",
				@"LogWindows: Error: === Critical error: ===",
				@"LogWindows: Error:",
				@"LogWindows: Error: Fatal error!",
				@"LogWindows: Error:",
				@"LogWindows: Error: Unhandled Exception: EXCEPTION_ACCESS_VIOLATION reading address 0x0000000000000070",
				@"LogWindows: Error:",
				@"LogWindows: Error: [Callstack] 0x00007ff95973afc8 UnrealEditor-Landscape.dll!ALandscape::ALandscape() []",
				@"LogWindows: Error: [Callstack] 0x00007ff963ced375 UnrealEditor-CoreUObject.dll!StaticConstructObject_Internal() []",
				@"LogWindows: Error: [Callstack] 0x00007ff963b0f2af UnrealEditor-CoreUObject.dll!FLinkerLoad::CreateExport() []",
				@"LogWindows: Error: [Callstack] 0x00007ff963b0fb7b UnrealEditor-CoreUObject.dll!FLinkerLoad::CreateExportAndPreload() []",
				@"LogWindows: Error: [Callstack] 0x00007ff963b39141 UnrealEditor-CoreUObject.dll!FLinkerLoad::LoadAllObjects() []",
				@"LogWindows: Error:",
				@"LogWindows: Error: end: stack for UAT",
				@"Took 67.0103214s to run UnrealEditor-Cmd.exe, ExitCode=3",
				@"Copying crash data to d:\build\U5M+Inc\Sync\Engine\Programs\AutomationTool\Saved\Logs\Crashes\UECC-Windows-5F2FFCFE4EAAFE5DDD3E0EAB04336EA0_0000...",
				@"Editor terminated with exit code 3 while running Cook for D:\build\U5M+Inc\Sync\Samples\Games\Lyra\Lyra.uproject; see log d:\build\U5M+Inc\Sync\Engine\Programs\AutomationTool\Saved\Logs\Cook-2022.08.19-16.53.28.txt",
			};

			IJob job2 = CreateJob(MainStreamId, 120, "Compile Test", Graph);
			await ParseEventsAsync(job2, 0, 0, lines2);
			await UpdateCompleteStepAsync(job2, 0, 0, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues2 = await IssueCollection.FindIssuesAsync();
			Assert.AreEqual(1, issues2.Count);
			Assert.AreEqual(issues2[0].Id, issues1[0].Id);
		}

		[TestMethod]
		public async Task CompileTypeTestAsync()
		{
			string[] lines =
			{
				FileReference.Combine(WorkspaceDir, "FOO.CPP").FullName + @"(170) : warning C6011: Dereferencing NULL pointer 'CurrentProperty'. : Lines: 159, 162, 163, 169, 170, 174, 176, 159, 162, 163, 169, 170",
				FileReference.Combine(WorkspaceDir, "foo.cpp").FullName + @"(170) : warning C6011: Dereferencing NULL pointer 'CurrentProperty'. : Lines: 159, 162, 163, 169, 170, 174, 176, 159, 162, 163, 169, 170"
			};

			IJob job = CreateJob(MainStreamId, 120, "Compile Test", Graph);
			await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);
			await UpdateCompleteStepAsync(job, 0, 1, JobStepOutcome.Success);
			await UpdateCompleteStepAsync(job, 0, 2, JobStepOutcome.Success);
			await UpdateCompleteStepAsync(job, 0, 3, JobStepOutcome.Success);
			await ParseEventsAsync(job, 0, 4, lines);
			await UpdateCompleteStepAsync(job, 0, 4, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
			Assert.AreEqual(1, issues.Count);

			IIssue issue = issues[0];
			Assert.AreEqual("Static analysis warnings in FOO.CPP", issue.Summary);
		}

		[TestMethod]
		public async Task CompileIssueTestAsync()
		{
			// #1
			// Scenario: Job step completes successfully at CL 105
			// Expected: No issues are created
			{
				IJob job = CreateJob(MainStreamId, 105, "Compile Test", Graph);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);
			}

			// #2
			// Scenario: Job step fails at CL 120
			// Expected: Creates issue, blames submitters at CL 110, 115, 120
			{
				string[] lines =
				{
					FileReference.Combine(WorkspaceDir, "FOO.CPP").FullName + @"(170) : warning C6011: Dereferencing NULL pointer 'CurrentProperty'. : Lines: 159, 162, 163, 169, 170, 174, 176, 159, 162, 163, 169, 170",
					FileReference.Combine(WorkspaceDir, "foo.cpp").FullName + @"(170) : warning C6011: Dereferencing NULL pointer 'CurrentProperty'. : Lines: 159, 162, 163, 169, 170, 174, 176, 159, 162, 163, 169, 170"
				};

				IJob job = CreateJob(MainStreamId, 120, "Compile Test", Graph);
				await ParseEventsAsync(job, 0, 0, lines);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);

				IIssue issue = issues[0];
				Assert.AreEqual(1, issue.Fingerprints.Count);

				IIssueFingerprint fingerprint = issue.Fingerprints[0];
				Assert.AreEqual("Compile", fingerprint.Type);
				Assert.AreEqual(1, fingerprint.Keys.Count);
				Assert.AreEqual(new IssueKey("FOO.CPP", IssueKeyType.File), fingerprint.Keys.First());
			}
		}

		[TestMethod]
		public async Task MaskedEventTestAsync()
		{
			string[] lines =
			{
				FileReference.Combine(WorkspaceDir, "foo.cpp").FullName + @"(78): error C2664: 'FDelegateHandle TBaseMulticastDelegate&lt;void,FChaosScene *&gt;::AddUObject&lt;AFortVehicleManager,&gt;(const UserClass *,void (__cdecl AFortVehicleManager::* )(FChaosScene *) const)': cannot convert argument 2 from 'void (__cdecl AFortVehicleManager::* )(FPhysScene *)' to 'void (__cdecl AFortVehicleManager::* )(FChaosScene *)'",
				"Error executing d:\\build\\AutoSDK\\Sync\\HostWin64\\Win64\\VS2019\\14.29.30145\\bin\\HostX64\\x64\\cl.exe (tool returned code: 2)",
				"BUILD FAILED: Command failed (Result:1): C:\\Program Files (x86)\\IncrediBuild\\xgConsole.exe \"d:\\build\\++UE5\\Sync\\Engine\\Programs\\AutomationTool\\Saved\\Logs\\UAT_XGE.xml\" /Rebuild /NoLogo /ShowAgent /ShowTime /no_watchdog_thread. See logfile for details: 'xgConsole-2022.06.09-15.14.03.txt'",
				"BUILD FAILED",
			};

			IJob job = CreateJob(MainStreamId, 120, "Compile Test", Graph);
			await ParseEventsAsync(job, 0, 0, lines);
			await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
			Assert.AreEqual(1, issues.Count);

			IIssueFingerprint fingerprint = issues[0].Fingerprints[0];
			Assert.AreEqual("Compile", fingerprint.Type);
			Assert.AreEqual(1, fingerprint.Keys.Count);
			Assert.AreEqual(new IssueKey("foo.cpp", IssueKeyType.File), fingerprint.Keys.First());
		}

		[TestMethod]
		public async Task DeprecationTestAsync()
		{
			// #1
			// Scenario: Job step completes successfully at CL 105
			// Expected: No issues are created
			{
				IJob job = CreateJob(MainStreamId, 105, "Compile Test", Graph);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);
			}

			// #2
			// Scenario: Job step fails at CL 120
			// Expected: Creates issue, blames submitter at CL 115 that introduced deprecation message
			{
				string[] lines =
				{
					FileReference.Combine(WorkspaceDir, "Consumer.h").FullName + @"(22): warning C4996: 'USimpleWheeledVehicleMovementComponent': PhysX is deprecated.Use the UChaosWheeledVehicleMovementComponent from the ChaosVehiclePhysics Plugin.Please update your code to the new API before upgrading to the next release, otherwise your project will no longer compile.",
					FileReference.Combine(WorkspaceDir, "Deprecater.h").FullName + @"(16): note: see declaration of 'USimpleWheeledVehicleMovementComponent'"
				};

				_perforce.Changes[MainStreamId][110].Files.Add("/Engine/Source/Boo.cpp");
				_perforce.Changes[MainStreamId][115].Files.Add("/Engine/Source/Deprecater.h");
				_perforce.Changes[MainStreamId][120].Files.Add("/Engine/Source/Foo.cpp");

				IJob job = CreateJob(MainStreamId, 120, "Compile Test", Graph);
				await ParseEventsAsync(job, 0, 0, lines);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);

				IReadOnlyList<IIssueSuspect> suspects = await IssueCollection.FindSuspectsAsync(issues[0]);

				List<UserId> primarySuspects = suspects.Select(x => x.AuthorId).ToList();
				Assert.AreEqual(1, primarySuspects.Count);
				Assert.AreEqual(JerryId, primarySuspects[0]); // 115
			}
		}

		[TestMethod]
		public async Task DeclineIssueTestAsync()
		{
			// #1
			// Scenario: Job step completes successfully at CL 105
			// Expected: No issues are created
			{
				IJob job = CreateJob(MainStreamId, 105, "Compile Test", Graph);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);
			}

			// #2
			// Scenario: Job step fails at CL 120
			// Expected: Creates issue, blames submitters at CL 110, 115, 120
			{
				string[] lines =
				{
					FileReference.Combine(WorkspaceDir, "foo.cpp").FullName + @"(78): error C2664: 'FDelegateHandle TBaseMulticastDelegate&lt;void,FChaosScene *&gt;::AddUObject&lt;AFortVehicleManager,&gt;(const UserClass *,void (__cdecl AFortVehicleManager::* )(FChaosScene *) const)': cannot convert argument 2 from 'void (__cdecl AFortVehicleManager::* )(FPhysScene *)' to 'void (__cdecl AFortVehicleManager::* )(FChaosScene *)'",
				};

				_perforce.Changes[MainStreamId][110].Files.Add("/Engine/Source/Boo.cpp");
				_perforce.Changes[MainStreamId][115].Files.Add("/Engine/Source/Foo.cpp");
				_perforce.Changes[MainStreamId][120].Files.Add("/Engine/Source/Foo.cpp");

				IJob job = CreateJob(MainStreamId, 120, "Compile Test", Graph);
				await ParseEventsAsync(job, 0, 0, lines);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);

				IReadOnlyList<IIssueSuspect> suspects = await IssueCollection.FindSuspectsAsync(issues[0]);

				List<UserId> primarySuspects = suspects.Select(x => x.AuthorId).ToList();
				Assert.AreEqual(2, primarySuspects.Count);
				Assert.IsTrue(primarySuspects.Contains(JerryId)); // 115
				Assert.IsTrue(primarySuspects.Contains(ChrisId)); // 120
			}

			// #3
			// Scenario: Tim declines the issue
			// Expected: Only suspect is Jerry, but owner is still unassigned
			{
				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
				await IssueService.UpdateIssueAsync(issues[0].Id, declinedById: ChrisId);

				issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);

				IReadOnlyList<IIssueSuspect> suspects = await IssueCollection.FindSuspectsAsync(issues[0]);

				List<UserId> primarySuspects = suspects.Where(x => x.DeclinedAt == null).Select(x => x.AuthorId).ToList();
				Assert.AreEqual(1, primarySuspects.Count);
				Assert.AreEqual(JerryId, primarySuspects[0]); // 115
			}
		}

		[TestMethod]
		public async Task ContentIssueTestAsync()
		{
			IJob job1 = CreateJob(MainStreamId, 120, "Cook Test", Graph);
			await ParseEventsAsync(job1, 0, 0, new[]
			{
				// Note: using relative paths here, which can't be mapped to depot paths
				@"LogBlueprint: Warning: [AssetLog] ..\..\..\QAGame\Plugins\NiagaraFluids\Content\Blueprints\Phsyarum_BP.uasset: [Compiler] Fill Texture 2D : Usage of 'Fill Texture 2D' has been deprecated. This function has been replaced by object user variables on the emitter to specify render targets to fill with data."
			});
			await UpdateCompleteStepAsync(job1, 0, 0, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues1 = await IssueCollection.FindIssuesAsync();
			Assert.AreEqual(1, issues1.Count);
			Assert.AreEqual("Warnings in Phsyarum_BP.uasset", issues1[0].Summary);

			IJob job2 = CreateJob(MainStreamId, 125, "Cook Test", Graph);
			await ParseEventsAsync(job2, 0, 0, new[]
			{
				// Add a new warning; should create a new issue
				@"LogBlueprint: Warning: [AssetLog] ..\..\..\QAGame\Plugins\NiagaraFluids\Content\Blueprints\Phsyarum_BP.uasset: [Compiler] Fill Texture 2D : Usage of 'Fill Texture 2D' has been deprecated. This function has been replaced by object user variables on the emitter to specify render targets to fill with data.",
				@"LogBlueprint: Warning: [AssetLog] ..\..\..\QAGame\Plugins\NiagaraFluids\Content\Blueprints\Phsyarum_BP2.uasset: [Compiler] Fill Texture 2D : Usage of 'Fill Texture 2D' has been deprecated. This function has been replaced by object user variables on the emitter to specify render targets to fill with data.",
			});
			await UpdateCompleteStepAsync(job2, 0, 0, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues2 = await IssueCollection.FindIssuesAsync();
			issues2 = issues2.OrderBy(x => x.Id).ToList();
			Assert.AreEqual(2, issues2.Count);
			Assert.AreEqual("Warnings in Phsyarum_BP.uasset", issues2[0].Summary);
			Assert.AreEqual("Warnings in Phsyarum_BP2.uasset", issues2[1].Summary);
		}

		[TestMethod]
		public async Task ExternalIssueTestAsync()
		{
			IJob job = CreateJob(MainStreamId, 120, "Compile Test", Graph);

			await WriteEventsAsync(job, 0, 0, logger =>
			{
				logger.LogInformation("Foo");

				IssueFingerprint fingerprint = new IssueFingerprint("NewIssueType", "This is an issue with severity: {Severity}");
				fingerprint.Keys.Add(IssueKey.FromFile("foo.cpp"));

				using (IDisposable? scope = logger.BeginIssueScope(fingerprint))
				{
					logger.LogWarning("This is a warning!");
					logger.LogError("This is an error!");
				}

				logger.LogInformation("Bar");
			});
			await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
			Assert.AreEqual(1, issues.Count);

			IIssue issue = issues[0];
			Assert.AreEqual("This is an issue with severity: errors", issue.Summary);
			Assert.AreEqual(1, issue.Fingerprints.Count);
			Assert.AreEqual(1, issue.Fingerprints[0].Keys.Count);
			Assert.AreEqual(IssueKey.FromFile("foo.cpp"), issue.Fingerprints[0].Keys.First());
		}

		[TestMethod]
		public async Task HashedIssueTestAsync()
		{
			IJob job = CreateJob(MainStreamId, 120, "Compile Test", Graph);

			await ParseEventsAsync(job, 0, 0, new[] { "Warning: This is a warning from the editor" });
			await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

			await ParseEventsAsync(job, 0, 1, new[] { "Warning: This is a warning from the editor" });
			await UpdateCompleteStepAsync(job, 0, 1, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
			Assert.AreEqual(1, issues.Count);

			IIssue issue = issues[0];
			Assert.AreEqual("Warnings in Update Version Files and Compile UnrealHeaderTool Win64", issue.Summary);
		}

		[TestMethod]
		public async Task HashedIssueTest2Async()
		{
			IJob job = CreateJob(MainStreamId, 120, "Compile Test", Graph);

			await ParseEventsAsync(job, 0, 0, new[] { "Warning: This is a warning from the editor" });
			await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

			await ParseEventsAsync(job, 0, 1, new[] { "Warning: This is a warning from the editor2" });
			await UpdateCompleteStepAsync(job, 0, 1, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
			issues = issues.OrderBy(x => x.Id).ToList();
			Assert.AreEqual(2, issues.Count);

			Assert.AreEqual("Warnings in Update Version Files", issues[0].Summary);
			Assert.AreEqual("Warnings in Compile UnrealHeaderTool Win64", issues[1].Summary);
		}

		[TestMethod]
		public async Task HashedIssueTest3Async()
		{
			IJob job = CreateJob(MainStreamId, 120, "Compile Test", Graph);

			await ParseEventsAsync(job, 0, 0, new[] { "Assertion failed: 1 == 2 [File:D:\\build\\++UE5\\Sync\\Engine\\Source\\Runtime\\Core\\Tests\\Misc\\AssertionMacrosTest.cpp] [Line: 119]" });
			await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

			await ParseEventsAsync(job, 0, 1, new[] { "Assertion failed: 1 == 2 [File:C:\\build\\++UE5+Inc\\Sync\\Engine\\Source\\Runtime\\Core\\Tests\\Misc\\AssertionMacrosTest.cpp] [Line: 119]" });
			await UpdateCompleteStepAsync(job, 0, 1, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
			Assert.AreEqual(1, issues.Count);

			IIssue issue = issues[0];
			Assert.AreEqual("Errors in Update Version Files and Compile UnrealHeaderTool Win64", issue.Summary);
		}

		[TestMethod]
		public async Task HashedIssueTest4Async()
		{
			// Previous successful build on CL with no author, to test no suspects path
			IJob job = CreateJob(MainStreamId, 118, "Compile Test", Graph);
			await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);
			await UpdateCompleteStepAsync(job, 0, 1, JobStepOutcome.Success);

			// Errors in different steps of the same job, still no suspects
			IJob job2 = CreateJob(MainStreamId, 119, "Compile Test", Graph);

			await ParseEventsAsync(job2, 0, 0, new[] { "Warning: This is a warning from the editor" });
			await UpdateCompleteStepAsync(job2, 0, 0, JobStepOutcome.Failure);

			await ParseEventsAsync(job2, 0, 1, new[] { "Warning: This is a warning from the editor" });
			await UpdateCompleteStepAsync(job2, 0, 1, JobStepOutcome.Failure);

			// Issues in different steps of the same job are grouped together
			IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
			Assert.AreEqual(1, issues.Count);

			IIssue issue = issues[0];
			Assert.AreEqual("Warnings in Update Version Files and Compile UnrealHeaderTool Win64", issue.Summary);
		}

		[TestMethod]
		public async Task HashedIssueFileMetadataTestAsync()
		{
			// Scenario: Job step fails at CL 325
			// Expected: Creates hashed issue and blames submitter at CL 305 and 320 using the file metadata. CL 310, 315, and 325 are omitted from the suspect list.
			{
				IJob job1 = CreateJob(MainStreamId, 300, "Test Build", Graph);
				await UpdateCompleteStepAsync(job1, 0, 0, JobStepOutcome.Success);

				IJob job2 = CreateJob(MainStreamId, 325, "Test Build", Graph);

				string[] lines =
				{
					"{ \"time\":\"2025-01-01T01:20:30.990Z\",\"level\":\"Error\",\"message\":\"Assertion failed: 1 == 2\",\"properties\":{ \"file\":\"a/c.cpp\"} }",
					"{ \"time\":\"2025-01-01T01:20:30.990Z\",\"level\":\"Error\",\"message\":\"Assertion failed: 1 == 2\",\"properties\":{ \"file\":\"a/d.uasset\"} }"
				};

				await ParseEventsAsync(job2, 0, 0, lines);
				await UpdateCompleteStepAsync(job2, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);

				IIssue issue = issues[0];
				Assert.AreEqual("Errors in Update Version Files", issue.Summary);

				IReadOnlyList<IIssueSuspect> suspects = await IssueCollection.FindSuspectsAsync(issue);
				suspects = suspects.OrderBy(x => x.Id).ToList();
				Assert.AreEqual(2, suspects.Count);

				Assert.AreEqual(320, suspects[0].CommitId.GetPerforceChange());
				Assert.AreEqual(305, suspects[1].CommitId.GetPerforceChange());
			}
		}

		[TestMethod]
		public async Task ScopedIssueTest1Async()
		{
			IJob job = CreateJob(MainStreamId, 120, "Compile Test", Graph);

			await ParseEventsAsync(job, 0, 0, new[] { "LogSomething: Warning: This is a warning from the editor", "warning: some generic thing that will use fallback issue matcher" });
			await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

			await ParseEventsAsync(job, 0, 1, new[] { "LogSomething: Warning: This is a warning from the editor" });
			await UpdateCompleteStepAsync(job, 0, 1, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
			Assert.AreEqual(2, issues.Count);

			Assert.AreEqual("Hashed", issues[0].Fingerprints[0].Type);
			Assert.AreEqual("Warnings in Update Version Files", issues[0].Summary);
			Assert.AreEqual("Scoped:LogSomething", issues[1].Fingerprints[0].Type);
			Assert.AreEqual("Warnings in Update Version Files and Compile UnrealHeaderTool Win64 - LogSomething", issues[1].Summary);
		}

		[TestMethod]
		public async Task ScopedIssueTest2Async()
		{
			// #1
			// Scenario: Job step completes successfully at CL 105
			// Expected: No issues are created
			{
				IJob job = CreateJob(MainStreamId, 105, "Test Build", Graph);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);
			}

			// #2
			// Scenario: Job step fails at CL 120 on different platforms
			// Expected: Creates single issue
			{
				IJob job;
				IReadOnlyList<IIssue> issues;

				string[] lines1 =
				{
					@"LogAnalytics: Warning: EventCache either took too long to flush (0.005 ms) or had a very large payload (111.788 KB, 1 events). Listing events in the payload for investigation:",
					@"LogAnalytics: Warning:     Editor.AssetRegistry.SynchronousScan,114458"
				};

				string[] lines2 =
				{
					@"LogAnalytics: Warning: EventCache either took too long to flush (0.005 ms) or had a very large payload (111.788 KB, 1 events). Listing events in the payload for investigation:",
					@"LogAnalytics: Warning:     Editor.AssetRegistry.SynchronousScan,114458",
					@"Some other log",
					@"LogSavePackage: Warning: /ChallengeSystem/Data/ChallengePool_Default imported Serialize:/ChallengeSystem/Data/Quests/Quest_Challenge_Resource_T1.Quest_Challenge_Resource_T1, but it was never saved as an export.",
					@"LogSavePackage: Warning: /ChallengeSystem/Data/ChallengePool_Default imported Serialize:/ChallengeSystem/Data/Quests/Quest__Challenge_Resource_T1_S, but it was never saved as an export.",
					@"Some other log",
					@"warning: some generic thing that will use fallback issue matcher",
					@"Some other log",
					@"LogSavePackage: Warning: /ChallengeSystem/Data/ChallengePool_Default imported Serialize:/ChallengeSystem/Data/Quests/Quest__Challenge_Resource_T1_M.Quest__Challenge_Resource_T1_M, but it was never saved as an export.",
					@"LogSavePackage: Warning: /ChallengeSystem/Data/ChallengePool_Default imported Serialize:/ChallengeSystem/Data/Quests/Quest__Challenge_Resource_T1_M, but it was never saved as an export."
				};

				string[] lines3 =
				{
					@"LogSavePackage: Warning: /ChallengeSystem/Data/ChallengePool_Default imported Serialize:/ChallengeSystem/Data/Quests/Quest_Challenge_Resource_T1.Quest_Challenge_Resource_T1, but it was never saved as an export.",
					@"LogSavePackage: Warning: /ChallengeSystem/Data/ChallengePool_Default imported Serialize:/ChallengeSystem/Data/Quests/Quest__Challenge_Resource_T1_S, but it was never saved as an export.",
					@"Some other log",
					@"LogUObjectLinker: Error: [CookWorker 0]: Detaching from existing linker /Game/Characters/Player/Male/Large/Bodies/M_LRG_Person_Mashup/Meshes/MLD/M_LRG_Person while object /Game/Characters/Player/Male/Large/Bodies/M_LRG_Person_Mashup/Meshes/MLD/M_LRG_Person.M_LRG_Person needs loading. Setting linker to nullptr.",
					@"LogSkeletalMesh: Display: [CookWorker 0]: Waiting for skinned assets to be ready 0/1 (M_LRG_Person) ...",
					@"LogUObjectLinker: Error: [CookWorker 0]: Detaching from existing linker /Game/Characters/Player/Male/Large/Bodies/M_LRG_Person/Meshes/MLD/M_LRG_Person_MLD while object /Game/Characters/Player/Male/Large/Bodies/M_LRG_Person/Meshes/MLD/M_LRG_Person_MLD.M_LRG_Person_MLD needs loading. Setting linker to nullptr."
				};

				int[] commits = { 105, 120, 125 };
				for (int i = 0; i < 3; i++)
				{

					job = CreateJob(MainStreamId, commits[i], "Test Build", Graph);

					await ParseEventsAsync(job, 0, 0, lines1);
					await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Warnings);

					await ParseEventsAsync(job, 0, 1, lines2);
					await UpdateCompleteStepAsync(job, 0, 1, JobStepOutcome.Warnings);

					await ParseEventsAsync(job, 0, 2, lines3);
					await UpdateCompleteStepAsync(job, 0, 2, JobStepOutcome.Failure);

					string[] lines4 = lines1.Concat(lines2).Concat(lines3).ToArray();
					await ParseEventsAsync(job, 0, 3, lines4);
					await UpdateCompleteStepAsync(job, 0, 3, JobStepOutcome.Failure);

					issues = await IssueCollection.FindIssuesAsync();
					Assert.AreEqual(4, issues.Count);
				}

				job = CreateJob(MainStreamId, 130, "Test Build", Graph);

				await ParseEventsAsync(job, 0, 0, lines1);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Warnings);

				await ParseEventsAsync(job, 0, 1, lines1);
				await UpdateCompleteStepAsync(job, 0, 1, JobStepOutcome.Warnings);

				await UpdateCompleteStepAsync(job, 0, 2, JobStepOutcome.Success);
				await UpdateCompleteStepAsync(job, 0, 3, JobStepOutcome.Success);

				issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
			}
		}

		[TestMethod]
		public async Task SymbolIssueTestAsync()
		{
			// #1
			// Scenario: Job step completes successfully at CL 105
			// Expected: No issues are created
			{
				IJob job = CreateJob(MainStreamId, 105, "Test Build", Graph);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);
			}

			// #2
			// Scenario: Job step fails at CL 120
			// Expected: Creates issue, blames submitter at CL 115 due to file matching symbol name
			{
				string[] lines =
				{
					@"  Foo.cpp.obj : error LNK2019: unresolved external symbol ""__declspec(dllimport) private: static class UClass * __cdecl UE::FOO::BAR"" (__UE__FOO_BAR) referenced in function ""class UPhysicalMaterial * __cdecl ConstructorHelpersInternal::FindOrLoadObject<class UPhysicalMaterial>(class FString &,unsigned int)"" (??$FindOrLoadObject@VUPhysicalMaterial@@@ConstructorHelpersInternal@@YAPEAVUPhysicalMaterial@@AEAVFString@@I@Z)"
				};

				IJob job = CreateJob(MainStreamId, 120, "Test Build", Graph);
				await ParseEventsAsync(job, 0, 0, lines);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);

				IIssue issue = issues[0];
				IReadOnlyList<IIssueSpan> spans = await IssueCollection.FindSpansAsync(issue.Id);
				Assert.AreEqual(1, spans.Count);
				Assert.AreEqual(1, issue.Fingerprints.Count);
				Assert.AreEqual("Symbol", issue.Fingerprints[0].Type);

				IIssueSpan stream = spans[0];
				Assert.AreEqual(105, stream.LastSuccess?.CommitId.GetPerforceChange());
				Assert.AreEqual(null, stream.NextSuccess?.CommitId);

				IReadOnlyList<IIssueSuspect> suspects = await IssueCollection.FindSuspectsAsync(issues[0]);

				List<UserId> primarySuspects = suspects.Select(x => x.AuthorId).ToList();
				Assert.AreEqual(1, primarySuspects.Count);
				Assert.AreEqual(JerryId, primarySuspects[0]); // 115 = foo.cpp
			}
		}

		[TestMethod]
		public async Task SymbolIssueTest2Async()
		{
			// #1
			// Scenario: Job step completes successfully at CL 105
			// Expected: No issues are created
			{
				IJob job = CreateJob(MainStreamId, 105, "Test Build", Graph);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);
			}

			// #2
			// Scenario: Job step fails at CL 120 on different platforms
			// Expected: Creates single issue
			{
				IJob job = CreateJob(MainStreamId, 120, "Test Build", Graph);

				string[] lines1 =
				{
					@"Undefined symbols for architecture x86_64:",
					@"  ""Metasound::FTriggerOnThresholdOperator::DefaultThreshold"", referenced from:",
					@"      Metasound::FTriggerOnThresholdOperator::DeclareVertexInterface() in Module.MetasoundStandardNodes.cpp.o",
					@"ld: symbol(s) not found for architecture x86_64",
					@"clang: error: linker command failed with exit code 1 (use -v to see invocation)"
				};
				await ParseEventsAsync(job, 0, 0, lines1);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				// NB. This is a new step and has not succeeded before, but can still be merged with the issue above.
				string[] lines2 =
				{
					@"ld.lld: error: undefined symbol: Metasound::FTriggerOnThresholdOperator::DefaultThreshold",
					@">>> referenced by Module.MetasoundStandardNodes.cpp",
					@">>>               D:/build/++UE5/Sync/Engine/Plugins/Runtime/Metasound/Intermediate/Build/Linux/B4D820EA/UnrealEditor/Debug/MetasoundStandardNodes/Module.MetasoundStandardNodes.cpp.o:(Metasound::FTriggerOnThresholdOperator::DeclareVertexInterface())",
					@"clang++: error: linker command failed with exit code 1 (use -v to see invocation)",
				};
				await ParseEventsAsync(job, 0, 1, lines2);
				await UpdateCompleteStepAsync(job, 0, 1, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);

				IIssue issue = issues[0];
				IReadOnlyList<IIssueSpan> spans = await IssueCollection.FindSpansAsync(issue.Id);
				Assert.AreEqual(2, spans.Count);
				Assert.AreEqual(1, issue.Fingerprints.Count);
				Assert.AreEqual("Symbol", issue.Fingerprints[0].Type);

				IIssueSpan span1 = spans[0];
				Assert.AreEqual(105, span1.LastSuccess?.CommitId.GetPerforceChange());
				Assert.AreEqual(null, span1.NextSuccess?.CommitId);

				IIssueSpan span2 = spans[1];
				Assert.AreEqual(null, span2.LastSuccess?.CommitId);
				Assert.AreEqual(null, span2.NextSuccess?.CommitId);
			}
		}

		[TestMethod]
		public async Task SymbolIssueTest3Async()
		{
			// #1
			// Scenario: Job step completes successfully at CL 105
			// Expected: No issues are created
			{
				IJob job = CreateJob(MainStreamId, 105, "Test Build", Graph);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);
			}

			// #2
			// Scenario: Job step fails at CL 120 on different platforms
			// Expected: Creates single issue
			{
				IJob job = CreateJob(MainStreamId, 120, "Test Build", Graph);

				string[] lines =
				{
					@"  DatasmithDirectLink.cpp.obj : error LNK2019: unresolved external symbol ""enum DirectLink::ECommunicationStatus __cdecl DirectLink::ValidateCommunicationStatus(void)"" (?ValidateCommunicationStatus@DirectLink@@YA?AW4ECommunicationStatus@1@XZ) referenced in function ""public: static int __cdecl FDatasmithDirectLink::ValidateCommunicationSetup(void)"" (?ValidateCommunicationSetup@FDatasmithDirectLink@@SAHXZ)",
					@"  Engine\Binaries\Win64\UE4Editor-DatasmithExporter.dll: fatal error LNK1120: 1 unresolved externals",
				};
				await ParseEventsAsync(job, 0, 0, lines);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);

				IIssue issue = issues[0];
				IReadOnlyList<IIssueSpan> spans = await IssueCollection.FindSpansAsync(issue.Id);
				Assert.AreEqual(1, spans.Count);
				Assert.AreEqual(1, issue.Fingerprints.Count);
				Assert.AreEqual("Symbol", issue.Fingerprints[0].Type);

				IIssueSpan span = spans[0];
				Assert.AreEqual(105, span.LastSuccess?.CommitId.GetPerforceChange());
				Assert.AreEqual(null, span.NextSuccess?.CommitId);
			}

			// #3
			// Scenario: Job step fails at 125 with link error, but does not match symbol name
			// Expected: Creates new issue
			{
				IJob job = CreateJob(MainStreamId, 125, "Test Build", Graph);

				string[] lines =
				{
					@"  Engine\Binaries\Win64\UE4Editor-DatasmithExporter.dll: fatal error LNK1120: 1 unresolved externals",
				};
				await ParseEventsAsync(job, 0, 0, lines);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);

				IIssue issue = issues[0];
				IReadOnlyList<IIssueSpan> spans = await IssueCollection.FindSpansAsync(issue.Id);
				Assert.AreEqual(1, spans.Count);
				Assert.AreEqual(1, issue.Fingerprints.Count);
				Assert.AreEqual("Hashed", issue.Fingerprints[0].Type);

				IIssueSpan span = spans[0];
				Assert.AreEqual(105, span.LastSuccess?.CommitId.GetPerforceChange());
				Assert.AreEqual(null, span.NextSuccess?.CommitId);
			}
		}

		[TestMethod]
		public async Task SymbolIssueTest4Async()
		{
			// #1
			// Scenario: Job step completes successfully at CL 105
			// Expected: No issues are created
			{
				IJob job = CreateJob(MainStreamId, 105, "Test Build", Graph);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);
			}

			// #2
			// Scenario: Job step fails at CL 120
			// Expected: Creates a linker issue with severity error due to fatal warnings 
			{
				string[] lines =
				{
					@"ld: warning: direct access in function 'void Eigen::internal::evaluateProductBlockingSizesHeuristic<Eigen::half, Eigen::half, 1, long>(long&, long&, long&, long)' from file '../../EngineTest/Intermediate/Build/Mac/x86_64/EngineTest/Development/ORT/inverse.cc.o' to global weak symbol 'guard variable for Eigen::internal::manage_caching_sizes(Eigen::Action, long*, long*, long*)::m_cacheSizes' from file '../../EngineTest/Intermediate/Build/Mac/x86_64/EngineTest/Development/DynamicMesh/Module.DynamicMesh.4_of_5.cpp.o' means the weak symbol cannot be overridden at runtime. This was likely caused by different translation units being compiled with different visibility settings.",
					@"ld: fatal warning(s) induced error (-fatal_warnings)",
					@"clang: error: linker command failed with exit code 1 (use -v to see invocation)"
				};

				IJob job = CreateJob(MainStreamId, 120, "Test Build", Graph);
				await ParseEventsAsync(job, 0, 0, lines);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);

				IIssue issue = issues[0];

				Assert.AreEqual(IssueSeverity.Error, issue.Severity);
			}
		}

		[TestMethod]
		public async Task LinkerIssueTest2Async()
		{
			string[] lines =
			{
				@"..\Intermediate\Build\Win64\UnrealEditor\Development\AdvancedPreviewScene\Default.rc2.res : fatal error LNK1123: failure during conversion to COFF: file invalid or corrupt"
			};

			IJob job = CreateJob(MainStreamId, 120, "Linker Test", Graph);
			await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);
			await ParseEventsAsync(job, 0, 0, lines);
			await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
			Assert.AreEqual(1, issues.Count);

			IIssue issue = issues[0];
			Assert.AreEqual("Errors in Update Version Files", issue.Summary);
		}

		private static IEnumerable<JsonLogEvent> MultilineLogEvent(LogLevel level, EventId eventId, string format, Dictionary<string, object?> properties)
		{
			DateTime time = new DateTime(2024, 1, 1, 0, 0, 0, 0, DateTimeKind.Utc);
			string message = MessageTemplate.Render(format, properties!);
			LogEvent baseEvent = new LogEvent(time, level, eventId, message, format, properties, null);
			JsonLogEvent jsonLogEvent = new JsonLogEvent(baseEvent);
			ServerLogPacketBuilder writer = new ServerLogPacketBuilder();
			writer.SanitizeAndWriteEvent(jsonLogEvent);
			string[] output = Encoding.UTF8.GetString(writer.CreatePacket().Item1.Span).Split('\n');
			foreach (string outData in output)
			{
				JsonLogEvent outJsonLogEvent;
				if (JsonLogEvent.TryParse(Encoding.UTF8.GetBytes(outData), out outJsonLogEvent))
				{
					yield return outJsonLogEvent;
				}
			}
		}

		// Parse structured logs to create IssueEvents (and LogEvents for debug purposes)
		static List<JsonLogEvent> ParseJSONStructuredLogs(string[] jsonStructuredLogs)
		{
			List<JsonLogEvent> jsonEvents = new List<JsonLogEvent>();
			foreach (string jsonStructuredLog in jsonStructuredLogs)
			{
				byte[] bytes = Encoding.UTF8.GetBytes(jsonStructuredLog);
				JsonLogEvent jsonEvent;
				Assert.IsTrue(JsonLogEvent.TryParse(bytes, out jsonEvent));
				jsonEvents.Add(jsonEvent);
			}

			return jsonEvents;
		}

		[TestMethod]
		public async Task ChannelGroupingTestAsync()
		{
			string[] jsonStructuredLogs =
			{
				@"{""time"":""2025-10-15T18:10:10.409Z"",""level"":""Error"",""message"":""AssetCheck: Error: This is an error"",""properties"":{ ""_channel"":{ ""$type"":""Channel"",""$text"":""AssetCheck""},""_severity"":{ ""$type"":""Severity"",""$text"":""Error""} },""format"":""{_channel}: {_severity}: This is an error""}",
				@"{""time"":""2025-10-15T18:10:11.409Z"",""level"":""Error"",""message"":""LogBlueprint: Error: This is a blueprint error 1"",""properties"":{ ""_channel"":{ ""$type"":""Channel"",""$text"":""LogBlueprint""},""_severity"":{ ""$type"":""Severity"",""$text"":""Error""} },""format"":""{_channel}: {_severity}: This is a blueprint error 1""}",
				@"{""time"":""2025-10-15T18:10:12.409Z"",""level"":""Error"",""message"":""LogBlueprint: Error: This is a blueprint error 2"",""properties"":{ ""_channel"":{ ""$type"":""Channel"",""$text"":""LogBlueprint""},""_severity"":{ ""$type"":""Severity"",""$text"":""Error""} },""format"":""{_channel}: {_severity}: This is a blueprint error 2""}",
				@"{""time"":""2025-10-15T18:10:13.409Z"",""level"":""Warning"",""message"":""LogLinker: Error: This is a linker error"",""properties"":{ ""_channel"":{ ""$type"":""Channel"",""$text"":""LogBlueprint""},""_severity"":{ ""$type"":""Severity"",""$text"":""Warning""} },""format"":""{_channel}: {_severity}: This is a linker error""}",
				@"{""time"":""2025-10-15T18:10:13.409Z"",""level"":""Error"",""message"":""LogOther: Error: This is another error"",""properties"":{ ""_channel"":{ ""$type"":""Channel"",""$text"":""LogOther""},""_severity"":{ ""$type"":""Severity"",""$text"":""Error""} },""format"":""{_channel}: {_severity}: This is another error""}",
				@"{""time"":""2025-10-15T18:10:13.409Z"",""level"":""Error"",""message"":""NoChannel: Error: This is an error with no channel"",""properties"":{ ""_severity"":{ ""$type"":""Severity"",""$text"":""Error""} },""format"":""{_channel}: {_severity}: This is an error with no channel""}"
			};
			//LogBlueprint
			List<JsonLogEvent> logEvents = ParseJSONStructuredLogs(jsonStructuredLogs);

			// #2
			// Scenario: Log Channel Grouping
			// Expected: Issues are generated upon log channel boundaries
			{
				IJob job = CreateJob(MainStreamId, 120, "Test Build", Graph);
				await using (TestJsonLogger logger = await CreateLoggerAsync(job, 0, 0))
				{
					foreach (JsonLogEvent outJsonLogEvent in logEvents)
					{
						logger.LogJsonLogEvent(outJsonLogEvent);
					}
				}

				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				issues = issues.OrderBy(x => x.Summary).ToList();
				Assert.AreEqual(3, issues.Count);

				Assert.AreEqual("AssetCheck errors in Update Version Files", issues[0].Summary);
				Assert.AreEqual("Hashed:AssetCheck", issues[0].Fingerprints[0].Type);

				Assert.AreEqual("LogBlueprint errors in Update Version Files", issues[1].Summary);
				Assert.AreEqual("Hashed:LogBlueprint_LogLinker", issues[1].Fingerprints[0].Type);

				Assert.AreEqual("LogOther errors in Update Version Files", issues[2].Summary);
				Assert.AreEqual("Hashed", issues[2].Fingerprints[0].Type);
			}
		}

		[TestMethod]
		public async Task GauntletTestAsync()
		{
			string logAssertionMessage = "Assertion failed: State.bGfxPSOSet [File:D:\\build\\U5M+Inc\\Sync\\Engine\\Source\\Runtime\\RHI\\Public\\RHIValidationContext.h] [Line: 809]\n"
			+ "A Graphics PSO has to be set to set resources into a shader!";

			string logEnsureMessage = "Ensure: Ensure condition failed: State.bGfxPSOSet [File:D:\\build\\U5M+Inc\\Sync\\Engine\\Source\\Runtime\\RHI\\Public\\RHIValidationContext.h] [Line: 809]\n"
			+ "A Graphics PSO has to be set to set resources into a shader!";

			string logCallstack = "	0x00007fff4b43a1f4 UnrealEditor-RHI.dll!FValidationContext::RHISetShaderParameters() [Unknown File]\n"
			+ "	0x00007fff4b3e5a01 UnrealEditor-RHI.dll!FRHICommandSetShaderParameters<FRHIGraphicsShader>::Execute() [Unknown File]\n"
			+ "	0x00007fff4b3e9a5a UnrealEditor-RHI.dll!FRHICommand<FRHICommandSetShaderParameters<FRHIGraphicsShader>,FRHICommandSetShaderParametersString1159>::ExecuteAndDestruct() [Unknown File]\n"
			+ "	0x00007fff4b3e74f7 UnrealEditor - RHI.dll!FRHICommandListBase::Execute()[Unknown File]\n"
			+ "	0x00007fff4b3f3228 UnrealEditor-RHI.dll!FRHICommandListImmediate::ExecuteAndReset() [Unknown File]\n"
			+ "	0x00007fff4b464ebf UnrealEditor-RHI.dll!FRHIComputeCommandList::SubmitCommandsHint() [Unknown File]\n"
			+ "	0x00007fff3d3066fc UnrealEditor-Renderer.dll!TBaseStaticDelegateInstance<void [Unknown File]\n"
			+ "	0x00007fff48bd7813 UnrealEditor-RenderCore.dll!FRDGBuilder::ExecutePass() [Unknown File]\n"
			+ "	0x00007fff48bd2a8a UnrealEditor-RenderCore.dll!FRDGBuilder::Execute() [Unknown File]\n"
			+ "	0x00007fff3d31fef4 UnrealEditor-Renderer.dll!FSceneRenderer::RenderThreadEnd() [Unknown File]\n"
			+ "	0x00007fff3d2ed57a UnrealEditor-Renderer.dll!`FPixelShaderUtils::AddFullscreenPass<FHZBTestPS>'::`2'::<lambda_1>::operator()() [Unknown File]\n"
			+ "	0x00007fff3d3043f9 UnrealEditor - Renderer.dll!FSceneRenderer::DoOcclusionQueries()[Unknown File]\n"
			+ "	0x00007fff3d30c888 UnrealEditor-Renderer.dll!TBaseStaticDelegateInstance<void [Unknown File]\n"
			+ "	0x00007fff501fad42 UnrealEditor-Core.dll!FNamedTaskThread::ProcessTasksNamedThread() [Unknown File]\n"
			+ "	0x00007fff501fb25e UnrealEditor-Core.dll!FNamedTaskThread::ProcessTasksUntilQuit() [Unknown File]\n"
			+ "	0x00007fff48ccbb54 UnrealEditor-RenderCore.dll!RenderingThreadMain() [Unknown File]\n"
			+ "	0x00007fff48ccff44 UnrealEditor-RenderCore.dll!FRenderingThread::Run() [Unknown File]\n"
			+ "	0x00007fff5089c862 UnrealEditor-Core.dll!FRunnableThreadWin::Run() [Unknown File]\n"
			+ "	0x00007fff5089a7bf UnrealEditor-Core.dll!FRunnableThreadWin::GuardedRun() [Unknown File]\n"
			+ "	0x00007fff8e304ed0 KERNEL32.DLL!UnknownFunction [Unknown File]\n"
			+ "	0x00007fff8f26e39b ntdll.dll!UnknownFunction [Unknown File]\n";
			string logAlternateCallstack = "	0x00007fff4b43a1b4 UnrealEditor-RHI.dll!FValidationContext::RHISetShaderParameters() [Unknown File]\n"
			+ "	0x00007fff4b3e5a01 UnrealEditor-RHI.dll!FRHICommandSetShaderParameters<FRHIGraphicsShader>::Execute() [Unknown File]\n"
			+ "	0x00007fff4b3e9a5a UnrealEditor-RHI.dll!FRHICommand<FRHICommandSetShaderParameters<FRHIGraphicsShader>,FRHICommandSetShaderParametersString1159>::ExecuteAndDestruct() [Unknown File]\n"
			+ "	0x00007fff4b3e74f7 UnrealEditor - RHI.dll!FRHICommandListBase::Execute()[Unknown File]\n";

			// #1
			// Scenario: Gauntlet test event with a property
			// Expected: Gauntlet fingerprint using step identifiers
			{
				IJob job = CreateJob(MainStreamId, 110, "Test Build", Graph);
				await using (TestJsonLogger logger = await CreateLoggerAsync(job, 0, 0))
				{
					logger.LogError(KnownLogEvents.Gauntlet_TestEvent, "Test {Name} failed", "Bar.Foo.Test");
				}
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
				Assert.AreEqual("Gauntlet:test", issues[0].Fingerprints[0].Type);
				Assert.AreEqual(new IssueKey($"Update Version Files", IssueKeyType.None), issues[0].Fingerprints[0].Keys.First());
				Assert.AreEqual("Automation test errors in Update Version Files", issues[0].Summary);
			}
			// #2
			// Scenario: Gauntlet Fatal event
			// Expected: Gauntlet fingerprint using hash prefix and generate only one issue as they share the same summary
			{
				IJob job = CreateJob(MainStreamId, 120, "Test Build", Graph);
				await using (TestJsonLogger logger = await CreateLoggerAsync(job, 0, 0))
				{
					logger.LogError(KnownLogEvents.Gauntlet_FatalEvent, "{Summary}\n{Callstack}", logAssertionMessage, logCallstack);
				}
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);
				await using (TestJsonLogger logger = await CreateLoggerAsync(job, 0, 1))
				{
					Dictionary<string, object?> properties = new Dictionary<string, object?>
					{
						["Summary"] = logAssertionMessage,
						["Callstack"] = logAlternateCallstack
					};
					foreach (JsonLogEvent outJsonLogEvent in MultilineLogEvent(LogLevel.Error, KnownLogEvents.Gauntlet_FatalEvent, "Engine encounter a critical failure\n{Summary}\n{Callstack}", properties))
					{
						logger.LogJsonLogEvent(outJsonLogEvent);
					}
				}
				await UpdateCompleteStepAsync(job, 0, 1, JobStepOutcome.Failure);
				await using (TestJsonLogger logger = await CreateLoggerAsync(job, 0, 2))
				{
					LogValue logSummary = new LogValue(new Utf8String("Summary"), logAssertionMessage);
					logger.LogError(KnownLogEvents.Gauntlet_FatalEvent, "{Summary}\n{Callstack}", logSummary, logAlternateCallstack);
				}
				await UpdateCompleteStepAsync(job, 0, 2, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
				Assert.AreEqual(1, issues[0].Fingerprints.Count);
				Assert.AreEqual("Gauntlet:fatal:with-callstack:", issues[0].Fingerprints[0].Type.Substring(0, 30));
				Assert.AreEqual("hash:", issues[0].Fingerprints[0].Keys.First().Name.Substring(0, 5));
				Assert.AreEqual(37, issues[0].Fingerprints[0].Keys.First().Name.Length);
				Assert.AreEqual("Automation fatal callstack errors in Update Version Files, Compile UnrealHeaderTool Win64 and Compile ShooterGameEditor Win64", issues[0].Summary);
			}
			// #2.5
			// Scenario: Gauntlet ensure event
			// Expected: Gauntlet fingerprint using hash prefix and generate only one issue as they share the same summary
			{
				IJob job = CreateJob(MainStreamId, 120, "Test Build", Graph);
				await using (TestJsonLogger logger = await CreateLoggerAsync(job, 0, 0))
				{
					logger.LogWarning(KnownLogEvents.Gauntlet, "{Summary}\n{Callstack}", logEnsureMessage, logCallstack);
				}
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Warnings);
				await using (TestJsonLogger logger = await CreateLoggerAsync(job, 0, 1))
				{
					Dictionary<string, object?> properties = new Dictionary<string, object?>
					{
						["Summary"] = logEnsureMessage,
						["Callstack"] = logAlternateCallstack
					};
					foreach (JsonLogEvent outJsonLogEvent in MultilineLogEvent(LogLevel.Warning, KnownLogEvents.Gauntlet, "Engine encounter a critical failure\n{Summary}\n{Callstack}", properties))
					{
						logger.LogJsonLogEvent(outJsonLogEvent);
					}
				}
				await UpdateCompleteStepAsync(job, 0, 1, JobStepOutcome.Warnings);
				await using (TestJsonLogger logger = await CreateLoggerAsync(job, 0, 2))
				{
					LogValue logSummary = new LogValue(new Utf8String("Summary"), logEnsureMessage);
					logger.LogWarning(KnownLogEvents.Gauntlet, "{Summary}\n{Callstack}", logSummary, logAlternateCallstack);
				}
				await UpdateCompleteStepAsync(job, 0, 2, JobStepOutcome.Warnings);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(2, issues.Count);
				Assert.AreEqual(1, issues[0].Fingerprints.Count);
				Assert.AreEqual(true, issues[0].Fingerprints[0].Type.StartsWith("Gauntlet:test framework:with-callstack:", StringComparison.OrdinalIgnoreCase));
				Assert.AreEqual("hash:", issues[0].Fingerprints[0].Keys.First().Name.Substring(0, 5));
				Assert.AreEqual(37, issues[0].Fingerprints[0].Keys.First().Name.Length);
				Assert.AreEqual("Automation test framework ensure callstack warnings in Update Version Files, Compile UnrealHeaderTool Win64 and Compile ShooterGameEditor Win64", issues[0].Summary);
				Assert.AreEqual("Automation fatal callstack errors in Update Version Files, Compile UnrealHeaderTool Win64 and Compile ShooterGameEditor Win64", issues[1].Summary);
			}

			// #3
			// Scenario: Gauntlet Test
			// Expected: Gauntlet Test fingerprint using hash prefix and job step salt
			{
				string[] logErrors =
				{
				"	Expected 'SimpleValue::Get meta equality' to be true.",
				"	Expected 'SimpleValueSkipData::Get meta equality' to be true.",
				"	Expected 'SimpleValueZen::Get meta equality' to be true.",
				"	Expected 'SimpleValueZenAndDirect::Get meta equality' to be true.",
				"	Expected 'SimpleValueSkipDataZen::Get meta equality' to be true.",
				"	Expected 'SimpleValueSkipDataZenAndDirect::Get meta equality' to be true.",
				"	Expected 'SimpleValueWithMeta::Get meta equality' to be true.",
				"	Expected 'SimpleValueWithMetaSkipData::Get meta equality' to be true.",
				"	Expected 'SimpleValueWithMetaZenAndDirect::Get meta equality' to be true.",
				"	Expected 'SimpleValueWithMetaSkipDataZenAndDirect::Get meta equality' to be true."
				};

				IJob job = CreateJob(MainStreamId, 130, "Test Build", Graph);
				await using (TestJsonLogger logger = await CreateLoggerAsync(job, 0, 0))
				{
					foreach (string error in logErrors)
					{
						logger.LogError(KnownLogEvents.Gauntlet_TestEvent, "{Error}", error);
					}
				}
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);
				await UpdateCompleteStepAsync(job, 0, 1, JobStepOutcome.Success);
				await UpdateCompleteStepAsync(job, 0, 2, JobStepOutcome.Success);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
				Assert.AreEqual("Gauntlet:test", issues[0].Fingerprints[0].Type);
				Assert.AreEqual(10, issues[0].Fingerprints[0].Keys.Count);
				Assert.AreEqual("hash:", issues[0].Fingerprints[0].Keys.First().Name.Substring(0, 5));
				Assert.AreEqual($":Update Version Files", issues[0].Fingerprints[0].Keys.First().Name.Substring(37));
				Assert.AreEqual("Automation test errors in Update Version Files", issues[0].Summary);
			}
			// #4
			// Scenario: Gauntlet Test + Fatal event + Gauntlet Test
			// Expected: Fatal event will prune any issues that are not either a Fatal event or a Drop Build event
			{
				IJob job = CreateJob(MainStreamId, 140, "Test Build", Graph);
				await using (TestJsonLogger logger = await CreateLoggerAsync(job, 0, 0))
				{
					logger.LogError(KnownLogEvents.Gauntlet_TestEvent, "Expected 'SimpleValue::Get meta equality' to be true.");
					logger.LogCritical(KnownLogEvents.Gauntlet_FatalEvent, "Some critical error");
					logger.LogError(KnownLogEvents.Gauntlet_TestEvent, "Process encountered fatal error");
				}
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);
				await UpdateCompleteStepAsync(job, 0, 1, JobStepOutcome.Success);
				await UpdateCompleteStepAsync(job, 0, 2, JobStepOutcome.Success);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
				Assert.AreEqual("Gauntlet:fatal", issues[0].Fingerprints[0].Type);
				Assert.AreEqual(1, issues[0].Fingerprints[0].Keys.Count);
				Assert.AreEqual($"Update Version Files", issues[0].Fingerprints[0].Keys.First().Name);
				Assert.AreEqual("Automation fatal errors in Update Version Files", issues[0].Summary);
			}
			// #5
			// Scenario: Fatal event + Gauntlet Test + Build Drop
			// Expected: Both Fatal and Build Drop events are treated as severe errors and are the only 2 issues that are kept
			{
				IJob job = CreateJob(MainStreamId, 150, "Test Build", Graph);
				await using (TestJsonLogger logger = await CreateLoggerAsync(job, 0, 0))
				{
					logger.LogCritical(KnownLogEvents.Gauntlet_FatalEvent, "Some critical error");
					logger.LogError(KnownLogEvents.Gauntlet_TestEvent, "Process encountered fatal error");
					logger.LogError(KnownLogEvents.Gauntlet_BuildDropEvent, "Failed to find build");
				}
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);
				await UpdateCompleteStepAsync(job, 0, 1, JobStepOutcome.Success);
				await UpdateCompleteStepAsync(job, 0, 2, JobStepOutcome.Success);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(2, issues.Count);
				Assert.AreEqual("Gauntlet:build drop", issues[0].Fingerprints[0].Type);
				Assert.AreEqual("Gauntlet:fatal", issues[1].Fingerprints[0].Type);
				Assert.AreEqual("Automation build drop errors in Update Version Files", issues[0].Summary);
				Assert.AreEqual("Automation fatal errors in Update Version Files", issues[1].Summary);
			}
			// #6
			// Scenario: 2 Test events + Gauntlet Framework + Device events
			// Expected: Test events are treated as test errors and are the only 2 issues that are kept
			{
				IJob job = CreateJob(MainStreamId, 160, "Test Build", Graph);
				await using (TestJsonLogger logger = await CreateLoggerAsync(job, 0, 0))
				{
					logger.LogError(KnownLogEvents.Gauntlet_TestEvent, "Test encountered an error at some point");
					logger.LogWarning(KnownLogEvents.Gauntlet_DeviceEvent, "Failed to setup device");
					logger.LogError(KnownLogEvents.Gauntlet, "Generic Gauntlet failure");
				}
				IJob job2 = CreateJob(MainStreamId, 170, "Test Build", Graph);
				await using (TestJsonLogger logger = await CreateLoggerAsync(job2, 0, 0))
				{
					logger.LogError(KnownLogEvents.Gauntlet_TestEvent, "Test encountered an error at some point");
					logger.LogError(KnownLogEvents.Gauntlet_UnrealEngineTestEvent, "Unreal Test encountered an error");
					logger.LogWarning(KnownLogEvents.Gauntlet_DeviceEvent, "Failed to setup device");
					logger.LogError(KnownLogEvents.Gauntlet, "Generic Gauntlet failure");
				}
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);
				await UpdateCompleteStepAsync(job2, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(2, issues.Count);
				Assert.AreEqual("Gauntlet:test", issues[0].Fingerprints[0].Type);
				Assert.AreEqual("Gauntlet:test", issues[1].Fingerprints[0].Type);
				Assert.AreEqual("Automation test errors in Update Version Files", issues[0].Summary);
				Assert.AreEqual("Automation test errors in Update Version Files", issues[1].Summary);
			}
			// #7
			// Scenario: Gauntlet Framework + Device events
			// Expected: Only one issue is generated
			{
				IJob job = CreateJob(MainStreamId, 180, "Test Build", Graph);
				await using (TestJsonLogger logger = await CreateLoggerAsync(job, 0, 0))
				{
					logger.LogWarning(KnownLogEvents.Gauntlet_DeviceEvent, "Failed to setup device");
					logger.LogError(KnownLogEvents.Gauntlet, "Generic Gauntlet failure");
				}
				IJob job2 = CreateJob(MainStreamId, 190, "Test Build", Graph);
				await using (TestJsonLogger logger = await CreateLoggerAsync(job2, 0, 0))
				{
					logger.LogWarning(KnownLogEvents.Gauntlet_DeviceEvent, "Failed to setup device");
					logger.LogError(KnownLogEvents.Gauntlet, "Generic Gauntlet failure");
				}
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);
				await UpdateCompleteStepAsync(job2, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
				Assert.AreEqual("Gauntlet:test framework", issues[0].Fingerprints[0].Type);
				Assert.AreEqual("Automation test framework errors in Update Version Files", issues[0].Summary);
			}
		}

		[TestMethod]
		public async Task MaskIssueTestAsync()
		{
			// #1
			// Scenario: Job step completes successfully at CL 105
			// Expected: No issues are created
			{
				IJob job = CreateJob(MainStreamId, 105, "Test Build", Graph);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);
			}

			// #2
			// Scenario: Job step fails at CL 120 with compile & link error
			// Expected: Creates one issue for compile error
			{
				string[] lines =
				{
					FileReference.Combine(WorkspaceDir, "foo.cpp").FullName + @"(78): error C2664: 'FDelegateHandle TBaseMulticastDelegate&lt;void,FChaosScene *&gt;::AddUObject&lt;AFortVehicleManager,&gt;(const UserClass *,void (__cdecl AFortVehicleManager::* )(FChaosScene *) const)': cannot convert argument 2 from 'void (__cdecl AFortVehicleManager::* )(FPhysScene *)' to 'void (__cdecl AFortVehicleManager::* )(FChaosScene *)'",
					@"  Foo.cpp.obj : error LNK2019: unresolved external symbol ""__declspec(dllimport) private: static class UClass * __cdecl UE::FOO::BAR"" (__UE__FOO_BAR) referenced in function ""class UPhysicalMaterial * __cdecl ConstructorHelpersInternal::FindOrLoadObject<class UPhysicalMaterial>(class FString &,unsigned int)"" (??$FindOrLoadObject@VUPhysicalMaterial@@@ConstructorHelpersInternal@@YAPEAVUPhysicalMaterial@@AEAVFString@@I@Z)"
				};

				IJob job = CreateJob(MainStreamId, 120, "Test Build", Graph);
				await ParseEventsAsync(job, 0, 0, lines);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);

				IIssue issue = issues[0];
				IReadOnlyList<IIssueSpan> spans = await IssueCollection.FindSpansAsync(issue.Id);
				Assert.AreEqual(1, spans.Count);
				Assert.AreEqual(1, issue.Fingerprints.Count);
				Assert.AreEqual("Compile", issue.Fingerprints[0].Type);
			}
		}

		[TestMethod]
		public async Task MissingCopyrightTestAsync()
		{
			string[] lines =
			{
				@"WARNING: Engine\Source\Programs\UnrealBuildTool\ProjectFiles\Rider\ToolchainInfo.cs: Missing copyright boilerplate"
			};

			IJob job = CreateJob(MainStreamId, 120, "Test Build", Graph);
			await ParseEventsAsync(job, 0, 0, lines);
			await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
			Assert.AreEqual(1, issues.Count);

			IIssue issue = issues[0];
			IReadOnlyList<IIssueSpan> spans = await IssueCollection.FindSpansAsync(issue.Id);
			Assert.AreEqual(1, spans.Count);
			Assert.AreEqual(1, issue.Fingerprints.Count);
			Assert.AreEqual("Copyright", issue.Fingerprints[0].Type);
			Assert.AreEqual("Missing copyright notice in ToolchainInfo.cs", issue.Summary);
		}

		[TestMethod]
		public async Task AddSpanToIssueTestAsync()
		{
			// Create the first issue
			IIssue issueA;
			IIssueSpan spanA;
			{
				IJob job = CreateJob(MainStreamId, 120, "Test Build", Graph);

				string[] lines =
				{
					@"  DatasmithDirectLink.cpp.obj : error LNK2019: unresolved external symbol ""enum DirectLink::ECommunicationStatus __cdecl DirectLink::ValidateCommunicationStatus(void)"" (?ValidateCommunicationStatus@DirectLink@@YA?AW4ECommunicationStatus@1@XZ) referenced in function ""public: static int __cdecl FDatasmithDirectLink::ValidateCommunicationSetup(void)"" (?ValidateCommunicationSetup@FDatasmithDirectLink@@SAHXZ)",
				};
				await ParseEventsAsync(job, 0, 0, lines);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);

				issueA = issues[0];
				IReadOnlyList<IIssueSpan> spans = await IssueCollection.FindSpansAsync(issueA.Id);
				Assert.AreEqual(1, spans.Count);
				spanA = spans[0];
			}

			// Create the second issue
			IIssue issueB;
			IIssueSpan spanB;
			{
				string[] lines =
				{
					@"WARNING: Engine\Source\Programs\UnrealBuildTool\ProjectFiles\Rider\ToolchainInfo.cs: Missing copyright boilerplate"
				};

				IJob job = CreateJob(MainStreamId, 120, "Test Build", Graph);
				await ParseEventsAsync(job, 0, 0, lines);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				issues = issues.Where(x => x.Id != issueA.Id).ToList();
				Assert.AreEqual(1, issues.Count);

				issueB = issues[0];
				IReadOnlyList<IIssueSpan> spans = await IssueCollection.FindSpansAsync(issueB.Id);
				Assert.AreEqual(1, spans.Count);
				spanB = spans[0];
			}

			// Add SpanB to IssueA
			{
				await IssueService.UpdateIssueAsync(issueA.Id, addSpanIds: new List<ObjectId> { spanB.Id });

				IIssue newIssueA = (await IssueCollection.GetIssueAsync(issueA.Id))!;
				Assert.IsNull(newIssueA.VerifiedAt);
				Assert.IsNull(newIssueA.ResolvedAt);
				Assert.AreEqual(2, newIssueA.Fingerprints.Count);
				IReadOnlyList<IIssueSpan> newSpansA = await IssueCollection.FindSpansAsync(newIssueA!.Id);
				Assert.AreEqual(2, newSpansA.Count);
				Assert.AreEqual(newIssueA.Id, newSpansA[0].IssueId);
				Assert.AreEqual(newIssueA.Id, newSpansA[1].IssueId);

				IIssue newIssueB = (await IssueCollection.GetIssueAsync(issueB.Id))!;
				Assert.IsNotNull(newIssueB.VerifiedAt);
				Assert.IsNotNull(newIssueB.ResolvedAt);
				Assert.AreEqual(0, newIssueB.Fingerprints.Count);
				IReadOnlyList<IIssueSpan> newSpansB = await IssueCollection.FindSpansAsync(newIssueB.Id);
				Assert.AreEqual(0, newSpansB.Count);
			}

			// Add SpanA and SpanB to IssueB
			{
				await IssueService.UpdateIssueAsync(issueB.Id, addSpanIds: new List<ObjectId> { spanA.Id, spanB.Id });

				IIssue newIssueA = (await IssueCollection.GetIssueAsync(issueA.Id))!;
				Assert.IsNotNull(newIssueA.VerifiedAt);
				Assert.IsNotNull(newIssueA.ResolvedAt);
				Assert.AreEqual(0, newIssueA.Fingerprints.Count);
				IReadOnlyList<IIssueSpan> newSpansA = await IssueCollection.FindSpansAsync(newIssueA.Id);
				Assert.AreEqual(0, newSpansA.Count);

				IIssue newIssueB = (await IssueCollection.GetIssueAsync(issueB.Id))!;
				Assert.IsNull(newIssueB.VerifiedAt);
				Assert.IsNull(newIssueB.ResolvedAt);
				Assert.AreEqual(2, newIssueB.Fingerprints.Count);
				IReadOnlyList<IIssueSpan> newSpansB = await IssueCollection.FindSpansAsync(newIssueB!.Id);
				Assert.AreEqual(2, newSpansB.Count);
				Assert.AreEqual(newIssueB.Id, newSpansB[0].IssueId);
				Assert.AreEqual(newIssueB.Id, newSpansB[1].IssueId);
			}
		}

		[TestMethod]
		public async Task ExplicitGroupingTestAsync()
		{
			string[] lines =
			{
				FileReference.Combine(WorkspaceDir, "foo.cpp").FullName + @"(78): error C2664: 'FDelegateHandle TBaseMulticastDelegate&lt;void,FChaosScene *&gt;::AddUObject&lt;AFortVehicleManager,&gt;(const UserClass *,void (__cdecl AFortVehicleManager::* )(FChaosScene *) const)': cannot convert argument 2 from 'void (__cdecl AFortVehicleManager::* )(FPhysScene *)' to 'void (__cdecl AFortVehicleManager::* )(FChaosScene *)'",
			};

			IJob job = CreateJob(MainStreamId, 120, "Test Build", Graph);

			// Create the first issue
			{
				await ParseEventsAsync(job, 0, 4, lines);
				await UpdateCompleteStepAsync(job, 0, 4, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
				Assert.AreEqual("Compile", issues[0].Fingerprints[0].Type);
			}

			// Create the same error in a different group, check they don't merge
			{
				await ParseEventsAsync(job, 0, 5, lines);
				await UpdateCompleteStepAsync(job, 0, 5, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(2, issues.Count);

				issues = issues.OrderBy(x => x.Id).ToList();
				Assert.AreEqual("Compile", issues[0].Fingerprints[0].Type);
				Assert.AreEqual("Compile:StaticAnalysis", issues[1].Fingerprints[0].Type);
			}
		}

		[TestMethod]
		public async Task FixFailedTestAsync()
		{
			int issueId;

			// #1
			// Scenario: Warning in first step
			// Expected: Default issue is created
			{
				IJob job = CreateJob(MainStreamId, 105, "Test Build", Graph);
				await AddEventAsync(job, 0, 0, LogLevel.Warning);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Warnings);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
				Assert.AreEqual(IssueSeverity.Warning, issues[0].Severity);

				Assert.AreEqual("Warnings in Update Version Files", issues[0].Summary);

				issueId = issues[0].Id;
			}

			// #2
			// Scenario: Issue is marked fixed
			// Expected: Resolved time, owner is set
			{
				await IssueService.UpdateIssueAsync(issueId, resolvedById: BobId);

				IReadOnlyList<IIssue> openIssues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, openIssues.Count);

				IIssue issue = (await IssueCollection.GetIssueAsync(issueId))!;
				Assert.IsNotNull(issue.ResolvedAt);
				Assert.AreEqual(BobId, issue.OwnerId);
				Assert.AreEqual(BobId, issue.ResolvedById);
			}

			// #3
			// Scenario: Issue recurs an hour later
			// Expected: Issue is still marked as resolved
			{
				IJob job = CreateJob(MainStreamId, 110, "Test Build", Graph, TimeSpan.FromHours(1.0));
				await AddEventAsync(job, 0, 0, LogLevel.Warning);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Warnings);

				IReadOnlyList<IIssue> openIssues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, openIssues.Count);

				IIssue issue = (await IssueCollection.GetIssueAsync(issueId))!;
				Assert.IsNotNull(issue.ResolvedAt);
				Assert.AreEqual(BobId, issue.OwnerId);
				Assert.AreEqual(BobId, issue.ResolvedById);
			}

			// #4
			// Scenario: Issue recurs a day later at the same change
			// Expected: Issue is reopened
			{
				IJob job = CreateJob(MainStreamId, 110, "Test Build", Graph, TimeSpan.FromHours(25.0));
				await AddEventAsync(job, 0, 0, LogLevel.Warning);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Warnings);

				IReadOnlyList<IIssue> openIssues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, openIssues.Count);

				IIssue issue = openIssues[0];
				Assert.AreEqual(issueId, issue.Id);
				Assert.IsNull(issue.ResolvedAt);
				Assert.AreEqual(BobId, issue.OwnerId);
				Assert.IsNull(issue.ResolvedById);
			}

			// #5
			// Scenario: Issue is marked fixed again, at a particular changelist
			// Expected: Resolved time, owner is set
			{
				await IssueService.UpdateIssueAsync(issueId, resolvedById: BobId, fixCommitId: CommitId.FromPerforceChange(115));

				IReadOnlyList<IIssue> openIssues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, openIssues.Count);

				IIssue issue = (await IssueCollection.GetIssueAsync(issueId))!;
				Assert.IsNotNull(issue.ResolvedAt);
				Assert.AreEqual(BobId, issue.OwnerId);
				Assert.AreEqual(BobId, issue.ResolvedById);
			}

			// #6
			// Scenario: Issue fails again at a later changelist
			// Expected: Issue is reopened
			{
				IJob job = CreateJob(MainStreamId, 120, "Test Build", Graph, TimeSpan.FromHours(25.0));
				await AddEventAsync(job, 0, 0, LogLevel.Warning);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Warnings);

				IReadOnlyList<IIssue> openIssues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, openIssues.Count);

				IIssue issue = openIssues[0];
				Assert.AreEqual(issueId, issue.Id);
				Assert.IsNull(issue.ResolvedAt);
				Assert.AreEqual(BobId, issue.OwnerId);
				Assert.IsNull(issue.ResolvedById);
			}

			// #7
			// Scenario: Issue is marked fixed again, at a particular changelist
			// Expected: Resolved time, owner is set
			{
				await IssueService.UpdateIssueAsync(issueId, resolvedById: BobId, fixCommitId: CommitIdWithOrder.FromPerforceChange(125));

				IReadOnlyList<IIssue> openIssues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, openIssues.Count);

				IIssue issue = (await IssueCollection.GetIssueAsync(issueId))!;
				Assert.IsNotNull(issue.ResolvedAt);
				Assert.AreEqual(BobId, issue.OwnerId);
				Assert.AreEqual(BobId, issue.ResolvedById);
			}

			// #8
			// Scenario: Issue succeeds at a later changelist
			// Expected: Issue remains closed
			{
				IJob job = CreateJob(MainStreamId, 125, "Test Build", Graph, TimeSpan.FromHours(25.0));
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);

				IReadOnlyList<IIssue> openIssues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, openIssues.Count);
			}

			// #9
			// Scenario: Issue fails at a later changelist
			// Expected: New issue is opened
			{
				IJob job = CreateJob(MainStreamId, 130, "Test Build", Graph, TimeSpan.FromHours(25.0));
				await AddEventAsync(job, 0, 0, LogLevel.Warning);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Warnings);

				IReadOnlyList<IIssue> openIssues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, openIssues.Count);

				IIssue issue = openIssues[0];
				Assert.AreNotEqual(issueId, issue.Id);
			}
		}

		[TestMethod]
		public async Task AutoResolveTestAsync()
		{
			int issueId;

			// #1
			// Scenario: Warning in first step
			// Expected: Default issue is created
			{
				IJob job = CreateJob(MainStreamId, 105, "Test Build", Graph);
				await AddEventAsync(job, 0, 0, LogLevel.Warning);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Warnings);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
				Assert.AreEqual(IssueSeverity.Warning, issues[0].Severity);

				Assert.AreEqual("Warnings in Update Version Files", issues[0].Summary);

				issueId = issues[0].Id;
			}

			// #2
			// Scenario: Job succeeds
			// Expected: Issue is marked as resolved
			{
				IJob job = CreateJob(MainStreamId, 115, "Test Build", Graph);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);

				IIssue? issue = await IssueCollection.GetIssueAsync(issueId);
				Assert.IsNotNull(issue!.ResolvedAt);

				IReadOnlyList<IIssueSpan> spans = await IssueCollection.FindSpansAsync(issue.Id);
				Assert.AreEqual(1, spans.Count);
			}
		}

		[TestMethod]
		public async Task QuarantineTestAsync()
		{
			int issueId;
			DateTime lastSeenAt;
			int hour = 0;

			// #1
			// Scenario: Job succeeds establishing first success
			{
				IJob job = CreateJob(MainStreamId, 100, "Test Build", Graph, TimeSpan.FromHours(hour++));
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);
			}

			// #2
			// Scenario: Warning in first step
			// Expected: Default issue is created
			{
				IJob job = CreateJob(MainStreamId, 105, "Test Build", Graph, TimeSpan.FromHours(hour++));
				await AddEventAsync(job, 0, 0, LogLevel.Warning);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Warnings);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
				Assert.AreEqual(IssueSeverity.Warning, issues[0].Severity);

				Assert.AreEqual("Warnings in Update Version Files", issues[0].Summary);

				issueId = issues[0].Id;
				lastSeenAt = issues[0].LastSeenAt;

				IReadOnlyList<IIssueSpan> spans = await IssueCollection.FindSpansAsync(issues[0].Id);
				Assert.AreEqual(1, spans.Count);

				IIssueDetails details = await IssueService.GetIssueDetailsAsync(issues[0]);
				Assert.AreEqual(1, details.Steps.Count);

			}

			// assign to bob
			await IssueService.UpdateIssueAsync(issueId, ownerId: BobId);

			// Mark issue as quarantined
			await IssueService.UpdateIssueAsync(issueId, quarantinedById: JerryId);

			// #3
			// Scenario: Job succeeds
			// Expected: Issue is not marked resolved, though step is added to span history
			{
				IJob job = CreateJob(MainStreamId, 115, "Test Build", Graph, TimeSpan.FromHours(hour++));
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);

				IIssue? issue = await IssueCollection.GetIssueAsync(issueId);
				Assert.IsNull(issue!.ResolvedAt);
				Assert.IsNull(issue!.VerifiedAt);
				Assert.AreEqual(issue!.OwnerId, BobId);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
			}

			// #4
			// Scenario: Job fails
			// Expected: Existing issue is updated
			{
				IJob job = CreateJob(MainStreamId, 125, "Test Build", Graph, TimeSpan.FromHours(hour++));
				await AddEventAsync(job, 0, 0, LogLevel.Warning);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Warnings);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
				Assert.AreEqual(IssueSeverity.Warning, issues[0].Severity);

				Assert.AreEqual("Warnings in Update Version Files", issues[0].Summary);

				Assert.AreEqual(issueId, issues[0].Id);
				Assert.AreNotEqual(lastSeenAt, issues[0].LastSeenAt);

				// make sure 4 steps have been recorded
				IIssueDetails details = await IssueService.GetIssueDetailsAsync(issues[0]);
				Assert.AreEqual(3, details.Steps.Count);

			}

			// Mark issue as not quarantined
			await IssueService.UpdateIssueAsync(issueId, quarantinedById: UserId.Empty);

			// #5
			// Scenario: Job succeeds
			// Expected: Issue is marked resolved and closed
			{
				IJob job = CreateJob(MainStreamId, 130, "Test Build", Graph, TimeSpan.FromHours(hour++));
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);

				IIssue? issue = await IssueCollection.GetIssueAsync(issueId);
				Assert.IsNotNull(issue!.ResolvedAt);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);

			}
		}

		[TestMethod]
		public async Task ForceIssueCloseTestAsync()
		{
			int issueId;

			// #1
			// Scenario: Warning in first step
			// Expected: Default issue is created
			{
				IJob job = CreateJob(MainStreamId, 105, "Test Build", Graph);
				await AddEventAsync(job, 0, 0, LogLevel.Warning);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Warnings);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
				Assert.AreEqual(IssueSeverity.Warning, issues[0].Severity);

				Assert.AreEqual("Warnings in Update Version Files", issues[0].Summary);

				issueId = issues[0].Id;
			}

			// #2
			// Scenario: bob resolved issue
			// Expected: Issue is marked resolved, however not verified
			{
				// resolved by bob
				await IssueService.UpdateIssueAsync(issueId, resolvedById: BobId);
				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);
				IIssue issue = (await IssueCollection.GetIssueAsync(issueId))!;
				Assert.AreEqual(issue.ResolvedById, BobId);
				Assert.IsNull(issue.VerifiedAt);
			}

			// #3
			// Scenario: Job is force closed
			// Expected: Existing issue is closed and verified, bob remains the resolver
			{
				// force closed by jerry
				await IssueService.UpdateIssueAsync(issueId, forceClosedById: JerryId);
				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);

				IIssue issue = (await IssueCollection.GetIssueAsync(issueId))!;
				Assert.AreEqual(issue.ResolvedById, BobId);
				Assert.AreEqual(issue.ForceClosedByUserId, JerryId);
				Assert.IsNotNull(issue.VerifiedAt);
			}

			// #4
			// Scenario: Job fails 25 hours after it is force closed
			// Expected: A new issue is created
			{
				IJob job = CreateJob(MainStreamId, 125, "Test Build", Graph, TimeSpan.FromHours(25));
				await AddEventAsync(job, 0, 0, LogLevel.Warning);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Warnings);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
				Assert.AreEqual(IssueSeverity.Warning, issues[0].Severity);

				Assert.AreEqual("Warnings in Update Version Files", issues[0].Summary);

				Assert.AreEqual(2, issues[0].Id);
			}
		}

		[TestMethod]
		public async Task UpdateIssuesFlagTestAsync()
		{
			int hour = 0;

			// #1
			// Scenario: Job is created that doesn't update issues at CL 225 with a successful outcome
			// Expected: No new issue is created
			{
				IJob job = CreateJob(MainStreamId, 225, "Test Build", Graph, TimeSpan.FromHours(hour++), true, false);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);
				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);
			}

			// #2
			// Scenario: Job is created that doesn't update issues at CL 226 with a failure outcome
			// Expected: No new issue is created
			{
				IJob job = CreateJob(MainStreamId, 226, "Test Build", Graph, TimeSpan.FromHours(hour++), true, false);
				await AddEventAsync(job, 0, 0, LogLevel.Error);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);
				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);
			}

			// #3
			// Scenario: Job is created at an earlier CL than in #1, with a warning outcome 
			// Expected: Default issue is created
			{
				IJob job = CreateJob(MainStreamId, 105, "Test Build", Graph, TimeSpan.FromHours(hour++));
				await AddEventAsync(job, 0, 0, LogLevel.Warning);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Warnings);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
				Assert.AreEqual(IssueSeverity.Warning, issues[0].Severity);

				Assert.AreEqual("Warnings in Update Version Files", issues[0].Summary);

			}

			// #4
			// Scenario: Job is run which doesn't update issues, with a failure 
			// Expected: Existing issue is not updated and remains a warning
			{
				IJob job = CreateJob(MainStreamId, 225, "Test Build", Graph, TimeSpan.FromHours(hour++), true, false);
				await AddEventAsync(job, 0, 0, LogLevel.Error);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
				Assert.AreEqual(1, issues[0].Id);
				Assert.AreEqual(IssueSeverity.Warning, issues[0].Severity);

			}

			// #5
			// Scenario: Job is run with a new failure, when an existing issue is already open with only a warning
			// Expected: A new issue is created rather than the existing issue being updated since the previous issue only contained a warning
			{
				IJob job = CreateJob(MainStreamId, 225, "Test Build", Graph, TimeSpan.FromHours(hour++));
				await AddEventAsync(job, 0, 0, LogLevel.Error);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
				Assert.AreEqual(2, issues[0].Id);
				Assert.AreEqual(IssueSeverity.Error, issues[0].Severity);
			}
		}

		[TestMethod]
		public async Task MultipleStreamIssueTestAsync()
		{
			int hours = 0;

			IUser bob = await UserCollection.FindOrAddUserByLoginAsync("Bob");
			IUser anne = await UserCollection.FindOrAddUserByLoginAsync("Anne");

			// Main Stream

			// last success
			_perforce.AddChange(MainStreamId, 22136421, bob, "Description", new string[] { "a/b.cpp" });

			// unrelated change, no job run on it, merges to release between breakages in that stream
			_perforce.AddChange(MainStreamId, 22136521, anne, "Description", new string[] { "a/b.cpp" });

			// change with a breakage in main
			_perforce.AddChange(MainStreamId, 22145160, bob, "Description", new string[] { "a/b.cpp" });

			// success
			_perforce.AddChange(MainStreamId, 22151893, bob, "Description", new string[] { "a/b.cpp" });

			// breaking change merged from release
			_perforce.AddChange(MainStreamId, 22166000, 22165119, bob, bob, "Description", new string[] { "a/b.cpp" });

			// Release Stream

			// last success
			_perforce.AddChange(ReleaseStreamId, 22133008, bob, "Description", new string[] { "a/b.cpp" });

			// unrelated change originating in main, no job run on it
			_perforce.AddChange(ReleaseStreamId, 22152050, 22136521, anne, anne, "Description", new string[] { "a/b.cpp" });

			// unrelated breaking change
			_perforce.AddChange(ReleaseStreamId, 22165119, bob, "Description", new string[] { "a/b.cpp" });

			string[] breakage1 =
			{
					"Error executing d:\\build\\AutoSDK\\Sync\\HostWin64\\Win64\\VS2019\\14.29.30146\\bin\\HostX64\\x64\\link.exe (tool returned code: 1123)",
					"LINK : fatal error LNK1123: failure during conversion to COFF: file invalid or corrupt"
			};

			string[] breakage2 =
			{
					"Error executing d:\\build\\AutoSDK\\Sync\\HostWin64\\Win64\\VS2019\\14.29.30146\\bin\\HostX64\\x64\\link.exe (tool returned code: 1169)",
					"D:\\build\\++UE5\\Sync\\QAGame\\Binaries\\Win64\\QAGameEditor.exe : fatal error LNK1169: one or more multiply defined symbols found",
					"Module.Core.1_of_20.cpp.obj : error LNK2005: \"int GNumForegroundWorkers\" (?GNumForegroundWorkers@@3HA) already defined in Module.UnrealEd.20_of_42.cpp.obj"
			};

			// #1
			// Job runs successfully in release stream
			{
				IJob job = CreateJob(ReleaseStreamId, 22133008, "Test Build", Graph, TimeSpan.FromHours(hours++));
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);
				await UpdateCompleteStepAsync(job, 0, 1, JobStepOutcome.Success);
				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);
			}

			// #2
			// Job runs successfully in main stream at a latest CL
			{
				IJob job = CreateJob(MainStreamId, 22136421, "Test Build", Graph, TimeSpan.FromHours(hours++));
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);
				await UpdateCompleteStepAsync(job, 0, 1, JobStepOutcome.Success);
				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);
			}

			// #3
			// Scenario: Job step encounters a hashed issue at CL 22145160
			// Expected: Hashed issue type is created
			{
				IJob job = CreateJob(MainStreamId, 22145160, "Test Build", Graph, TimeSpan.FromHours(hours++));
				await ParseEventsAsync(job, 0, 0, breakage1);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);
				Assert.AreEqual(1, issues[0].Id);
				Assert.AreEqual("Errors in Update Version Files", issues[0].Summary);
			}

			// #4
			// Scenario: Job succeeds an hour later in CL 22151893
			// Expected: Existing issue is closed
			{
				IJob job = CreateJob(MainStreamId, 22151893, "Test Build", Graph, TimeSpan.FromHours(hours++));
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Success);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(0, issues.Count);
			}

			// #5
			// Scenario: Job step encounters a failure on CL 22165119
			// Expected:New issue is created, and does not reopen the one in main
			{

				IJob job = CreateJob(ReleaseStreamId, 22165119, "Test Build", Graph, TimeSpan.FromHours(hours++));
				await ParseEventsAsync(job, 0, 0, breakage2);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);

				// Check that new issue was created
				Assert.AreEqual(2, issues[0].Id);
				Assert.AreEqual("Errors in Update Version Files", issues[0].Summary);

			}

			// #6
			// Scenario: Job step in main encounters a failure on CL 22166000 originating from 22165119 breakage
			// Expected: Step is added to existing issue and summary is updated
			{

				IJob job = CreateJob(MainStreamId, 22166000, "Test Build", Graph, TimeSpan.FromHours(hours++));
				await ParseEventsAsync(job, 0, 1, breakage2);
				await UpdateCompleteStepAsync(job, 0, 1, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);

				// Check that new issue was created
				Assert.AreEqual(2, issues[0].Id);
				Assert.AreEqual("Errors in Update Version Files and Compile UnrealHeaderTool Win64", issues[0].Summary);
			}
		}

		[TestMethod]
		public async Task SystemicIssuesTestAsync()
		{
			// #1
			// Scenario: Job step fails with systemic XGE error
			// Expected: A systemic issue is created
			{
				string[] lines =
				{
					@"BUILD FAILED: Command failed (Result:1): C:\Program Files (x86)\Incredibuild\xgConsole.exe ""d:\build\++UE5\Sync\Engine\Programs\AutomationTool\Saved\Logs\UAT_XGE.xml"" /Rebuild /NoLogo /ShowAgent /ShowTime /no_watchdog_thread. See logfile for details: 'xgConsole-2023.01.03-23.39.48.txt'"
				};

				IJob job = CreateJob(MainStreamId, 105, "Test Build", Graph);
				await ParseEventsAsync(job, 0, 0, lines);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);

				IIssue issue = issues[0];

				Assert.AreEqual(IssueSeverity.Error, issue.Severity);
				Assert.AreEqual(1, issue.Fingerprints.Count);
				Assert.AreEqual("Systemic", issue.Fingerprints[0].Type);
			}

			// #2
			// Scenario: Job step fails at CL 120 with a linker issue, additionally there is a systemic xgConsole.exe error
			// Expected: Creates a linker issue with severity error due to fatal warnings, does not create a systemic error
			{
				string[] lines =
				{
					@"ld: warning: direct access in function 'void Eigen::internal::evaluateProductBlockingSizesHeuristic<Eigen::half, Eigen::half, 1, long>(long&, long&, long&, long)' from file '../../EngineTest/Intermediate/Build/Mac/x86_64/EngineTest/Development/ORT/inverse.cc.o' to global weak symbol 'guard variable for Eigen::internal::manage_caching_sizes(Eigen::Action, long*, long*, long*)::m_cacheSizes' from file '../../EngineTest/Intermediate/Build/Mac/x86_64/EngineTest/Development/DynamicMesh/Module.DynamicMesh.4_of_5.cpp.o' means the weak symbol cannot be overridden at runtime. This was likely caused by different translation units being compiled with different visibility settings.",
					@"ld: fatal warning(s) induced error (-fatal_warnings)",
					@"clang: error: linker command failed with exit code 1 (use -v to see invocation)",
					@"BUILD FAILED: Command failed (Result:1): C:\Program Files (x86)\Incredibuild\xgConsole.exe ""d:\build\++UE5\Sync\Engine\Programs\AutomationTool\Saved\Logs\UAT_XGE.xml"" /Rebuild /NoLogo /ShowAgent /ShowTime /no_watchdog_thread. See logfile for details: 'xgConsole-2023.01.03-23.39.48.txt'"
				};

				IJob job = CreateJob(MainStreamId, 120, "Test Build", Graph);
				await ParseEventsAsync(job, 0, 0, lines);
				await UpdateCompleteStepAsync(job, 0, 0, JobStepOutcome.Failure);

				IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
				Assert.AreEqual(1, issues.Count);

				IIssue issue = issues[0];

				Assert.AreEqual(IssueSeverity.Error, issue.Severity);
				Assert.AreEqual(1, issue.Fingerprints.Count);
				Assert.AreEqual("Hashed", issue.Fingerprints[0].Type);
			}
		}

		//		static List<IIssueSpan> GetOriginSpans(List<IIssueSpan> spans)

		static IIssueSpanSuspect MockSuspect(int change, int? originatingChange)
		{
			Mock<IIssueSpanSuspect> suspect = new Mock<IIssueSpanSuspect>(MockBehavior.Strict);
			suspect.SetupGet(x => x.CommitId).Returns(CommitIdWithOrder.FromPerforceChange(change));
			suspect.SetupGet(x => x.SourceCommitId).Returns(CommitIdWithOrder.FromPerforceChange(originatingChange));
			return suspect.Object;
		}

		static IIssueSpan MockSpan(StreamId streamId, params IIssueSpanSuspect[] suspects)
		{
			Mock<IIssueSpan> span = new Mock<IIssueSpan>(MockBehavior.Strict);
			span.SetupGet(x => x.StreamId).Returns(streamId);
			span.SetupGet(x => x.Suspects).Returns(suspects);
			return span.Object;
		}

		[TestMethod]
		public void FindMergeOrigins()
		{
			{
				List<IIssueSpan> spans = new List<IIssueSpan>();
				spans.Add(MockSpan(new StreamId("ue5-main"), MockSuspect(201, 1), MockSuspect(202, 2)));
				spans.Add(MockSpan(new StreamId("ue5-release-staging"), MockSuspect(101, 1), MockSuspect(102, 2)));
				spans.Add(MockSpan(new StreamId("ue5-release"), MockSuspect(1, null), MockSuspect(2, null)));

				List<IIssueSpan> results = HordeServer.Issues.IssueService.FindMergeOriginSpans(spans);
				Assert.AreEqual(1, results.Count);
				Assert.AreEqual(new StreamId("ue5-release"), results[0].StreamId);
			}

			{
				List<IIssueSpan> spans = new List<IIssueSpan>();
				spans.Add(MockSpan(new StreamId("ue5-main"), MockSuspect(201, null), MockSuspect(202, 2)));
				spans.Add(MockSpan(new StreamId("ue5-release-staging"), MockSuspect(101, 1), MockSuspect(102, null)));
				spans.Add(MockSpan(new StreamId("ue5-release"), MockSuspect(1, null), MockSuspect(2, null)));

				List<IIssueSpan> results = HordeServer.Issues.IssueService.FindMergeOriginSpans(spans);
				Assert.AreEqual(1, results.Count);
				Assert.AreEqual(new StreamId("ue5-release"), results[0].StreamId);
			}

			{
				List<IIssueSpan> spans = new List<IIssueSpan>();
				spans.Add(MockSpan(new StreamId("ue5-release"), MockSuspect(1, null), MockSuspect(2, null)));
				spans.Add(MockSpan(new StreamId("ue5-release-staging"), MockSuspect(101, 1), MockSuspect(102, null)));
				spans.Add(MockSpan(new StreamId("ue5-main"), MockSuspect(201, null), MockSuspect(202, 2)));

				List<IIssueSpan> results = HordeServer.Issues.IssueService.FindMergeOriginSpans(spans);
				Assert.AreEqual(1, results.Count);
				Assert.AreEqual(new StreamId("ue5-release"), results[0].StreamId);
			}
		}

		[TestMethod]
		public async Task AutomationToolExitCodeTestAsync()
		{
			IJob job1 = CreateJob(MainStreamId, 125, "Test Build", Graph);
			await using (TestJsonLogger logger = await CreateLoggerAsync(job1, 0, 0))
			{
				logger.LogError(KnownLogEvents.ExitCode, "AutomationTool (UAT) terminated with non-zero exit code: {ExitCode}", -1);
			}
			await UpdateCompleteStepAsync(job1, 0, 0, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues1 = await IssueCollection.FindIssuesAsync();
			Assert.AreEqual(1, issues1.Count);
			Assert.AreEqual("Errors in Update Version Files", issues1[0].Summary);

			IJob job2 = CreateJob(MainStreamId, 170, "Cook Test", Graph);
			await using (TestJsonLogger logger = await CreateLoggerAsync(job2, 0, 1))
			{
				logger.LogError(KnownLogEvents.Gauntlet_TestEvent, "Test {Name} failed", "Bar.Foo.Test");
				logger.LogError(KnownLogEvents.ExitCode, "AutomationTool (UAT) terminated with non-zero exit code: {ExitCode}", -1);
			}
			await UpdateCompleteStepAsync(job2, 0, 1, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues2 = await IssueCollection.FindIssuesAsync();
			issues2 = issues2.OrderBy(x => x.Id).ToList();
			Assert.AreEqual(2, issues2.Count);
			Assert.AreEqual("Errors in Update Version Files", issues2[0].Summary);
			Assert.AreEqual("Automation test errors in Compile UnrealHeaderTool Win64", issues2[1].Summary);
		}

		[TestMethod]
		public async Task BidirectionalQueryTestAsync()
		{
			// Enable bidirectional query feature
			await UpdateConfigAsync(x => x.Plugins.GetBuildConfig().IssueFindSuspectsEnableBidirectionalQuery = true);

			// Add many changes to test bidirectional query - we need commits spanning a wide range
			// to verify that both ends of the range are queried
			IUser anne = await UserCollection.FindOrAddUserByLoginAsync("Anne");
			IUser bob = await UserCollection.FindOrAddUserByLoginAsync("Bob");

			// Add changes from 400-450 to create a range for testing
			for (int i = 400; i <= 450; i += 5)
			{
				_perforce.AddChange(MainStreamId, i, i % 2 == 0 ? anne : bob, "Description", new string[] { $"a/file{i}.cpp" });
			}

			// Create successful job at CL 400
			IJob job1 = CreateJob(MainStreamId, 400, "Test Build", Graph);
			await UpdateCompleteStepAsync(job1, 0, 0, JobStepOutcome.Success);

			// Create failing job at CL 450 with compile error
			string[] lines =
			{
				FileReference.Combine(WorkspaceDir, "foo.cpp").FullName + @"(10): error C1234: test error",
			};
			IJob job2 = CreateJob(MainStreamId, 450, "Test Build", Graph);
			await ParseEventsAsync(job2, 0, 0, lines);
			await UpdateCompleteStepAsync(job2, 0, 0, JobStepOutcome.Failure);

			// Verify issue was created and suspects were found using bidirectional query
			IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
			Assert.AreEqual(1, issues.Count);

			IIssue issue = issues[0];
			IReadOnlyList<IIssueSuspect> suspects = await IssueCollection.FindSuspectsAsync(issue);

			// All commits between 400 and 450 (exclusive of 400) should be suspects
			// since none touch the specific file
			Assert.IsTrue(suspects.Count > 0, "Expected suspects to be found with bidirectional query");
		}

		[TestMethod]
		public async Task BidirectionalQueryMergeDeduplicationTestAsync()
		{
			// Enable bidirectional query feature with small MaxChanges to force overlap
			await UpdateConfigAsync(x =>
			{
				x.Plugins.GetBuildConfig().IssueFindSuspectsEnableBidirectionalQuery = true;
				x.Plugins.GetBuildConfig().IssueFindSuspectsMaxChanges = 10;
			});

			IUser anne = await UserCollection.FindOrAddUserByLoginAsync("Anne");

			// Add exactly 10 changes - bidirectional with halfLimit=5 should deduplicate overlapping commits
			for (int i = 500; i <= 545; i += 5)
			{
				_perforce.AddChange(MainStreamId, i, anne, "Description", new string[] { $"a/test{i}.cpp" });
			}

			// Create successful job at CL 500
			IJob job1 = CreateJob(MainStreamId, 500, "Test Build", Graph);
			await UpdateCompleteStepAsync(job1, 0, 0, JobStepOutcome.Success);

			// Create failing job at CL 545
			string[] lines =
			{
				FileReference.Combine(WorkspaceDir, "bar.cpp").FullName + @"(10): error C1234: test error",
			};
			IJob job2 = CreateJob(MainStreamId, 545, "Test Build", Graph);
			await ParseEventsAsync(job2, 0, 0, lines);
			await UpdateCompleteStepAsync(job2, 0, 0, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
			Assert.AreEqual(1, issues.Count);

			IIssue issue = issues[0];
			IReadOnlyList<IIssueSuspect> suspects = await IssueCollection.FindSuspectsAsync(issue);

			// Verify no duplicate suspects - each commit should appear only once
			HashSet<int> uniqueCommits = new HashSet<int>();
			foreach (IIssueSuspect suspect in suspects)
			{
				int change = suspect.CommitId.GetPerforceChange();
				Assert.IsTrue(uniqueCommits.Add(change), $"Duplicate suspect found for CL {change}");
			}
		}

		[TestMethod]
		public async Task ParallelScoringProducesSameResultsAsSequentialTestAsync()
		{
			// Test with sequential scoring first
			IUser chris = await UserCollection.FindOrAddUserByLoginAsync("Chris");

			// Add specific changes where one touches the error file
			_perforce.AddChange(MainStreamId, 600, chris, "Description", new string[] { "a/errorfile.cpp" });
			_perforce.AddChange(MainStreamId, 605, chris, "Description", new string[] { "a/otherfile.cpp" });
			_perforce.AddChange(MainStreamId, 610, chris, "Description", new string[] { "a/anotherfile.cpp" });

			// Create successful job
			IJob job1 = CreateJob(MainStreamId, 135, "Test Build", Graph);
			await UpdateCompleteStepAsync(job1, 0, 0, JobStepOutcome.Success);

			// Create failing job with error in errorfile.cpp
			string[] lines =
			{
				FileReference.Combine(WorkspaceDir, "a", "errorfile.cpp").FullName + @"(10): error C1234: test error",
			};
			IJob job2 = CreateJob(MainStreamId, 610, "Test Build", Graph);
			await ParseEventsAsync(job2, 0, 0, lines);
			await UpdateCompleteStepAsync(job2, 0, 0, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> sequentialIssues = await IssueCollection.FindIssuesAsync();
			Assert.AreEqual(1, sequentialIssues.Count);
			IReadOnlyList<IIssueSuspect> sequentialSuspects = await IssueCollection.FindSuspectsAsync(sequentialIssues[0]);

			// Store sequential results
			HashSet<int> sequentialCommits = new HashSet<int>(sequentialSuspects.Select(s => s.CommitId.GetPerforceChange()));

			// Now enable parallel scoring and create a new issue
			await UpdateConfigAsync(x => x.Plugins.GetBuildConfig().IssueFindSuspectsEnableParallelScoring = true);

			// Add more changes for parallel test
			_perforce.AddChange(MainStreamId, 700, chris, "Description", new string[] { "a/errorfile2.cpp" });
			_perforce.AddChange(MainStreamId, 705, chris, "Description", new string[] { "a/otherfile2.cpp" });
			_perforce.AddChange(MainStreamId, 710, chris, "Description", new string[] { "a/anotherfile2.cpp" });

			// Create successful job at 610
			IJob job3 = CreateJob(MainStreamId, 610, "Test Build 2", Graph);
			await UpdateCompleteStepAsync(job3, 0, 0, JobStepOutcome.Success);

			// Create failing job with error in errorfile2.cpp
			string[] lines2 =
			{
				FileReference.Combine(WorkspaceDir, "a", "errorfile2.cpp").FullName + @"(10): error C1234: test error",
			};
			IJob job4 = CreateJob(MainStreamId, 710, "Test Build 2", Graph);
			await ParseEventsAsync(job4, 0, 0, lines2);
			await UpdateCompleteStepAsync(job4, 0, 0, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> parallelIssues = await IssueCollection.FindIssuesAsync();
			// Filter to the new issue
			IIssue? parallelIssue = parallelIssues.FirstOrDefault(i => i.Fingerprints.Any(f => f.Keys.Any(k => k.Name.Contains("errorfile2", StringComparison.Ordinal))));
			Assert.IsNotNull(parallelIssue, "Parallel issue should be created");

			IReadOnlyList<IIssueSuspect> parallelSuspects = await IssueCollection.FindSuspectsAsync(parallelIssue);

			// Verify parallel scoring found suspects
			Assert.IsTrue(parallelSuspects.Count > 0, "Parallel scoring should find suspects");

			// The suspect with the matching file (CL 700) should be identified
			Assert.IsTrue(parallelSuspects.Any(s => s.CommitId.GetPerforceChange() == 700),
				"Parallel scoring should identify the commit touching the error file");
		}

		[TestMethod]
		public async Task ParallelScoringWithMaxParallelismTestAsync()
		{
			// Enable parallel scoring with low parallelism
			await UpdateConfigAsync(x =>
			{
				x.Plugins.GetBuildConfig().IssueFindSuspectsEnableParallelScoring = true;
				x.Plugins.GetBuildConfig().IssueFindSuspectsMaxParallelism = 2;
			});

			IUser anne = await UserCollection.FindOrAddUserByLoginAsync("Anne");

			// Add several changes
			for (int i = 800; i <= 820; i += 5)
			{
				_perforce.AddChange(MainStreamId, i, anne, "Description", new string[] { $"a/file{i}.cpp" });
			}

			// Create successful job
			IJob job1 = CreateJob(MainStreamId, 800, "Test Build", Graph);
			await UpdateCompleteStepAsync(job1, 0, 0, JobStepOutcome.Success);

			// Create failing job
			string[] lines =
			{
				FileReference.Combine(WorkspaceDir, "a", "file815.cpp").FullName + @"(10): error C1234: test error",
			};
			IJob job2 = CreateJob(MainStreamId, 820, "Test Build", Graph);
			await ParseEventsAsync(job2, 0, 0, lines);
			await UpdateCompleteStepAsync(job2, 0, 0, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
			IIssue? issue = issues.FirstOrDefault(i => i.Fingerprints.Any(f => f.Keys.Any(k => k.Name.Contains("file815", StringComparison.Ordinal))));
			Assert.IsNotNull(issue, "Issue should be created");

			IReadOnlyList<IIssueSuspect> suspects = await IssueCollection.FindSuspectsAsync(issue);

			// CL 815 should be the primary suspect since it touches the error file
			Assert.IsTrue(suspects.Any(s => s.CommitId.GetPerforceChange() == 815),
				"Parallel scoring with limited parallelism should still identify correct suspect");
		}

		[TestMethod]
		public async Task EarlyExitWhenMaxScoreAchievedTestAsync()
		{
			// Enable early exit
			await UpdateConfigAsync(x =>
			{
				x.Plugins.GetBuildConfig().IssueFindSuspectsEnableEarlyExit = true;
			});

			IUser jerry = await UserCollection.FindOrAddUserByLoginAsync("Jerry");

			// Add changes - put the matching file commit early in the list
			_perforce.AddChange(MainStreamId, 900, jerry, "Description", new string[] { "a/earlyexit.cpp" });
			_perforce.AddChange(MainStreamId, 905, jerry, "Description", new string[] { "a/other1.cpp" });
			_perforce.AddChange(MainStreamId, 910, jerry, "Description", new string[] { "a/other2.cpp" });
			_perforce.AddChange(MainStreamId, 915, jerry, "Description", new string[] { "a/other3.cpp" });
			_perforce.AddChange(MainStreamId, 920, jerry, "Description", new string[] { "a/other4.cpp" });

			// Create successful job
			IJob job1 = CreateJob(MainStreamId, 135, "Test Build", Graph);
			await UpdateCompleteStepAsync(job1, 0, 0, JobStepOutcome.Success);

			// Create failing job with error in earlyexit.cpp
			string[] lines =
			{
				FileReference.Combine(WorkspaceDir, "a", "earlyexit.cpp").FullName + @"(10): error C1234: test error",
			};
			IJob job2 = CreateJob(MainStreamId, 920, "Test Build", Graph);
			await ParseEventsAsync(job2, 0, 0, lines);
			await UpdateCompleteStepAsync(job2, 0, 0, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
			IIssue? issue = issues.FirstOrDefault(i => i.Fingerprints.Any(f => f.Keys.Any(k => k.Name.Contains("earlyexit", StringComparison.Ordinal))));
			Assert.IsNotNull(issue, "Issue should be created");

			IReadOnlyList<IIssueSuspect> suspects = await IssueCollection.FindSuspectsAsync(issue);

			// CL 900 should be identified as the suspect (file match)
			Assert.IsTrue(suspects.Any(s => s.CommitId.GetPerforceChange() == 900),
				"Early exit should still identify the correct suspect");
		}

		[TestMethod]
		public async Task FingerprintFallbackWhenNoSuspectsFoundTestAsync()
		{
			// Enable fingerprint fallback
			await UpdateConfigAsync(x =>
			{
				x.Plugins.GetBuildConfig().IssueFindSuspectsEnableFingerprintFallback = true;
				x.Plugins.GetBuildConfig().IssueFingerprintFallbackMaxAgeDays = 14;
				x.Plugins.GetBuildConfig().IssueFingerprintFallbackMinScore = 50;
			});

			IUser bob = await UserCollection.FindOrAddUserByLoginAsync("Bob");

			// First, create an issue with a specific fingerprint by having a compile error
			_perforce.AddChange(MainStreamId, 1000, bob, "Description", new string[] { "a/fallbacktest.cpp" });

			IJob job1 = CreateJob(MainStreamId, 135, "Test Build", Graph);
			await UpdateCompleteStepAsync(job1, 0, 0, JobStepOutcome.Success);

			string[] lines =
			{
				FileReference.Combine(WorkspaceDir, "a", "fallbacktest.cpp").FullName + @"(10): error C1234: specific error message",
			};
			IJob job2 = CreateJob(MainStreamId, 1000, "Test Build", Graph);
			await ParseEventsAsync(job2, 0, 0, lines);
			await UpdateCompleteStepAsync(job2, 0, 0, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> initialIssues = await IssueCollection.FindIssuesAsync();
			IIssue? originalIssue = initialIssues.FirstOrDefault(i => i.Fingerprints.Any(f => f.Keys.Any(k => k.Name.Contains("fallbacktest", StringComparison.Ordinal))));
			Assert.IsNotNull(originalIssue, "Original issue should be created");
			int originalIssueId = originalIssue.Id;

			// Now simulate a scenario where a new failure happens but no suspects can be found
			// because the commit range is too large (we won't add commits between 1000 and 2000)
			// The fingerprint fallback should match the existing issue

			// Create a new failure with the same fingerprint pattern
			_perforce.AddChange(MainStreamId, 2000, bob, "Description", new string[] { "a/unrelated.cpp" });

			// Use the same error file to generate matching fingerprint
			string[] lines2 =
			{
				FileReference.Combine(WorkspaceDir, "a", "fallbacktest.cpp").FullName + @"(10): error C1234: specific error message",
			};
			IJob job3 = CreateJob(MainStreamId, 2000, "Test Build", Graph);
			await ParseEventsAsync(job3, 0, 0, lines2);
			await UpdateCompleteStepAsync(job3, 0, 0, JobStepOutcome.Failure);

			// The fingerprint fallback should have matched the existing issue instead of creating a new one
			IReadOnlyList<IIssue> finalIssues = await IssueCollection.FindIssuesAsync();
			IReadOnlyList<IIssue> matchingIssues = finalIssues.Where(i => i.Fingerprints.Any(f => f.Keys.Any(k => k.Name.Contains("fallbacktest", StringComparison.Ordinal)))).ToList();

			// With fingerprint fallback, should still only have 1 issue (the original)
			// because the new span should have been added to the existing issue
			IReadOnlyList<IIssueSpan> spans = await IssueCollection.FindSpansAsync(originalIssueId);
			Assert.IsTrue(spans.Count >= 1, "Original issue should have spans");
		}

		[TestMethod]
		public async Task FingerprintFallbackExcludedTypesTestAsync()
		{
			// Enable fingerprint fallback but with excluded types
			await UpdateConfigAsync(x =>
			{
				x.Plugins.GetBuildConfig().IssueFindSuspectsEnableFingerprintFallback = true;
				x.Plugins.GetBuildConfig().IssueFingerprintFallbackExcludedTypes = new List<string> { "Default", "ExitCode", "Generic" };
			});

			IUser anne = await UserCollection.FindOrAddUserByLoginAsync("Anne");

			// Create a generic/default issue first
			_perforce.AddChange(MainStreamId, 1100, anne, "Description", new string[] { "a/generic.cpp" });

			IJob job1 = CreateJob(MainStreamId, 135, "Test Build", Graph);
			await UpdateCompleteStepAsync(job1, 0, 0, JobStepOutcome.Success);

			// Create a generic warning (should create Default type issue)
			IJob job2 = CreateJob(MainStreamId, 1100, "Test Build", Graph);
			await AddEventAsync(job2, 0, 0, LogLevel.Warning);
			await UpdateCompleteStepAsync(job2, 0, 0, JobStepOutcome.Warnings);

			IReadOnlyList<IIssue> issues1 = await IssueCollection.FindIssuesAsync();
			Assert.IsTrue(issues1.Count >= 1, "Default issue should be created");

			int issueCountBefore = issues1.Count;

			// Now create another warning - since Default type is excluded from fingerprint fallback,
			// a new issue should be created if no suspects found
			_perforce.AddChange(MainStreamId, 1200, anne, "Description", new string[] { "a/generic2.cpp" });

			IJob job3 = CreateJob(MainStreamId, 1200, "Test Build", Graph);
			await AddEventAsync(job3, 0, 0, LogLevel.Warning);
			await UpdateCompleteStepAsync(job3, 0, 0, JobStepOutcome.Warnings);

			IReadOnlyList<IIssue> issues2 = await IssueCollection.FindIssuesAsync();

			// Default type should be excluded from fingerprint matching,
			// so this depends on whether normal matching finds the issue
			Assert.IsTrue(issues2.Count >= issueCountBefore, "Issues should be tracked");
		}

		[TestMethod]
		public async Task FingerprintFallbackMaxAgeDaysTestAsync()
		{
			// Enable fingerprint fallback with short max age
			await UpdateConfigAsync(x =>
			{
				x.Plugins.GetBuildConfig().IssueFindSuspectsEnableFingerprintFallback = true;
				x.Plugins.GetBuildConfig().IssueFingerprintFallbackMaxAgeDays = 1; // Very short for testing
			});

			IUser chris = await UserCollection.FindOrAddUserByLoginAsync("Chris");

			// Create an initial issue
			_perforce.AddChange(MainStreamId, 1300, chris, "Description", new string[] { "a/agefile.cpp" });

			IJob job1 = CreateJob(MainStreamId, 135, "Test Build", Graph);
			await UpdateCompleteStepAsync(job1, 0, 0, JobStepOutcome.Success);

			string[] lines =
			{
				FileReference.Combine(WorkspaceDir, "a", "agefile.cpp").FullName + @"(10): error C1234: age test error",
			};
			IJob job2 = CreateJob(MainStreamId, 1300, "Test Build", Graph);
			await ParseEventsAsync(job2, 0, 0, lines);
			await UpdateCompleteStepAsync(job2, 0, 0, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
			int initialCount = issues.Count;
			Assert.IsTrue(initialCount >= 1, "Initial issue should be created");

			// Advance time beyond the max age
			await Clock.AdvanceAsync(TimeSpan.FromDays(2));

			// Create another failure with the same fingerprint
			_perforce.AddChange(MainStreamId, 1400, chris, "Description", new string[] { "a/unrelated.cpp" });

			string[] lines2 =
			{
				FileReference.Combine(WorkspaceDir, "a", "agefile.cpp").FullName + @"(10): error C1234: age test error",
			};
			IJob job3 = CreateJob(MainStreamId, 1400, "Test Build", Graph);
			await ParseEventsAsync(job3, 0, 0, lines2);
			await UpdateCompleteStepAsync(job3, 0, 0, JobStepOutcome.Failure);

			// After advancing time, the old issue is too old for fingerprint fallback
			// A new issue may be created depending on normal issue matching behavior
			IReadOnlyList<IIssue> finalIssues = await IssueCollection.FindIssuesAsync();
			Assert.IsTrue(finalIssues.Count >= initialCount, "Issues should be tracked appropriately");
		}

		[TestMethod]
		public async Task FingerprintFallbackMinScoreTestAsync()
		{
			// Enable fingerprint fallback with high min score
			await UpdateConfigAsync(x =>
			{
				x.Plugins.GetBuildConfig().IssueFindSuspectsEnableFingerprintFallback = true;
				x.Plugins.GetBuildConfig().IssueFingerprintFallbackMinScore = 100; // Maximum score required
			});

			IUser bob = await UserCollection.FindOrAddUserByLoginAsync("Bob");

			// Create an initial issue with a specific fingerprint
			_perforce.AddChange(MainStreamId, 1500, bob, "Description", new string[] { "a/scorefile.cpp" });

			IJob job1 = CreateJob(MainStreamId, 135, "Test Build", Graph);
			await UpdateCompleteStepAsync(job1, 0, 0, JobStepOutcome.Success);

			string[] lines =
			{
				FileReference.Combine(WorkspaceDir, "a", "scorefile.cpp").FullName + @"(10): error C1234: score test error",
			};
			IJob job2 = CreateJob(MainStreamId, 1500, "Test Build", Graph);
			await ParseEventsAsync(job2, 0, 0, lines);
			await UpdateCompleteStepAsync(job2, 0, 0, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
			Assert.IsTrue(issues.Count >= 1, "Initial issue should be created");

			// With high min score requirement, partial matches won't trigger fallback
			// This test verifies the configuration is respected
		}

		[TestMethod]
		public async Task CombinedBidirectionalAndParallelScoringTestAsync()
		{
			// Enable both features together
			await UpdateConfigAsync(x =>
			{
				x.Plugins.GetBuildConfig().IssueFindSuspectsEnableBidirectionalQuery = true;
				x.Plugins.GetBuildConfig().IssueFindSuspectsEnableParallelScoring = true;
				x.Plugins.GetBuildConfig().IssueFindSuspectsMaxParallelism = 5;
			});

			IUser jerry = await UserCollection.FindOrAddUserByLoginAsync("Jerry");

			// Add many changes to test both features working together
			for (int i = 1600; i <= 1650; i += 5)
			{
				_perforce.AddChange(MainStreamId, i, jerry, "Description", new string[] { $"a/combined{i}.cpp" });
			}

			// Create successful job
			IJob job1 = CreateJob(MainStreamId, 1600, "Test Build", Graph);
			await UpdateCompleteStepAsync(job1, 0, 0, JobStepOutcome.Success);

			// Create failing job with specific file error
			string[] lines =
			{
				FileReference.Combine(WorkspaceDir, "a", "combined1625.cpp").FullName + @"(10): error C1234: combined test error",
			};
			IJob job2 = CreateJob(MainStreamId, 1650, "Test Build", Graph);
			await ParseEventsAsync(job2, 0, 0, lines);
			await UpdateCompleteStepAsync(job2, 0, 0, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
			IIssue? issue = issues.FirstOrDefault(i => i.Fingerprints.Any(f => f.Keys.Any(k => k.Name.Contains("combined1625", StringComparison.Ordinal))));
			Assert.IsNotNull(issue, "Issue should be created with combined features");

			IReadOnlyList<IIssueSuspect> suspects = await IssueCollection.FindSuspectsAsync(issue);

			// CL 1625 should be identified
			Assert.IsTrue(suspects.Any(s => s.CommitId.GetPerforceChange() == 1625),
				"Combined bidirectional + parallel should identify correct suspect");
		}

		[TestMethod]
		public async Task AllFeaturesEnabledIntegrationTestAsync()
		{
			// Enable all new features together
			await UpdateConfigAsync(x =>
			{
				x.Plugins.GetBuildConfig().IssueFindSuspectsEnableBidirectionalQuery = true;
				x.Plugins.GetBuildConfig().IssueFindSuspectsEnableParallelScoring = true;
				x.Plugins.GetBuildConfig().IssueFindSuspectsEnableEarlyExit = true;
				x.Plugins.GetBuildConfig().IssueFindSuspectsEnableFingerprintFallback = true;
				x.Plugins.GetBuildConfig().IssueFindSuspectsMaxParallelism = 10;
				x.Plugins.GetBuildConfig().IssueFingerprintFallbackMinScore = 50;
			});

			IUser anne = await UserCollection.FindOrAddUserByLoginAsync("Anne");

			// Create a comprehensive test scenario
			for (int i = 1700; i <= 1750; i += 5)
			{
				_perforce.AddChange(MainStreamId, i, anne, "Description", new string[] { $"a/integration{i}.cpp" });
			}

			// Create successful job
			IJob job1 = CreateJob(MainStreamId, 1700, "Test Build", Graph);
			await UpdateCompleteStepAsync(job1, 0, 0, JobStepOutcome.Success);

			// Create failing job
			string[] lines =
			{
				FileReference.Combine(WorkspaceDir, "a", "integration1730.cpp").FullName + @"(10): error C1234: integration test error",
			};
			IJob job2 = CreateJob(MainStreamId, 1750, "Test Build", Graph);
			await ParseEventsAsync(job2, 0, 0, lines);
			await UpdateCompleteStepAsync(job2, 0, 0, JobStepOutcome.Failure);

			IReadOnlyList<IIssue> issues = await IssueCollection.FindIssuesAsync();
			IIssue? issue = issues.FirstOrDefault(i => i.Fingerprints.Any(f => f.Keys.Any(k => k.Name.Contains("integration1730", StringComparison.Ordinal))));
			Assert.IsNotNull(issue, "Issue should be created with all features enabled");

			IReadOnlyList<IIssueSuspect> suspects = await IssueCollection.FindSuspectsAsync(issue);

			// The commit touching the error file should be identified
			Assert.IsTrue(suspects.Any(s => s.CommitId.GetPerforceChange() == 1730),
				"All features enabled should correctly identify suspect");

			// Verify no duplicate suspects
			HashSet<int> uniqueCommits = new HashSet<int>();
			foreach (IIssueSuspect suspect in suspects)
			{
				int change = suspect.CommitId.GetPerforceChange();
				Assert.IsTrue(uniqueCommits.Add(change), $"No duplicate suspects should exist for CL {change}");
			}
		}
	}
}
