// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Security.Cryptography;
using System.Text;
using Google.Api.Gax;
using Google.Api.Gax.Grpc;
using Google.Cloud.Compute.V1;
using Google.Cloud.SecretManager.V1;
using Google.LongRunning;
using Google.Protobuf;
using Google.Protobuf.WellKnownTypes;
using EpicGames.Horde;
using EpicGames.Horde.Agents.Leases;
using Grpc.Core;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.IdentityModel.JsonWebTokens;
using Microsoft.IdentityModel.Protocols;
using Microsoft.IdentityModel.Protocols.OpenIdConnect;
using Microsoft.IdentityModel.Tokens;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using Moq;
using UBACloud.Leases;
using UBACloud.Providers;
using UBACloud.Providers.Gcp;
using UBACloud.Tests.Support;
using ComputeOperation = Google.Cloud.Compute.V1.Operation;

namespace UBACloud.Tests.Providers
{
	/// <summary>
	/// Serves a fixed list through the generated clients' paged return type.
	/// </summary>
	sealed class StaticPagedAsyncEnumerable<TResponse, TResource> : PagedAsyncEnumerable<TResponse, TResource>
	{
		readonly IReadOnlyList<TResource> _items;

		public StaticPagedAsyncEnumerable(IEnumerable<TResource> items) => _items = items.ToList();

		public override async IAsyncEnumerator<TResource> GetAsyncEnumerator(CancellationToken cancellationToken = default)
		{
			foreach (TResource item in _items)
			{
				await Task.Yield();
				yield return item;
			}
		}
	}

	[TestClass]
	public class GcpProviderTests
	{
		const string Project = "proj";
		const string Zone = "europe-west4-a";
		const string SpotMig = "ubacloud-t17-spot";
		const string OnDemandMig = "ubacloud-t17-ondemand";
		const string BrokerUrl = "https://broker.example";
		const string Network = "https://www.googleapis.com/compute/v1/projects/proj/global/networks/ubacloud-t17";

		readonly ManualTimeProvider _time = new ManualTimeProvider(new DateTimeOffset(2026, 11, 4, 12, 0, 0, TimeSpan.Zero));
		readonly Mock<InstanceGroupManagersClient> _groups = new Mock<InstanceGroupManagersClient>();
		readonly Mock<InstancesClient> _instances = new Mock<InstancesClient>();
		readonly Mock<FirewallsClient> _firewalls = new Mock<FirewallsClient>();
		readonly Mock<IConfigurationManager<OpenIdConnectConfiguration>> _google = new Mock<IConfigurationManager<OpenIdConnectConfiguration>>();
		readonly RsaSecurityKey _googleKey = new RsaSecurityKey(RSA.Create(2048)) { KeyId = "google-test" };
		readonly GcpOptions _options = new GcpOptions { Project = Project, Zone = Zone, SpotMig = SpotMig, OnDemandMig = OnDemandMig, BrokerUrl = BrokerUrl };

		public GcpProviderTests()
		{
			OpenIdConnectConfiguration configuration = new OpenIdConnectConfiguration { Issuer = "https://accounts.google.com" };
			configuration.SigningKeys.Add(_googleKey);
			_google.Setup(x => x.GetConfigurationAsync(It.IsAny<CancellationToken>())).ReturnsAsync(configuration);
		}

		GcpProvider CreateProvider() => new GcpProvider(_groups.Object, _instances.Object, _firewalls.Object, _google.Object, _options, "t17", _time);

		static string Url(string name) => $"https://www.googleapis.com/compute/v1/projects/{Project}/zones/{Zone}/instances/{name}";

		static ManagedInstance Managed(string name, string action, string? status = null)
		{
			ManagedInstance managed = new ManagedInstance { Instance = Url(name), Name = name, CurrentAction = action };
			if (status != null)
			{
				managed.InstanceStatus = status;
			}
			return managed;
		}

		static Instance Vm(string name, string natIp, DateTimeOffset created, string provisioning = "STANDARD")
		{
			Instance instance = new Instance { Name = name, CreationTimestamp = created.ToString("yyyy-MM-dd'T'HH:mm:ss.fffzzz"), Scheduling = new Scheduling { ProvisioningModel = provisioning } };
			instance.NetworkInterfaces.Add(new NetworkInterface { Network = Network, AccessConfigs = { new AccessConfig { NatIP = natIp } } });
			return instance;
		}

