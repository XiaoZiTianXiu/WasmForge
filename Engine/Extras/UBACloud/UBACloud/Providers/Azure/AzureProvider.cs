// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Globalization;
using System.Security.Cryptography.X509Certificates;
using System.Text.Json;
using Azure;
using Azure.Core;
using Azure.ResourceManager;
using Azure.ResourceManager.Compute;
using Azure.ResourceManager.Compute.Models;
using Azure.ResourceManager.Network;
using Azure.ResourceManager.Network.Models;
using Azure.ResourceManager.Resources;

namespace UBACloud.Providers.Azure
{
	/// <summary>
	/// Helpers in two VMSS Flex sets (spot and on-demand) of one resource group; <c>sku.capacity</c> is the group target.
	/// Instance ids are VM names.
	/// </summary>
	public sealed class AzureProvider : IHelperProvider
	{
		/// <summary>
		/// Tag that marks a VM as belonging to the install.
		/// </summary>
		public const string InstallTag = "ubacloud-install";

		const int MinRulePriority = 1000;
		const int MaxRulePriority = 3999;
		static readonly TimeSpan s_maxNonceAge = TimeSpan.FromMinutes(10);
		static readonly TimeSpan s_maxNonceSkew = TimeSpan.FromMinutes(5);
		// Inside UBT's 60 s assign timeout.
		static readonly TimeSpan s_ruleWriteTimeout = TimeSpan.FromSeconds(50);

		readonly ArmClient _arm;
		readonly AzureOptions _options;
		readonly string _install;
		readonly TimeProvider _time;
		readonly ILogger<AzureProvider> _logger;
		readonly ResourceIdentifier _resourceGroupId;
		readonly ResourceIdentifier _spotSetId;
		readonly ResourceIdentifier _onDemandSetId;
		readonly IReadOnlyList<string> _stockoutCodes;
		readonly ResourceIdentifier? _nsgId;
		readonly X509Certificate2Collection _identityRoots = new X509Certificate2Collection();
		readonly X509Certificate2Collection _identityIntermediates = new X509Certificate2Collection();
		SetMembers _listedMembers = new SetMembers(0, 0);

		/// <summary>
		/// Creates the provider; no ARM call is made until the first method call.
		/// </summary>
		public AzureProvider(ArmClient arm, AzureOptions options, string install, TimeProvider time, ILogger<AzureProvider> logger)
		{
			_arm = arm;
			_options = options;
			_install = install;
			_time = time;
			_logger = logger;
			_resourceGroupId = ResourceGroupResource.CreateResourceIdentifier(options.SubscriptionId, options.ResourceGroup);
			_spotSetId = VirtualMachineScaleSetResource.CreateResourceIdentifier(options.SubscriptionId, options.ResourceGroup, options.SpotScaleSet);
			_onDemandSetId = VirtualMachineScaleSetResource.CreateResourceIdentifier(options.SubscriptionId, options.ResourceGroup, options.OnDemandScaleSet);
			_stockoutCodes = StockoutCodes.OrDefaults(options.StockoutCodes, AzureOptions.DefaultStockoutCodes);
			_nsgId = string.IsNullOrEmpty(options.NetworkSecurityGroup) ? null : NetworkSecurityGroupResource.CreateResourceIdentifier(options.SubscriptionId, options.ResourceGroup, options.NetworkSecurityGroup);
			if (!string.IsNullOrWhiteSpace(options.IdentityRootsPem))
			{
				_identityRoots.ImportFromPem(options.IdentityRootsPem);
			}
			if (!string.IsNullOrWhiteSpace(options.IdentityIntermediatesPem))
			{
				_identityIntermediates.ImportFromPem(options.IdentityIntermediatesPem);
			}
		}

