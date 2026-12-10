// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using CommandLine;

namespace UBACloud.Agent
{
	/// <summary>
	/// Invalid agent flags or missing helper settings; the message is fit for the console.
	/// </summary>
	public sealed class AgentOptionsException : Exception
	{
		/// <summary>
		/// Creates the exception.
		/// </summary>
		public AgentOptionsException(string message) : base(message)
		{
		}
	}

	/// <summary>
	/// Settings of the <c>agent</c> subcommand. On a cloud they come from instance metadata; flags exist for tests and the dev compose.
	/// </summary>
	public sealed class AgentOptions
	{
		/// <summary>Port of the compute listener UBT connects to.</summary>
		public const int DefaultComputePort = 7000;

		/// <summary>Starts the worker as the <c>uba</c> user through the sudoers rule (plan decision 6).</summary>
		public const string DefaultWorkerCommand = "sudo -n /opt/ubacloud/bin/start-worker";

		/// <summary>Resets the helper after a lease through the sudoers rule (plan decision 6).</summary>
		public const string DefaultResetScript = "sudo -n /opt/ubacloud/bin/reset-lease.sh";

		const string Usage = "usage: ubacloud agent [--cloud gcp|aws|azure|fake] [--broker-url U] [--instance-id I (fake only)] [--compute-port P] [--advertise-ip A] [--worker-command C] [--reset-script S]";

		sealed class Flags
		{
			[Option("cloud")]
			public string? Cloud { get; set; }

			[Option("broker-url")]
			public string? BrokerUrl { get; set; }

			[Option("instance-id")]
			public string? InstanceId { get; set; }

			[Option("compute-port")]
			public int ComputePort { get; set; } = DefaultComputePort;

			[Option("advertise-ip")]
			public string? AdvertiseIp { get; set; }

			[Option("worker-command")]
			public string WorkerCommand { get; set; } = DefaultWorkerCommand;

			[Option("reset-script")]
			public string ResetScript { get; set; } = DefaultResetScript;
		}

		AgentOptions(InstanceMetadata metadata, string brokerUrl, Flags flags)
		{
			Metadata = metadata;
			BrokerUrl = brokerUrl;
			InstanceId = flags.InstanceId;
			ComputePort = flags.ComputePort;
			AdvertiseIp = flags.AdvertiseIp;
			WorkerCommand = flags.WorkerCommand;
			ResetScript = flags.ResetScript;
		}

		/// <summary>Cloud the helper runs on.</summary>
		public HelperCloud Cloud => Metadata.Cloud;

		/// <summary>Metadata reader for <see cref="Cloud"/>; source of the identity document and preemption notices.</summary>
		public InstanceMetadata Metadata { get; }

		/// <summary>Broker base URL: <c>--broker-url</c>, else the <c>ubacloud-broker-url</c> metadata key.</summary>
		public string BrokerUrl { get; }

		/// <summary>Instance id given by <c>--instance-id</c>; set only for the fake cloud.</summary>
		public string? InstanceId { get; }

		/// <summary>Port of the compute listener.</summary>
		public int ComputePort { get; }

		/// <summary>Address advertised at registration; the broker honours it only for the fake cloud.</summary>
		public string? AdvertiseIp { get; }

		/// <summary>Command line that starts <c>ubacloud worker</c>; the listener appends the worker arguments.</summary>
		public string WorkerCommand { get; }

		/// <summary>Command line run after each lease.</summary>
		public string ResetScript { get; }

		/// <summary>
		/// Parses <paramref name="args"/> (without the subcommand), detects the cloud unless <c>--cloud</c> names it, and reads missing settings from metadata.
		/// </summary>
		/// <exception cref="AgentOptionsException">Invalid flags, no cloud detected, or no broker URL.</exception>
		public static async Task<AgentOptions> ResolveAsync(IReadOnlyList<string> args, HttpClient httpClient, TimeProvider timeProvider, CancellationToken cancellationToken)
		{
			using Parser parser = new Parser(settings => settings.HelpWriter = null);
			if (parser.ParseArguments<Flags>(args) is not Parsed<Flags> parsed)
			{
				throw new AgentOptionsException(Usage);
			}
			Flags flags = parsed.Value;

			InstanceMetadata metadata = await CreateMetadataAsync(flags, httpClient, timeProvider, cancellationToken);
			if (metadata.Cloud != HelperCloud.Fake && flags.InstanceId != null)
			{
				throw new AgentOptionsException("--instance-id is only valid with --cloud fake; on a cloud the broker takes it from the identity document.");
			}

			string? brokerUrl = flags.BrokerUrl ?? await metadata.GetKeyAsync(InstanceMetadata.BrokerUrlKey, cancellationToken);
			if (String.IsNullOrEmpty(brokerUrl))
			{
				throw new AgentOptionsException($"No broker URL: set the {InstanceMetadata.BrokerUrlKey} instance metadata key or pass --broker-url.");
			}
			return new AgentOptions(metadata, brokerUrl, flags);
		}

		static async Task<InstanceMetadata> CreateMetadataAsync(Flags flags, HttpClient httpClient, TimeProvider timeProvider, CancellationToken cancellationToken)
		{
			if (flags.Cloud == null)
			{
				return await InstanceMetadata.DetectAsync(httpClient, timeProvider, cancellationToken)
					?? throw new AgentOptionsException("No cloud metadata service answered (GCP, AWS, Azure); pass --cloud fake for local runs.");
			}
			if (!Enum.TryParse(flags.Cloud, true, out HelperCloud cloud) || !Enum.IsDefined(cloud) || Char.IsDigit(flags.Cloud[0]))
			{
				throw new AgentOptionsException($"Unknown cloud '{flags.Cloud}'. {Usage}");
			}
			if (cloud == HelperCloud.Fake && String.IsNullOrEmpty(flags.InstanceId))
			{
				throw new AgentOptionsException("--cloud fake needs --instance-id.");
			}
			return new InstanceMetadata(cloud, httpClient, timeProvider, flags.InstanceId);
		}
	}
}