		static InstanceManagedByIgmError IgmError(string code, DateTimeOffset at)
			=> new InstanceManagedByIgmError { Error = new InstanceManagedByIgmErrorManagedInstanceError { Code = code, Message = code }, Timestamp = at.ToString("yyyy-MM-dd'T'HH:mm:ss.fffzzz") };

		void SetupGroup(string mig, int targetSize, params ManagedInstance[] members)
		{
			_groups.Setup(x => x.GetAsync(It.Is<GetInstanceGroupManagerRequest>(r => r.Project == Project && r.Zone == Zone && r.InstanceGroupManager == mig), It.IsAny<CallSettings>()))
				.ReturnsAsync(new InstanceGroupManager { Name = mig, TargetSize = targetSize });
			_groups.Setup(x => x.ListManagedInstancesAsync(It.Is<ListManagedInstancesInstanceGroupManagersRequest>(r => r.Project == Project && r.Zone == Zone && r.InstanceGroupManager == mig), It.IsAny<CallSettings>()))
				.Returns(new StaticPagedAsyncEnumerable<InstanceGroupManagersListManagedInstancesResponse, ManagedInstance>(members));
		}

		void SetupErrors(string mig, params InstanceManagedByIgmError[] errors)
		{
			_groups.Setup(x => x.ListErrorsAsync(It.Is<ListErrorsInstanceGroupManagersRequest>(r => r.Project == Project && r.Zone == Zone && r.InstanceGroupManager == mig), It.IsAny<CallSettings>()))
				.Returns(new StaticPagedAsyncEnumerable<InstanceGroupManagersListErrorsResponse, InstanceManagedByIgmError>(errors));
		}

		void SetupInstances(params Instance[] vms)
		{
			_instances.Setup(x => x.ListAsync(It.Is<ListInstancesRequest>(r => r.Project == Project && r.Zone == Zone && r.Filter == "labels.ubacloud-install = \"t17\""), It.IsAny<CallSettings>()))
				.Returns(new StaticPagedAsyncEnumerable<InstanceList, Instance>(vms));
		}

		void SetupDefaultInventory()
		{
			DateTimeOffset created = _time.GetUtcNow().AddMinutes(-5);
			SetupGroup(SpotMig, 2, Managed("a", "NONE"), Managed("b", "CREATING"));
			SetupGroup(OnDemandMig, 2, Managed("c", "DELETING"), Managed("d", "VERIFYING"));
			SetupErrors(SpotMig);
			SetupInstances(
				Vm("a", "203.0.113.1", created, "SPOT"),
				Vm("b", "203.0.113.2", created, "SPOT"),
				Vm("c", "203.0.113.3", created),
				Vm("e", "203.0.113.5", created, "SPOT"));
		}

		[TestMethod]
		public async Task List_merges_migs_labels_and_statuses()
		{
			SetupDefaultInventory();
			DateTimeOffset created = _time.GetUtcNow().AddMinutes(-5);

			HelperInventory inventory = await CreateProvider().ListAsync(CancellationToken.None);

			Assert.AreEqual(2, inventory.SpotTarget);
			Assert.AreEqual(2, inventory.OnDemandTarget);
			Assert.IsFalse(inventory.SpotStockoutSignal);
			Dictionary<string, Helper> helpers = inventory.Helpers.ToDictionary(h => h.InstanceId);
			Assert.HasCount(5, helpers);
			Assert.AreEqual(new Helper("a", "203.0.113.1", true, created, HelperStatus.Running, true), helpers["a"]);
			Assert.AreEqual(new Helper("b", "203.0.113.2", true, created, HelperStatus.Starting, true), helpers["b"]);
			Assert.AreEqual(new Helper("c", "203.0.113.3", false, created, HelperStatus.Deleting, true), helpers["c"]);
			Assert.AreEqual(new Helper("d", "", false, DateTimeOffset.MinValue, HelperStatus.Starting, true), helpers["d"], "MIG member without an instance resource yet has no known creation time");
			Assert.AreEqual(new Helper("e", "203.0.113.5", true, created, HelperStatus.Running, false), helpers["e"], "labelled instance in neither MIG");
		}

