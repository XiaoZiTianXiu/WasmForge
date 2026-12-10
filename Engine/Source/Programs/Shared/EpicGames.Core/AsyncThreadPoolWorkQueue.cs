// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Threading;
using System.Threading.Channels;
using System.Threading.Tasks;

namespace EpicGames.Core;

/// <summary>
/// Allows queuing a large number of async tasks to the default thread pool
/// In contrast to <see cref="ThreadPoolWorkQueue" />, the number of concurrent workers can be set
/// </summary>
public sealed class AsyncThreadPoolWorkQueue : IDisposable
{
	/// <summary>
	/// Number of concurrent workers that will process tasks
	/// </summary>
	private readonly int _numWorkers;

	/// <summary>
	/// Number of tasks that have been enqueued but not yet finished executing. Updated atomically.
	/// A queued item is counted from the moment it is enqueued until its body (including any nested
	/// enqueues it performs) has completed. The queue is fully drained when this reaches zero, at
	/// which point the worker that observed the transition completes the channel so the remaining
	/// workers can exit their read loop.
	/// </summary>
	private int _numOutstandingTasks;

	/// <summary>
	/// Channel used as the queue for tasks
	/// </summary>
	readonly Channel<Func<CancellationToken, Task>> _tasks = Channel.CreateUnbounded<Func<CancellationToken, Task>>();

	/// <summary>
	/// Constructor
	/// </summary>
	/// <param name="numWorkers">Number of concurrent workers executing tasks</param>
	public AsyncThreadPoolWorkQueue(int numWorkers)
	{
		_numWorkers = numWorkers;
	}

	/// <summary>
	/// Dispose
	/// </summary>
	public void Dispose()
	{
		// Nothing to dispose. The channel does not hold unmanaged resources and completion is
		// driven by ExecuteAsync/WorkerAsync. Kept for source compatibility with `using` callers.
	}

	/// <summary>
	/// Enqueue a task to be executed
	/// </summary>
	/// <param name="task"></param>
	public async Task EnqueueAsync(Func<CancellationToken, Task> task)
	{
		// Count the item before it is written so the running task that enqueued it cannot decrement
		// the outstanding count to zero (and complete the channel) before this item is visible.
		Interlocked.Increment(ref _numOutstandingTasks);
		await _tasks.Writer.WriteAsync(task);
	}

	/// <summary>
	/// Execute all enqueued tasks
	/// In contrast to Parallel.ForEachAsync, new tasks can be enqueued during execution.
	/// If any work item throws, the queue still drains to completion and the exception(s) are
	/// surfaced as an <see cref="AggregateException"/> rather than being swallowed - and the call
	/// never hangs, even when every worker faults.
	/// </summary>
	/// <param name="cancellationToken">Cancellation token</param>
	public async Task ExecuteAsync(CancellationToken cancellationToken = default)
	{
		// Fenced read so this is not reordered ahead of EnqueueAsync's Interlocked.Increment.
		if (Volatile.Read(ref _numOutstandingTasks) < 1)
		{
			return;
		}

		List<Task> workerTasks = new(_numWorkers);
		for (int i = 0; i < _numWorkers; i++)
		{
			workerTasks.Add(Task.Run(() => WorkerAsync(cancellationToken), cancellationToken));
		}

		try
		{
			// Workers always terminate: their read loop ends when the channel is completed (which
			// happens when the last item is drained) or throws when cancellation is requested.
			await Task.WhenAll(workerTasks);
		}
		finally
		{
			// Backstop for the cancellation / all-workers-faulted paths: make sure the channel is
			// closed so no worker is left parked in ReadAllAsync. Idempotent if already completed.
			_tasks.Writer.TryComplete();
		}
	}

	/// <summary>
	/// Worker executing tasks. Item exceptions are collected and rethrown as an
	/// <see cref="AggregateException"/> once the queue has drained, so a faulting item never causes
	/// the worker to exit early and strand the remaining (already counted) work.
	/// </summary>
	/// <param name="cancellationToken">Cancellation token</param>
	private async Task WorkerAsync(CancellationToken cancellationToken)
	{
		List<Exception>? exceptions = null;
		await foreach (Func<CancellationToken, Task> task in _tasks.Reader.ReadAllAsync(cancellationToken))
		{
			try
			{
				await task(cancellationToken);
			}
			catch (Exception ex) when (!cancellationToken.IsCancellationRequested)
			{
				// Record and keep draining. Only swallow item faults while we are not being
				// cancelled - if the shared token fires, let the exception propagate so the loop
				// unwinds promptly (ReadAllAsync will also throw on the next iteration).
				(exceptions ??= []).Add(ex);
			}
			finally
			{
				if (Interlocked.Decrement(ref _numOutstandingTasks) == 0)
				{
					// The queue is fully drained. Complete the channel so every worker's read loop
					// terminates and ExecuteAsync can return.
					_tasks.Writer.TryComplete();
				}
			}
		}

		if (exceptions != null)
		{
			throw new AggregateException(exceptions);
		}
	}
}
