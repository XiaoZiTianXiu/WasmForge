// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Diagnostics;
using System.Threading;
using System.Threading.Tasks;
using EpicGames.Horde.Agents.Metrics;
using HordeAgent.Services;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.VisualStudio.TestTools.UnitTesting;

namespace HordeAgent.Tests.Services;

/// <summary>
/// Inner <see cref="ISystemMetrics"/> stub whose disk reads block on a gate until released, emulating an
/// unresponsive working drive. CPU and memory reads never block. Disk read invocations are counted so a
/// test can assert how many probe threads actually entered the inner.
/// </summary>
internal sealed class HangingSystemMetrics : ISystemMetrics, IDisposable
{
	private readonly ManualResetEventSlim _gate;
	private int _workingDiskCalls;
	private int _systemDiskCalls;

	public DiskMetrics WorkingDisk { get; set; } = new() { FreeSpace = 111, TotalSize = 1000 };
	public DiskMetrics SystemDisk { get; set; } = new() { FreeSpace = 222, TotalSize = 2000 };
	public CpuMetrics? Cpu { get; set; } = new() { User = 1, System = 2, Idle = 97 };
	public MemoryMetrics? Memory { get; set; } = new() { Total = 100, Available = 50, Used = 50, UsedPercentage = 0.5f };
	public CpuTimeMetrics? CpuTime { get; set; }

	public int WorkingDiskCalls => Volatile.Read(ref _workingDiskCalls);
	public int SystemDiskCalls => Volatile.Read(ref _systemDiskCalls);

	public HangingSystemMetrics(bool startReleased)
	{
		_gate = new ManualResetEventSlim(startReleased);
	}

	public void Release() => _gate.Set();

	public CpuMetrics? GetCpu() => Cpu;
	public CpuTimeMetrics? GetCpuTime() => CpuTime;
	public MemoryMetrics? GetMemory() => Memory;

	public DiskMetrics? GetWorkingDisk()
	{
		Interlocked.Increment(ref _workingDiskCalls);
		WaitOnGate();
		return WorkingDisk;
	}

	public DiskMetrics? GetSystemDisk()
	{
		Interlocked.Increment(ref _systemDiskCalls);
		WaitOnGate();
		return SystemDisk;
	}

	private void WaitOnGate()
	{
		try
		{
			_gate.Wait();
		}
		catch (ObjectDisposedException)
		{
			// Disposed during shutdown while a leaked probe thread was still reading; treat as released
		}
	}

	public void Dispose()
	{
		// Release any leaked probe thread still blocked in a disk read so it can exit
		_gate.Set();
		_gate.Dispose();
	}
}

[TestClass]
public sealed class CachingSystemMetricsTests
{
	private static readonly TimeSpan s_fastInterval = TimeSpan.FromMilliseconds(50);
	private static readonly TimeSpan s_shortTimeout = TimeSpan.FromMilliseconds(200);
	private static readonly TimeSpan s_longCacheAge = TimeSpan.FromSeconds(10);

	[TestMethod]
	[Timeout(10000)]
	public async Task GetWorkingDisk_WhenInnerBlocks_ReturnsNullWithoutHangingAsync()
	{
		using HangingSystemMetrics inner = new(startReleased: false);
		await using CachingSystemMetrics metrics = new(inner, NullLogger.Instance, s_fastInterval, s_shortTimeout, s_longCacheAge);

		// Construction returned despite the inner blocking (the [Timeout] catches a regression to blocking),
		// and with no successful probe yet the disk reads serve null rather than a stale or bogus value.
		Assert.IsNull(metrics.GetWorkingDisk());
		Assert.IsNull(metrics.GetSystemDisk());
	}

	[TestMethod]
	[Timeout(10000)]
	public async Task GetWorkingDisk_AfterSuccessfulProbe_ReturnsInnerValueAsync()
	{
		using HangingSystemMetrics inner = new(startReleased: true)
		{
			WorkingDisk = new DiskMetrics { FreeSpace = 123, TotalSize = 456 },
			SystemDisk = new DiskMetrics { FreeSpace = 789, TotalSize = 1011 },
		};
		await using CachingSystemMetrics metrics = new(inner, NullLogger.Instance, s_fastInterval, TimeSpan.FromSeconds(2), s_longCacheAge);

		// The timeout-guarded priming probe in the constructor populated the cache
		DiskMetrics? working = metrics.GetWorkingDisk();
		DiskMetrics? system = metrics.GetSystemDisk();
		Assert.IsNotNull(working);
		Assert.AreEqual(123, working.FreeSpace);
		Assert.AreEqual(456, working.TotalSize);
		Assert.IsNotNull(system);
		Assert.AreEqual(789, system.FreeSpace);
		Assert.AreEqual(1011, system.TotalSize);
	}