		[TestMethod]
		public async Task Resize_called_per_group()
		{
			_groups.Setup(x => x.ResizeAsync(It.IsAny<ResizeInstanceGroupManagerRequest>(), It.IsAny<CallSettings>()))
				.ReturnsAsync((Google.LongRunning.Operation<ComputeOperation, ComputeOperation>)null!);

			await CreateProvider().SetTargetAsync(3, 1, CancellationToken.None);

			_groups.Verify(x => x.ResizeAsync(It.Is<ResizeInstanceGroupManagerRequest>(r => r.Project == Project && r.Zone == Zone && r.InstanceGroupManager == SpotMig && r.Size == 3), It.IsAny<CallSettings>()), Times.Once);
			_groups.Verify(x => x.ResizeAsync(It.Is<ResizeInstanceGroupManagerRequest>(r => r.Project == Project && r.Zone == Zone && r.InstanceGroupManager == OnDemandMig && r.Size == 1), It.IsAny<CallSettings>()), Times.Once);
			_groups.Verify(x => x.ResizeAsync(It.IsAny<ResizeInstanceGroupManagerRequest>(), It.IsAny<CallSettings>()), Times.Exactly(2));
		}

		[TestMethod]
		public async Task Delete_uses_delete_instances()
		{
			SetupDefaultInventory();
			_groups.Setup(x => x.DeleteInstancesAsync(It.IsAny<DeleteInstancesInstanceGroupManagerRequest>(), It.IsAny<CallSettings>()))
				.ReturnsAsync((Google.LongRunning.Operation<ComputeOperation, ComputeOperation>)null!);

			await CreateProvider().DeleteAsync("d", CancellationToken.None);

			_groups.Verify(x => x.DeleteInstancesAsync(
				It.Is<DeleteInstancesInstanceGroupManagerRequest>(r => r.Project == Project && r.Zone == Zone && r.InstanceGroupManager == OnDemandMig
					&& r.InstanceGroupManagersDeleteInstancesRequestResource.Instances.SequenceEqual(new[] { Url("d") })),
				It.IsAny<CallSettings>()), Times.Once);
			_instances.Verify(x => x.DeleteAsync(It.IsAny<DeleteInstanceRequest>(), It.IsAny<CallSettings>()), Times.Never);
		}

		[TestMethod]
		public async Task Delete_of_instance_outside_both_groups_deletes_the_instance()
		{
			SetupDefaultInventory();
			_instances.Setup(x => x.DeleteAsync(It.IsAny<DeleteInstanceRequest>(), It.IsAny<CallSettings>()))
				.ReturnsAsync((Google.LongRunning.Operation<ComputeOperation, ComputeOperation>)null!);

			await CreateProvider().DeleteAsync("e", CancellationToken.None);

			_instances.Verify(x => x.DeleteAsync(It.Is<DeleteInstanceRequest>(r => r.Project == Project && r.Zone == Zone && r.Instance == "e"), It.IsAny<CallSettings>()), Times.Once);
			_groups.Verify(x => x.DeleteInstancesAsync(It.IsAny<DeleteInstancesInstanceGroupManagerRequest>(), It.IsAny<CallSettings>()), Times.Never);
		}

		[TestMethod]
		public async Task Stockout_signal_from_list_errors()
		{
			SetupDefaultInventory();
			DateTimeOffset now = _time.GetUtcNow();
			GcpProvider provider = CreateProvider();

			SetupErrors(SpotMig, IgmError("ZONE_RESOURCE_POOL_EXHAUSTED_WITH_DETAILS", now.AddMinutes(-3)), IgmError("CONDITION_NOT_MET", now.AddSeconds(-30)));
			bool oldOrUnrelated = (await provider.ListAsync(CancellationToken.None)).SpotStockoutSignal;
			SetupErrors(SpotMig, IgmError("ZONE_RESOURCE_POOL_EXHAUSTED_WITH_DETAILS", now.AddSeconds(-90)));
			bool recentPrefix = (await provider.ListAsync(CancellationToken.None)).SpotStockoutSignal;
			SetupErrors(SpotMig, IgmError("QUOTA_EXCEEDED", now.AddSeconds(-10)));
			bool recentExact = (await provider.ListAsync(CancellationToken.None)).SpotStockoutSignal;
			_options.StockoutCodes = new List<string> { "CUSTOM_CODE" };
			bool notConfigured = (await provider.ListAsync(CancellationToken.None)).SpotStockoutSignal;

			Assert.IsFalse(oldOrUnrelated);
			Assert.IsTrue(recentPrefix);
			Assert.IsTrue(recentExact);
			Assert.IsFalse(notConfigured);
		}

