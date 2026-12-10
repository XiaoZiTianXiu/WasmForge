// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Security.Cryptography;
using System.Security.Cryptography.Pkcs;
using System.Security.Cryptography.X509Certificates;
using System.Text;
using Amazon.AutoScaling;
using Amazon.AutoScaling.Model;
using Amazon.EC2;
using Amazon.EC2.Model;
using Amazon.SecretsManager;
using Amazon.SecretsManager.Model;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using Moq;
using UBACloud.Providers;
using UBACloud.Providers.Aws;
using UBACloud.Tests.Support;
using AsgInstance = Amazon.AutoScaling.Model.Instance;
using Ec2Filter = Amazon.EC2.Model.Filter;
using Ec2Instance = Amazon.EC2.Model.Instance;

namespace UBACloud.Tests.Providers
{
	[TestClass]
	public class AwsProviderTests
	{
		const string SpotAsg = "ubacloud-t23-spot";
		const string OnDemandAsg = "ubacloud-t23-ondemand";
		const string SecurityGroupId = "sg-0install";
		const string AccountId = "123456789012";

		static readonly DateTimeOffset s_start = new DateTimeOffset(2026, 11, 4, 12, 0, 0, TimeSpan.Zero);

		readonly ManualTimeProvider _time = new ManualTimeProvider(s_start);
		readonly Mock<IAmazonAutoScaling> _autoScaling = new Mock<IAmazonAutoScaling>();
		readonly Mock<IAmazonEC2> _ec2 = new Mock<IAmazonEC2>();
		readonly AwsOptions _options = new AwsOptions { SpotAsg = SpotAsg, OnDemandAsg = OnDemandAsg, Region = "us-east-1", AccountId = AccountId, SecurityGroupId = SecurityGroupId };

		AwsProvider CreateProvider() => new AwsProvider(_autoScaling.Object, _ec2.Object, _options, "t23", _time);

		static AsgInstance Member(string id, string lifecycle) => new AsgInstance { InstanceId = id, LifecycleState = new LifecycleState(lifecycle) };

		static Ec2Instance Vm(string id, string? publicIp, DateTimeOffset launched, string state = "running", bool spot = false)
			=> new Ec2Instance
			{
				InstanceId = id,
				PublicIpAddress = publicIp,
				LaunchTime = launched.UtcDateTime,
				State = new InstanceState { Name = new InstanceStateName(state) },
				InstanceLifecycle = spot ? InstanceLifecycleType.Spot : null,
			};

		void SetupGroups(int spotDesired, IEnumerable<AsgInstance> spot, int onDemandDesired, IEnumerable<AsgInstance> onDemand)
		{
			_autoScaling.Setup(x => x.DescribeAutoScalingGroupsAsync(It.IsAny<DescribeAutoScalingGroupsRequest>(), It.IsAny<CancellationToken>()))
				.ReturnsAsync(new DescribeAutoScalingGroupsResponse
				{
					AutoScalingGroups = new List<AutoScalingGroup>
					{
						new AutoScalingGroup { AutoScalingGroupName = OnDemandAsg, DesiredCapacity = onDemandDesired, Instances = onDemand.ToList() },
						new AutoScalingGroup { AutoScalingGroupName = SpotAsg, DesiredCapacity = spotDesired, Instances = spot.ToList() },
					},
				});
		}

		void SetupInstances(params List<Ec2Instance>[] pages)
		{
			for (int idx = 0; idx < pages.Length; idx++)
			{
				string? token = idx == 0 ? null : $"page{idx}";
				DescribeInstancesResponse response = new DescribeInstancesResponse
				{
					Reservations = new List<Reservation> { new Reservation { Instances = pages[idx] } },
					NextToken = idx + 1 < pages.Length ? $"page{idx + 1}" : null,
				};
				_ec2.Setup(x => x.DescribeInstancesAsync(It.Is<DescribeInstancesRequest>(r => r.NextToken == token), It.IsAny<CancellationToken>())).ReturnsAsync(response);
			}
		}

		void SetupActivities(params Activity[] activities)
		{
			_autoScaling.Setup(x => x.DescribeScalingActivitiesAsync(It.IsAny<DescribeScalingActivitiesRequest>(), It.IsAny<CancellationToken>()))
				.ReturnsAsync(new DescribeScalingActivitiesResponse { Activities = activities.ToList() });
		}

		static Activity Failed(string message, DateTimeOffset at)
			=> new Activity { StatusCode = ScalingActivityStatusCode.Failed, StatusMessage = message, StartTime = at.UtcDateTime, EndTime = at.UtcDateTime };

