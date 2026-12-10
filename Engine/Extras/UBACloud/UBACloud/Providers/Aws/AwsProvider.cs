// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Concurrent;
using System.Security.Cryptography.X509Certificates;
using System.Text.Json;
using Amazon.AutoScaling;
using Amazon.AutoScaling.Model;
using Amazon.EC2;
using Amazon.EC2.Model;
using AsgInstance = Amazon.AutoScaling.Model.Instance;
using Ec2Filter = Amazon.EC2.Model.Filter;
using Ec2Instance = Amazon.EC2.Model.Instance;

namespace UBACloud.Providers.Aws
{
	/// <summary>
	/// Helpers in a spot and an on-demand Auto Scaling group. The EC2 instance id is the helper's instance id.
	/// </summary>
	public sealed class AwsProvider : IHelperProvider
	{
		const int FromPort = 7000;
		const int ToPort = 7001;

		static readonly TimeSpan s_stockoutWindow = TimeSpan.FromMinutes(2);

		// Terminated instances stay listed for about an hour; they are gone, not helpers.
		static readonly List<string> s_liveStates = new List<string> { "pending", "running", "shutting-down", "stopping", "stopped" };

		readonly IAmazonAutoScaling _autoScaling;
		readonly IAmazonEC2 _ec2;
		readonly AwsOptions _options;
		readonly string _install;
		readonly TimeProvider _time;

		// Instance id -> member of either group, from the last listing; an instance in neither group cannot be terminated through Auto Scaling.
		readonly ConcurrentDictionary<string, bool> _inGroup = new ConcurrentDictionary<string, bool>(StringComparer.Ordinal);

		/// <summary>
		/// Creates the provider over Auto Scaling and EC2 clients.
		/// </summary>
		public AwsProvider(IAmazonAutoScaling autoScaling, IAmazonEC2 ec2, AwsOptions options, string install, TimeProvider time)
		{
			_autoScaling = autoScaling;
			_ec2 = ec2;
			_options = options;
			_install = install;
			_time = time;
		}

		/// <inheritdoc/>
		public async Task<HelperInventory> ListAsync(CancellationToken ct)
		{
			DateTimeOffset now = _time.GetUtcNow();

			DescribeAutoScalingGroupsRequest groupsRequest = new DescribeAutoScalingGroupsRequest { AutoScalingGroupNames = new List<string> { _options.SpotAsg, _options.OnDemandAsg } };
			DescribeAutoScalingGroupsResponse groupsResponse = await _autoScaling.DescribeAutoScalingGroupsAsync(groupsRequest, ct);
			Dictionary<string, AutoScalingGroup> groups = groupsResponse.AutoScalingGroups.ToDictionary(x => x.AutoScalingGroupName, StringComparer.Ordinal);

			Dictionary<string, Ec2Instance> instances = await ListInstancesAsync(ct);

			List<Helper> helpers = new List<Helper>();
			Dictionary<string, bool> inGroup = new Dictionary<string, bool>(StringComparer.Ordinal);
			foreach ((string name, bool spot) in new[] { (_options.SpotAsg, true), (_options.OnDemandAsg, false) })
			{
				foreach (AsgInstance member in groups[name].Instances)
				{
					instances.TryGetValue(member.InstanceId, out Ec2Instance? instance);
					helpers.Add(new Helper(member.InstanceId, instance?.PublicIpAddress ?? String.Empty, spot, CreatedOf(instance, now), StatusOf(member.LifecycleState?.Value), true));
					inGroup[member.InstanceId] = true;
				}
			}
			foreach (Ec2Instance instance in instances.Values.Where(x => !inGroup.ContainsKey(x.InstanceId)))
			{
				bool spot = instance.InstanceLifecycle == InstanceLifecycleType.Spot;
				helpers.Add(new Helper(instance.InstanceId, instance.PublicIpAddress ?? String.Empty, spot, CreatedOf(instance, now), StatusOf(instance.State?.Name), false));
				inGroup[instance.InstanceId] = false;
			}

			_inGroup.Clear();
			foreach (KeyValuePair<string, bool> pair in inGroup)
			{
				_inGroup[pair.Key] = pair.Value;
			}

			bool stockout = await SpotStockedOutAsync(now, ct);
			return new HelperInventory(helpers, groups[_options.SpotAsg].DesiredCapacity, groups[_options.OnDemandAsg].DesiredCapacity, stockout);
		}

