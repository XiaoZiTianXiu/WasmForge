// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using Microsoft.VisualStudio.TestTools.UnitTesting;

namespace EpicGames.Core.Tests;

[TestClass]
public sealed class AsyncThreadPoolWorkQueueTests : IDisposable
{
	private readonly AsyncThreadPoolWorkQueue _queue = new(4);

	public void Dispose()
	{
		_queue.Dispose();
	}

	[TestMethod]
	public async Task ExecuteEnqueuedTasksAsync()
	{
		int c = 0;
		await _queue.EnqueueAsync((_) =>
		{
			Interlocked.Increment(ref c);
			return Task.CompletedTask;
		});
		await _queue.EnqueueAsync((_) =>
		{
			Interlocked.Increment(ref c);
			return Task.CompletedTask;
		});
		await _queue.ExecuteAsync();
		Assert.AreEqual(2, c);
	}

	[TestMethod]
	public async Task ExecuteManyEnqueuedTasksAsync()
	{
		int c = 0;
		int numTasks = 100000;

		for (int i = 0; i < numTasks; i++)
		{
			await _queue.EnqueueAsync((_) =>
			{
				Interlocked.Increment(ref c);
				return Task.CompletedTask;
			});
		}

		await _queue.ExecuteAsync();
		Assert.AreEqual(numTasks, c);
	}

	[TestMethod]
	public async Task ExecuteNestedEnqueuedTasksAsync()
	{
		bool task1 = false;
		bool task2 = false;
		bool task3 = false;

		await _queue.EnqueueAsync(async (ct1) =>
		{
			await Task.Delay(10, ct1);
			await _queue.EnqueueAsync(async (ct2) =>
			{
				await Task.Delay(10, ct2);
				await _queue.EnqueueAsync(async (ct3) =>
				{
					await Task.Delay(10, ct3);
					task3 = true;
				});
				task2 = true;
			});
			task1 = true;
		});

		await _queue.ExecuteAsync();
		Assert.IsTrue(task1);
		Assert.IsTrue(task2);
		Assert.IsTrue(task3);
	}

	[TestMethod]
	public async Task ThrowingWorkItemFaultsExecuteAsync()
	{
		// A single throwing item used to fault its worker and permanently strand the queue,
		// hanging ExecuteAsync forever. It must now fault promptly and surface the exception.
		using AsyncThreadPoolWorkQueue queue = new(4);

		await queue.EnqueueAsync((_) => throw new InvalidOperationException("boom"));

		Task execute = queue.ExecuteAsync();
		Task winner = await Task.WhenAny(execute, Task.Delay(TimeSpan.FromSeconds(30)));
		Assert.AreSame(execute, winner);

		AggregateException ex = await Assert.ThrowsAsync<AggregateException>(async () => await execute);
		Assert.IsTrue(ex.Flatten().InnerExceptions.Any(x => x is InvalidOperationException { Message: "boom" }));
	}

	[TestMethod]
	public async Task AllWorkersFaultingDoesNotHangAsync()
	{
		// Reproduces the production deadlock shape: far more throwing items than workers, so every
		// worker would fault near-simultaneously. The queue must still drain and fault, not hang.
		using AsyncThreadPoolWorkQueue queue = new(4);

		for (int i = 0; i < 1000; i++)
		{
			await queue.EnqueueAsync((_) => throw new InvalidOperationException("boom"));
		}

		Task execute = queue.ExecuteAsync();
		Task winner = await Task.WhenAny(execute, Task.Delay(TimeSpan.FromSeconds(30)));
		Assert.AreSame(execute, winner);
		await Assert.ThrowsAsync<AggregateException>(async () => await execute);
	}

	[TestMethod]
	public async Task GoodItemsStillRunWhenOneItemThrowsAsync()
	{
		// A faulting item must not prevent the other already-enqueued items from running to
		// completion - the worker records the fault and keeps draining.
		using AsyncThreadPoolWorkQueue queue = new(4);

		int completed = 0;
		await queue.EnqueueAsync((_) => throw new InvalidOperationException("boom"));
		for (int i = 0; i < 100; i++)
		{
			await queue.EnqueueAsync((_) =>
			{
				Interlocked.Increment(ref completed);
				return Task.CompletedTask;
			});
		}

		await Assert.ThrowsAsync<AggregateException>(async () => await queue.ExecuteAsync());
		Assert.AreEqual(100, completed);
	}

	[TestMethod]
	public async Task ItemOwnTokenCancellationIsCollectedNotFatalAsync()
	{
		// A work item that throws OperationCanceledException from its OWN token (while the shared queue token is
		// NOT cancelled) must be collected like any other fault and must not terminate the worker early or strand
		// the remaining items. This guards the 'when (!cancellationToken.IsCancellationRequested)' filter.
		using AsyncThreadPoolWorkQueue queue = new(4);
		CancellationToken cancelledToken = new(true);

		int completed = 0;
		await queue.EnqueueAsync((_) => throw new OperationCanceledException(cancelledToken));
		for (int i = 0; i < 50; i++)
		{
			await queue.EnqueueAsync((_) =>
			{
				Interlocked.Increment(ref completed);
				return Task.CompletedTask;
			});
		}

		AggregateException ex = await Assert.ThrowsAsync<AggregateException>(async () => await queue.ExecuteAsync());
		Assert.IsTrue(ex.Flatten().InnerExceptions.Any(x => x is OperationCanceledException));
		Assert.AreEqual(50, completed);
	}

	[TestMethod]
	public async Task CancellationDuringExecuteIsObservedAsync()
	{
		// A cancelled run must terminate (throw an OperationCanceledException) rather than hang.
		using AsyncThreadPoolWorkQueue queue = new(4);
		using CancellationTokenSource cancellationSource = new();

		for (int i = 0; i < 1000; i++)
		{
			await queue.EnqueueAsync(async (ct) => await Task.Delay(TimeSpan.FromSeconds(60), ct));
		}

		cancellationSource.CancelAfter(TimeSpan.FromMilliseconds(100));

		Task execute = queue.ExecuteAsync(cancellationSource.Token);
		Task winner = await Task.WhenAny(execute, Task.Delay(TimeSpan.FromSeconds(30)));
		Assert.AreSame(execute, winner);
		await Assert.ThrowsAsync<OperationCanceledException>(async () => await execute);
	}

	[Ignore]
	[TestMethod]
	public async Task VerifyMaxConcurrencyAsync()
	{
		const int NumTasks = 10000;
		const int NumWorkers = 3;
		int c = 0;
		using AsyncThreadPoolWorkQueue queue = new(NumWorkers);

		HashSet<int> uniqueTaskIds = new(NumTasks);
		for (int i = 0; i < NumTasks; i++)
		{
			await queue.EnqueueAsync((_) =>
			{
				uniqueTaskIds.Add(Task.CurrentId!.Value);
				Interlocked.Increment(ref c);
				return Task.CompletedTask;
			});
		}

		await queue.ExecuteAsync();

		Assert.AreEqual(NumTasks, c);
		Assert.AreEqual(NumWorkers, uniqueTaskIds.Count);
	}
}

