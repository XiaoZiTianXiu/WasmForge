// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.ClientModel.Primitives;
using System.Globalization;
using System.Security.Cryptography;
using System.Security.Cryptography.Pkcs;
using System.Security.Cryptography.X509Certificates;
using System.Text;
using Azure;
using Azure.Core;
using Azure.ResourceManager;
using Azure.ResourceManager.Compute;
using Azure.ResourceManager.Compute.Mocking;
using Azure.ResourceManager.Compute.Models;
using Azure.ResourceManager.Network;
using Azure.ResourceManager.Network.Mocking;
using Azure.ResourceManager.Network.Models;
using Azure.ResourceManager.Resources;
using Azure.Security.KeyVault.Secrets;
using Microsoft.Extensions.Configuration;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using Moq;
using UBACloud.Providers;
using UBACloud.Providers.Azure;
using UBACloud.Tests.Support;

namespace UBACloud.Tests.Providers
{
	/// <summary>
	/// In-memory ARM: one resource group with the spot and on-demand Flex sets, their VMs and public IPs.
	/// </summary>
	sealed class FakeArm
	{
		public const string Sub = "00000000-0000-0000-0000-000000000027";
		public const string Rg = "ubacloud-t27";
		public const string Install = "t27";
		public const string Nsg = "ubacloud-t27-helpers";
		const string RgId = "/subscriptions/" + Sub + "/resourceGroups/" + Rg;
		const string NsgId = RgId + "/providers/Microsoft.Network/networkSecurityGroups/" + Nsg;
		public static readonly DateTimeOffset Now = new DateTimeOffset(2026, 11, 4, 12, 0, 0, TimeSpan.Zero);

		public readonly Mock<ArmClient> Arm = new Mock<ArmClient>();
		public readonly List<Mock<VirtualMachineResource>> Vms = new List<Mock<VirtualMachineResource>>();
		public readonly List<PublicIPAddressResource> Ips = new List<PublicIPAddressResource>();
		public readonly Dictionary<string, Mock<VirtualMachineScaleSetResource>> Sets = new Dictionary<string, Mock<VirtualMachineScaleSetResource>>(StringComparer.OrdinalIgnoreCase);
		public readonly Dictionary<string, long> Capacity = new Dictionary<string, long>(StringComparer.OrdinalIgnoreCase) { ["spot"] = 0, ["ondemand"] = 0 };
		public readonly List<(string Set, long Capacity, WaitUntil WaitUntil)> Patches = new List<(string, long, WaitUntil)>();
		public readonly List<(string Vm, WaitUntil WaitUntil, bool? Force)> Deletes = new List<(string, WaitUntil, bool?)>();
		public int VmListings { get; private set; }
		public List<string> SpotSetStatusCodes { get; } = new List<string>();
		public readonly ManualTimeProvider Time = new ManualTimeProvider(Now);
		public readonly List<SecurityRuleResource> Rules = new List<SecurityRuleResource>();
		public readonly List<(string Name, SecurityRuleData Data, WaitUntil WaitUntil)> RuleWrites = new List<(string, SecurityRuleData, WaitUntil)>();
		public readonly List<string> RuleDeletes = new List<string>();

