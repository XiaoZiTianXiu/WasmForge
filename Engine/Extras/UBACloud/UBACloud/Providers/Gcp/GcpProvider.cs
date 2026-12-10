// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Concurrent;
using System.Globalization;
using System.Runtime.CompilerServices;
using System.Text.Json;
using Google.Api.Gax;
using Google.Api.Gax.Grpc;
using Google.Cloud.Compute.V1;
using Google.LongRunning;
using Grpc.Core;
using Microsoft.IdentityModel.JsonWebTokens;
using Microsoft.IdentityModel.Protocols;
using Microsoft.IdentityModel.Protocols.OpenIdConnect;
using Microsoft.IdentityModel.Tokens;
using ComputeOperation = Google.Cloud.Compute.V1.Operation;

namespace UBACloud.Providers.Gcp
{
	/// <summary>
	/// Helpers in a spot and an on-demand managed instance group of one zone. The instance name is the helper's instance id.
	/// </summary>
	public sealed class GcpProvider : IHelperProvider
	{
		const string GoogleConfigurationUrl = "https://accounts.google.com/.well-known/openid-configuration";

		const string GoogleIssuer = "https://accounts.google.com";

		static readonly TimeSpan s_stockoutWindow = TimeSpan.FromMinutes(2);
		static readonly TimeSpan s_identityFreshness = TimeSpan.FromMinutes(10);
		static readonly TimeSpan s_firewallOperationTimeout = TimeSpan.FromSeconds(20);

		readonly InstanceGroupManagersClient _groups;
		readonly InstancesClient _instances;
		readonly Lazy<FirewallsClient> _firewalls;
		readonly IConfigurationManager<OpenIdConnectConfiguration> _google;
		readonly GcpOptions _options;
		readonly string _install;
		readonly TimeProvider _time;
		readonly JsonWebTokenHandler _tokenHandler = new JsonWebTokenHandler();
		string? _network;

		// Instance name -> owning MIG (null when in neither) from the last listing; DeleteInstances needs the group.
		readonly ConcurrentDictionary<string, string?> _owners = new ConcurrentDictionary<string, string?>(StringComparer.Ordinal);

		/// <summary>
		/// Creates the provider over the generated Compute clients; the firewall client (application default credentials) and Google's signing keys load on first use.
		/// </summary>
		public GcpProvider(InstanceGroupManagersClient groups, InstancesClient instances, GcpOptions options, string install, TimeProvider time)
			: this(groups, instances, new Lazy<FirewallsClient>(() => FirewallsClient.Create()), new ConfigurationManager<OpenIdConnectConfiguration>(GoogleConfigurationUrl, new OpenIdConnectConfigurationRetriever()), options, install, time)
		{
		}

		/// <summary>
		/// Creates the provider over explicit clients and a source of Google's signing keys.
		/// </summary>
		public GcpProvider(InstanceGroupManagersClient groups, InstancesClient instances, FirewallsClient firewalls, IConfigurationManager<OpenIdConnectConfiguration> google, GcpOptions options, string install, TimeProvider time)
			: this(groups, instances, new Lazy<FirewallsClient>(firewalls), google, options, install, time)
		{
		}

		GcpProvider(InstanceGroupManagersClient groups, InstancesClient instances, Lazy<FirewallsClient> firewalls, IConfigurationManager<OpenIdConnectConfiguration> google, GcpOptions options, string install, TimeProvider time)
		{
			_groups = groups;
			_instances = instances;
			_firewalls = firewalls;
			_google = google;
			_options = options;
			_install = install;
			_time = time;
		}