		[TestMethod]
		[DataRow("STOPPING")]
		[DataRow("STOPPED")]
		[DataRow("TERMINATED")]
		[DataRow("SUSPENDING")]
		[DataRow("SUSPENDED")]
		public async Task Stopped_member_is_starting_not_running(string status)
		{
			DateTimeOffset created = _time.GetUtcNow().AddMinutes(-5);
			SetupGroup(SpotMig, 2, Managed("a", "NONE", status), Managed("b", "DELETING", status));
			SetupGroup(OnDemandMig, 1, Managed("c", "NONE", "RUNNING"));
			SetupErrors(SpotMig);
			SetupInstances(Vm("a", "203.0.113.1", created, "SPOT"), Vm("b", "203.0.113.2", created, "SPOT"), Vm("c", "203.0.113.3", created));

			Dictionary<string, Helper> helpers = (await CreateProvider().ListAsync(CancellationToken.None)).Helpers.ToDictionary(h => h.InstanceId);

			Assert.AreEqual(HelperStatus.Starting, helpers["a"].Status, "a preempted spot VM waits for the group's repair");
			Assert.AreEqual(HelperStatus.Deleting, helpers["b"].Status, "the group's own action wins");
			Assert.AreEqual(HelperStatus.Running, helpers["c"].Status);
		}

		[TestMethod]
		public async Task Stockout_fallback_does_not_count_stopped_spot_member()
		{
			DateTimeOffset created = _time.GetUtcNow().AddMinutes(-5);
			SetupGroup(SpotMig, 1, Managed("a", "NONE", "TERMINATED"));
			SetupGroup(OnDemandMig, 0);
			SetupInstances(Vm("a", "203.0.113.1", created, "SPOT"));
			GcpProvider provider = CreateProvider();
			LeaseBook book = new LeaseBook(new byte[32], CasPartition.Shared, NullLogger<LeaseBook>.Instance);
			Sizer sizer = new Sizer(TestBroker.Options(8));

			SizeResult result = null!;
			foreach (int step in new[] { 0, 50, 50 })
			{
				_time.Advance(TimeSpan.FromSeconds(step));
				DateTimeOffset now = _time.GetUtcNow();
				SetupErrors(SpotMig, IgmError("ZONE_RESOURCE_POOL_EXHAUSTED", now.AddSeconds(-10)));
				HelperInventory inventory = await provider.ListAsync(CancellationToken.None);
				book.ApplyInventory(inventory, now);
				sizer.Record503("alice", "r1", now);
				sizer.Record503("bob", "r1", now);
				result = sizer.Size(book.Snapshot(), inventory.SpotStockoutSignal, now);
			}

			Assert.IsTrue(result.OnDemandFallback);
			Assert.AreEqual(1, result.SpotTarget, "the stopped member keeps its slot in the group");
			Assert.AreEqual(2, result.OnDemandTarget, "a stopped spot member is no running capacity");
		}

