// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.ComponentModel;
using System.Diagnostics;
using System.Globalization;
using System.Net;
using System.Net.Sockets;
using System.Security.Cryptography;
using System.Text;
using EpicGames.Core;
using EpicGames.Horde.Agents.Leases;
using Microsoft.Extensions.Logging;
using UBACloud.Leases;

namespace UBACloud.Agent
{
	/// <summary>
	/// The helper's compute port: validates the lease nonce UBT sends first, starts one worker per lease through the
	/// worker command and relays the connection to the worker's loopback port, then runs the reset script.
	/// One lease at a time, all for the first lease's tenant; every refused connection is closed without a reply.
	/// </summary>
	public sealed class ComputeListener : IAgentListener, IAsyncDisposable
	{
		/// <summary>Sandbox directory handed to the worker on helpers.</summary>
		public const string DefaultSandboxDir = "/var/lib/ubacloud/sandbox";

		/// <summary>Root of the per-tenant shared directories on helpers.</summary>
		public const string DefaultSharedRoot = "/var/lib/ubacloud/shared";

		/// <summary>File next to the shared root that records the tenant this helper serves, for the life of the VM.</summary>
		public const string TenantFileName = "tenant";

		static readonly TimeSpan s_nonceTimeout = TimeSpan.FromSeconds(30);
		static readonly TimeSpan s_workerStartTimeout = TimeSpan.FromSeconds(60);
		static readonly TimeSpan s_workerExitTimeout = TimeSpan.FromSeconds(30);
		static readonly TimeSpan s_resetTimeout = TimeSpan.FromMinutes(10);
		const int RelayBufferSize = 64 * 1024;

		readonly AgentOptions _options;
		readonly TimeProvider _time;
		readonly ILogger _logger;
		readonly string _sharedRoot;
		readonly string _sandboxDir;
		readonly string _signalFile;
		readonly string _tenantFile;
		readonly object _lock = new object();
		readonly CancellationTokenSource _cts = new CancellationTokenSource();
		readonly HashSet<Task> _connections = new HashSet<Task>();
		// Never pruned: a helper serves at most MaxLeasesPerHelper leases before it is recycled.
		readonly HashSet<LeaseId> _usedLeases = new HashSet<LeaseId>();

		byte[]? _secret;
		Socket? _listenSocket;
		Task _acceptTask = Task.CompletedTask;
		bool _closed;
		bool _busy;
		bool _retired;
		string? _leaseId;
		// The first lease's tenant, kept in _tenantFile across agent restarts; the shared directories are not isolated
		// from each other, so this helper serves no other.
		string? _servedTenant;

		/// <summary>
		/// Creates a listener for <see cref="AgentOptions.ComputePort"/>. The directory and signal file parameters exist for tests.
		/// A tenant file that cannot be read or holds no tenant retires the listener at once.
		/// </summary>
		public ComputeListener(AgentOptions options, TimeProvider timeProvider, ILogger logger, string sharedRoot = DefaultSharedRoot, string sandboxDir = DefaultSandboxDir, string signalFile = AgentCommand.TerminationSignalFile)
		{
			_options = options;
			_time = timeProvider;
			_logger = logger;
			_sharedRoot = sharedRoot;
			_sandboxDir = sandboxDir;
			_signalFile = signalFile;
			_tenantFile = Path.Combine(Path.GetDirectoryName(sharedRoot)!, TenantFileName);
			if (!TryReadServedTenant(out _servedTenant))
			{
				_retired = true;
				_closed = true;
			}
		}

		/// <summary>Bound TCP port once <see cref="Open"/> ran; differs from the configured port only when that is 0.</summary>
		public int Port { get; private set; }

		/// <inheritdoc/>
		public string? LeaseId
		{
			get
			{
				lock (_lock)
				{
					return _leaseId;
				}
			}
		}

		/// <inheritdoc/>
		public bool Retired
		{
			get
			{
				lock (_lock)
				{
					return _retired;
				}
			}
		}