		public FakeArm()
		{
			Mock<ResourceGroupResource> rg = new Mock<ResourceGroupResource>();
			Mock<MockableComputeResourceGroupResource> computeRg = new Mock<MockableComputeResourceGroupResource>();
			Mock<MockableNetworkResourceGroupResource> networkRg = new Mock<MockableNetworkResourceGroupResource>();
			Mock<VirtualMachineCollection> vms = new Mock<VirtualMachineCollection>();
			Mock<PublicIPAddressCollection> ips = new Mock<PublicIPAddressCollection>();
			Mock<MockableComputeArmClient> computeArm = new Mock<MockableComputeArmClient>();
			Mock<MockableNetworkArmClient> networkArm = new Mock<MockableNetworkArmClient>();
			Mock<NetworkSecurityGroupResource> nsg = new Mock<NetworkSecurityGroupResource>();
			Mock<SecurityRuleCollection> rules = new Mock<SecurityRuleCollection>();

			Arm.Setup(x => x.GetResourceGroupResource(It.Is<ResourceIdentifier>(id => string.Equals(id.ToString(), RgId, StringComparison.OrdinalIgnoreCase)))).Returns(rg.Object);
			Arm.Setup(x => x.GetCachedClient(It.IsAny<Func<ArmClient, MockableComputeArmClient>>())).Returns(computeArm.Object);
			Arm.Setup(x => x.GetCachedClient(It.IsAny<Func<ArmClient, MockableNetworkArmClient>>())).Returns(networkArm.Object);
			networkArm.Setup(x => x.GetNetworkSecurityGroupResource(It.Is<ResourceIdentifier>(id => string.Equals(id.ToString(), NsgId, StringComparison.OrdinalIgnoreCase)))).Returns(nsg.Object);
			nsg.Setup(x => x.GetSecurityRules()).Returns(rules.Object);
			rules.Setup(x => x.GetAllAsync(It.IsAny<CancellationToken>())).Returns(() => Pageable(Rules.ToList()));
			rules.Setup(x => x.CreateOrUpdateAsync(It.IsAny<WaitUntil>(), It.IsAny<string>(), It.IsAny<SecurityRuleData>(), It.IsAny<CancellationToken>()))
				.Callback((WaitUntil waitUntil, string name, SecurityRuleData data, CancellationToken _) => RuleWrites.Add((name, data, waitUntil)))
				.ReturnsAsync(Mock.Of<ArmOperation<SecurityRuleResource>>());
			rg.Setup(x => x.GetCachedClient(It.IsAny<Func<ArmClient, MockableComputeResourceGroupResource>>())).Returns(computeRg.Object);
			rg.Setup(x => x.GetCachedClient(It.IsAny<Func<ArmClient, MockableNetworkResourceGroupResource>>())).Returns(networkRg.Object);
			computeRg.Setup(x => x.GetVirtualMachines()).Returns(vms.Object);
			networkRg.Setup(x => x.GetPublicIPAddresses()).Returns(ips.Object);
			vms.Setup(x => x.GetAllAsync(It.IsAny<string>(), It.IsAny<GetVirtualMachineExpandType?>(), It.IsAny<CancellationToken>()))
				.Returns(() =>
				{
					VmListings++;
					return Pageable(Vms.Select(v => v.Object).ToList());
				});
			ips.Setup(x => x.GetAllAsync(It.IsAny<CancellationToken>())).Returns(() => Pageable(Ips.ToList()));

			foreach (string name in new[] { "spot", "ondemand" })
			{
				Mock<VirtualMachineScaleSetResource> set = new Mock<VirtualMachineScaleSetResource>();
				string setName = name;
				set.Setup(x => x.Data).Returns(() => Read<VirtualMachineScaleSetData>($$$"""{"id":"{{{SetId(setName)}}}","name":"{{{setName}}}","location":"westeurope","sku":{"name":"Standard_D32as_v5","capacity":{{{Capacity[setName]}}}},"properties":{"orchestrationMode":"Flexible"}}"""));
				set.Setup(x => x.GetAsync(It.IsAny<VirtualMachineScaleSetGetExpand?>(), It.IsAny<CancellationToken>()))
					.ReturnsAsync(() => Response.FromValue(set.Object, Mock.Of<Response>()));
				set.Setup(x => x.GetInstanceViewAsync(It.IsAny<CancellationToken>()))
					.ReturnsAsync(() => Response.FromValue(Read<VirtualMachineScaleSetInstanceView>(StatusesJson(setName == "spot" ? SpotSetStatusCodes : new List<string>())), Mock.Of<Response>()));
				set.Setup(x => x.UpdateAsync(It.IsAny<WaitUntil>(), It.IsAny<VirtualMachineScaleSetPatch>(), It.IsAny<CancellationToken>()))
					.Callback((WaitUntil waitUntil, VirtualMachineScaleSetPatch patch, CancellationToken _) => Patches.Add((setName, patch.Sku.Capacity ?? -1, waitUntil)))
					.ReturnsAsync(Mock.Of<ArmOperation<VirtualMachineScaleSetResource>>());
				Sets[name] = set;
			}
			computeArm.Setup(x => x.GetVirtualMachineScaleSetResource(It.IsAny<ResourceIdentifier>()))
				.Returns((ResourceIdentifier id) => Sets[id.Name].Object);
		}

		public static string SetId(string name) => $"{RgId}/providers/Microsoft.Compute/virtualMachineScaleSets/{name}";

		public static AzureOptions Options() => new AzureOptions
		{
			SubscriptionId = Sub,
			ResourceGroup = Rg,
			SpotScaleSet = "spot",
			OnDemandScaleSet = "ondemand",
			KeyVaultUri = "https://ubacloud-t27.vault.azure.net/",
			NetworkSecurityGroup = Nsg,
		};

		public AzureProvider Provider(AzureOptions? options = null)
			=> new AzureProvider(Arm.Object, options ?? Options(), Install, Time, NullLogger<AzureProvider>.Instance);

		/// <summary>
		/// Adds an inbound rule to the helper subnet NSG.
		/// </summary>
		public void AddRule(string name, int priority, string? description, string source = "198.51.100.1/32")
		{
			string descriptionJson = description == null ? "" : ",\"description\":\"" + description + "\"";
			string json = "{\"id\":\"" + NsgId + "/securityRules/" + name + "\",\"name\":\"" + name + "\",\"properties\":{\"protocol\":\"Tcp\",\"sourceAddressPrefix\":\"" + source
				+ "\",\"sourcePortRange\":\"*\",\"destinationAddressPrefix\":\"*\",\"destinationPortRanges\":[\"7000-7001\"],\"access\":\"Allow\",\"priority\":" + priority.ToString(CultureInfo.InvariantCulture)
				+ ",\"direction\":\"Inbound\"" + descriptionJson + "}}";
			Mock<SecurityRuleResource> rule = new Mock<SecurityRuleResource>();
			rule.Setup(x => x.Data).Returns(Read<SecurityRuleData>(json));
			rule.Setup(x => x.DeleteAsync(It.IsAny<WaitUntil>(), It.IsAny<CancellationToken>()))
				.Callback(() => RuleDeletes.Add(name))
				.ReturnsAsync(Mock.Of<ArmOperation>());
			Rules.Add(rule.Object);
		}