		// The group repairs a preempted spot VM by recreating it under the same name; until then the broker leaves it alone,
		// and once it has been silent for the silence limit it is deleted like any helper that never came up.
		[TestMethod]
		public async Task Stopped_spot_member_is_kept_for_the_silence_limit_then_deleted_from_its_group()
		{
			DateTimeOffset created = _time.GetUtcNow().AddMinutes(-5);
			SetupGroup(SpotMig, 1, Managed("a", "NONE", "RUNNING"));
			SetupGroup(OnDemandMig, 0);
			SetupErrors(SpotMig);
			SetupInstances(Vm("a", "203.0.113.1", created, "SPOT"));
			_groups.Setup(x => x.DeleteInstancesAsync(It.IsAny<DeleteInstancesInstanceGroupManagerRequest>(), It.IsAny<CallSettings>()))
				.ReturnsAsync((Google.LongRunning.Operation<ComputeOperation, ComputeOperation>)null!);
			LeaseBook book = new LeaseBook(new byte[32], CasPartition.Shared, NullLogger<LeaseBook>.Instance);
			using Reconciler reconciler = new Reconciler(CreateProvider(), book, new Sizer(TestBroker.Options(8)), TestBroker.Options(8), _time, NullLogger<Reconciler>.Instance);

			await reconciler.TickAsync(_time.GetUtcNow(), CancellationToken.None);
			Guid boot = Guid.NewGuid();
			Assert.IsTrue(book.ApplyRegistration("a", boot, 8, 7000, null, _time.GetUtcNow()));
			Assert.IsTrue(book.ApplyHeartbeat("a", boot, AgentState.Preempted, null, _time.GetUtcNow()));
			SetupGroup(SpotMig, 1, Managed("a", "NONE", "TERMINATED"));

			for (int i = 0; i < 5; i++)
			{
				_time.Advance(TimeSpan.FromSeconds(30));
				await reconciler.TickAsync(_time.GetUtcNow(), CancellationToken.None);
			}
			Assert.AreEqual(HelperStatus.Starting, book.Get("a")!.Status);
			_groups.Verify(x => x.DeleteInstancesAsync(It.IsAny<DeleteInstancesInstanceGroupManagerRequest>(), It.IsAny<CallSettings>()), Times.Never);
			_groups.Verify(x => x.ResizeAsync(It.IsAny<ResizeInstanceGroupManagerRequest>(), It.IsAny<CallSettings>()), Times.Never, "the stopped member still fills the group's target");

			_time.Advance(TimeSpan.FromSeconds(30));
			await reconciler.TickAsync(_time.GetUtcNow(), CancellationToken.None);
			_groups.Verify(x => x.DeleteInstancesAsync(
				It.Is<DeleteInstancesInstanceGroupManagerRequest>(r => r.InstanceGroupManager == SpotMig && r.InstanceGroupManagersDeleteInstancesRequestResource.Instances.SequenceEqual(new[] { Url("a") })),
				It.IsAny<CallSettings>()), Times.Once);
		}

		[TestMethod]
		public async Task Preempted_member_recreated_by_the_group_becomes_claimable()
		{
			DateTimeOffset created = _time.GetUtcNow().AddMinutes(-5);
			SetupGroup(SpotMig, 1, Managed("a", "NONE", "RUNNING"));
			SetupGroup(OnDemandMig, 0);
			SetupErrors(SpotMig);
			SetupInstances(Vm("a", "203.0.113.1", created, "SPOT"));
			GcpProvider provider = CreateProvider();
			LeaseBook book = new LeaseBook(new byte[32], CasPartition.Shared, NullLogger<LeaseBook>.Instance);
			book.ApplyInventory(await provider.ListAsync(CancellationToken.None), _time.GetUtcNow());
			Guid oldBoot = Guid.NewGuid();
			Assert.IsTrue(book.ApplyRegistration("a", oldBoot, 8, 7000, null, _time.GetUtcNow()));
			Assert.IsTrue(book.ApplyHeartbeat("a", oldBoot, AgentState.Preempted, null, _time.GetUtcNow()));

			SetupGroup(SpotMig, 1, Managed("a", "NONE", "TERMINATED"));
			book.ApplyInventory(await provider.ListAsync(CancellationToken.None), _time.GetUtcNow());
			Assert.IsFalse(book.TryClaim("a", "alice", "shared", 2, _time.GetUtcNow(), out _), "a stopped member is not claimable");

			_time.Advance(TimeSpan.FromMinutes(1));
			SetupGroup(SpotMig, 1, Managed("a", "RECREATING", "PROVISIONING"));
			book.ApplyInventory(await provider.ListAsync(CancellationToken.None), _time.GetUtcNow());
			Assert.AreEqual(HelperStatus.Starting, book.Get("a")!.Status);

			SetupGroup(SpotMig, 1, Managed("a", "NONE", "RUNNING"));
			SetupInstances(Vm("a", "203.0.113.9", _time.GetUtcNow(), "SPOT"));
			book.ApplyInventory(await provider.ListAsync(CancellationToken.None), _time.GetUtcNow());
			Guid newBoot = Guid.NewGuid();
			Assert.IsTrue(book.ApplyRegistration("a", newBoot, 8, 7000, null, _time.GetUtcNow()));

			Assert.AreEqual(HelperState.Idle, book.Get("a")!.State);
			Assert.AreEqual("203.0.113.9", book.Get("a")!.PublicIp);
			Assert.IsTrue(book.TryClaim("a", "alice", "shared", 2, _time.GetUtcNow(), out _));
		}

