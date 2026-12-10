// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Net;
using System.Text;
using System.Text.Json;
using Microsoft.VisualStudio.TestTools.UnitTesting;
using UBACloud.Agent;
using UBACloud.Tests.Support;

namespace UBACloud.Tests.Agent
{
	[TestClass]
	public class InstanceMetadataTests
	{
		const string BrokerUrl = "https://broker.example";

		readonly ManualTimeProvider _time = new ManualTimeProvider(DateTimeOffset.FromUnixTimeSeconds(1767225600));

		static FakeImds NewImds(HelperCloud cloud)
		{
			FakeImds imds = new FakeImds(cloud);
			imds.Keys[InstanceMetadata.BrokerUrlKey] = BrokerUrl;
			return imds;
		}

		[TestMethod]
		[DataRow(HelperCloud.Gcp)]
		[DataRow(HelperCloud.Aws)]
		[DataRow(HelperCloud.Azure)]
		public async Task Cloud_detected_without_flag_and_keys_read_per_cloud(HelperCloud cloud)
		{
			FakeImds imds = NewImds(cloud);
			using HttpClient http = new HttpClient(imds);

			AgentOptions options = await AgentOptions.ResolveAsync(Array.Empty<string>(), http, _time, CancellationToken.None);

			Assert.AreEqual(cloud, options.Cloud);
			Assert.AreEqual(cloud, options.Metadata.Cloud);
			Assert.AreEqual(BrokerUrl, options.BrokerUrl);
			Assert.AreEqual(AgentOptions.DefaultComputePort, options.ComputePort);
			Assert.AreEqual(AgentOptions.DefaultWorkerCommand, options.WorkerCommand);
			Assert.AreEqual(AgentOptions.DefaultResetScript, options.ResetScript);
			Assert.IsNull(options.InstanceId);
		}

		[TestMethod]
		public async Task No_cloud_detected_fails()
		{
			FakeImds imds = new FakeImds(null);
			using HttpClient http = new HttpClient(imds);

			Assert.IsNull(await InstanceMetadata.DetectAsync(http, _time, CancellationToken.None));
			await Assert.ThrowsExactlyAsync<AgentOptionsException>(() => AgentOptions.ResolveAsync(Array.Empty<string>(), http, _time, CancellationToken.None));
		}

		[TestMethod]
		public async Task Missing_broker_url_fails()
		{
			FakeImds imds = new FakeImds(HelperCloud.Gcp);
			using HttpClient http = new HttpClient(imds);

			await Assert.ThrowsExactlyAsync<AgentOptionsException>(() => AgentOptions.ResolveAsync(Array.Empty<string>(), http, _time, CancellationToken.None));
		}

		[TestMethod]
		public async Task Flags_override_metadata()
		{
			FakeImds imds = NewImds(HelperCloud.Gcp);
			using HttpClient http = new HttpClient(imds);
			string[] args =
			{
				"--cloud", "gcp", "--broker-url", "https://other.example", "--compute-port", "7100", "--advertise-ip", "10.0.0.5",
				"--worker-command", "dotnet w.dll worker", "--reset-script", "/tmp/reset.sh",
			};

			AgentOptions options = await AgentOptions.ResolveAsync(args, http, _time, CancellationToken.None);

			Assert.AreEqual(HelperCloud.Gcp, options.Cloud);
			Assert.AreEqual("https://other.example", options.BrokerUrl);
			Assert.AreEqual(7100, options.ComputePort);
			Assert.AreEqual("10.0.0.5", options.AdvertiseIp);
			Assert.AreEqual("dotnet w.dll worker", options.WorkerCommand);
			Assert.AreEqual("/tmp/reset.sh", options.ResetScript);
			Assert.IsFalse(imds.Requests.Any(r => r.Contains("computeMetadata/v1/ ", StringComparison.Ordinal)), "explicit --cloud must skip the probe");
		}