		/// <inheritdoc/>
		public async Task SetTargetAsync(int spot, int onDemand, CancellationToken ct)
		{
			await _autoScaling.SetDesiredCapacityAsync(new SetDesiredCapacityRequest { AutoScalingGroupName = _options.SpotAsg, DesiredCapacity = spot, HonorCooldown = false }, ct);
			await _autoScaling.SetDesiredCapacityAsync(new SetDesiredCapacityRequest { AutoScalingGroupName = _options.OnDemandAsg, DesiredCapacity = onDemand, HonorCooldown = false }, ct);
		}

		/// <inheritdoc/>
		public async Task DeleteAsync(string instanceId, CancellationToken ct)
		{
			if (!_inGroup.ContainsKey(instanceId))
			{
				await ListAsync(ct);
			}
			if (!_inGroup.TryGetValue(instanceId, out bool inGroup))
			{
				return;
			}

			if (inGroup)
			{
				await _autoScaling.TerminateInstanceInAutoScalingGroupAsync(new TerminateInstanceInAutoScalingGroupRequest { InstanceId = instanceId, ShouldDecrementDesiredCapacity = true }, ct);
			}
			else
			{
				await _ec2.TerminateInstancesAsync(new TerminateInstancesRequest { InstanceIds = new List<string> { instanceId } }, ct);
			}
		}

		/// <inheritdoc/>
		/// <remarks>
		/// <paramref name="token"/> is the base64 <c>rsa2048</c> PKCS7 from IMDS, signed by the region certificate in
		/// <see cref="AwsOptions.IdentityCertPem"/>. AWS documents never expire; the lease service limits their reuse.
		/// </remarks>
		public async Task<string?> VerifyIdentityAsync(string token, CancellationToken ct)
		{
			string region = !String.IsNullOrEmpty(_options.Region) ? _options.Region : _ec2.Config?.RegionEndpoint?.SystemName ?? String.Empty;
			if (String.IsNullOrEmpty(_options.IdentityCertPem) || String.IsNullOrEmpty(_options.AccountId) || String.IsNullOrEmpty(region))
			{
				return null;
			}

			X509Certificate2Collection trusted = new X509Certificate2Collection();
			trusted.ImportFromPem(_options.IdentityCertPem);
			byte[]? content = Pkcs7Identity.Verify(token, trusted);
			if (content == null || !TryReadDocument(content, out string instanceId, out string accountId, out string documentRegion))
			{
				return null;
			}
			if (!String.Equals(accountId, _options.AccountId, StringComparison.Ordinal) || !String.Equals(documentRegion, region, StringComparison.Ordinal))
			{
				return null;
			}

			DescribeInstancesRequest request = new DescribeInstancesRequest
			{
				Filters = new List<Ec2Filter>
				{
					new Ec2Filter("instance-id", new List<string> { instanceId }),
					new Ec2Filter("tag:ubacloud-install", new List<string> { _install }),
					new Ec2Filter("instance-state-name", s_liveStates),
				},
			};
			DescribeInstancesResponse response = await _ec2.DescribeInstancesAsync(request, ct);
			bool known = response.Reservations.SelectMany(x => x.Instances).Any(x => String.Equals(x.InstanceId, instanceId, StringComparison.Ordinal));
			return known ? instanceId : null;
		}