		string IdentityToken(DateTimeOffset issuedAt, string project = Project, string instanceId = "1001", string audience = BrokerUrl, string issuer = "https://accounts.google.com", SecurityKey? key = null)
		{
			Dictionary<string, object> computeEngine = new Dictionary<string, object>
			{
				["project_id"] = project,
				["project_number"] = 123456789,
				["zone"] = Zone,
				["instance_id"] = instanceId,
				["instance_name"] = "a",
			};
			SecurityTokenDescriptor descriptor = new SecurityTokenDescriptor
			{
				Issuer = issuer,
				Audience = audience,
				IssuedAt = issuedAt.UtcDateTime,
				NotBefore = issuedAt.UtcDateTime,
				Expires = issuedAt.AddHours(1).UtcDateTime,
				Claims = new Dictionary<string, object> { ["google"] = new Dictionary<string, object> { ["compute_engine"] = computeEngine } },
				SigningCredentials = new SigningCredentials(key ?? _googleKey, SecurityAlgorithms.RsaSha256),
			};
			return new JsonWebTokenHandler().CreateToken(descriptor);
		}

		void SetupIdentityInventory()
		{
			Instance helper = Vm("a", "203.0.113.1", _time.GetUtcNow().AddMinutes(-5));
			helper.Id = 1001;
			Instance other = Vm("b", "203.0.113.2", _time.GetUtcNow().AddMinutes(-5));
			other.Id = 1002;
			SetupInstances(helper, other);
		}

		[TestMethod]
		public async Task Valid_identity_token_returns_instance()
		{
			SetupIdentityInventory();

			string? instance = await CreateProvider().VerifyIdentityAsync(IdentityToken(_time.GetUtcNow().AddMinutes(-2)), CancellationToken.None);

			Assert.AreEqual("a", instance, "the instance name, resolved from the inventory by numeric id");
		}

		[TestMethod]
		public async Task Stale_identity_token_rejected()
		{
			SetupIdentityInventory();
			GcpProvider provider = CreateProvider();

			string? stale = await provider.VerifyIdentityAsync(IdentityToken(_time.GetUtcNow().AddMinutes(-11)), CancellationToken.None);
			string? fresh = await provider.VerifyIdentityAsync(IdentityToken(_time.GetUtcNow().AddMinutes(-9)), CancellationToken.None);

			Assert.IsNull(stale);
			Assert.AreEqual("a", fresh);
		}

		[TestMethod]
		public async Task Identity_token_with_wrong_signature_audience_or_issuer_rejected()
		{
			SetupIdentityInventory();
			GcpProvider provider = CreateProvider();
			DateTimeOffset issuedAt = _time.GetUtcNow().AddMinutes(-1);
			RsaSecurityKey forged = new RsaSecurityKey(RSA.Create(2048)) { KeyId = _googleKey.KeyId };

			Assert.IsNull(await provider.VerifyIdentityAsync(IdentityToken(issuedAt, key: forged), CancellationToken.None));
			Assert.IsNull(await provider.VerifyIdentityAsync(IdentityToken(issuedAt, audience: "https://other.example"), CancellationToken.None));
			Assert.IsNull(await provider.VerifyIdentityAsync(IdentityToken(issuedAt, issuer: "https://evil.example"), CancellationToken.None));
			Assert.IsNull(await provider.VerifyIdentityAsync("not.a.jwt", CancellationToken.None));
		}

		[TestMethod]
		public async Task Wrong_project_returns_null()
		{
			SetupIdentityInventory();
			GcpProvider provider = CreateProvider();
			DateTimeOffset issuedAt = _time.GetUtcNow().AddMinutes(-1);

			string? otherProject = await provider.VerifyIdentityAsync(IdentityToken(issuedAt, project: "other-proj"), CancellationToken.None);
			string? notInInventory = await provider.VerifyIdentityAsync(IdentityToken(issuedAt, instanceId: "9999"), CancellationToken.None);

			Assert.IsNull(otherProject);
			Assert.IsNull(notInInventory);
		}

		static Operation<ComputeOperation, ComputeOperation> CompletedOperation(bool failed = false)
		{
			Google.LongRunning.Operation proto = new Google.LongRunning.Operation { Name = "op", Done = true };
			if (failed)
			{
				proto.Error = new Google.Rpc.Status { Code = (int)StatusCode.PermissionDenied, Message = "denied" };
			}
			else
			{
				proto.Response = Any.Pack(new ComputeOperation { Name = "op" });
			}
			return new Operation<ComputeOperation, ComputeOperation>(proto, new Mock<OperationsClient>().Object);
		}

		static string RuleName(string cidr) => "ubacloud-t17-" + Convert.ToHexString(SHA1.HashData(Encoding.UTF8.GetBytes(cidr)))[..10].ToLowerInvariant();