		[TestMethod]
		public async Task Fake_cloud_comes_only_from_flags()
		{
			FakeImds imds = new FakeImds(null);
			using HttpClient http = new HttpClient(imds);
			string[] args = { "--cloud", "fake", "--instance-id", "h1", "--broker-url", "http://127.0.0.1:5000", "--compute-port", "17000", "--advertise-ip", "127.0.0.1" };

			AgentOptions options = await AgentOptions.ResolveAsync(args, http, _time, CancellationToken.None);

			Assert.AreEqual(HelperCloud.Fake, options.Cloud);
			Assert.AreEqual("h1", options.InstanceId);
			Assert.AreEqual(17000, options.ComputePort);
			Assert.AreEqual("fake:h1", await options.Metadata.GetIdentityDocumentAsync(options.BrokerUrl, CancellationToken.None));
			Assert.IsFalse(await options.Metadata.IsPreemptedAsync(CancellationToken.None));
			Assert.AreEqual(0, imds.Requests.Count);
		}

		[TestMethod]
		public async Task Invalid_flag_combinations_fail()
		{
			FakeImds imds = NewImds(HelperCloud.Gcp);
			using HttpClient http = new HttpClient(imds);

			await Assert.ThrowsExactlyAsync<AgentOptionsException>(() => AgentOptions.ResolveAsync(new[] { "--instance-id", "h1" }, http, _time, CancellationToken.None));
			await Assert.ThrowsExactlyAsync<AgentOptionsException>(() => AgentOptions.ResolveAsync(new[] { "--cloud", "fake", "--broker-url", BrokerUrl }, http, _time, CancellationToken.None));
			await Assert.ThrowsExactlyAsync<AgentOptionsException>(() => AgentOptions.ResolveAsync(new[] { "--cloud", "mars" }, http, _time, CancellationToken.None));
			await Assert.ThrowsExactlyAsync<AgentOptionsException>(() => AgentOptions.ResolveAsync(new[] { "--bogus" }, http, _time, CancellationToken.None));
		}

		[TestMethod]
		public async Task Imdsv2_token_is_requested_once()
		{
			FakeImds imds = NewImds(HelperCloud.Aws);
			using HttpClient http = new HttpClient(imds);

			AgentOptions options = await AgentOptions.ResolveAsync(Array.Empty<string>(), http, _time, CancellationToken.None);
			await options.Metadata.GetIdentityDocumentAsync(BrokerUrl, CancellationToken.None);
			await options.Metadata.IsPreemptedAsync(CancellationToken.None);
			await options.Metadata.IsPreemptedAsync(CancellationToken.None);

			Assert.AreEqual(1, imds.TokenRequests);
			Assert.IsTrue(imds.Requests.Where(r => r.StartsWith("GET /latest/", StringComparison.Ordinal)).All(r => r.EndsWith($"token={FakeImds.AwsToken}", StringComparison.Ordinal)));
		}

		[TestMethod]
		public async Task Imdsv2_token_is_renewed_before_expiry()
		{
			FakeImds imds = NewImds(HelperCloud.Aws);
			using HttpClient http = new HttpClient(imds);
			InstanceMetadata metadata = (await InstanceMetadata.DetectAsync(http, _time, CancellationToken.None))!;

			_time.Advance(TimeSpan.FromHours(6) - TimeSpan.FromMinutes(2));
			await metadata.IsPreemptedAsync(CancellationToken.None);
			Assert.AreEqual(1, imds.TokenRequests);

			_time.Advance(TimeSpan.FromMinutes(1));
			await metadata.IsPreemptedAsync(CancellationToken.None);
			Assert.AreEqual(2, imds.TokenRequests);
		}