		[TestMethod]
		public async Task List_merges_asgs_tags_and_statuses()
		{
			DateTimeOffset launched = s_start.AddMinutes(-20);
			SetupGroups(
				3, new[] { Member("i-spot1", "InService"), Member("i-spot2", "Pending:Wait") },
				1, new[] { Member("i-od1", "Terminating:Wait") });
			SetupInstances(
				new List<Ec2Instance> { Vm("i-spot1", "203.0.113.1", launched, spot: true) },
				new List<Ec2Instance> { Vm("i-od1", "203.0.113.2", launched.AddMinutes(1), "shutting-down"), Vm("i-orphan", "203.0.113.3", launched.AddMinutes(2), spot: true) });
			SetupActivities();

			HelperInventory inventory = await CreateProvider().ListAsync(CancellationToken.None);

			Assert.AreEqual(3, inventory.SpotTarget);
			Assert.AreEqual(1, inventory.OnDemandTarget);
			Assert.IsFalse(inventory.SpotStockoutSignal);
			CollectionAssert.AreEquivalent(
				new[]
				{
					new Helper("i-spot1", "203.0.113.1", true, launched, HelperStatus.Running, true),
					new Helper("i-spot2", "", true, s_start, HelperStatus.Starting, true),
					new Helper("i-od1", "203.0.113.2", false, launched.AddMinutes(1), HelperStatus.Deleting, true),
					new Helper("i-orphan", "203.0.113.3", true, launched.AddMinutes(2), HelperStatus.Running, false),
				},
				inventory.Helpers.ToArray());
			_autoScaling.Verify(x => x.DescribeAutoScalingGroupsAsync(
				It.Is<DescribeAutoScalingGroupsRequest>(r => r.AutoScalingGroupNames.Count == 2 && r.AutoScalingGroupNames.Contains(SpotAsg) && r.AutoScalingGroupNames.Contains(OnDemandAsg)),
				It.IsAny<CancellationToken>()));
			_ec2.Verify(x => x.DescribeInstancesAsync(
				It.Is<DescribeInstancesRequest>(r => r.Filters.Any(f => f.Name == "tag:ubacloud-install" && f.Values.SequenceEqual(new[] { "t23" }))
					&& r.Filters.Any(f => f.Name == "instance-state-name" && !f.Values.Contains("terminated"))),
				It.IsAny<CancellationToken>()), Times.Exactly(2));
		}

		[TestMethod]
		public async Task Set_desired_capacity_per_group()
		{
			await CreateProvider().SetTargetAsync(4, 2, CancellationToken.None);

			_autoScaling.Verify(x => x.SetDesiredCapacityAsync(It.Is<SetDesiredCapacityRequest>(r => r.AutoScalingGroupName == SpotAsg && r.DesiredCapacity == 4 && r.HonorCooldown == false), It.IsAny<CancellationToken>()), Times.Once);
			_autoScaling.Verify(x => x.SetDesiredCapacityAsync(It.Is<SetDesiredCapacityRequest>(r => r.AutoScalingGroupName == OnDemandAsg && r.DesiredCapacity == 2 && r.HonorCooldown == false), It.IsAny<CancellationToken>()), Times.Once);
		}

		[TestMethod]
		public async Task Terminate_decrements()
		{
			SetupGroups(1, new[] { Member("i-spot1", "InService") }, 0, Array.Empty<AsgInstance>());
			SetupInstances(new List<Ec2Instance> { Vm("i-spot1", "203.0.113.1", s_start), Vm("i-orphan", "203.0.113.3", s_start) });
			SetupActivities();
			AwsProvider provider = CreateProvider();

			await provider.DeleteAsync("i-spot1", CancellationToken.None);
			await provider.DeleteAsync("i-orphan", CancellationToken.None);
			await provider.DeleteAsync("i-gone", CancellationToken.None);

			_autoScaling.Verify(x => x.TerminateInstanceInAutoScalingGroupAsync(It.Is<TerminateInstanceInAutoScalingGroupRequest>(r => r.InstanceId == "i-spot1" && r.ShouldDecrementDesiredCapacity == true), It.IsAny<CancellationToken>()), Times.Once);
			_autoScaling.Verify(x => x.TerminateInstanceInAutoScalingGroupAsync(It.Is<TerminateInstanceInAutoScalingGroupRequest>(r => r.InstanceId != "i-spot1"), It.IsAny<CancellationToken>()), Times.Never);
			_ec2.Verify(x => x.TerminateInstancesAsync(It.Is<TerminateInstancesRequest>(r => r.InstanceIds.SequenceEqual(new[] { "i-orphan" })), It.IsAny<CancellationToken>()), Times.Once, "an instance in neither group is terminated directly");
			_ec2.Verify(x => x.TerminateInstancesAsync(It.Is<TerminateInstancesRequest>(r => r.InstanceIds.Contains("i-gone")), It.IsAny<CancellationToken>()), Times.Never);
		}