		/// <inheritdoc/>
		public void Open(ReadOnlySpan<byte> agentSecret)
		{
			lock (_lock)
			{
				if (_closed)
				{
					return;
				}
				if (_secret != null)
				{
					CryptographicOperations.ZeroMemory(_secret);
				}
				_secret = agentSecret.ToArray();
				if (_listenSocket == null)
				{
					Socket socket = new Socket(AddressFamily.InterNetwork, SocketType.Stream, ProtocolType.Tcp);
					socket.Bind(new IPEndPoint(IPAddress.Any, _options.ComputePort));
					socket.Listen();
					_listenSocket = socket;
					Port = ((IPEndPoint)socket.LocalEndPoint!).Port;
					_acceptTask = AcceptLoopAsync(socket);
					_logger.LogInformation("Compute listener open on port {Port}", Port);
				}
			}
		}

		/// <inheritdoc/>
		public void Close()
		{
			lock (_lock)
			{
				_closed = true;
				_listenSocket?.Dispose();
				if (_secret != null)
				{
					CryptographicOperations.ZeroMemory(_secret);
					_secret = null;
				}
			}
		}

		/// <summary>Closes the listener and stops any running lease.</summary>
		public async ValueTask DisposeAsync()
		{
			Close();
			await _cts.CancelAsync();
			await _acceptTask;
			Task[] connections;
			lock (_lock)
			{
				connections = _connections.ToArray();
			}
			await Task.WhenAll(connections);
			_cts.Dispose();
		}

		async Task AcceptLoopAsync(Socket listenSocket)
		{
			for (; ; )
			{
				Socket client;
				try
				{
					client = await listenSocket.AcceptAsync(_cts.Token);
				}
				catch (Exception ex) when (ex is SocketException or ObjectDisposedException or OperationCanceledException)
				{
					return;
				}

				lock (_lock)
				{
					Task task = HandleConnectionAsync(client);
					_connections.Add(task);
					_ = task.ContinueWith(t => { lock (_lock) { _connections.Remove(t); } }, CancellationToken.None, TaskContinuationOptions.ExecuteSynchronously, TaskScheduler.Default);
				}
			}
		}

		async Task HandleConnectionAsync(Socket client)
		{
			await Task.Yield();
			using (client)
			{
				EndPoint? remote = client.RemoteEndPoint;
				byte[] nonce = new byte[LeaseCrypto.NonceLength];
				try
				{
					using CancellationTokenSource timeout = CancellationTokenSource.CreateLinkedTokenSource(_cts.Token);
					timeout.CancelAfter(s_nonceTimeout);
					if (!await client.TryReceiveMessageAsync(nonce, SocketFlags.None, timeout.Token))
					{
						return;
					}
				}
				catch (Exception ex) when (ex is SocketException or OperationCanceledException)
				{
					return;
				}

				if (!TryAccept(nonce, out string leaseId, out byte protocol, out string tenantHex, out byte[] key))
				{
					_logger.LogInformation("Refused a compute connection from {Remote}", remote);
					return;
				}

				_logger.LogInformation("Lease {LeaseId} attached from {Remote}", leaseId, remote);
				try
				{
					await RunLeaseAsync(client, key, protocol, tenantHex, _cts.Token);
				}
				catch (OperationCanceledException) when (_cts.IsCancellationRequested)
				{
				}
				catch (Exception ex)
				{
					_logger.LogWarning(ex, "Lease {LeaseId} failed", leaseId);
				}
				finally
				{
					CryptographicOperations.ZeroMemory(key);
				}

				client.Close();
				bool reset = await ResetAsync(_cts.Token);
				lock (_lock)
				{
					if (!reset)
					{
						// Leftovers of this lease would leak into the next one; the agent reports Retiring so the broker deletes the VM.
						_retired = true;
						Close();
					}
					_busy = false;
					_leaseId = null;
				}
				_logger.LogInformation("Lease {LeaseId} ended", leaseId);
			}
		}