		void SetupHelperLookup()
		{
			_instances.Setup(x => x.GetAsync(It.Is<GetInstanceRequest>(r => r.Project == Project && r.Zone == Zone && r.Instance == "a"), It.IsAny<CallSettings>()))
				.ReturnsAsync(Vm("a", "203.0.113.1", _time.GetUtcNow()));
		}

		[TestMethod]
		public async Task Same_cidr_twice_patches_not_inserts()
		{
			const string Cidr = "198.51.100.7/32";
			string name = RuleName(Cidr);
			SetupHelperLookup();
			Firewall? stored = null;
			_firewalls.Setup(x => x.GetAsync(It.Is<GetFirewallRequest>(r => r.Project == Project && r.Firewall == name), It.IsAny<CallSettings>()))
				.Returns(() => stored != null ? Task.FromResult(stored) : Task.FromException<Firewall>(new RpcException(new Grpc.Core.Status(StatusCode.NotFound, "missing"))));
			_firewalls.Setup(x => x.InsertAsync(It.IsAny<InsertFirewallRequest>(), It.IsAny<CallSettings>()))
				.Callback<InsertFirewallRequest, CallSettings>((r, _) => stored = r.FirewallResource.Clone())
				.ReturnsAsync(CompletedOperation());
			_firewalls.Setup(x => x.PatchAsync(It.IsAny<PatchFirewallRequest>(), It.IsAny<CallSettings>()))
				.Callback<PatchFirewallRequest, CallSettings>((r, _) => stored!.Description = r.FirewallResource.Description)
				.ReturnsAsync(CompletedOperation());
			GcpProvider provider = CreateProvider();
			DateTimeOffset first = _time.GetUtcNow().AddMinutes(10);
			DateTimeOffset second = first.AddMinutes(5);

			await provider.AllowIpAsync("a", Cidr, first, CancellationToken.None);
			await provider.AllowIpAsync("a", Cidr, second, CancellationToken.None);
			await provider.AllowIpAsync("a", Cidr, first, CancellationToken.None);

			_firewalls.Verify(x => x.InsertAsync(It.Is<InsertFirewallRequest>(r => r.Project == Project
				&& r.FirewallResource.Name == name
				&& r.FirewallResource.Network == Network
				&& r.FirewallResource.Direction == "INGRESS"
				&& r.FirewallResource.SourceRanges.SequenceEqual(new[] { Cidr })
				&& r.FirewallResource.TargetTags.SequenceEqual(new[] { "ubacloud-t17-helper" })
				&& r.FirewallResource.Allowed.Count == 1
				&& r.FirewallResource.Allowed[0].IPProtocol == "tcp"
				&& r.FirewallResource.Allowed[0].Ports.SequenceEqual(new[] { "7000-7001" })
				&& r.FirewallResource.Description == $"ubacloud until={first.ToUnixTimeSeconds()}"), It.IsAny<CallSettings>()), Times.Once);
			_firewalls.Verify(x => x.InsertAsync(It.IsAny<InsertFirewallRequest>(), It.IsAny<CallSettings>()), Times.Once);
			_firewalls.Verify(x => x.PatchAsync(It.Is<PatchFirewallRequest>(r => r.Project == Project && r.Firewall == name && r.FirewallResource.Description == $"ubacloud until={second.ToUnixTimeSeconds()}"), It.IsAny<CallSettings>()), Times.Once);
			_firewalls.Verify(x => x.PatchAsync(It.IsAny<PatchFirewallRequest>(), It.IsAny<CallSettings>()), Times.Once, "an earlier until never shortens the rule");
		}

		[TestMethod]
		public async Task Failed_rule_operation_throws()
		{
			SetupHelperLookup();
			_firewalls.Setup(x => x.GetAsync(It.IsAny<GetFirewallRequest>(), It.IsAny<CallSettings>()))
				.ThrowsAsync(new RpcException(new Grpc.Core.Status(StatusCode.NotFound, "missing")));
			_firewalls.Setup(x => x.InsertAsync(It.IsAny<InsertFirewallRequest>(), It.IsAny<CallSettings>()))
				.ReturnsAsync(CompletedOperation(failed: true));

			await Assert.ThrowsExactlyAsync<OperationFailedException>(() => CreateProvider().AllowIpAsync("a", "198.51.100.7/32", _time.GetUtcNow().AddMinutes(10), CancellationToken.None));
		}