		[TestMethod]
		public async Task Stockout_signal_from_activities()
		{
			SetupGroups(1, Array.Empty<AsgInstance>(), 0, Array.Empty<AsgInstance>());
			SetupInstances(new List<Ec2Instance>());
			AwsProvider provider = CreateProvider();

			SetupActivities(Failed("Could not launch Spot Instances. InsufficientInstanceCapacity - There is no Spot capacity available. Launching EC2 instance failed.", s_start.AddMinutes(-1)));
			Assert.IsTrue((await provider.ListAsync(CancellationToken.None)).SpotStockoutSignal, "recent capacity failure");

			SetupActivities(Failed("Could not launch Spot Instances. SpotMaxPriceTooLow - Your Spot request price is lower than the minimum.", s_start.AddSeconds(-30)));
			Assert.IsTrue((await provider.ListAsync(CancellationToken.None)).SpotStockoutSignal, "price too low");

			SetupActivities(Failed("Could not launch Spot Instances. InsufficientInstanceCapacity - none.", s_start.AddMinutes(-3)));
			Assert.IsFalse((await provider.ListAsync(CancellationToken.None)).SpotStockoutSignal, "older than 2 min");

			SetupActivities(Failed("The security group 'sg-1' does not exist. Launching EC2 instance failed.", s_start.AddMinutes(-1)));
			Assert.IsFalse((await provider.ListAsync(CancellationToken.None)).SpotStockoutSignal, "unrelated failure");

			_options.StockoutCodes.Add("CustomCapacityCode");
			SetupActivities(Failed("CustomCapacityCode", s_start.AddMinutes(-1)), Failed("InsufficientInstanceCapacity", s_start.AddMinutes(-1)));
			Assert.IsTrue((await provider.ListAsync(CancellationToken.None)).SpotStockoutSignal, "configured code");
			SetupActivities(Failed("InsufficientInstanceCapacity", s_start.AddMinutes(-1)));
			Assert.IsFalse((await provider.ListAsync(CancellationToken.None)).SpotStockoutSignal, "configured codes replace the defaults");

			_autoScaling.Verify(x => x.DescribeScalingActivitiesAsync(It.Is<DescribeScalingActivitiesRequest>(r => r.AutoScalingGroupName != SpotAsg), It.IsAny<CancellationToken>()), Times.Never);
		}

		[TestMethod]
		public async Task Document_signed_by_test_cert_verifies()
		{
			using X509Certificate2 cert = CreateCert("CN=aws-test-region");
			UseIdentityCert(cert);
			SetupKnownInstance("i-0abc123");

			string? instanceId = await CreateProvider().VerifyIdentityAsync(SignDocument(cert, Document("i-0abc123")), CancellationToken.None);

			Assert.AreEqual("i-0abc123", instanceId);
		}

		[TestMethod]
		public async Task Tampered_document_returns_null()
		{
			using X509Certificate2 cert = CreateCert("CN=aws-test-region");
			UseIdentityCert(cert);
			SetupKnownInstance("i-0abc123");
			SetupKnownInstance("i-0abc124");
			byte[] signed = Convert.FromBase64String(SignDocument(cert, Document("i-0abc123")));
			byte[] original = Encoding.UTF8.GetBytes("i-0abc123");
			int at = signed.AsSpan().IndexOf(original);
			Encoding.UTF8.GetBytes("i-0abc124").CopyTo(signed, at);

			Assert.IsNull(await CreateProvider().VerifyIdentityAsync(Convert.ToBase64String(signed), CancellationToken.None));
			Assert.IsNull(await CreateProvider().VerifyIdentityAsync("not base64 !", CancellationToken.None));
			Assert.IsNull(await CreateProvider().VerifyIdentityAsync(Convert.ToBase64String(Encoding.UTF8.GetBytes("garbage")), CancellationToken.None));
		}

		[TestMethod]
		public async Task Document_signed_by_other_cert_returns_null()
		{
			using X509Certificate2 trusted = CreateCert("CN=aws-test-region");
			using X509Certificate2 attacker = CreateCert("CN=aws-test-region");
			UseIdentityCert(trusted);
			SetupKnownInstance("i-0abc123");
			AwsProvider provider = CreateProvider();

			Assert.IsNull(await provider.VerifyIdentityAsync(SignDocument(attacker, Document("i-0abc123")), CancellationToken.None), "signer not trusted");
			Assert.IsNull(await provider.VerifyIdentityAsync(SignDocument(attacker, Document("i-0abc123"), embedCert: true), CancellationToken.None), "embedded signer cert is not trusted");
		}