		bool TryAccept(byte[] nonce, out string leaseId, out byte protocol, out string tenantHex, out byte[] key)
		{
			leaseId = String.Empty;
			key = Array.Empty<byte>();
			lock (_lock)
			{
				if (_closed || _busy || _secret == null
					|| !LeaseCrypto.TryParseNonce(_secret, nonce, _time.GetUtcNow(), out LeaseId id, out protocol, out tenantHex)
					|| !_usedLeases.Add(id))
				{
					protocol = 0;
					tenantHex = String.Empty;
					return false;
				}
				if (tenantHex != _servedTenant)
				{
					// Another tenant means a broker that lost its memory of this helper's tenant; the agent reports Retiring so the broker deletes the VM.
					if (_servedTenant != null)
					{
						_logger.LogWarning("Lease {LeaseId} is for another tenant; retiring this helper", id);
					}
					if (_servedTenant != null || !TryWriteServedTenant(tenantHex))
					{
						_retired = true;
						Close();
						return false;
					}
					_servedTenant = tenantHex;
				}
				key = LeaseCrypto.DeriveKey(_secret, nonce);
				leaseId = id.ToString();
				_busy = true;
				_leaseId = leaseId;
				return true;
			}
		}

		// False when the file exists but cannot be read or holds no tenant; a missing file means no lease was served yet.
		bool TryReadServedTenant(out string? tenantHex)
		{
			tenantHex = null;
			string content;
			try
			{
				content = File.ReadAllText(_tenantFile);
			}
			catch (Exception ex) when (ex is FileNotFoundException or DirectoryNotFoundException)
			{
				return true;
			}
			catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
			{
				_logger.LogError(ex, "Tenant file {TenantFile} cannot be read; retiring this helper", _tenantFile);
				return false;
			}
			if (content.Length == 0 || !content.All(Char.IsAsciiHexDigitLower))
			{
				_logger.LogError("Tenant file {TenantFile} holds no tenant; retiring this helper", _tenantFile);
				return false;
			}
			tenantHex = content;
			return true;
		}

		// Written through a renamed temporary file, so an agent restart never reads a partial tenant.
		bool TryWriteServedTenant(string tenantHex)
		{
			string temp = _tenantFile + ".tmp";
			try
			{
				using (FileStream stream = new FileStream(temp, FileMode.Create, FileAccess.Write))
				{
					stream.Write(Encoding.ASCII.GetBytes(tenantHex));
					stream.Flush(true);
				}
				File.Move(temp, _tenantFile, true);
				return true;
			}
			catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
			{
				_logger.LogError(ex, "Recording the tenant in {TenantFile} failed; retiring this helper", _tenantFile);
				return false;
			}
		}

		async Task RunLeaseAsync(Socket client, byte[] key, byte protocol, string tenantHex, CancellationToken cancellationToken)
		{
			ProcessStartInfo startInfo = CreateStartInfo(_options.WorkerCommand);
			startInfo.RedirectStandardInput = true;
			startInfo.RedirectStandardOutput = true;
			startInfo.ArgumentList.Add("--sandbox");
			startInfo.ArgumentList.Add(_sandboxDir);
			startInfo.ArgumentList.Add("--shared");
			startInfo.ArgumentList.Add(Path.Combine(_sharedRoot, tenantHex));
			startInfo.ArgumentList.Add("--cores");
			startInfo.ArgumentList.Add(Environment.ProcessorCount.ToString(CultureInfo.InvariantCulture));
			startInfo.ArgumentList.Add("--signal-file");
			startInfo.ArgumentList.Add(_signalFile);

			using Process process = Process.Start(startInfo)!;
			try
			{
				// Key and protocol go through stdin so they never appear on a command line or in an environment.
				await process.StandardInput.WriteAsync($"{Convert.ToHexStringLower(key)}\n{protocol.ToString(CultureInfo.InvariantCulture)}\n".AsMemory(), cancellationToken);
				await process.StandardInput.FlushAsync(cancellationToken);
				process.StandardInput.Close();

				int port = await ReadPortAsync(process.StandardOutput, cancellationToken);
				if (port == 0)
				{
					_logger.LogWarning("Worker did not report a port");
					return;
				}

				using Socket worker = new Socket(AddressFamily.InterNetwork, SocketType.Stream, ProtocolType.Tcp);
				await worker.ConnectAsync(IPAddress.Loopback, port, cancellationToken);
				await RelayAsync(client, worker, cancellationToken);

				using CancellationTokenSource exitTimeout = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken);
				exitTimeout.CancelAfter(s_workerExitTimeout);
				await process.WaitForExitAsync(exitTimeout.Token);
			}
			catch (OperationCanceledException) when (!cancellationToken.IsCancellationRequested)
			{
				_logger.LogWarning("Worker did not exit in time");
			}
			finally
			{
				Kill(process);
			}
		}

