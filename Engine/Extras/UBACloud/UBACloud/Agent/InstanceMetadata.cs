// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Globalization;
using System.Net;
using System.Text.Json;

namespace UBACloud.Agent
{
	/// <summary>
	/// Cloud a helper runs on.
	/// </summary>
	public enum HelperCloud
	{
		/// <summary>Local tests and the dev compose; values come from flags.</summary>
		Fake,
		/// <summary>Google Cloud.</summary>
		Gcp,
		/// <summary>Amazon Web Services.</summary>
		Aws,
		/// <summary>Microsoft Azure.</summary>
		Azure,
	}

	/// <summary>
	/// Reads helper settings, the identity document and preemption notices from the cloud's instance metadata service.
	/// </summary>
	public sealed class InstanceMetadata
	{
		/// <summary>Metadata key holding the broker URL.</summary>
		public const string BrokerUrlKey = "ubacloud-broker-url";

		/// <summary>Metadata key holding the install name.</summary>
		public const string InstallKey = "ubacloud-install";

		/// <summary>Prefix of fake identity documents, matching <c>FakeProvider</c>.</summary>
		public const string FakeIdentityPrefix = "fake:";

		/// <summary>Timeout of each detection probe.</summary>
		public static readonly TimeSpan ProbeTimeout = TimeSpan.FromSeconds(1);

		const string BaseUri = "http://169.254.169.254";
		const string GcpRoot = "/computeMetadata/v1/";
		const string AzureInstanceApi = "api-version=2021-02-01";
		const string AwsTokenHeader = "X-aws-ec2-metadata-token";
		static readonly TimeSpan s_awsTokenTtl = TimeSpan.FromHours(6);

		readonly HttpClient _httpClient;
		readonly TimeProvider _timeProvider;
		readonly string? _fakeInstanceId;
		string? _awsToken;
		DateTimeOffset _awsTokenExpiry;
		string? _azureVmName;

		/// <summary>
		/// Creates a reader for a known cloud. <paramref name="fakeInstanceId"/> is required for <see cref="HelperCloud.Fake"/> and ignored otherwise.
		/// </summary>
		public InstanceMetadata(HelperCloud cloud, HttpClient httpClient, TimeProvider timeProvider, string? fakeInstanceId = null)
		{
			if (cloud == HelperCloud.Fake && String.IsNullOrEmpty(fakeInstanceId))
			{
				throw new ArgumentException("The fake cloud needs an instance id.", nameof(fakeInstanceId));
			}
			Cloud = cloud;
			_httpClient = httpClient;
			_timeProvider = timeProvider;
			_fakeInstanceId = fakeInstanceId;
		}

		/// <summary>
		/// Cloud this reader talks to.
		/// </summary>
		public HelperCloud Cloud { get; }

		/// <summary>
		/// Probes GCP, then AWS IMDSv2, then Azure, each with <see cref="ProbeTimeout"/>. Never detects <see cref="HelperCloud.Fake"/>.
		/// </summary>
		/// <returns>A reader for the detected cloud, or null when no metadata service answered.</returns>
		public static async Task<InstanceMetadata?> DetectAsync(HttpClient httpClient, TimeProvider timeProvider, CancellationToken cancellationToken)
		{
			static bool IsGoogle(HttpResponseMessage response) => response.Headers.TryGetValues("Metadata-Flavor", out IEnumerable<string>? values) && values.Contains("Google");

			if (await ProbeAsync(() => CreateRequest(HelperCloud.Gcp, GcpRoot, null), IsGoogle, httpClient, cancellationToken) != null)
			{
				return new InstanceMetadata(HelperCloud.Gcp, httpClient, timeProvider);
			}

			string? awsToken = await ProbeAsync(CreateAwsTokenRequest, _ => true, httpClient, cancellationToken);
			if (awsToken != null)
			{
				InstanceMetadata aws = new InstanceMetadata(HelperCloud.Aws, httpClient, timeProvider);
				aws.SetAwsToken(awsToken);
				return aws;
			}

			if (await ProbeAsync(() => CreateRequest(HelperCloud.Azure, $"/metadata/instance?{AzureInstanceApi}", null), _ => true, httpClient, cancellationToken) != null)
			{
				return new InstanceMetadata(HelperCloud.Azure, httpClient, timeProvider);
			}
			return null;
		}