		[TestMethod]
		public async Task Document_must_match_account_region_and_inventory()
		{
			using X509Certificate2 cert = CreateCert("CN=aws-test-region");
			UseIdentityCert(cert);
			_ec2.Setup(x => x.DescribeInstancesAsync(It.IsAny<DescribeInstancesRequest>(), It.IsAny<CancellationToken>())).ReturnsAsync(new DescribeInstancesResponse());
			SetupKnownInstance("i-0abc123");
			AwsProvider provider = CreateProvider();

			Assert.IsNull(await provider.VerifyIdentityAsync(SignDocument(cert, Document("i-0abc123", account: "999999999999")), CancellationToken.None), "other account");
			Assert.IsNull(await provider.VerifyIdentityAsync(SignDocument(cert, Document("i-0abc123", region: "eu-west-1")), CancellationToken.None), "other region");
			Assert.IsNull(await provider.VerifyIdentityAsync(SignDocument(cert, Document("i-0unknown")), CancellationToken.None), "not in inventory");
			Assert.IsNull(await provider.VerifyIdentityAsync(SignDocument(cert, "{\"instanceId\":42}"), CancellationToken.None), "malformed json");

			_options.AccountId = String.Empty;
			Assert.IsNull(await provider.VerifyIdentityAsync(SignDocument(cert, Document("i-0abc123", account: "")), CancellationToken.None), "unconfigured account refuses all");
			_options.AccountId = AccountId;
			_options.IdentityCertPem = String.Empty;
			Assert.IsNull(await CreateProvider().VerifyIdentityAsync(SignDocument(cert, Document("i-0abc123")), CancellationToken.None), "unconfigured certificate refuses all");

			_ec2.Verify(x => x.DescribeInstancesAsync(
				It.Is<DescribeInstancesRequest>(r => r.Filters.Any(f => f.Name == "tag:ubacloud-install" && f.Values.SequenceEqual(new[] { "t23" }))
					&& r.Filters.Any(f => f.Name == "instance-state-name" && !f.Values.Contains("terminated"))),
				It.IsAny<CancellationToken>()), Times.AtLeastOnce);
		}

		[TestMethod]
		public async Task Allow_ip_authorizes_helper_ports_with_expiry()
		{
			List<AuthorizeSecurityGroupIngressRequest> requests = CaptureAuthorize();
			DateTimeOffset until = s_start.AddHours(2);

			await CreateProvider().AllowIpAsync("i-spot1", "198.51.100.7/32", until, CancellationToken.None);
			await CreateProvider().AllowIpAsync("i-spot1", "2001:db8::7/128", until, CancellationToken.None);

			Assert.HasCount(2, requests);
			IpPermission v4 = requests[0].IpPermissions.Single();
			Assert.AreEqual(SecurityGroupId, requests[0].GroupId);
			Assert.AreEqual("tcp", v4.IpProtocol);
			Assert.AreEqual(7000, v4.FromPort);
			Assert.AreEqual(7001, v4.ToPort);
			Assert.AreEqual("198.51.100.7/32", v4.Ipv4Ranges.Single().CidrIp);
			Assert.AreEqual($"ubacloud until={until.ToUnixTimeSeconds()}", v4.Ipv4Ranges.Single().Description);
			IpPermission v6 = requests[1].IpPermissions.Single();
			Assert.IsEmpty(v6.Ipv4Ranges ?? new List<IpRange>());
			Assert.AreEqual("2001:db8::7/128", v6.Ipv6Ranges.Single().CidrIpv6);
			Assert.AreEqual($"ubacloud until={until.ToUnixTimeSeconds()}", v6.Ipv6Ranges.Single().Description);
		}

		[TestMethod]
		public async Task Allow_ip_failure_throws()
		{
			_ec2.Setup(x => x.AuthorizeSecurityGroupIngressAsync(It.IsAny<AuthorizeSecurityGroupIngressRequest>(), It.IsAny<CancellationToken>()))
				.ThrowsAsync(new AmazonEC2Exception("rules per security group limit exceeded") { ErrorCode = "RulesPerSecurityGroupLimitExceeded" });

			await Assert.ThrowsAsync<AmazonEC2Exception>(() => CreateProvider().AllowIpAsync("i-spot1", "198.51.100.7/32", s_start.AddHours(2), CancellationToken.None));

			_options.SecurityGroupId = String.Empty;
			await Assert.ThrowsAsync<InvalidOperationException>(() => CreateProvider().AllowIpAsync("i-spot1", "198.51.100.7/32", s_start.AddHours(2), CancellationToken.None));
		}