		/// <inheritdoc/>
		public async Task<HelperInventory> ListAsync(CancellationToken ct)
		{
			CallSettings call = CallSettings.FromCancellationToken(ct);
			DateTimeOffset now = _time.GetUtcNow();

			Dictionary<string, Instance> instances = new Dictionary<string, Instance>(StringComparer.Ordinal);
			await foreach (Instance instance in ListInstallInstancesAsync(call, ct))
			{
				instances[instance.Name] = instance;
			}

			List<Helper> helpers = new List<Helper>();
			Dictionary<string, string?> owners = new Dictionary<string, string?>(StringComparer.Ordinal);
			foreach ((string mig, bool spot) in new[] { (_options.SpotMig, true), (_options.OnDemandMig, false) })
			{
				ListManagedInstancesInstanceGroupManagersRequest request = new ListManagedInstancesInstanceGroupManagersRequest { Project = _options.Project, Zone = _options.Zone, InstanceGroupManager = mig };
				await foreach (ManagedInstance managed in _groups.ListManagedInstancesAsync(request, call).WithCancellation(ct))
				{
					string name = NameOf(managed);
					instances.TryGetValue(name, out Instance? instance);
					helpers.Add(new Helper(name, PublicIpOf(instance), spot, CreatedOf(instance), StatusOf(managed), true));
					owners[name] = mig;
				}
			}
			foreach (Instance instance in instances.Values.Where(x => !owners.ContainsKey(x.Name)))
			{
				bool spot = String.Equals(instance.Scheduling?.ProvisioningModel, "SPOT", StringComparison.Ordinal);
				helpers.Add(new Helper(instance.Name, PublicIpOf(instance), spot, CreatedOf(instance), HelperStatus.Running, false));
				owners[instance.Name] = null;
			}

			_owners.Clear();
			foreach (KeyValuePair<string, string?> owner in owners)
			{
				_owners[owner.Key] = owner.Value;
			}

			int spotTarget = await TargetSizeAsync(_options.SpotMig, call);
			int onDemandTarget = await TargetSizeAsync(_options.OnDemandMig, call);
			bool stockout = await SpotStockedOutAsync(now, call, ct);
			return new HelperInventory(helpers, spotTarget, onDemandTarget, stockout);
		}

		/// <inheritdoc/>
		public async Task SetTargetAsync(int spot, int onDemand, CancellationToken ct)
		{
			// The resize operation is not polled: the next listing shows its effect.
			CallSettings call = CallSettings.FromCancellationToken(ct);
			await _groups.ResizeAsync(new ResizeInstanceGroupManagerRequest { Project = _options.Project, Zone = _options.Zone, InstanceGroupManager = _options.SpotMig, Size = spot }, call);
			await _groups.ResizeAsync(new ResizeInstanceGroupManagerRequest { Project = _options.Project, Zone = _options.Zone, InstanceGroupManager = _options.OnDemandMig, Size = onDemand }, call);
		}

		/// <inheritdoc/>
		public async Task DeleteAsync(string instanceId, CancellationToken ct)
		{
			if (!_owners.ContainsKey(instanceId))
			{
				await ListAsync(ct);
			}
			if (!_owners.TryGetValue(instanceId, out string? mig))
			{
				return;
			}

			CallSettings call = CallSettings.FromCancellationToken(ct);
			if (mig == null)
			{
				await _instances.DeleteAsync(new DeleteInstanceRequest { Project = _options.Project, Zone = _options.Zone, Instance = instanceId }, call);
				return;
			}

			DeleteInstancesInstanceGroupManagerRequest request = new DeleteInstancesInstanceGroupManagerRequest
			{
				Project = _options.Project,
				Zone = _options.Zone,
				InstanceGroupManager = mig,
				InstanceGroupManagersDeleteInstancesRequestResource = new InstanceGroupManagersDeleteInstancesRequest
				{
					Instances = { $"https://www.googleapis.com/compute/v1/projects/{_options.Project}/zones/{_options.Zone}/instances/{instanceId}" },
				},
			};
			await _groups.DeleteInstancesAsync(request, call);
		}

		/// <inheritdoc/>
		/// <remarks>Expects the Google-signed JWT from the metadata server's <c>identity?audience=&lt;broker URL&gt;&amp;format=full</c>; returns the instance name.</remarks>
		public async Task<string?> VerifyIdentityAsync(string token, CancellationToken ct)
		{
			if (String.IsNullOrEmpty(_options.BrokerUrl))
			{
				return null;
			}

			OpenIdConnectConfiguration google = await _google.GetConfigurationAsync(ct);
			TokenValidationParameters parameters = new TokenValidationParameters
			{
				ValidIssuer = GoogleIssuer,
				ValidAudience = _options.BrokerUrl,
				IssuerSigningKeys = google.SigningKeys,
				ValidAlgorithms = new[] { SecurityAlgorithms.RsaSha256 },
				RequireSignedTokens = true,
				// Checked below against the injected clock.
				ValidateLifetime = false,
			};
			TokenValidationResult result = await _tokenHandler.ValidateTokenAsync(token, parameters);
			if (!result.IsValid || result.SecurityToken is not JsonWebToken jwt)
			{
				return null;
			}

			DateTimeOffset now = _time.GetUtcNow();
			DateTimeOffset issuedAt = new DateTimeOffset(jwt.IssuedAt, TimeSpan.Zero);
			DateTimeOffset expires = new DateTimeOffset(jwt.ValidTo, TimeSpan.Zero);
			if (jwt.IssuedAt == System.DateTime.MinValue || now - issuedAt > s_identityFreshness || issuedAt - now > parameters.ClockSkew || expires + parameters.ClockSkew < now)
			{
				return null;
			}

			if (!TryReadComputeEngine(jwt, out string? project, out ulong instanceId) || !String.Equals(project, _options.Project, StringComparison.Ordinal))
			{
				return null;
			}

			CallSettings call = CallSettings.FromCancellationToken(ct);
			await foreach (Instance instance in ListInstallInstancesAsync(call, ct))
			{
				if (instance.Id == instanceId)
				{
					return instance.Name;
				}
			}
			return null;
		}