		[TestMethod]
		[DataRow(HelperCloud.Gcp, "gcp-jwt")]
		[DataRow(HelperCloud.Aws, "aws-pkcs7")]
		[DataRow(HelperCloud.Azure, "azure-pkcs7")]
		public async Task Gcp_aws_azure_identity_documents_fetched(HelperCloud cloud, string expected)
		{
			FakeImds imds = NewImds(cloud);
			using HttpClient http = new HttpClient(imds);
			InstanceMetadata metadata = (await InstanceMetadata.DetectAsync(http, _time, CancellationToken.None))!;

			string document = await metadata.GetIdentityDocumentAsync(BrokerUrl, CancellationToken.None);

			Assert.AreEqual(expected, document);
			if (cloud == HelperCloud.Gcp)
			{
				Assert.AreEqual($"audience={Uri.EscapeDataString(BrokerUrl)}&format=full", imds.LastIdentityQuery);
			}
			if (cloud == HelperCloud.Azure)
			{
				Assert.AreEqual("api-version=2020-09-01&nonce=1767225600", imds.LastIdentityQuery);
			}
		}

		[TestMethod]
		[DataRow(HelperCloud.Gcp)]
		[DataRow(HelperCloud.Aws)]
		[DataRow(HelperCloud.Azure)]
		public async Task Gcp_aws_azure_preemption_detected(HelperCloud cloud)
		{
			FakeImds imds = NewImds(cloud);
			using HttpClient http = new HttpClient(imds);
			InstanceMetadata metadata = (await InstanceMetadata.DetectAsync(http, _time, CancellationToken.None))!;

			Assert.IsFalse(await metadata.IsPreemptedAsync(CancellationToken.None));
			if (cloud == HelperCloud.Azure)
			{
				imds.AzureEvents.Add(("Preempt", "other-vm"));
				imds.AzureEvents.Add(("Reboot", FakeImds.AzureVmName));
				Assert.IsFalse(await metadata.IsPreemptedAsync(CancellationToken.None), "events for other VMs or other types are ignored");
				imds.AzureEvents.Add(("Preempt", FakeImds.AzureVmName));
			}
			else
			{
				imds.Preempted = true;
			}
			Assert.IsTrue(await metadata.IsPreemptedAsync(CancellationToken.None));
		}

		/// <summary>
		/// Minimal metadata server for one cloud (or none), enforcing each cloud's required headers.
		/// </summary>
		sealed class FakeImds : HttpMessageHandler
		{
			public const string AwsToken = "aws-token";
			public const string AzureVmName = "ubacloud-studio1-spot_3";

			readonly HelperCloud? _cloud;

			public FakeImds(HelperCloud? cloud) => _cloud = cloud;

			public Dictionary<string, string> Keys { get; } = new Dictionary<string, string>();
			public List<string> Requests { get; } = new List<string>();
			public List<(string Type, string Resource)> AzureEvents { get; } = new List<(string, string)>();
			public bool Preempted { get; set; }
			public int TokenRequests { get; private set; }
			public string? LastIdentityQuery { get; private set; }

			protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancellationToken)
			{
				Uri uri = request.RequestUri!;
				string token = request.Headers.TryGetValues("X-aws-ec2-metadata-token", out IEnumerable<string>? t) ? String.Join(",", t) : "";
				lock (Requests)
				{
					Requests.Add($"{request.Method} {uri.AbsolutePath} token={token}");
				}
				if (uri.Host != "169.254.169.254")
				{
					return Task.FromResult(Status(HttpStatusCode.BadGateway));
				}
				return Task.FromResult(_cloud switch
				{
					HelperCloud.Gcp => Gcp(request, uri),
					HelperCloud.Aws => Aws(request, uri, token),
					HelperCloud.Azure => Azure(request, uri),
					_ => Status(HttpStatusCode.NotFound),
				});
			}