		[TestMethod]
		public async Task Duplicate_rule_extends_description()
		{
			SetupDuplicate();
			SetupRules(
				Rule("sgr-other", "198.51.100.8/32", $"ubacloud until={s_start.AddHours(1).ToUnixTimeSeconds()}"),
				Rule("sgr-mine", "198.51.100.7/32", $"ubacloud until={s_start.AddHours(1).ToUnixTimeSeconds()}"),
				Rule("sgr-egress", "198.51.100.7/32", $"ubacloud until={s_start.AddHours(1).ToUnixTimeSeconds()}", egress: true));
			List<UpdateSecurityGroupRuleDescriptionsIngressRequest> updates = CaptureDescriptionUpdates();
			AwsProvider provider = CreateProvider();

			await provider.AllowIpAsync("i-spot1", "198.51.100.7/32", s_start.AddHours(3), CancellationToken.None);
			await provider.AllowIpAsync("i-spot1", "198.51.100.7/32", s_start.AddMinutes(30), CancellationToken.None);

			UpdateSecurityGroupRuleDescriptionsIngressRequest update = updates.Single();
			Assert.AreEqual(SecurityGroupId, update.GroupId);
			Assert.AreEqual("sgr-mine", update.SecurityGroupRuleDescriptions.Single().SecurityGroupRuleId);
			Assert.AreEqual($"ubacloud until={s_start.AddHours(3).ToUnixTimeSeconds()}", update.SecurityGroupRuleDescriptions.Single().Description);
			_ec2.Verify(x => x.DescribeSecurityGroupRulesAsync(It.Is<DescribeSecurityGroupRulesRequest>(r => r.Filters.Any(f => f.Name == "group-id" && f.Values.SequenceEqual(new[] { SecurityGroupId }))), It.IsAny<CancellationToken>()), Times.AtLeastOnce);
		}

		[TestMethod]
		public async Task Duplicate_of_baseline_rule_is_left_untouched()
		{
			SetupDuplicate();
			SetupRules(Rule("sgr-studio", "198.51.100.7/32", "studio office"), Rule("sgr-blank", "198.51.100.9/32", null));
			List<UpdateSecurityGroupRuleDescriptionsIngressRequest> updates = CaptureDescriptionUpdates();
			AwsProvider provider = CreateProvider();

			await provider.AllowIpAsync("i-spot1", "198.51.100.7/32", s_start.AddHours(3), CancellationToken.None);
			await provider.AllowIpAsync("i-spot1", "198.51.100.9/32", s_start.AddHours(3), CancellationToken.None);

			Assert.IsEmpty(updates);
			_ec2.Verify(x => x.RevokeSecurityGroupIngressAsync(It.IsAny<RevokeSecurityGroupIngressRequest>(), It.IsAny<CancellationToken>()), Times.Never);
		}

		[TestMethod]
		public async Task Expired_prefixed_rule_revoked_baseline_kept()
		{
			long past = s_start.AddMinutes(-1).ToUnixTimeSeconds();
			long future = s_start.AddMinutes(10).ToUnixTimeSeconds();
			SetupRules(
				new[]
				{
					Rule("sgr-expired", "198.51.100.7/32", $"ubacloud until={past}"),
					Rule("sgr-live", "198.51.100.8/32", $"ubacloud until={future}"),
					Rule("sgr-studio", "203.0.113.0/24", "studio office"),
				},
				new[]
				{
					Rule("sgr-expired6", "2001:db8::7/128", $"ubacloud until={past}"),
					Rule("sgr-lookalike", "198.51.100.9/32", $"ubacloud until={past} keep"),
					Rule("sgr-egress", "0.0.0.0/0", $"ubacloud until={past}", egress: true),
				});
			List<RevokeSecurityGroupIngressRequest> revokes = new List<RevokeSecurityGroupIngressRequest>();
			_ec2.Setup(x => x.RevokeSecurityGroupIngressAsync(It.IsAny<RevokeSecurityGroupIngressRequest>(), It.IsAny<CancellationToken>()))
				.Callback<RevokeSecurityGroupIngressRequest, CancellationToken>((r, _) => revokes.Add(r))
				.ReturnsAsync(new RevokeSecurityGroupIngressResponse { Return = true });

			await CreateProvider().RevokeExpiredAsync(s_start, CancellationToken.None);

			Assert.AreEqual(SecurityGroupId, revokes.Single().GroupId);
			CollectionAssert.AreEquivalent(new[] { "sgr-expired", "sgr-expired6" }, revokes.Single().SecurityGroupRuleIds);
		}