		/// <inheritdoc/>
		/// <remarks>One rule per client address, targeted at the install's helper tag; the expiry lives in the description.</remarks>
		public async Task AllowIpAsync(string instanceId, string cidr, DateTimeOffset until, CancellationToken ct)
		{
			CallSettings call = CallSettings.FromCancellationToken(ct);
			FirewallsClient firewalls = _firewalls.Value;
			string name = FirewallRule.Name(_install, cidr);

			Firewall? existing;
			try
			{
				existing = await firewalls.GetAsync(new GetFirewallRequest { Project = _options.Project, Firewall = name }, call);
			}
			catch (RpcException ex) when (ex.StatusCode == StatusCode.NotFound)
			{
				existing = null;
			}

			Operation<ComputeOperation, ComputeOperation> operation;
			if (existing == null)
			{
				Firewall rule = new Firewall
				{
					Name = name,
					Network = await NetworkOfAsync(instanceId, call),
					Direction = "INGRESS",
					SourceRanges = { cidr },
					TargetTags = { $"ubacloud-{_install}-helper" },
					Allowed = { new Allowed { IPProtocol = "tcp", Ports = { "7000-7001" } } },
					Description = FirewallRule.Describe(until),
				};
				operation = await firewalls.InsertAsync(new InsertFirewallRequest { Project = _options.Project, FirewallResource = rule }, call);
			}
			else if (FirewallRule.TryParseExpiry(existing.Description, out DateTimeOffset current) && current >= until)
			{
				return;
			}
			else
			{
				Firewall patch = new Firewall { Description = FirewallRule.Describe(until) };
				operation = await firewalls.PatchAsync(new PatchFirewallRequest { Project = _options.Project, Firewall = name, FirewallResource = patch }, call);
			}

			// The rule must be in force before the lease is handed to UBT; the cap keeps us inside UBT's 60 s request timeout.
			Operation<ComputeOperation, ComputeOperation> completed = await operation.PollUntilCompletedAsync(new PollSettings(Expiration.FromTimeout(s_firewallOperationTimeout), TimeSpan.FromSeconds(1)), call);
			if (completed.IsFaulted)
			{
				throw completed.Exception;
			}
		}

		/// <inheritdoc/>
		/// <remarks>Only rules named by <see cref="AllowIpAsync"/> are touched; deletions are not awaited.</remarks>
		public async Task RevokeExpiredAsync(DateTimeOffset now, CancellationToken ct)
		{
			CallSettings call = CallSettings.FromCancellationToken(ct);
			FirewallsClient firewalls = _firewalls.Value;
			ListFirewallsRequest request = new ListFirewallsRequest { Project = _options.Project, Filter = $"name eq \"{FirewallRule.NamePattern(_install)}\"" };

			List<string> expired = new List<string>();
			await foreach (Firewall rule in firewalls.ListAsync(request, call).WithCancellation(ct))
			{
				if (FirewallRule.IsOwnedName(_install, rule.Name) && FirewallRule.TryParseExpiry(rule.Description, out DateTimeOffset until) && until < now)
				{
					expired.Add(rule.Name);
				}
			}
			foreach (string name in expired)
			{
				await firewalls.DeleteAsync(new DeleteFirewallRequest { Project = _options.Project, Firewall = name }, call);
			}
		}

		// Rules go on the helpers' VPC, which Terraform names; reading it from a helper avoids another setting.
		async Task<string> NetworkOfAsync(string instanceId, CallSettings call)
		{
			if (_network == null)
			{
				Instance instance = await _instances.GetAsync(new GetInstanceRequest { Project = _options.Project, Zone = _options.Zone, Instance = instanceId }, call);
				_network = instance.NetworkInterfaces.Select(x => x.Network).FirstOrDefault(x => !String.IsNullOrEmpty(x))
					?? throw new InvalidOperationException($"Instance {instanceId} has no network interface.");
			}
			return _network;
		}

		ConfiguredCancelableAsyncEnumerable<Instance> ListInstallInstancesAsync(CallSettings call, CancellationToken ct)
		{
			ListInstancesRequest request = new ListInstancesRequest { Project = _options.Project, Zone = _options.Zone, Filter = $"labels.ubacloud-install = \"{_install}\"" };
			return _instances.ListAsync(request, call).WithCancellation(ct);
		}