		/// <summary>
		/// Adds a VM with one NIC and, when <paramref name="ip"/> is set, a public IP on it.
		/// </summary>
		public Mock<VirtualMachineResource> AddVm(string name, string? set, string provisioningState = "Succeeded", string? ip = null, string? installTag = Install, bool spot = false, DateTimeOffset? created = null, string? vmId = null, params string[] statusCodes)
		{
			string nicId = $"{RgId}/providers/Microsoft.Network/networkInterfaces/{name}-nic";
			string setJson = (set == null ? "" : "\"virtualMachineScaleSet\":{\"id\":\"" + SetId(set) + "\"},") + (vmId == null ? "" : "\"vmId\":\"" + vmId + "\",");
			string tags = installTag == null ? "{}" : $$"""{"ubacloud-install":"{{installTag}}"}""";
			string json = $$$"""
				{"id":"{{{RgId}}}/providers/Microsoft.Compute/virtualMachines/{{{name}}}","name":"{{{name}}}","location":"westeurope","tags":{{{tags}}},
				 "properties":{{{{setJson}}}"provisioningState":"{{{provisioningState}}}","timeCreated":"{{{(created ?? new DateTimeOffset(2026, 11, 4, 10, 0, 0, TimeSpan.Zero)).ToString("O")}}}",
				  "priority":"{{{(spot ? "Spot" : "Regular")}}}",
				  "networkProfile":{"networkInterfaces":[{"id":"{{{nicId}}}","properties":{"primary":true}}]},
				  "instanceView":{{{StatusesJson(statusCodes)}}}}}
				""";
			Mock<VirtualMachineResource> vm = new Mock<VirtualMachineResource>();
			vm.Setup(x => x.Data).Returns(Read<VirtualMachineData>(json));
			vm.Setup(x => x.DeleteAsync(It.IsAny<WaitUntil>(), It.IsAny<bool?>(), It.IsAny<CancellationToken>()))
				.Callback((WaitUntil waitUntil, bool? force, CancellationToken _) =>
				{
					Deletes.Add((name, waitUntil, force));
					Vms.Remove(vm);
				})
				.ReturnsAsync(Mock.Of<ArmOperation>());
			Vms.Add(vm);
			if (ip != null)
			{
				Mock<PublicIPAddressResource> pip = new Mock<PublicIPAddressResource>();
				pip.Setup(x => x.Data).Returns(Read<PublicIPAddressData>($$$"""{"id":"{{{RgId}}}/providers/Microsoft.Network/publicIPAddresses/{{{name}}}-pip","name":"{{{name}}}-pip","properties":{"ipAddress":"{{{ip}}}","ipConfiguration":{"id":"{{{nicId}}}/ipConfigurations/ipconfig1"} } }"""));
				Ips.Add(pip.Object);
			}
			return vm;
		}

		static string StatusesJson(IEnumerable<string> codes)
			=> "{\"statuses\":[" + string.Join(",", codes.Select(c => $$"""{"code":"{{c}}","level":"Error"}""")) + "]}";

		static T Read<T>(string json) where T : IPersistableModel<T>
			=> ModelReaderWriter.Read<T>(BinaryData.FromString(json))!;

		static AsyncPageable<T> Pageable<T>(IReadOnlyList<T> values) where T : notnull
			=> AsyncPageable<T>.FromPages(new[] { Page<T>.FromValues(values, null, Mock.Of<Response>()) });
	}

	/// <summary>
	/// Local stand-in for the Microsoft chain: root, intermediate and a signer that signs attested documents like IMDS.
	/// </summary>
	sealed class TestChain
	{
		public readonly X509Certificate2 Root;
		public readonly X509Certificate2 Intermediate;
		public readonly X509Certificate2 Signer;

		public TestChain(DateTimeOffset now, string signerSubject, DateTimeOffset? signerNotAfter = null)
		{
			using RSA rootKey = RSA.Create(2048);
			using RSA intermediateKey = RSA.Create(2048);
			using RSA signerKey = RSA.Create(2048);
			Root = Ca("CN=UBACloud Test Root", rootKey).CreateSelfSigned(now.AddYears(-2), now.AddYears(10));
			Intermediate = Ca("CN=UBACloud Test Issuing CA", intermediateKey).Create(Root, now.AddYears(-1), now.AddYears(5), new byte[] { 2 }).CopyWithPrivateKey(intermediateKey);
			CertificateRequest signer = new CertificateRequest(signerSubject, signerKey, HashAlgorithmName.SHA256, RSASignaturePadding.Pkcs1);
			signer.CertificateExtensions.Add(new X509BasicConstraintsExtension(false, false, 0, true));
			signer.CertificateExtensions.Add(new X509KeyUsageExtension(X509KeyUsageFlags.DigitalSignature, true));
			Signer = signer.Create(Intermediate, now.AddDays(-30), signerNotAfter ?? now.AddDays(300), new byte[] { 3 }).CopyWithPrivateKey(signerKey);
		}