		/// <inheritdoc/>
		/// <remarks>One rule per client address on the install security group; <paramref name="instanceId"/> is not needed.</remarks>
		public async Task AllowIpAsync(string instanceId, string cidr, DateTimeOffset until, CancellationToken ct)
		{
			string groupId = RequireSecurityGroup();
			string description = FirewallRule.Describe(until);
			bool ipv6 = cidr.Contains(':', StringComparison.Ordinal);
			IpPermission permission = new IpPermission { IpProtocol = "tcp", FromPort = FromPort, ToPort = ToPort };
			if (ipv6)
			{
				permission.Ipv6Ranges = new List<Ipv6Range> { new Ipv6Range { CidrIpv6 = cidr, Description = description } };
			}
			else
			{
				permission.Ipv4Ranges = new List<IpRange> { new IpRange { CidrIp = cidr, Description = description } };
			}

			try
			{
				AuthorizeSecurityGroupIngressResponse response = await _ec2.AuthorizeSecurityGroupIngressAsync(new AuthorizeSecurityGroupIngressRequest { GroupId = groupId, IpPermissions = new List<IpPermission> { permission } }, ct);
				if (!response.Return)
				{
					throw new InvalidOperationException($"Adding the rule for {cidr} to {groupId} failed.");
				}
				return;
			}
			catch (AmazonEC2Exception ex) when (ex.ErrorCode == "InvalidPermission.Duplicate")
			{
			}

			// The same address already has a rule. Only a broker rule is extended; a baseline rule stays as Terraform wrote it.
			foreach (SecurityGroupRule rule in await ListIngressRulesAsync(groupId, ct))
			{
				if (rule.IpProtocol == "tcp" && rule.FromPort == FromPort && rule.ToPort == ToPort && String.Equals(ipv6 ? rule.CidrIpv6 : rule.CidrIpv4, cidr, StringComparison.Ordinal))
				{
					if (FirewallRule.TryParseExpiry(rule.Description, out DateTimeOffset current) && current < until)
					{
						UpdateSecurityGroupRuleDescriptionsIngressRequest update = new UpdateSecurityGroupRuleDescriptionsIngressRequest
						{
							GroupId = groupId,
							SecurityGroupRuleDescriptions = new List<SecurityGroupRuleDescription> { new SecurityGroupRuleDescription { SecurityGroupRuleId = rule.SecurityGroupRuleId, Description = description } },
						};
						UpdateSecurityGroupRuleDescriptionsIngressResponse response = await _ec2.UpdateSecurityGroupRuleDescriptionsIngressAsync(update, ct);
						if (!response.Return)
						{
							throw new InvalidOperationException($"Extending the rule for {cidr} in {groupId} failed.");
						}
					}
					return;
				}
			}
		}

		/// <inheritdoc/>
		public async Task RevokeExpiredAsync(DateTimeOffset now, CancellationToken ct)
		{
			string groupId = RequireSecurityGroup();
			List<string> expired = (await ListIngressRulesAsync(groupId, ct))
				.Where(rule => FirewallRule.TryParseExpiry(rule.Description, out DateTimeOffset until) && until < now)
				.Select(rule => rule.SecurityGroupRuleId)
				.ToList();
			if (expired.Count == 0)
			{
				return;
			}
			RevokeSecurityGroupIngressResponse response = await _ec2.RevokeSecurityGroupIngressAsync(new RevokeSecurityGroupIngressRequest { GroupId = groupId, SecurityGroupRuleIds = expired }, ct);
			if (!response.Return)
			{
				throw new InvalidOperationException($"Revoking {expired.Count} expired rules in {groupId} failed.");
			}
		}

		string RequireSecurityGroup()
			=> !String.IsNullOrEmpty(_options.SecurityGroupId) ? _options.SecurityGroupId : throw new InvalidOperationException("UBACloud:Aws:SecurityGroupId is not configured.");

		async Task<List<SecurityGroupRule>> ListIngressRulesAsync(string groupId, CancellationToken ct)
		{
			List<SecurityGroupRule> rules = new List<SecurityGroupRule>();
			string? nextToken = null;
			do
			{
				DescribeSecurityGroupRulesRequest request = new DescribeSecurityGroupRulesRequest
				{
					Filters = new List<Ec2Filter> { new Ec2Filter("group-id", new List<string> { groupId }) },
					NextToken = nextToken,
				};
				DescribeSecurityGroupRulesResponse response = await _ec2.DescribeSecurityGroupRulesAsync(request, ct);
				rules.AddRange(response.SecurityGroupRules.Where(x => !x.IsEgress));
				nextToken = response.NextToken;
			}
			while (!String.IsNullOrEmpty(nextToken));
			return rules;
		}