		[TestMethod]
		public async Task Revoke_failure_throws()
		{
			SetupRules(Rule("sgr-expired", "198.51.100.7/32", $"ubacloud until={s_start.AddMinutes(-1).ToUnixTimeSeconds()}"));
			_ec2.Setup(x => x.RevokeSecurityGroupIngressAsync(It.IsAny<RevokeSecurityGroupIngressRequest>(), It.IsAny<CancellationToken>()))
				.ReturnsAsync(new RevokeSecurityGroupIngressResponse { Return = false });

			await Assert.ThrowsAsync<InvalidOperationException>(() => CreateProvider().RevokeExpiredAsync(s_start, CancellationToken.None));
		}

		static X509Certificate2 CreateCert(string subject)
		{
			using RSA rsa = RSA.Create(2048);
			CertificateRequest request = new CertificateRequest(subject, rsa, HashAlgorithmName.SHA256, RSASignaturePadding.Pkcs1);
			return request.CreateSelfSigned(s_start.AddYears(-1), s_start.AddYears(10));
		}

		void UseIdentityCert(X509Certificate2 cert) => _options.IdentityCertPem = cert.ExportCertificatePem();

		static string Document(string instanceId, string account = AccountId, string region = "us-east-1")
			=> $"{{\n  \"accountId\" : \"{account}\",\n  \"architecture\" : \"x86_64\",\n  \"availabilityZone\" : \"{region}a\",\n  \"instanceId\" : \"{instanceId}\",\n  \"instanceType\" : \"c6a.8xlarge\",\n  \"pendingTime\" : \"2026-11-04T11:50:00Z\",\n  \"region\" : \"{region}\",\n  \"version\" : \"2017-09-30\"\n}}";

		// The rsa2048 document as IMDS serves it: base64 PKCS7 with the content attached, no certificates, wrapped lines.
		static string SignDocument(X509Certificate2 cert, string document, bool embedCert = false)
		{
			SignedCms cms = new SignedCms(new ContentInfo(Encoding.UTF8.GetBytes(document)), false);
			cms.ComputeSignature(new CmsSigner(cert) { IncludeOption = embedCert ? X509IncludeOption.EndCertOnly : X509IncludeOption.None });
			return Convert.ToBase64String(cms.Encode(), Base64FormattingOptions.InsertLineBreaks);
		}

		void SetupKnownInstance(string instanceId)
		{
			_ec2.Setup(x => x.DescribeInstancesAsync(It.Is<DescribeInstancesRequest>(r => r.Filters.Any(f => f.Name == "instance-id" && f.Values.Contains(instanceId))), It.IsAny<CancellationToken>()))
				.ReturnsAsync(new DescribeInstancesResponse { Reservations = new List<Reservation> { new Reservation { Instances = new List<Ec2Instance> { Vm(instanceId, "203.0.113.1", s_start) } } } });
		}

		List<AuthorizeSecurityGroupIngressRequest> CaptureAuthorize()
		{
			List<AuthorizeSecurityGroupIngressRequest> requests = new List<AuthorizeSecurityGroupIngressRequest>();
			_ec2.Setup(x => x.AuthorizeSecurityGroupIngressAsync(It.IsAny<AuthorizeSecurityGroupIngressRequest>(), It.IsAny<CancellationToken>()))
				.Callback<AuthorizeSecurityGroupIngressRequest, CancellationToken>((r, _) => requests.Add(r))
				.ReturnsAsync(new AuthorizeSecurityGroupIngressResponse { Return = true });
			return requests;
		}

		void SetupDuplicate()
		{
			_ec2.Setup(x => x.AuthorizeSecurityGroupIngressAsync(It.IsAny<AuthorizeSecurityGroupIngressRequest>(), It.IsAny<CancellationToken>()))
				.ThrowsAsync(new AmazonEC2Exception("the specified rule already exists") { ErrorCode = "InvalidPermission.Duplicate" });
		}