		/// <inheritdoc/>
		public async Task<HelperInventory> ListAsync(CancellationToken ct)
		{
			ResourceGroupResource resourceGroup = _arm.GetResourceGroupResource(_resourceGroupId);
			Task<List<VirtualMachineResource>> vmsTask = ToListAsync(resourceGroup.GetVirtualMachines().GetAllAsync(null, GetVirtualMachineExpandType.InstanceView, ct));
			Task<List<PublicIPAddressResource>> ipsTask = ToListAsync(resourceGroup.GetPublicIPAddresses().GetAllAsync(ct));
			VirtualMachineScaleSetResource spotSet = _arm.GetVirtualMachineScaleSetResource(_spotSetId);
			Task<Response<VirtualMachineScaleSetResource>> spotTask = spotSet.GetAsync(null, ct);
			Task<Response<VirtualMachineScaleSetResource>> onDemandTask = _arm.GetVirtualMachineScaleSetResource(_onDemandSetId).GetAsync(null, ct);
			Task<Response<VirtualMachineScaleSetInstanceView>> spotViewTask = spotSet.GetInstanceViewAsync(ct);
			await Task.WhenAll(vmsTask, ipsTask, spotTask, onDemandTask, spotViewTask);

			Dictionary<string, string> ipByNic = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
			foreach (PublicIPAddressResource ip in await ipsTask)
			{
				ResourceIdentifier? nicId = ip.Data.IPConfiguration?.Id?.Parent;
				if (nicId is not null && !string.IsNullOrEmpty(ip.Data.IPAddress))
				{
					ipByNic[nicId.ToString()] = ip.Data.IPAddress;
				}
			}

			List<Helper> helpers = new List<Helper>();
			int spotMembers = 0;
			int onDemandMembers = 0;
			bool stockout = IsStockout((await spotViewTask).Value.Statuses);
			foreach (VirtualMachineResource vm in await vmsTask)
			{
				VirtualMachineData data = vm.Data;
				bool inSpot = SameId(data.VirtualMachineScaleSetId, _spotSetId);
				bool inGroup = inSpot || SameId(data.VirtualMachineScaleSetId, _onDemandSetId);
				if (!inGroup && !(data.Tags.TryGetValue(InstallTag, out string? install) && install == _install))
				{
					continue;
				}
				bool spot = inGroup ? inSpot : data.Priority == VirtualMachinePriorityType.Spot;
				spotMembers += inSpot ? 1 : 0;
				onDemandMembers += inGroup && !inSpot ? 1 : 0;
				if (inSpot && data.InstanceView != null && IsStockout(data.InstanceView.Statuses))
				{
					stockout = true;
				}
				string publicIp = PrimaryNicId(data) is string nic && ipByNic.TryGetValue(nic, out string? address) ? address : "";
				helpers.Add(new Helper(data.Name, publicIp, spot, data.TimeCreated ?? DateTimeOffset.MinValue, StatusOf(data.ProvisioningState), inGroup));
			}

			_listedMembers = new SetMembers(spotMembers, onDemandMembers);
			return new HelperInventory(helpers, Capacity((await spotTask).Value), Capacity((await onDemandTask).Value), stockout);
		}

		/// <inheritdoc/>
		/// <remarks>
		/// Never below the set's VMs in the last listing, counting those still deleting: they remain Flex set members, and a
		/// capacity under the member count would let Azure pick another victim. The tick after a VM disappears lowers it.
		/// </remarks>
		public Task SetTargetAsync(int spot, int onDemand, CancellationToken ct)
		{
			SetMembers listed = _listedMembers;
			return Task.WhenAll(PatchCapacityAsync(_spotSetId, Math.Max(spot, listed.Spot), ct), PatchCapacityAsync(_onDemandSetId, Math.Max(onDemand, listed.OnDemand), ct));
		}

		/// <inheritdoc/>
		public async Task DeleteAsync(string instanceId, CancellationToken ct)
		{
			ResourceGroupResource resourceGroup = _arm.GetResourceGroupResource(_resourceGroupId);
			VirtualMachineResource? vm = (await ToListAsync(resourceGroup.GetVirtualMachines().GetAllAsync(null, null, ct)))
				.FirstOrDefault(x => string.Equals(x.Data.Name, instanceId, StringComparison.OrdinalIgnoreCase));
			if (vm == null)
			{
				_logger.LogInformation("VM {InstanceId} is already gone", instanceId);
				return;
			}

			// Not awaited to completion: the reconciler tick runs inside requests. SetTargetAsync keeps capacity at or above
			// the set's members until the VM is gone.
			await vm.DeleteAsync(WaitUntil.Started, forceDeletion: true, ct);
		}