		/// <summary>
		/// Body of a successful probe response that passes <paramref name="accept"/>, or null on any failure or timeout.
		/// </summary>
		static async Task<string?> ProbeAsync(Func<HttpRequestMessage> createRequest, Func<HttpResponseMessage, bool> accept, HttpClient httpClient, CancellationToken cancellationToken)
		{
			using CancellationTokenSource cts = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken);
			cts.CancelAfter(ProbeTimeout);
			try
			{
				using HttpRequestMessage request = createRequest();
				using HttpResponseMessage response = await httpClient.SendAsync(request, cts.Token);
				if (!response.IsSuccessStatusCode || !accept(response))
				{
					return null;
				}
				return await response.Content.ReadAsStringAsync(cts.Token);
			}
			catch (Exception ex) when (ex is HttpRequestException || (ex is OperationCanceledException && !cancellationToken.IsCancellationRequested))
			{
				return null;
			}
		}

		/// <summary>
		/// Reads a helper setting: GCP instance attribute, AWS instance tag, or Azure tag. Null when unset, and always for the fake cloud.
		/// </summary>
		public async Task<string?> GetKeyAsync(string key, CancellationToken cancellationToken)
		{
			string escaped = Uri.EscapeDataString(key);
			switch (Cloud)
			{
				case HelperCloud.Gcp:
					return await GetAsync($"{GcpRoot}instance/attributes/{escaped}", true, cancellationToken);
				case HelperCloud.Aws:
					return await GetAsync($"/latest/meta-data/tags/instance/{escaped}", true, cancellationToken);
				case HelperCloud.Azure:
					string json = (await GetAsync($"/metadata/instance/compute/tagsList?{AzureInstanceApi}", false, cancellationToken))!;
					using (JsonDocument tags = JsonDocument.Parse(json))
					{
						foreach (JsonElement tag in tags.RootElement.EnumerateArray())
						{
							if (tag.GetProperty("name").GetString() == key)
							{
								return tag.GetProperty("value").GetString();
							}
						}
					}
					return null;
				default:
					return null;
			}
		}

		/// <summary>
		/// Fetches the cloud-signed identity document presented at registration: a GCP JWT for <paramref name="audience"/> (the broker URL),
		/// the AWS <c>rsa2048</c> PKCS7 document, or the base64 PKCS7 <c>signature</c> of the Azure attested document whose nonce is the
		/// current unix time. The fake cloud returns <c>fake:&lt;instance id&gt;</c>.
		/// </summary>
		public async Task<string> GetIdentityDocumentAsync(string audience, CancellationToken cancellationToken)
		{
			switch (Cloud)
			{
				case HelperCloud.Gcp:
					return (await GetAsync($"{GcpRoot}instance/service-accounts/default/identity?audience={Uri.EscapeDataString(audience)}&format=full", false, cancellationToken))!;
				case HelperCloud.Aws:
					return (await GetAsync("/latest/dynamic/instance-identity/rsa2048", false, cancellationToken))!;
				case HelperCloud.Azure:
					string nonce = _timeProvider.GetUtcNow().ToUnixTimeSeconds().ToString("D10", CultureInfo.InvariantCulture);
					string json = (await GetAsync($"/metadata/attested/document?api-version=2020-09-01&nonce={nonce}", false, cancellationToken))!;
					using (JsonDocument document = JsonDocument.Parse(json))
					{
						return document.RootElement.GetProperty("signature").GetString() ?? throw new InvalidDataException("Attested document has no signature.");
					}
				default:
					return FakeIdentityPrefix + _fakeInstanceId;
			}
		}