		List<UpdateSecurityGroupRuleDescriptionsIngressRequest> CaptureDescriptionUpdates()
		{
			List<UpdateSecurityGroupRuleDescriptionsIngressRequest> updates = new List<UpdateSecurityGroupRuleDescriptionsIngressRequest>();
			_ec2.Setup(x => x.UpdateSecurityGroupRuleDescriptionsIngressAsync(It.IsAny<UpdateSecurityGroupRuleDescriptionsIngressRequest>(), It.IsAny<CancellationToken>()))
				.Callback<UpdateSecurityGroupRuleDescriptionsIngressRequest, CancellationToken>((r, _) => updates.Add(r))
				.ReturnsAsync(new UpdateSecurityGroupRuleDescriptionsIngressResponse { Return = true });
			return updates;
		}

		static SecurityGroupRule Rule(string id, string cidr, string? description, bool egress = false)
		{
			SecurityGroupRule rule = new SecurityGroupRule { SecurityGroupRuleId = id, GroupId = SecurityGroupId, IsEgress = egress, IpProtocol = "tcp", FromPort = 7000, ToPort = 7001, Description = description };
			if (cidr.Contains(':', StringComparison.Ordinal))
			{
				rule.CidrIpv6 = cidr;
			}
			else
			{
				rule.CidrIpv4 = cidr;
			}
			return rule;
		}

		void SetupRules(params SecurityGroupRule[] rules) => SetupRules(new[] { rules });

		void SetupRules(params SecurityGroupRule[][] pages)
		{
			for (int idx = 0; idx < pages.Length; idx++)
			{
				string? token = idx == 0 ? null : $"rules{idx}";
				DescribeSecurityGroupRulesResponse response = new DescribeSecurityGroupRulesResponse
				{
					SecurityGroupRules = pages[idx].ToList(),
					NextToken = idx + 1 < pages.Length ? $"rules{idx + 1}" : null,
				};
				_ec2.Setup(x => x.DescribeSecurityGroupRulesAsync(It.Is<DescribeSecurityGroupRulesRequest>(r => r.NextToken == token), It.IsAny<CancellationToken>())).ReturnsAsync(response);
			}
		}

		[TestMethod]
		public async Task Secret_round_trip()
		{
			Dictionary<string, string> stored = new Dictionary<string, string>();
			Mock<IAmazonSecretsManager> client = new Mock<IAmazonSecretsManager>();
			client.Setup(x => x.PutSecretValueAsync(It.IsAny<PutSecretValueRequest>(), It.IsAny<CancellationToken>()))
				.Callback<PutSecretValueRequest, CancellationToken>((r, _) => stored[r.SecretId] = r.SecretString)
				.ReturnsAsync(new PutSecretValueResponse());
			client.Setup(x => x.GetSecretValueAsync(It.IsAny<GetSecretValueRequest>(), It.IsAny<CancellationToken>()))
				.Returns<GetSecretValueRequest, CancellationToken>((r, _) => stored.TryGetValue(r.SecretId, out string? value)
					? Task.FromResult(new GetSecretValueResponse { SecretString = value })
					: Task.FromException<GetSecretValueResponse>(new ResourceNotFoundException("Secrets Manager can't find the specified secret.")));
			AwsSecretStore store = new AwsSecretStore(client.Object);

			await store.PutAsync("ubacloud-t23-users", "{\"alice\":{\"version\":2}}", CancellationToken.None);

			Assert.AreEqual("{\"alice\":{\"version\":2}}", await store.GetAsync("ubacloud-t23-users", CancellationToken.None));
			Assert.IsNull(await store.GetAsync("ubacloud-t23-missing", CancellationToken.None));
		}

		[TestMethod]
		public async Task Get_or_create_puts_once_with_fixed_request_token()
		{
			List<PutSecretValueRequest> puts = new List<PutSecretValueRequest>();
			Mock<IAmazonSecretsManager> client = new Mock<IAmazonSecretsManager>();
			client.Setup(x => x.GetSecretValueAsync(It.IsAny<GetSecretValueRequest>(), It.IsAny<CancellationToken>()))
				.ThrowsAsync(new ResourceNotFoundException("Secrets Manager can't find the specified secret value for staging label: AWSCURRENT"));
			client.Setup(x => x.PutSecretValueAsync(It.IsAny<PutSecretValueRequest>(), It.IsAny<CancellationToken>()))
				.Callback<PutSecretValueRequest, CancellationToken>((r, _) => puts.Add(r))
				.ReturnsAsync(new PutSecretValueResponse());
			ISecretStore store = new AwsSecretStore(client.Object);

			string signingKey = await store.GetOrCreateAsync("ubacloud-t23-signing", () => "generated", CancellationToken.None);
			await store.GetOrCreateAsync("ubacloud-t23-signing", () => "again", CancellationToken.None);
			await store.GetOrCreateAsync("ubacloud-t23-admin", () => "admin", CancellationToken.None);

			Assert.AreEqual("generated", signingKey);
			Assert.AreEqual("ubacloud-t23-signing", puts[0].SecretId);
			Assert.AreEqual("generated", puts[0].SecretString);
			Assert.IsTrue(puts[0].ClientRequestToken.Length is >= 32 and <= 64, puts[0].ClientRequestToken);
			Assert.AreEqual(puts[0].ClientRequestToken, puts[1].ClientRequestToken, "same token for the same secret: only the first put creates a version");
			Assert.AreNotEqual(puts[0].ClientRequestToken, puts[2].ClientRequestToken);
		}