		/// <inheritdoc/>
		/// <remarks>
		/// <paramref name="token"/> is the <c>signature</c> field of the IMDS attested document: base64 PKCS7 signed by a
		/// <c>*.metadata.azure.com</c> certificate. Its nonce is the agent's unix time, which bounds replay to 10 minutes.
		/// </remarks>
		public async Task<string?> VerifyIdentityAsync(string token, CancellationToken ct)
		{
			DateTimeOffset now = _time.GetUtcNow();
			if (Pkcs7Identity.VerifyChain(token, _identityRoots, _identityIntermediates, now) is not { } verified
				|| !verified.Signers.All(IsMetadataSigner)
				|| !TryReadAttested(verified.Content, out string subscriptionId, out string vmId, out DateTimeOffset nonceTime, out DateTimeOffset expiresOn))
			{
				return null;
			}
			if (!string.Equals(subscriptionId, _options.SubscriptionId, StringComparison.OrdinalIgnoreCase) || expiresOn <= now || now - nonceTime > s_maxNonceAge || nonceTime - now > s_maxNonceSkew)
			{
				return null;
			}

			ResourceGroupResource resourceGroup = _arm.GetResourceGroupResource(_resourceGroupId);
			VirtualMachineResource? vm = (await ToListAsync(resourceGroup.GetVirtualMachines().GetAllAsync(null, null, ct)))
				.FirstOrDefault(x => string.Equals(x.Data.VmId, vmId, StringComparison.OrdinalIgnoreCase) && IsInstallVm(x.Data));
			return vm?.Data.Name;
		}

		/// <inheritdoc/>
		/// <remarks>One rule per client address on the helper subnet NSG; <paramref name="instanceId"/> is not needed.</remarks>
		public async Task AllowIpAsync(string instanceId, string cidr, DateTimeOffset until, CancellationToken ct)
		{
			SecurityRuleCollection rules = RequireRules();
			string name = FirewallRule.Name(_install, cidr);
			List<SecurityRuleData> existing = (await ToListAsync(rules.GetAllAsync(ct))).Select(x => x.Data).ToList();
			SecurityRuleData? current = existing.FirstOrDefault(x => string.Equals(x.Name, name, StringComparison.OrdinalIgnoreCase));
			if (current != null && FirewallRule.TryParseExpiry(current.Description, out DateTimeOffset currentUntil) && currentUntil >= until)
			{
				return;
			}

			int priority = current?.Priority ?? FreePriority(existing);
			SecurityRuleData data = new SecurityRuleData
			{
				Protocol = SecurityRuleProtocol.Tcp,
				SourceAddressPrefix = cidr,
				SourcePortRange = "*",
				DestinationAddressPrefix = "*",
				Access = SecurityRuleAccess.Allow,
				Priority = priority,
				Direction = SecurityRuleDirection.Inbound,
				Description = FirewallRule.Describe(until),
			};
			data.DestinationPortRanges.Add("7000-7001");

			using CancellationTokenSource timeout = new CancellationTokenSource(s_ruleWriteTimeout, _time);
			using CancellationTokenSource linked = CancellationTokenSource.CreateLinkedTokenSource(ct, timeout.Token);
			await rules.CreateOrUpdateAsync(WaitUntil.Completed, name, data, linked.Token);
			_logger.LogInformation("NSG rule {Rule} allows {Cidr} until {Until} (priority {Priority})", name, cidr, until, priority);
		}

		/// <inheritdoc/>
		public async Task RevokeExpiredAsync(DateTimeOffset now, CancellationToken ct)
		{
			SecurityRuleCollection rules = RequireRules();
			foreach (SecurityRuleResource rule in await ToListAsync(rules.GetAllAsync(ct)))
			{
				if (FirewallRule.IsOwnedName(_install, rule.Data.Name) && FirewallRule.TryParseExpiry(rule.Data.Description, out DateTimeOffset until) && until < now)
				{
					// Not awaited to completion: the reconciler tick runs inside requests, and a rule being deleted keeps its priority taken.
					await rule.DeleteAsync(WaitUntil.Started, ct);
					_logger.LogInformation("Deleting expired NSG rule {Rule}", rule.Data.Name);
				}
			}
		}

		SecurityRuleCollection RequireRules()
			=> _nsgId is not null ? _arm.GetNetworkSecurityGroupResource(_nsgId).GetSecurityRules() : throw new InvalidOperationException("UBACloud:Azure:NetworkSecurityGroup is not configured.");

		// Priorities are unique per NSG and direction; treating every rule's priority as taken is simpler and still leaves 3000 slots.
		static int FreePriority(IEnumerable<SecurityRuleData> rules)
		{
			HashSet<int> taken = rules.Where(x => x.Priority.HasValue).Select(x => x.Priority!.Value).ToHashSet();
			for (int priority = MinRulePriority; priority <= MaxRulePriority; priority++)
			{
				if (!taken.Contains(priority))
				{
					return priority;
				}
			}
			throw new InvalidOperationException($"No free NSG priority between {MinRulePriority} and {MaxRulePriority}.");
		}