		static Firewall Rule(string name, string description) => new Firewall { Name = name, Description = description };

		[TestMethod]
		public async Task Expired_prefixed_rule_deleted_others_untouched()
		{
			DateTimeOffset now = _time.GetUtcNow();
			string expired = RuleName("198.51.100.1/32");
			string live = RuleName("198.51.100.2/32");
			_firewalls.Setup(x => x.ListAsync(It.IsAny<ListFirewallsRequest>(), It.IsAny<CallSettings>()))
				.Returns(new StaticPagedAsyncEnumerable<FirewallList, Firewall>(new[]
				{
					Rule(expired, $"ubacloud until={now.AddSeconds(-1).ToUnixTimeSeconds()}"),
					Rule(live, $"ubacloud until={now.AddMinutes(5).ToUnixTimeSeconds()}"),
					Rule("ubacloud-t17-studio-ingress", $"ubacloud until={now.AddHours(-1).ToUnixTimeSeconds()}"),
					Rule("ubacloud-t17-x-0123456789", $"ubacloud until={now.AddHours(-1).ToUnixTimeSeconds()}"),
					Rule("ubacloud-t170-0123456789", $"ubacloud until={now.AddHours(-1).ToUnixTimeSeconds()}"),
					Rule("default-allow-ssh", $"ubacloud until={now.AddHours(-1).ToUnixTimeSeconds()}"),
					Rule("ubacloud-t17-abcdefabcd", "managed by terraform"),
				}));
			_firewalls.Setup(x => x.DeleteAsync(It.IsAny<DeleteFirewallRequest>(), It.IsAny<CallSettings>()))
				.ReturnsAsync(CompletedOperation());

			await CreateProvider().RevokeExpiredAsync(now, CancellationToken.None);

			_firewalls.Verify(x => x.ListAsync(It.Is<ListFirewallsRequest>(r => r.Project == Project && r.Filter.Contains("ubacloud-t17-", StringComparison.Ordinal)), It.IsAny<CallSettings>()), Times.Once);
			_firewalls.Verify(x => x.DeleteAsync(It.Is<DeleteFirewallRequest>(r => r.Project == Project && r.Firewall == expired), It.IsAny<CallSettings>()), Times.Once);
			_firewalls.Verify(x => x.DeleteAsync(It.IsAny<DeleteFirewallRequest>(), It.IsAny<CallSettings>()), Times.Once);
		}

		[TestMethod]
		public async Task Secret_round_trip()
		{
			Mock<SecretManagerServiceClient> client = new Mock<SecretManagerServiceClient>();
			Dictionary<string, ByteString> versions = new Dictionary<string, ByteString>();
			client.Setup(x => x.AddSecretVersionAsync(It.IsAny<AddSecretVersionRequest>(), It.IsAny<CallSettings>()))
				.Callback<AddSecretVersionRequest, CallSettings>((r, _) => versions[r.Parent] = r.Payload.Data)
				.ReturnsAsync(new SecretVersion());
			client.Setup(x => x.AccessSecretVersionAsync(It.IsAny<AccessSecretVersionRequest>(), It.IsAny<CallSettings>()))
				.Returns<AccessSecretVersionRequest, CallSettings>((r, _) =>
				{
					string parent = r.Name.Substring(0, r.Name.LastIndexOf("/versions/latest", StringComparison.Ordinal));
					return versions.TryGetValue(parent, out ByteString? data)
						? Task.FromResult(new AccessSecretVersionResponse { Name = r.Name, Payload = new SecretPayload { Data = data } })
						: Task.FromException<AccessSecretVersionResponse>(new RpcException(new Grpc.Core.Status(StatusCode.NotFound, "missing")));
				});
			GcpSecretStore store = new GcpSecretStore(client.Object, _options);

			await store.PutAsync("ubacloud-t17-users", "{\"alice\":{\"version\":2}}", CancellationToken.None);
			string? value = await store.GetAsync("ubacloud-t17-users", CancellationToken.None);
			string? missing = await store.GetAsync("ubacloud-t17-nothing", CancellationToken.None);

			Assert.AreEqual("{\"alice\":{\"version\":2}}", value);
			Assert.IsNull(missing);
			Assert.IsTrue(versions.ContainsKey("projects/proj/secrets/ubacloud-t17-users"));
		}
	}
}