		[TestMethod]
		public async Task Get_or_create_returns_stored_value_when_version_exists()
		{
			Mock<IAmazonSecretsManager> client = new Mock<IAmazonSecretsManager>();
			client.SetupSequence(x => x.GetSecretValueAsync(It.IsAny<GetSecretValueRequest>(), It.IsAny<CancellationToken>()))
				.ThrowsAsync(new ResourceNotFoundException("no value"))
				.ReturnsAsync(new GetSecretValueResponse { SecretString = "stored" });
			client.Setup(x => x.PutSecretValueAsync(It.IsAny<PutSecretValueRequest>(), It.IsAny<CancellationToken>()))
				.ThrowsAsync(new ResourceExistsException("A resource with the ID you requested already exists."));
			ISecretStore store = new AwsSecretStore(client.Object);

			Assert.AreEqual("stored", await store.GetOrCreateAsync("ubacloud-t23-admin", () => "lost race", CancellationToken.None));
		}

		[TestMethod]
		public async Task Get_or_create_rereads_when_token_was_used_with_another_value()
		{
			Mock<IAmazonSecretsManager> client = new Mock<IAmazonSecretsManager>();
			client.SetupSequence(x => x.GetSecretValueAsync(It.IsAny<GetSecretValueRequest>(), It.IsAny<CancellationToken>()))
				.ThrowsAsync(new ResourceNotFoundException("no value"))
				.ReturnsAsync(new GetSecretValueResponse { SecretString = "stored" });
			client.Setup(x => x.PutSecretValueAsync(It.IsAny<PutSecretValueRequest>(), It.IsAny<CancellationToken>()))
				.ThrowsAsync(new InvalidRequestException("You can't modify an existing version, you can only create a new version."));
			ISecretStore store = new AwsSecretStore(client.Object);

			Assert.AreEqual("stored", await store.GetOrCreateAsync("ubacloud-t23-signing", () => "retry value", CancellationToken.None));
		}

		[TestMethod]
		public async Task Get_or_create_retries_a_read_that_lags_the_existing_version()
		{
			Mock<IAmazonSecretsManager> client = new Mock<IAmazonSecretsManager>();
			client.SetupSequence(x => x.GetSecretValueAsync(It.IsAny<GetSecretValueRequest>(), It.IsAny<CancellationToken>()))
				.ThrowsAsync(new ResourceNotFoundException("no value"))
				.ThrowsAsync(new ResourceNotFoundException("not visible yet"))
				.ReturnsAsync(new GetSecretValueResponse { SecretString = "stored" });
			client.Setup(x => x.PutSecretValueAsync(It.IsAny<PutSecretValueRequest>(), It.IsAny<CancellationToken>()))
				.ThrowsAsync(new ResourceExistsException("A resource with the ID you requested already exists."));
			ISecretStore store = new AwsSecretStore(client.Object);

			Assert.AreEqual("stored", await store.GetOrCreateAsync("ubacloud-t23-admin", () => "lost race", CancellationToken.None));
			client.Verify(x => x.GetSecretValueAsync(It.IsAny<GetSecretValueRequest>(), It.IsAny<CancellationToken>()), Times.Exactly(3));
		}

		[TestMethod]
		public async Task Get_or_create_keeps_existing_value()
		{
			Mock<IAmazonSecretsManager> client = new Mock<IAmazonSecretsManager>();
			client.Setup(x => x.GetSecretValueAsync(It.IsAny<GetSecretValueRequest>(), It.IsAny<CancellationToken>()))
				.ReturnsAsync(new GetSecretValueResponse { SecretString = "existing" });
			ISecretStore store = new AwsSecretStore(client.Object);

			Assert.AreEqual("existing", await store.GetOrCreateAsync("ubacloud-t23-admin", () => "new", CancellationToken.None));
			client.Verify(x => x.PutSecretValueAsync(It.IsAny<PutSecretValueRequest>(), It.IsAny<CancellationToken>()), Times.Never());
		}
	}
}