		/// <summary>
		/// The attested document's <c>signature</c> field: base64 PKCS7 with the content and the signer certificate attached.
		/// </summary>
		public string Sign(string document)
		{
			SignedCms cms = new SignedCms(new ContentInfo(Encoding.UTF8.GetBytes(document)), false);
			cms.ComputeSignature(new CmsSigner(Signer) { IncludeOption = X509IncludeOption.EndCertOnly });
			return Convert.ToBase64String(cms.Encode());
		}

		static CertificateRequest Ca(string subject, RSA key)
		{
			CertificateRequest request = new CertificateRequest(subject, key, HashAlgorithmName.SHA256, RSASignaturePadding.Pkcs1);
			request.CertificateExtensions.Add(new X509BasicConstraintsExtension(true, false, 0, true));
			request.CertificateExtensions.Add(new X509KeyUsageExtension(X509KeyUsageFlags.KeyCertSign | X509KeyUsageFlags.CrlSign, true));
			return request;
		}
	}

	[TestClass]
	public class AzureProviderTests
	{
		[TestMethod]
		public async Task List_resolves_public_ips_and_statuses()
		{
			FakeArm arm = new FakeArm();
			arm.Capacity["spot"] = 3;
			arm.Capacity["ondemand"] = 1;
			DateTimeOffset created = new DateTimeOffset(2026, 11, 4, 9, 30, 0, TimeSpan.Zero);
			arm.AddVm("spot-1", "spot", "Succeeded", ip: "20.0.0.1", spot: true, created: created);
			arm.AddVm("spot-2", "spot", "Creating", spot: true);
			arm.AddVm("ondemand-1", "ondemand", "Deleting", ip: "20.0.0.3");
			arm.AddVm("orphan", null, "Succeeded", ip: "20.0.0.4", spot: true);
			arm.AddVm("other-install", null, "Succeeded", ip: "20.0.0.5", installTag: "someone-else");
			arm.AddVm("untagged", null, "Succeeded", ip: "20.0.0.6", installTag: null);

			HelperInventory inventory = await arm.Provider().ListAsync(CancellationToken.None);

			Assert.AreEqual(3, inventory.SpotTarget);
			Assert.AreEqual(1, inventory.OnDemandTarget);
			Assert.IsFalse(inventory.SpotStockoutSignal);
			CollectionAssert.AreEquivalent(
				new[]
				{
					new Helper("spot-1", "20.0.0.1", true, created, HelperStatus.Running, true),
					new Helper("spot-2", "", true, new DateTimeOffset(2026, 11, 4, 10, 0, 0, TimeSpan.Zero), HelperStatus.Starting, true),
					new Helper("ondemand-1", "20.0.0.3", false, new DateTimeOffset(2026, 11, 4, 10, 0, 0, TimeSpan.Zero), HelperStatus.Deleting, true),
					new Helper("orphan", "20.0.0.4", true, new DateTimeOffset(2026, 11, 4, 10, 0, 0, TimeSpan.Zero), HelperStatus.Running, false),
				},
				inventory.Helpers.ToArray());
		}

		[TestMethod]
		public async Task Capacity_patched_per_set()
		{
			FakeArm arm = new FakeArm();

			await arm.Provider().SetTargetAsync(4, 2, CancellationToken.None);

			CollectionAssert.AreEquivalent(new[] { ("spot", 4L, WaitUntil.Started), ("ondemand", 2L, WaitUntil.Started) }, arm.Patches);
		}

		[TestMethod]
		public async Task Delete_does_not_wait_for_completion()
		{
			FakeArm arm = new FakeArm();
			arm.Capacity["spot"] = 2;
			arm.AddVm("spot-1", "spot", spot: true);
			arm.AddVm("spot-2", "spot", spot: true);

			await arm.Provider().DeleteAsync("spot-1", CancellationToken.None);

			CollectionAssert.AreEqual(new[] { ("spot-1", WaitUntil.Started, (bool?)true) }, arm.Deletes);
			Assert.AreEqual(1, arm.VmListings, "only the lookup of the VM by name");
			Assert.IsEmpty(arm.Patches, "capacity follows on a later tick, once the VM has left the set");
		}