		static async Task<int> ReadPortAsync(StreamReader output, CancellationToken cancellationToken)
		{
			using CancellationTokenSource timeout = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken);
			timeout.CancelAfter(s_workerStartTimeout);
			try
			{
				for (string? line; (line = await output.ReadLineAsync(timeout.Token)) != null;)
				{
					if (line.StartsWith("PORT ", StringComparison.Ordinal) && Int32.TryParse(line.AsSpan(5), NumberStyles.None, CultureInfo.InvariantCulture, out int port))
					{
						return port;
					}
				}
			}
			catch (OperationCanceledException) when (!cancellationToken.IsCancellationRequested)
			{
			}
			return 0;
		}

		/// <summary>
		/// Copies bytes both ways until the worker side closes. A client half-close is forwarded and the worker's output
		/// still relayed; the worker's idle timeout bounds a client that vanished without closing.
		/// </summary>
		static async Task RelayAsync(Socket client, Socket worker, CancellationToken cancellationToken)
		{
			using CancellationTokenSource cts = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken);
			Task toWorker = PumpAsync(client, worker, cts.Token);
			Task toClient = PumpAsync(worker, client, cts.Token);
			await Task.WhenAny(toWorker, toClient);
			if (toWorker.IsCompletedSuccessfully)
			{
				await Task.WhenAny(toClient);
			}
			await cts.CancelAsync();
			try
			{
				await Task.WhenAll(toWorker, toClient);
			}
			catch (Exception ex) when (ex is SocketException or OperationCanceledException or ObjectDisposedException)
			{
			}
		}

		static async Task PumpAsync(Socket from, Socket to, CancellationToken cancellationToken)
		{
			byte[] buffer = new byte[RelayBufferSize];
			for (; ; )
			{
				int read = await from.ReceiveAsync(buffer, SocketFlags.None, cancellationToken);
				if (read == 0)
				{
					break;
				}
				await to.SendAsync(buffer.AsMemory(0, read), SocketFlags.None, cancellationToken);
			}
			try
			{
				to.Shutdown(SocketShutdown.Send);
			}
			catch (SocketException)
			{
			}
		}

		/// <summary>Runs the reset script; false when it could not run, failed or timed out.</summary>
		async Task<bool> ResetAsync(CancellationToken cancellationToken)
		{
			try
			{
				using Process process = Process.Start(CreateStartInfo(_options.ResetScript))!;
				try
				{
					using CancellationTokenSource timeout = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken);
					timeout.CancelAfter(s_resetTimeout);
					await process.WaitForExitAsync(timeout.Token);
					if (process.ExitCode != 0)
					{
						_logger.LogError("Reset script exited with {ExitCode}; retiring this helper", process.ExitCode);
						return false;
					}
					return true;
				}
				finally
				{
					Kill(process);
				}
			}
			catch (Exception ex) when (ex is Win32Exception or InvalidOperationException)
			{
				_logger.LogError(ex, "Reset script could not run; retiring this helper");
			}
			catch (OperationCanceledException) when (!cancellationToken.IsCancellationRequested)
			{
				_logger.LogError("Reset script timed out; retiring this helper");
			}
			catch (OperationCanceledException)
			{
			}
			return false;
		}

		static ProcessStartInfo CreateStartInfo(string commandLine)
		{
			string[] command = CommandLineArguments.Split(commandLine);
			ProcessStartInfo startInfo = new ProcessStartInfo(command[0]) { UseShellExecute = false };
			foreach (string argument in command.Skip(1))
			{
				startInfo.ArgumentList.Add(argument);
			}
			return startInfo;
		}

		static void Kill(Process process)
		{
			try
			{
				if (!process.HasExited)
				{
					process.Kill(true);
				}
			}
			catch (Exception ex) when (ex is Win32Exception or InvalidOperationException)
			{
				// The worker may run under another user through sudo; it exits on its own once its socket closes.
			}
		}
	}
}