			HttpResponseMessage Gcp(HttpRequestMessage request, Uri uri)
			{
				const string Root = "/computeMetadata/v1/";
				// Fake routes must use each cloud's documented paths verbatim; a typo here once hid a 404 in the agent.
				if (!HasHeader(request, "Metadata-Flavor", "Google") || !uri.AbsolutePath.StartsWith(Root, StringComparison.Ordinal))
				{
					return Status(HttpStatusCode.Forbidden);
				}
				string path = uri.AbsolutePath.Substring(Root.Length);
				HttpResponseMessage response = path switch
				{
					"" => Text("instance/\nproject/\n"),
					"instance/preempted" => Text(Preempted ? "TRUE" : "FALSE"),
					"instance/service-accounts/default/identity" => Identity(uri, "gcp-jwt"),
					_ when path.StartsWith("instance/attributes/", StringComparison.Ordinal) => Key(path.Substring("instance/attributes/".Length)),
					_ => Status(HttpStatusCode.NotFound),
				};
				response.Headers.Add("Metadata-Flavor", "Google");
				return response;
			}

			HttpResponseMessage Aws(HttpRequestMessage request, Uri uri, string token)
			{
				if (request.Method == HttpMethod.Put && uri.AbsolutePath == "/latest/api/token" && request.Headers.Contains("X-aws-ec2-metadata-token-ttl-seconds"))
				{
					TokenRequests++;
					return Text(AwsToken);
				}
				if (request.Method != HttpMethod.Get || token != AwsToken)
				{
					return Status(HttpStatusCode.Unauthorized);
				}
				return uri.AbsolutePath switch
				{
					"/latest/meta-data/spot/instance-action" => Preempted ? Text("{\"action\":\"terminate\",\"time\":\"2026-01-01T00:02:00Z\"}") : Status(HttpStatusCode.NotFound),
					"/latest/dynamic/instance-identity/rsa2048" => Text("aws-pkcs7"),
					string p when p.StartsWith("/latest/meta-data/tags/instance/", StringComparison.Ordinal) => Key(p.Substring("/latest/meta-data/tags/instance/".Length)),
					_ => Status(HttpStatusCode.NotFound),
				};
			}

			HttpResponseMessage Azure(HttpRequestMessage request, Uri uri)
			{
				if (!HasHeader(request, "Metadata", "true") || request.Headers.Contains("Metadata-Flavor"))
				{
					return Status(HttpStatusCode.BadRequest);
				}
				return uri.AbsolutePath switch
				{
					"/metadata/instance" => Text("{\"compute\":{}}"),
					"/metadata/instance/compute/name" => Text(AzureVmName),
					"/metadata/instance/compute/tagsList" => Text(JsonSerializer.Serialize(Keys.Select(kv => new { name = kv.Key, value = kv.Value }))),
					"/metadata/attested/document" => Identity(uri, "{\"encoding\":\"pkcs7\",\"signature\":\"azure-pkcs7\"}"),
					"/metadata/scheduledevents" => Text(JsonSerializer.Serialize(new
					{
						DocumentIncarnation = 1,
						Events = AzureEvents.Select((e, i) => new { EventId = $"e{i}", EventType = e.Type, ResourceType = "VirtualMachine", Resources = new[] { e.Resource }, EventStatus = "Scheduled" }),
					})),
					_ => Status(HttpStatusCode.NotFound),
				};
			}

			HttpResponseMessage Identity(Uri uri, string body)
			{
				LastIdentityQuery = uri.Query.TrimStart('?');
				return Text(body);
			}

			HttpResponseMessage Key(string key) => Keys.TryGetValue(key, out string? value) ? Text(value) : Status(HttpStatusCode.NotFound);

			static bool HasHeader(HttpRequestMessage request, string name, string value)
				=> request.Headers.TryGetValues(name, out IEnumerable<string>? values) && values.Contains(value);

			static HttpResponseMessage Text(string body) => new HttpResponseMessage(HttpStatusCode.OK) { Content = new StringContent(body, Encoding.UTF8) };

			static HttpResponseMessage Status(HttpStatusCode code) => new HttpResponseMessage(code);
		}
	}
}