		[TestMethod]
		public async Task SetTarget_never_patches_capacity_below_listed_set_members()
		{
			FakeArm arm = new FakeArm();
			arm.Capacity["spot"] = 1;
			arm.AddVm("spot-1", "spot", "Deleting", spot: true);
			arm.AddVm("orphan", null, spot: true);
			AzureProvider provider = arm.Provider();

			await provider.ListAsync(CancellationToken.None);
			await provider.SetTargetAsync(0, 0, CancellationToken.None);
			await provider.SetTargetAsync(3, 0, CancellationToken.None);
			arm.Vms.RemoveAll(x => x.Object.Data.Name == "spot-1");
			await provider.ListAsync(CancellationToken.None);
			await provider.SetTargetAsync(0, 0, CancellationToken.None);

			CollectionAssert.AreEqual(
				new[] { ("spot", 1L), ("ondemand", 0L), ("spot", 3L), ("ondemand", 0L), ("spot", 0L), ("ondemand", 0L) },
				arm.Patches.Select(x => (x.Set, x.Capacity)).ToArray(),
				"a deleting VM still counts in the Flex set; the orphan does not");
		}

		[TestMethod]
		public async Task Delete_out_of_group_vm_patches_nothing()
		{
			FakeArm arm = new FakeArm();
			arm.AddVm("orphan", null);

			await arm.Provider().DeleteAsync("orphan", CancellationToken.None);
			await arm.Provider().DeleteAsync("gone", CancellationToken.None);

			Assert.HasCount(1, arm.Deletes);
			Assert.IsEmpty(arm.Patches);
		}

		[TestMethod]
		public async Task Stockout_from_instance_view()
		{
			FakeArm vmLevel = new FakeArm();
			vmLevel.AddVm("spot-1", "spot", "Failed", spot: true, statusCodes: "ProvisioningState/failed/ZonalAllocationFailed");
			vmLevel.AddVm("ondemand-1", "ondemand", "Failed", statusCodes: "ProvisioningState/failed/AllocationFailed");
			FakeArm setLevel = new FakeArm();
			setLevel.SpotSetStatusCodes.Add("ProvisioningState/failed/SkuNotAvailable");
			FakeArm onDemandOnly = new FakeArm();
			onDemandOnly.AddVm("ondemand-1", "ondemand", "Failed", statusCodes: "ProvisioningState/failed/AllocationFailed");
			FakeArm otherError = new FakeArm();
			otherError.AddVm("spot-1", "spot", "Failed", spot: true, statusCodes: "ProvisioningState/failed/InternalExecutionError");
			FakeArm custom = new FakeArm();
			custom.AddVm("spot-1", "spot", "Failed", spot: true, statusCodes: "ProvisioningState/failed/InternalExecutionError");
			AzureOptions customOptions = FakeArm.Options();
			customOptions.StockoutCodes = new List<string> { "InternalExecutionError" };

			Assert.IsTrue((await vmLevel.Provider().ListAsync(CancellationToken.None)).SpotStockoutSignal);
			Assert.IsTrue((await setLevel.Provider().ListAsync(CancellationToken.None)).SpotStockoutSignal);
			Assert.IsFalse((await onDemandOnly.Provider().ListAsync(CancellationToken.None)).SpotStockoutSignal, "on-demand failures are not a spot signal");
			Assert.IsFalse((await otherError.Provider().ListAsync(CancellationToken.None)).SpotStockoutSignal);
			Assert.IsTrue((await custom.Provider(customOptions).ListAsync(CancellationToken.None)).SpotStockoutSignal);
		}

		const string VmId = "3f2504e0-4f89-41d3-9a0c-0305e82c3301";
		static readonly TestChain s_chain = new TestChain(FakeArm.Now, "CN=westeurope.metadata.azure.com");

		static AzureOptions IdentityOptions(TestChain chain)
		{
			AzureOptions options = FakeArm.Options();
			options.IdentityRootsPem = chain.Root.ExportCertificatePem();
			options.IdentityIntermediatesPem = chain.Intermediate.ExportCertificatePem();
			return options;
		}

		static string Nonce(DateTimeOffset at) => at.ToUnixTimeSeconds().ToString(CultureInfo.InvariantCulture);

		// The attested document's timeStamp format, e.g. "11/04/26 18:00:00 -0000".
		static string Stamp(DateTimeOffset at) => at.UtcDateTime.ToString("MM/dd/yy HH:mm:ss", CultureInfo.InvariantCulture) + " -0000";

		static string Attested(string nonce, DateTimeOffset expiresOn, string subscriptionId = FakeArm.Sub, string vmId = VmId)
			=> $$"""{"licenseType":"","nonce":"{{nonce}}","plan":{"name":"","product":"","publisher":""},"sku":"server","subscriptionId":"{{subscriptionId}}","timeStamp":{"createdOn":"{{Stamp(expiresOn.AddHours(-6))}}","expiresOn":"{{Stamp(expiresOn)}}"},"vmId":"{{vmId}}"}""";

		static string Fresh(string subscriptionId = FakeArm.Sub, string vmId = VmId)
			=> Attested(Nonce(FakeArm.Now.AddMinutes(-1)), FakeArm.Now.AddHours(6), subscriptionId, vmId);