		/// <summary>
		/// True once the cloud has announced that this instance is being preempted. Always false for the fake cloud.
		/// </summary>
		public async Task<bool> IsPreemptedAsync(CancellationToken cancellationToken)
		{
			switch (Cloud)
			{
				case HelperCloud.Gcp:
					string preempted = (await GetAsync($"{GcpRoot}instance/preempted", false, cancellationToken))!;
					return String.Equals(preempted.Trim(), "TRUE", StringComparison.OrdinalIgnoreCase);
				case HelperCloud.Aws:
					return await GetAsync("/latest/meta-data/spot/instance-action", true, cancellationToken) != null;
				case HelperCloud.Azure:
					_azureVmName ??= (await GetAsync($"/metadata/instance/compute/name?{AzureInstanceApi}&format=text", false, cancellationToken))!.Trim();
					string json = (await GetAsync("/metadata/scheduledevents?api-version=2020-07-01", false, cancellationToken))!;
					using (JsonDocument events = JsonDocument.Parse(json))
					{
						return events.RootElement.GetProperty("Events").EnumerateArray().Any(e =>
							e.GetProperty("EventType").GetString() == "Preempt"
							&& e.GetProperty("Resources").EnumerateArray().Any(r => String.Equals(r.GetString(), _azureVmName, StringComparison.OrdinalIgnoreCase)));
					}
				default:
					return false;
			}
		}

		/// <summary>
		/// Response body; null for 404 when <paramref name="optional"/>, otherwise any non-success status throws.
		/// </summary>
		async Task<string?> GetAsync(string pathAndQuery, bool optional, CancellationToken cancellationToken)
		{
			if (Cloud == HelperCloud.Aws && (_awsToken == null || _timeProvider.GetUtcNow() >= _awsTokenExpiry))
			{
				using HttpRequestMessage tokenRequest = CreateAwsTokenRequest();
				using HttpResponseMessage tokenResponse = await _httpClient.SendAsync(tokenRequest, cancellationToken);
				tokenResponse.EnsureSuccessStatusCode();
				SetAwsToken(await tokenResponse.Content.ReadAsStringAsync(cancellationToken));
			}

			using HttpRequestMessage request = CreateRequest(Cloud, pathAndQuery, _awsToken);
			using HttpResponseMessage response = await _httpClient.SendAsync(request, cancellationToken);
			if (optional && response.StatusCode == HttpStatusCode.NotFound)
			{
				return null;
			}
			response.EnsureSuccessStatusCode();
			return await response.Content.ReadAsStringAsync(cancellationToken);
		}

		static HttpRequestMessage CreateRequest(HelperCloud cloud, string pathAndQuery, string? awsToken)
		{
			HttpRequestMessage request = new HttpRequestMessage(HttpMethod.Get, BaseUri + pathAndQuery);
			switch (cloud)
			{
				case HelperCloud.Gcp:
					request.Headers.Add("Metadata-Flavor", "Google");
					break;
				case HelperCloud.Aws:
					request.Headers.Add(AwsTokenHeader, awsToken);
					break;
				case HelperCloud.Azure:
					request.Headers.Add("Metadata", "true");
					break;
			}
			return request;
		}

		static HttpRequestMessage CreateAwsTokenRequest()
		{
			HttpRequestMessage request = new HttpRequestMessage(HttpMethod.Put, BaseUri + "/latest/api/token");
			request.Headers.Add("X-aws-ec2-metadata-token-ttl-seconds", ((int)s_awsTokenTtl.TotalSeconds).ToString(CultureInfo.InvariantCulture));
			return request;
		}

		void SetAwsToken(string token)
		{
			_awsToken = token;
			// Refresh a minute early so no request carries a token that expires in flight.
			_awsTokenExpiry = _timeProvider.GetUtcNow() + s_awsTokenTtl - TimeSpan.FromMinutes(1);
		}
	}
}