		// The claims sit in the nested object google.compute_engine; instance_id is a decimal string.
		static bool TryReadComputeEngine(JsonWebToken jwt, out string? project, out ulong instanceId)
		{
			project = null;
			instanceId = 0;
			using JsonDocument payload = JsonDocument.Parse(Base64UrlEncoder.Decode(jwt.EncodedPayload));
			if (payload.RootElement.TryGetProperty("google", out JsonElement google) && google.ValueKind == JsonValueKind.Object
				&& google.TryGetProperty("compute_engine", out JsonElement computeEngine) && computeEngine.ValueKind == JsonValueKind.Object
				&& computeEngine.TryGetProperty("project_id", out JsonElement projectId) && projectId.ValueKind == JsonValueKind.String
				&& computeEngine.TryGetProperty("instance_id", out JsonElement id) && id.ValueKind == JsonValueKind.String
				&& UInt64.TryParse(id.GetString(), NumberStyles.None, CultureInfo.InvariantCulture, out instanceId))
			{
				project = projectId.GetString();
				return true;
			}
			return false;
		}

		async Task<int> TargetSizeAsync(string mig, CallSettings call)
		{
			InstanceGroupManager group = await _groups.GetAsync(new GetInstanceGroupManagerRequest { Project = _options.Project, Zone = _options.Zone, InstanceGroupManager = mig }, call);
			return group.TargetSize;
		}

		async Task<bool> SpotStockedOutAsync(DateTimeOffset now, CallSettings call, CancellationToken ct)
		{
			IReadOnlyList<string> codes = StockoutCodes.OrDefaults(_options.StockoutCodes, GcpOptions.DefaultStockoutCodes);
			ListErrorsInstanceGroupManagersRequest request = new ListErrorsInstanceGroupManagersRequest { Project = _options.Project, Zone = _options.Zone, InstanceGroupManager = _options.SpotMig };
			await foreach (InstanceManagedByIgmError error in _groups.ListErrorsAsync(request, call).WithCancellation(ct))
			{
				if (DateTimeOffset.TryParse(error.Timestamp, CultureInfo.InvariantCulture, DateTimeStyles.AssumeUniversal, out DateTimeOffset at)
					&& now - at <= s_stockoutWindow
					&& error.Error?.Code is string code
					&& codes.Any(pattern => CodeMatches(pattern, code)))
				{
					return true;
				}
			}
			return false;
		}

		static bool CodeMatches(string pattern, string code)
			=> pattern.EndsWith('*')
				? code.StartsWith(pattern[..^1], StringComparison.Ordinal)
				: String.Equals(pattern, code, StringComparison.Ordinal);

		static string NameOf(ManagedInstance managed)
			=> !String.IsNullOrEmpty(managed.Name) ? managed.Name : managed.Instance[(managed.Instance.LastIndexOf('/') + 1)..];

		static string PublicIpOf(Instance? instance)
			=> instance?.NetworkInterfaces.SelectMany(x => x.AccessConfigs).Select(x => x.NatIP).FirstOrDefault(x => !String.IsNullOrEmpty(x)) ?? String.Empty;

		// A member still being created, or one a spot stock-out keeps in CREATING, has no instance resource: its creation time is unknown (MinValue).
		static DateTimeOffset CreatedOf(Instance? instance)
			=> instance != null && DateTimeOffset.TryParse(instance.CreationTimestamp, CultureInfo.InvariantCulture, DateTimeStyles.AssumeUniversal, out DateTimeOffset created) ? created : DateTimeOffset.MinValue;

		// A preempted spot VM stops (spot VMs in a MIG cannot use termination action DELETE) and stays a member with action NONE
		// until the group repairs it by recreating it under the same name. Reported as Starting, it keeps its slot in the group
		// target but is neither claimable nor running capacity for the stock-out fallback. It is deliberately not exempt from the
		// reconciler's silence limit: the repair recreates the VM from the template anyway, so deleting a member still down after
		// that limit costs only its name, frees its disk, and turns a repair stuck on capacity into a create whose stock-out error
		// the fallback sees.
		static HelperStatus StatusOf(ManagedInstance managed) => managed.CurrentAction switch
		{
			"DELETING" or "ABANDONING" => HelperStatus.Deleting,
			"CREATING" or "CREATING_WITHOUT_RETRIES" or "RECREATING" or "VERIFYING" => HelperStatus.Starting,
			_ => managed.InstanceStatus switch
			{
				"STOPPING" or "STOPPED" or "TERMINATED" or "SUSPENDING" or "SUSPENDED" => HelperStatus.Starting,
				_ => HelperStatus.Running,
			},
		};
	}
}