		static string RuleName(string cidr)
			=> "ubacloud-" + FakeArm.Install + "-" + Convert.ToHexStringLower(SHA1.HashData(Encoding.UTF8.GetBytes(cidr))).Substring(0, 10);

		static string Until(DateTimeOffset at) => "ubacloud until=" + at.ToUnixTimeSeconds().ToString(CultureInfo.InvariantCulture);

		[TestMethod]
		public async Task Document_from_test_chain_verifies()
		{
			FakeArm arm = new FakeArm();
			arm.AddVm("spot-1", "spot", spot: true, vmId: VmId);
			arm.AddVm("spot-2", "spot", spot: true, vmId: "11111111-2222-3333-4444-555555555555");

			Assert.AreEqual("spot-1", await arm.Provider(IdentityOptions(s_chain)).VerifyIdentityAsync(s_chain.Sign(Fresh()), CancellationToken.None));
		}

		[TestMethod]
		public async Task Expired_document_returns_null()
		{
			FakeArm arm = new FakeArm();
			arm.AddVm("spot-1", "spot", spot: true, vmId: VmId);
			AzureProvider provider = arm.Provider(IdentityOptions(s_chain));
			TestChain expiredSigner = new TestChain(FakeArm.Now, "CN=westeurope.metadata.azure.com", signerNotAfter: FakeArm.Now.AddMinutes(-1));

			Assert.IsNull(await provider.VerifyIdentityAsync(s_chain.Sign(Attested(Nonce(FakeArm.Now.AddMinutes(-1)), FakeArm.Now.AddSeconds(-1))), CancellationToken.None), "expiresOn passed");
			Assert.IsNull(await arm.Provider(IdentityOptions(expiredSigner)).VerifyIdentityAsync(expiredSigner.Sign(Fresh()), CancellationToken.None), "signer certificate expired at the injected time");
		}

		[TestMethod]
		public async Task Stale_nonce_returns_null()
		{
			FakeArm arm = new FakeArm();
			arm.AddVm("spot-1", "spot", spot: true, vmId: VmId);
			AzureProvider provider = arm.Provider(IdentityOptions(s_chain));
			DateTimeOffset expires = FakeArm.Now.AddHours(6);

			Assert.AreEqual("spot-1", await provider.VerifyIdentityAsync(s_chain.Sign(Attested(Nonce(FakeArm.Now.AddMinutes(-10)), expires)), CancellationToken.None));
			Assert.IsNull(await provider.VerifyIdentityAsync(s_chain.Sign(Attested(Nonce(FakeArm.Now.AddMinutes(-10).AddSeconds(-1)), expires)), CancellationToken.None), "older than 10 min");
			Assert.IsNull(await provider.VerifyIdentityAsync(s_chain.Sign(Attested(Nonce(FakeArm.Now.AddMinutes(6)), expires)), CancellationToken.None), "too far in the future");
			Assert.IsNull(await provider.VerifyIdentityAsync(s_chain.Sign(Attested("", expires)), CancellationToken.None), "missing");
			Assert.IsNull(await provider.VerifyIdentityAsync(s_chain.Sign(Attested("+1793793600", expires)), CancellationToken.None), "not plain digits");
		}

		[TestMethod]
		public async Task Untrusted_chain_or_foreign_signer_returns_null()
		{
			FakeArm arm = new FakeArm();
			arm.AddVm("spot-1", "spot", spot: true, vmId: VmId);
			AzureProvider provider = arm.Provider(IdentityOptions(s_chain));
			TestChain otherRoot = new TestChain(FakeArm.Now, "CN=westeurope.metadata.azure.com");
			TestChain wrongName = new TestChain(FakeArm.Now, "CN=metadata.azure.com.evil.example");
			AzureOptions wrongNameOptions = IdentityOptions(wrongName);
			AzureOptions noIntermediate = IdentityOptions(s_chain);
			noIntermediate.IdentityIntermediatesPem = "";
			AzureOptions systemRoots = IdentityOptions(s_chain);
			systemRoots.IdentityRootsPem = "";

			Assert.IsNull(await provider.VerifyIdentityAsync(otherRoot.Sign(Fresh()), CancellationToken.None), "other root");
			Assert.IsNull(await arm.Provider(wrongNameOptions).VerifyIdentityAsync(wrongName.Sign(Fresh()), CancellationToken.None), "signer not *.metadata.azure.com");
			Assert.IsNull(await arm.Provider(noIntermediate).VerifyIdentityAsync(s_chain.Sign(Fresh()), CancellationToken.None), "chain incomplete");
			Assert.IsNull(await arm.Provider(systemRoots).VerifyIdentityAsync(s_chain.Sign(Fresh()), CancellationToken.None), "test root is not a system root");
			Assert.IsNull(await provider.VerifyIdentityAsync("not base64!", CancellationToken.None));
		}