		static bool TryReadDocument(byte[] content, out string instanceId, out string accountId, out string region)
		{
			instanceId = accountId = region = String.Empty;
			try
			{
				using JsonDocument document = JsonDocument.Parse(content);
				JsonElement root = document.RootElement;
				if (root.ValueKind != JsonValueKind.Object
					|| !root.TryGetProperty("instanceId", out JsonElement id) || id.ValueKind != JsonValueKind.String
					|| !root.TryGetProperty("accountId", out JsonElement account) || account.ValueKind != JsonValueKind.String
					|| !root.TryGetProperty("region", out JsonElement documentRegion) || documentRegion.ValueKind != JsonValueKind.String)
				{
					return false;
				}
				instanceId = id.GetString()!;
				accountId = account.GetString()!;
				region = documentRegion.GetString()!;
				return instanceId.Length > 0;
			}
			catch (JsonException)
			{
				return false;
			}
		}

		async Task<Dictionary<string, Ec2Instance>> ListInstancesAsync(CancellationToken ct)
		{
			Dictionary<string, Ec2Instance> instances = new Dictionary<string, Ec2Instance>(StringComparer.Ordinal);
			string? nextToken = null;
			do
			{
				DescribeInstancesRequest request = new DescribeInstancesRequest
				{
					Filters = new List<Ec2Filter>
					{
						new Ec2Filter("tag:ubacloud-install", new List<string> { _install }),
						new Ec2Filter("instance-state-name", s_liveStates),
					},
					NextToken = nextToken,
				};
				DescribeInstancesResponse response = await _ec2.DescribeInstancesAsync(request, ct);
				foreach (Ec2Instance instance in response.Reservations.SelectMany(x => x.Instances))
				{
					instances[instance.InstanceId] = instance;
				}
				nextToken = response.NextToken;
			}
			while (!String.IsNullOrEmpty(nextToken));
			return instances;
		}

		async Task<bool> SpotStockedOutAsync(DateTimeOffset now, CancellationToken ct)
		{
			IReadOnlyList<string> codes = StockoutCodes.OrDefaults(_options.StockoutCodes, AwsOptions.DefaultStockoutCodes);
			// Newest first, so the first page covers the window.
			DescribeScalingActivitiesResponse response = await _autoScaling.DescribeScalingActivitiesAsync(new DescribeScalingActivitiesRequest { AutoScalingGroupName = _options.SpotAsg }, ct);
			return response.Activities.Any(activity =>
				activity.StatusCode == ScalingActivityStatusCode.Failed
				&& now - new DateTimeOffset(activity.StartTime.ToUniversalTime()) <= s_stockoutWindow
				&& activity.StatusMessage is string message
				&& codes.Any(code => message.Contains(code, StringComparison.Ordinal)));
		}

		// A member still launching may not be listed by EC2 yet; "now" keeps the silence clock from firing early.
		static DateTimeOffset CreatedOf(Ec2Instance? instance, DateTimeOffset now)
			=> instance != null ? new DateTimeOffset(instance.LaunchTime.ToUniversalTime()) : now;

		// Auto Scaling lifecycle states (Pending:Wait, Terminating:Proceed, ...) and EC2 instance states.
		static HelperStatus StatusOf(string? state) => state switch
		{
			null => HelperStatus.Running,
			"pending" => HelperStatus.Starting,
			"shutting-down" or "stopping" or "Terminated" => HelperStatus.Deleting,
			_ when state.StartsWith("Pending", StringComparison.Ordinal) => HelperStatus.Starting,
			_ when state.StartsWith("Terminating", StringComparison.Ordinal) => HelperStatus.Deleting,
			_ => HelperStatus.Running,
		};
	}
}