		bool IsInstallVm(VirtualMachineData data)
			=> SameId(data.VirtualMachineScaleSetId, _spotSetId) || SameId(data.VirtualMachineScaleSetId, _onDemandSetId) || (data.Tags.TryGetValue(InstallTag, out string? install) && install == _install);

		static bool IsMetadataSigner(X509Certificate2 signer)
		{
			string name = signer.GetNameInfo(X509NameType.SimpleName, false);
			return string.Equals(name, "metadata.azure.com", StringComparison.OrdinalIgnoreCase) || name.EndsWith(".metadata.azure.com", StringComparison.OrdinalIgnoreCase);
		}

		static bool TryReadAttested(byte[] content, out string subscriptionId, out string vmId, out DateTimeOffset nonceTime, out DateTimeOffset expiresOn)
		{
			subscriptionId = vmId = "";
			nonceTime = expiresOn = default;
			try
			{
				using JsonDocument document = JsonDocument.Parse(content);
				JsonElement root = document.RootElement;
				if (root.ValueKind != JsonValueKind.Object
					|| !root.TryGetProperty("subscriptionId", out JsonElement subscription) || subscription.ValueKind != JsonValueKind.String
					|| !root.TryGetProperty("vmId", out JsonElement vm) || vm.ValueKind != JsonValueKind.String
					|| !root.TryGetProperty("nonce", out JsonElement nonce) || nonce.ValueKind != JsonValueKind.String
					|| !root.TryGetProperty("timeStamp", out JsonElement timeStamp) || timeStamp.ValueKind != JsonValueKind.Object
					|| !timeStamp.TryGetProperty("expiresOn", out JsonElement expires) || expires.ValueKind != JsonValueKind.String)
				{
					return false;
				}
				string nonceText = nonce.GetString()!;
				if (nonceText.Length is 0 or > 12 || !nonceText.All(char.IsAsciiDigit)
					|| !DateTimeOffset.TryParseExact(expires.GetString(), "MM/dd/yy HH:mm:ss zzz", CultureInfo.InvariantCulture, DateTimeStyles.None, out expiresOn))
				{
					return false;
				}
				subscriptionId = subscription.GetString()!;
				vmId = vm.GetString()!;
				nonceTime = DateTimeOffset.FromUnixTimeSeconds(long.Parse(nonceText, NumberStyles.None, CultureInfo.InvariantCulture));
				return true;
			}
			catch (JsonException)
			{
				return false;
			}
		}

		Task PatchCapacityAsync(ResourceIdentifier setId, long capacity, CancellationToken ct)
			=> _arm.GetVirtualMachineScaleSetResource(setId).UpdateAsync(WaitUntil.Started, new VirtualMachineScaleSetPatch { Sku = new ComputeSku { Capacity = capacity } }, ct);

		bool IsStockout(IEnumerable<InstanceViewStatus> statuses)
			=> statuses.Any(s => s.Code != null && _stockoutCodes.Contains(s.Code.Substring(s.Code.LastIndexOf('/') + 1), StringComparer.OrdinalIgnoreCase));

		static HelperStatus StatusOf(string? provisioningState) => provisioningState switch
		{
			"Creating" => HelperStatus.Starting,
			"Deleting" => HelperStatus.Deleting,
			_ => HelperStatus.Running,
		};

		sealed record SetMembers(int Spot, int OnDemand);

		static int Capacity(VirtualMachineScaleSetResource set) => (int)(set.Data.Sku?.Capacity ?? 0);

		static string? PrimaryNicId(VirtualMachineData data)
		{
			IList<VirtualMachineNetworkInterfaceReference>? nics = data.NetworkProfile?.NetworkInterfaces;
			return (nics?.FirstOrDefault(n => n.Primary == true) ?? nics?.FirstOrDefault())?.Id?.ToString();
		}

		static bool SameId(ResourceIdentifier? a, ResourceIdentifier b)
			=> a is not null && string.Equals(a.ToString(), b.ToString(), StringComparison.OrdinalIgnoreCase);

		static async Task<List<T>> ToListAsync<T>(AsyncPageable<T> pageable) where T : notnull
		{
			List<T> items = new List<T>();
			await foreach (T item in pageable)
			{
				items.Add(item);
			}
			return items;
		}
	}
}