		[TestMethod]
		public async Task Wrong_subscription_or_unknown_vm_returns_null()
		{
			FakeArm arm = new FakeArm();
			arm.AddVm("spot-1", "spot", spot: true, vmId: VmId);
			arm.AddVm("stranger", null, installTag: "someone-else", vmId: "99999999-2222-3333-4444-555555555555");
			AzureProvider provider = arm.Provider(IdentityOptions(s_chain));

			Assert.IsNull(await provider.VerifyIdentityAsync(s_chain.Sign(Fresh(subscriptionId: "00000000-0000-0000-0000-000000000099")), CancellationToken.None));
			Assert.IsNull(await provider.VerifyIdentityAsync(s_chain.Sign(Fresh(vmId: "aaaaaaaa-2222-3333-4444-555555555555")), CancellationToken.None));
			Assert.IsNull(await provider.VerifyIdentityAsync(s_chain.Sign(Fresh(vmId: "99999999-2222-3333-4444-555555555555")), CancellationToken.None), "VM of another install");
		}

		[TestMethod]
		public async Task Priority_allocated_from_free_slot()
		{
			FakeArm arm = new FakeArm();
			arm.AddRule("allow-studio-ssh", 1000, "baseline");
			arm.AddRule(RuleName("198.51.100.1/32"), 1001, Until(FakeArm.Now.AddHours(1)));
			arm.AddRule("deny-rest", 1003, null);
			DateTimeOffset until = FakeArm.Now.AddHours(2);

			await arm.Provider().AllowIpAsync("spot-1", "198.51.100.7/32", until, CancellationToken.None);

			Assert.HasCount(1, arm.RuleWrites);
			(string name, SecurityRuleData data, WaitUntil waitUntil) = arm.RuleWrites[0];
			Assert.AreEqual(RuleName("198.51.100.7/32"), name);
			Assert.AreEqual(WaitUntil.Completed, waitUntil);
			Assert.AreEqual(1002, data.Priority);
			Assert.AreEqual(SecurityRuleDirection.Inbound, data.Direction);
			Assert.AreEqual(SecurityRuleAccess.Allow, data.Access);
			Assert.AreEqual(SecurityRuleProtocol.Tcp, data.Protocol);
			Assert.AreEqual("198.51.100.7/32", data.SourceAddressPrefix);
			Assert.AreEqual("*", data.SourcePortRange);
			CollectionAssert.AreEqual(new[] { "7000-7001" }, data.DestinationPortRanges.ToArray());
			Assert.AreEqual(Until(until), data.Description);
		}

		[TestMethod]
		public async Task Repeat_extends_description_only_when_later()
		{
			FakeArm arm = new FakeArm();
			arm.AddRule(RuleName("2001:db8::7/128"), 1005, Until(FakeArm.Now.AddHours(1)), source: "2001:db8::7/128");
			AzureProvider provider = arm.Provider();

			await provider.AllowIpAsync("spot-1", "2001:db8::7/128", FakeArm.Now.AddMinutes(30), CancellationToken.None);
			Assert.IsEmpty(arm.RuleWrites, "an earlier until never shortens the rule");

			await provider.AllowIpAsync("spot-1", "2001:db8::7/128", FakeArm.Now.AddHours(2), CancellationToken.None);
			Assert.HasCount(1, arm.RuleWrites);
			Assert.AreEqual(RuleName("2001:db8::7/128"), arm.RuleWrites[0].Name);
			Assert.AreEqual(1005, arm.RuleWrites[0].Data.Priority);
			Assert.AreEqual("2001:db8::7/128", arm.RuleWrites[0].Data.SourceAddressPrefix);
			Assert.AreEqual(Until(FakeArm.Now.AddHours(2)), arm.RuleWrites[0].Data.Description);
		}

		[TestMethod]
		public async Task Expired_prefixed_rule_deleted_baseline_kept()
		{
			FakeArm arm = new FakeArm();
			string expired = RuleName("198.51.100.7/32");
			arm.AddRule(expired, 1000, Until(FakeArm.Now.AddSeconds(-1)));
			arm.AddRule(RuleName("198.51.100.8/32"), 1001, Until(FakeArm.Now.AddHours(1)));
			arm.AddRule(RuleName("198.51.100.9/32"), 1002, "hand edited");
			arm.AddRule("allow-studio", 1003, Until(FakeArm.Now.AddHours(-1)));
			arm.AddRule("ubacloud-t27-baseline", 1004, Until(FakeArm.Now.AddHours(-1)));
			arm.AddRule("ubacloud-other-0123456789", 1005, Until(FakeArm.Now.AddHours(-1)));

			await arm.Provider().RevokeExpiredAsync(FakeArm.Now, CancellationToken.None);

			CollectionAssert.AreEqual(new[] { expired }, arm.RuleDeletes);
		}

