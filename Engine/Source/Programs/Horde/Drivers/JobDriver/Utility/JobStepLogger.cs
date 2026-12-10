// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using EpicGames.Horde;
using EpicGames.Horde.Agents;
using EpicGames.Horde.Jobs;
using EpicGames.Horde.Logs;
using Horde.Common.Rpc;
using Microsoft.Extensions.Logging;

namespace JobDriver.Utility
{
	/// <summary>
	/// Creates <see cref="JobStepLogger"/> instances. Hides the OTel pipeline so that
	/// <see cref="JobDriver.Execution.JobExecutor"/> and its callers do not need to plumb an
	/// OpenTelemetry-specific dependency through their constructors. Concrete implementations may
	/// own a dedicated logger factory and OTel logger provider, hence the IAsyncDisposable contract.
	/// </summary>
	public interface IJobStepLoggerFactory : IAsyncDisposable
	{
		/// <summary>
		/// Create a <see cref="JobStepLogger"/> for a single job step.
		/// </summary>
		JobStepLogger Create(IHordeClient hordeClient, AgentId agentId, JobId jobId, JobStepBatchId batchId, LogId batchLogId, JobStepId stepId, LogId stepLogId, string stepName, bool? warnings, LogLevel outputLevel, ILogger localLogger, ILogger internalLogger);
	}

	/// <summary>
	/// Logger which updates the job step outcome whenever a warning or error is detected.
	/// </summary>
	public sealed class JobStepLogger : IServerLogger
	{
		/// <summary>
		/// The current outcome for this step. Updated to reflect any errors and warnings that occurred.
		/// </summary>
		public JobStepOutcome Outcome => _outcome;

		readonly IHordeClient _hordeClient;
		readonly JobId _jobId;
		readonly JobStepBatchId _jobBatchId;
		readonly JobStepId _jobStepId;
		readonly bool _warnings;

		readonly IServerLogger _serverLogger;
		readonly ILogger _localLogger;
		readonly ILogger? _otelLogger;
		readonly IDisposable? _otelScope;
		JobStepOutcome _outcome;
		Task _updateOutcomeTask;
		readonly CancellationTokenSource _cancellationSource;
		readonly ILogger _internalLogger;

		/// <summary>
		/// Constructor. Internal so all construction flows through <see cref="IJobStepLoggerFactory.Create"/>,
		/// which owns the OTel pipeline.
		/// </summary>
		internal JobStepLogger(IHordeClient hordeClient, AgentId agentId, JobId jobId, JobStepBatchId batchId, LogId batchLogId, JobStepId stepId, LogId stepLogId, string stepName, bool? warnings, LogLevel outputLevel, ILogger localLogger, ILogger internalLogger, ILoggerFactory? otelLoggerFactory)
		{
			_hordeClient = hordeClient;
			_jobId = jobId;
			_jobBatchId = batchId;
			_jobStepId = stepId;
			_warnings = warnings ?? true;
			_serverLogger = hordeClient.CreateServerLogger(stepLogId, outputLevel);
			_localLogger = localLogger;
			_outcome = JobStepOutcome.Success;
			_updateOutcomeTask = Task.CompletedTask;
			_cancellationSource = new CancellationTokenSource();
			_internalLogger = internalLogger;

			if (otelLoggerFactory != null)
			{
				_otelLogger = otelLoggerFactory.CreateLogger("JobDriver.Step");
				// The dedicated OTel-only factory does not share an external scope provider with the framework
				// logger; push the full batch + step attribute union here so every step log record carries it.
				_otelScope = _otelLogger.BeginScope(new Dictionary<string, object?>
				{
					["horde.agent.id"] = agentId.ToString(),
					["horde.lease.log_id"] = batchLogId.ToString(),
					["horde.job.id"] = jobId.ToString(),
					["horde.job.batch.id"] = batchId.ToString(),
					["horde.job.batch.step.id"] = stepId.ToString(),
					["horde.job.batch.step.name"] = stepName,
					["horde.job.batch.step.log_id"] = stepLogId.ToString(),
				});
			}
		}

		/// <inheritdoc/>
		public IDisposable? BeginScope<TState>(TState state) where TState : notnull
		{
			IDisposable? localScope = _localLogger.BeginScope(state);
			IDisposable? otelScope = _otelLogger?.BeginScope(state);
			if (otelScope == null)
			{
				return localScope;
			}
			return new CombinedScope(localScope, otelScope);
		}