	[TestMethod]
	[Timeout(10000)]
	public async Task GetWorkingDisk_RecoversAfterInnerUnblocksAsync()
	{
		using HangingSystemMetrics inner = new(startReleased: false)
		{
			WorkingDisk = new DiskMetrics { FreeSpace = 42, TotalSize = 100 },
		};
		await using CachingSystemMetrics metrics = new(inner, NullLogger.Instance, s_fastInterval, s_shortTimeout, s_longCacheAge);

		Assert.IsNull(metrics.GetWorkingDisk());

		// Drive recovers: the stuck probe returns, the single-flight guard resets and the next interval samples
		inner.Release();

		DiskMetrics? working = await WaitForNonNullAsync(() => metrics.GetWorkingDisk(), TimeSpan.FromSeconds(5));
		Assert.IsNotNull(working);
		Assert.AreEqual(42, working.FreeSpace);
		Assert.AreEqual(100, working.TotalSize);
	}

	[TestMethod]
	[Timeout(10000)]
	public async Task SustainedHang_StartsAtMostOneProbeThreadAsync()
	{
		using HangingSystemMetrics inner = new(startReleased: false);
		await using CachingSystemMetrics metrics = new(inner, NullLogger.Instance, s_fastInterval, TimeSpan.FromMilliseconds(100), s_longCacheAge);

		// Let many sampler intervals elapse while the inner stays blocked
		await Task.Delay(1000);

		// Single-flight: only the priming probe ever entered the inner; every later interval was skipped,
		// bounding leaked threads to one for the whole outage
		Assert.AreEqual(1, inner.WorkingDiskCalls);
	}

	[TestMethod]
	[Timeout(10000)]
	public async Task CpuMemoryAndCpuTime_PassThroughToInnerEvenWhileDiskHangsAsync()
	{
		CpuMetrics cpu = new() { User = 10, System = 20, Idle = 70 };
		MemoryMetrics mem = new() { Total = 16, Available = 8, Used = 8, UsedPercentage = 0.5f };
		CpuTimeMetrics cpuTime = new() { User = TimeSpan.FromSeconds(1), System = TimeSpan.FromSeconds(2), Idle = TimeSpan.FromSeconds(3) };
		using HangingSystemMetrics inner = new(startReleased: false) { Cpu = cpu, Memory = mem, CpuTime = cpuTime };
		await using CachingSystemMetrics metrics = new(inner, NullLogger.Instance, s_fastInterval, s_shortTimeout, s_longCacheAge);

		Assert.AreSame(cpu, metrics.GetCpu());
		Assert.AreSame(mem, metrics.GetMemory());
		Assert.AreSame(cpuTime, metrics.GetCpuTime());
	}

	[TestMethod]
	[Timeout(10000)]
	public async Task GetWorkingDisk_WhenCacheExpires_ReturnsNullAsync()
	{
		// Prime succeeds, but with the probe interval far longer than the cache max age no refresh runs before
		// the cached value ages out, so the decorator must stop serving it and fall back to null.
		TimeSpan shortCacheAge = TimeSpan.FromMilliseconds(100);
		TimeSpan longInterval = TimeSpan.FromSeconds(30);
		using HangingSystemMetrics inner = new(startReleased: true);
		await using CachingSystemMetrics metrics = new(inner, NullLogger.Instance, longInterval, TimeSpan.FromSeconds(2), shortCacheAge);

		Assert.IsNotNull(metrics.GetWorkingDisk());

		await Task.Delay(shortCacheAge + TimeSpan.FromMilliseconds(400));

		Assert.IsNull(metrics.GetWorkingDisk());
		Assert.IsNull(metrics.GetSystemDisk());
	}

	private static async Task<DiskMetrics?> WaitForNonNullAsync(Func<DiskMetrics?> probe, TimeSpan timeout)
	{
		Stopwatch sw = Stopwatch.StartNew();
		while (sw.Elapsed < timeout)
		{
			DiskMetrics? value = probe();
			if (value != null)
			{
				return value;
			}
			await Task.Delay(25);
		}
		return probe();
	}
}