		[TestMethod]
		public async Task Firewall_without_nsg_setting_throws()
		{
			FakeArm arm = new FakeArm();
			AzureOptions options = FakeArm.Options();
			options.NetworkSecurityGroup = "";
			AzureProvider provider = arm.Provider(options);

			await Assert.ThrowsExactlyAsync<InvalidOperationException>(() => provider.AllowIpAsync("spot-1", "198.51.100.7/32", FakeArm.Now.AddHours(2), CancellationToken.None));
			await Assert.ThrowsExactlyAsync<InvalidOperationException>(() => provider.RevokeExpiredAsync(FakeArm.Now, CancellationToken.None));
		}

		[TestMethod]
		public async Task Secret_round_trip()
		{
			Dictionary<string, string> vault = new Dictionary<string, string>(StringComparer.Ordinal);
			Mock<SecretClient> client = new Mock<SecretClient>();
			client.Setup(x => x.GetSecretAsync(It.IsAny<string>(), It.IsAny<string>(), It.IsAny<CancellationToken>()))
				.Returns((string name, string _, CancellationToken _) => vault.TryGetValue(name, out string? value)
					? Task.FromResult(Response.FromValue(SecretModelFactory.KeyVaultSecret(new SecretProperties(name), value), Mock.Of<Response>()))
					: Task.FromException<Response<KeyVaultSecret>>(new RequestFailedException(404, "SecretNotFound")));
			client.Setup(x => x.SetSecretAsync(It.IsAny<string>(), It.IsAny<string>(), It.IsAny<CancellationToken>()))
				.Callback((string name, string value, CancellationToken _) => vault[name] = value)
				.ReturnsAsync((string name, string value, CancellationToken _) => Response.FromValue(SecretModelFactory.KeyVaultSecret(new SecretProperties(name), value), Mock.Of<Response>()));
			client.Setup(x => x.GetSecretAsync("ubacloud-t27-broken", It.IsAny<string>(), It.IsAny<CancellationToken>()))
				.ThrowsAsync(new RequestFailedException(403, "Forbidden"));
			AzureSecretStore store = new AzureSecretStore(client.Object);

			Assert.IsNull(await store.GetAsync("ubacloud-t27-users", CancellationToken.None));
			await store.PutAsync("ubacloud-t27-users", """{"dev":{"version":2}}""", CancellationToken.None);
			Assert.AreEqual("""{"dev":{"version":2}}""", await store.GetAsync("ubacloud-t27-users", CancellationToken.None));
			await Assert.ThrowsExactlyAsync<RequestFailedException>(() => store.GetAsync("ubacloud-t27-broken", CancellationToken.None));
		}

		[TestMethod]
		public void Registration_binds_options_and_resolves_offline()
		{
			IConfiguration configuration = new ConfigurationBuilder().AddInMemoryCollection(new Dictionary<string, string?>
			{
				["UBACloud:Install"] = "t27",
				["UBACloud:Azure:SubscriptionId"] = FakeArm.Sub,
				["UBACloud:Azure:ResourceGroup"] = FakeArm.Rg,
				["UBACloud:Azure:SpotScaleSet"] = "spot",
				["UBACloud:Azure:OnDemandScaleSet"] = "ondemand",
				["UBACloud:Azure:KeyVaultUri"] = "https://ubacloud-t27.vault.azure.net/",
			}).Build();
			ServiceCollection services = new ServiceCollection();
			services.AddSingleton<ILoggerFactory>(NullLoggerFactory.Instance);
			services.AddSingleton(typeof(ILogger<>), typeof(Logger<>));

			AzureRegistration.AddAzureProvider(services, configuration);
			using ServiceProvider provider = services.BuildServiceProvider();

			Assert.IsInstanceOfType<AzureProvider>(provider.GetRequiredService<IHelperProvider>());
			Assert.IsInstanceOfType<AzureSecretStore>(provider.GetRequiredService<ISecretStore>());
			AzureOptions options = provider.GetRequiredService<Microsoft.Extensions.Options.IOptions<AzureOptions>>().Value;
			Assert.AreEqual("spot", options.SpotScaleSet);
			Assert.AreEqual("ondemand", options.OnDemandScaleSet);
		}

		[TestMethod]
		public void Registration_rejects_missing_scale_set()
		{
			IConfiguration configuration = new ConfigurationBuilder().AddInMemoryCollection(new Dictionary<string, string?>
			{
				["UBACloud:Install"] = "t27",
				["UBACloud:Azure:SubscriptionId"] = FakeArm.Sub,
				["UBACloud:Azure:ResourceGroup"] = FakeArm.Rg,
				["UBACloud:Azure:KeyVaultUri"] = "https://ubacloud-t27.vault.azure.net/",
			}).Build();
			ServiceCollection services = new ServiceCollection();
			services.AddSingleton<ILoggerFactory>(NullLoggerFactory.Instance);
			services.AddSingleton(typeof(ILogger<>), typeof(Logger<>));

			AzureRegistration.AddAzureProvider(services, configuration);
			using ServiceProvider provider = services.BuildServiceProvider();

			Assert.ThrowsExactly<Microsoft.Extensions.Options.OptionsValidationException>(() => provider.GetRequiredService<IHelperProvider>());
		}
	}
}