		sealed class CombinedScope : IDisposable
		{
			readonly IDisposable? _a;
			readonly IDisposable? _b;

			public CombinedScope(IDisposable? a, IDisposable? b)
			{
				_a = a;
				_b = b;
			}

			public void Dispose()
			{
				_a?.Dispose();
				_b?.Dispose();
			}
		}

		/// <inheritdoc/>
		public async ValueTask DisposeAsync()
		{
			try
			{
				if (!_updateOutcomeTask.IsCompleted)
				{
					await _cancellationSource.CancelAsync();
					await _updateOutcomeTask;
					_cancellationSource.Dispose();
				}

				await _serverLogger.DisposeAsync();

				// Pop OTel scope last so any log emitted while the server logger drains still carries the
				// batch + step scope attributes.
				_otelScope?.Dispose();
			}
			catch (Exception e)
			{
				_internalLogger.LogError(e, "Error while disposing job step logger");
			}
		}

		/// <inheritdoc/>
		public bool IsEnabled(LogLevel logLevel)
			=> _serverLogger.IsEnabled(logLevel) || _localLogger.IsEnabled(logLevel) || (_otelLogger?.IsEnabled(logLevel) ?? false);

		/// <inheritdoc/>
		public void Log<TState>(LogLevel logLevel, EventId eventId, TState state, Exception? exception, Func<TState, Exception?, string> formatter)
		{
			// Downgrade warnings to information if not required
			if (logLevel == LogLevel.Warning && !_warnings)
			{
				logLevel = LogLevel.Information;

				// If this is a json log event, we need to re-encode it to pick up the new log level.
				if (state is JsonLogEvent jsonEvent)
				{
					LogEvent logEvent = LogEvent.FromState(logLevel, eventId, state, exception, formatter);
					state = (TState)(object)new JsonLogEvent(logEvent);
				}
			}

			// Optional in-process mirror (NullLogger in production); kept as a hook for tests and local diagnostics.
			_localLogger.Log<TState>(logLevel, eventId, state, exception, formatter);

			// Canonical sink: streams the record to the Horde server's log store keyed by step LogId.
			_serverLogger.Log<TState>(logLevel, eventId, state, exception, formatter);

			// Independent OTel pipeline. Lives outside the framework logger so it does not share a console
			// provider; if it did, step content would land on driver stdout, where the parent agent reparses
			// it and double-uploads via IServerLogger.
			_otelLogger?.Log<TState>(logLevel, eventId, state, exception, formatter);

			// Update the state of this job if this is an error status
			JobStepOutcome newOutcome = _outcome;
			if (logLevel == LogLevel.Error || logLevel == LogLevel.Critical)
			{
				newOutcome = JobStepOutcome.Failure;
			}
			else if (logLevel == LogLevel.Warning && Outcome != JobStepOutcome.Failure)
			{
				newOutcome = JobStepOutcome.Warnings;
			}

			// If it changed, create a new task to update the job state on the server
			if (newOutcome != _outcome)
			{
				Task prevUpdateTask = _updateOutcomeTask;
				_updateOutcomeTask = Task.Run(() => UpdateOutcomeAsync(prevUpdateTask, newOutcome, _cancellationSource.Token), _cancellationSource.Token);
				_outcome = newOutcome;
			}
		}

		/// <inheritdoc/>
		public async Task StopAsync()
		{
			await _serverLogger.StopAsync();
			await _updateOutcomeTask;
		}

		async Task UpdateOutcomeAsync(Task prevTask, JobStepOutcome newOutcome, CancellationToken cancellationToken)
		{
			// Wait for the last task to complete
			await prevTask;

			// Update the outcome of this jobstep
			try
			{
				JobRpc.JobRpcClient jobRpc = await _hordeClient.CreateGrpcClientAsync<JobRpc.JobRpcClient>(cancellationToken);
				await jobRpc.UpdateStepAsync(new RpcUpdateStepRequest(_jobId, _jobBatchId, _jobStepId, JobStepState.Unspecified, newOutcome), cancellationToken: cancellationToken);
			}
			catch (Exception ex)
			{
				_internalLogger.LogWarning(ex, "Unable to update step outcome to {NewOutcome}", Outcome);
			}
		}
	}
}
