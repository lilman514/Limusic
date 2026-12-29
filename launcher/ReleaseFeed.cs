using System;
using System.IO;
using System.Linq;
using System.Net;
using System.Net.Http;
using System.Security.Cryptography;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;
using System.Web.Script.Serialization;

// The framework compiler otherwise targets .NET 4.0 and negotiates legacy TLS.
[assembly: System.Runtime.Versioning.TargetFramework(".NETFramework,Version=v4.8")]

namespace LimusicLauncher
{
    internal sealed class ReleaseFeed : IDisposable
    {
        private static readonly string Repository = ReadRepository();
        private const string AssetName = "Limusic-Windows-x64.zip";
        private readonly HttpClient client;

        private static string ReadRepository()
        {
            using (var stream = typeof(ReleaseFeed).Assembly.GetManifestResourceStream("ReleaseRepository.txt"))
            using (var reader = new StreamReader(stream))
                return reader.ReadToEnd();
        }

        internal ReleaseFeed(HttpMessageHandler handler = null)
        {
            client = new HttpClient(handler ?? new HttpClientHandler { AllowAutoRedirect = false });
            client.Timeout = TimeSpan.FromSeconds(20);
            client.DefaultRequestHeaders.UserAgent.ParseAdd("LimusicLauncher/1.0");
        }

        public sealed class Release
        {
            public string tag_name { get; set; }
            public Asset[] assets { get; set; }
            internal bool Bundled;
            internal Version Version { get { return ParseVersion(tag_name); } }
        }

        public sealed class Asset
        {
            public string name { get; set; }
            public string digest { get; set; }
            public long size { get; set; }
        }

        internal static Version ParseVersion(string tag)
        {
            Version version;
            return tag != null && Regex.IsMatch(tag, @"\Alimusic-v(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\z")
                && Version.TryParse(tag.Substring(9), out version) ? version : null;
        }

        internal async Task<Release> Latest(CancellationToken cancel)
        {
            Release bundle = null;
            using (var metadata = typeof(ReleaseFeed).Assembly.GetManifestResourceStream("BundledRelease.json"))
            {
                if (metadata != null)
                {
                    using (var reader = new StreamReader(metadata))
                        bundle = new JavaScriptSerializer().Deserialize<Release>(reader.ReadToEnd());
                    if (bundle == null || bundle.Version == null)
                        throw new InvalidDataException("The bundled release has an invalid version.");
                    bundle.Bundled = true;
                }
            }

            try
            {
                var remote = await FetchLatest(cancel).ConfigureAwait(false);
                return bundle != null && bundle.Version >= remote.Version ? bundle : remote;
            }
            catch (HttpRequestException)
            {
                if (bundle == null)
                    throw;
            }
            catch (OperationCanceledException)
            {
                if (bundle == null || cancel.IsCancellationRequested)
                    throw;
            }
            cancel.ThrowIfCancellationRequested();
            return bundle;
        }

        private async Task<Release> FetchLatest(CancellationToken cancel)
        {
            string url = "https://api.github.com/repos/" + Repository + "/releases/latest";
            using (var response = await client.GetAsync(url, cancel).ConfigureAwait(false))
            {
                if (response.StatusCode == HttpStatusCode.NotFound)
                    throw new HttpRequestException("No public Limusic release is available yet.");
                response.EnsureSuccessStatusCode();
                string json = await response.Content.ReadAsStringAsync().ConfigureAwait(false);
                var release = new JavaScriptSerializer().Deserialize<Release>(json);
                if (release == null || release.Version == null)
                    throw new InvalidDataException("The latest GitHub release is missing a Limusic version.");
                return release;
            }
        }

        internal async Task Download(Release release, string file, Action<int> percent, CancellationToken cancel)
        {
            cancel.ThrowIfCancellationRequested();
            var matches = (release.assets ?? new Asset[0]).Where(x => x != null && x.name == AssetName).ToArray();
            if (matches.Length != 1 || matches[0].size <= 0
                || !Regex.IsMatch(matches[0].digest ?? "", @"\Asha256:[a-fA-F0-9]{64}\z"))
                throw new InvalidDataException("The release is missing its Windows package or checksum.");
            var asset = matches[0];

            if (release.Bundled)
            {
                var package = typeof(ReleaseFeed).Assembly.GetManifestResourceStream(AssetName);
                if (package == null)
                    throw new InvalidDataException("The bundled Windows package is missing.");
                using (package)
                    await Save(package, asset, file, percent, cancel).ConfigureAwait(false);
                return;
            }

            string url = "https://github.com/" + Repository + "/releases/download/" + release.tag_name + "/" + AssetName;
            using (var response = await client.GetAsync(url, HttpCompletionOption.ResponseHeadersRead, cancel)
                .ConfigureAwait(false))
            {
                if (response.StatusCode != HttpStatusCode.Redirect)
                {
                    await SaveResponse(response, asset, file, percent, cancel).ConfigureAwait(false);
                    return;
                }
                Uri location = response.Headers.Location;
                if (location == null || !location.IsAbsoluteUri || location.Scheme != Uri.UriSchemeHttps
                    || !location.IsDefaultPort || location.UserInfo.Length != 0
                    || (location.Host != "release-assets.githubusercontent.com"
                        && location.Host != "objects.githubusercontent.com"))
                    throw new InvalidDataException("GitHub returned an unexpected download location.");

                using (var download = await client.GetAsync(location, HttpCompletionOption.ResponseHeadersRead, cancel)
                    .ConfigureAwait(false))
                    await SaveResponse(download, asset, file, percent, cancel).ConfigureAwait(false);
            }
        }

        private static async Task SaveResponse(HttpResponseMessage response, Asset asset, string file, Action<int> percent,
            CancellationToken cancel)
        {
            response.EnsureSuccessStatusCode();
            using (var input = await response.Content.ReadAsStreamAsync().ConfigureAwait(false))
                await Save(input, asset, file, percent, cancel).ConfigureAwait(false);
        }

        private static async Task Save(Stream input, Asset asset, string file, Action<int> percent,
            CancellationToken cancel)
        {
            using (var output = new FileStream(file, FileMode.CreateNew, FileAccess.Write, FileShare.None, 131072, true))
            using (var hash = SHA256.Create())
            using (var timeout = CancellationTokenSource.CreateLinkedTokenSource(cancel))
            using (timeout.Token.Register(input.Dispose))
            {
                var buffer = new byte[131072];
                long bytes = 0;
                int last = -1;
                while (true)
                {
                    timeout.CancelAfter(TimeSpan.FromSeconds(30));
                    int count = await input.ReadAsync(buffer, 0, buffer.Length, timeout.Token).ConfigureAwait(false);
                    if (count == 0)
                        break;
                    bytes += count;
                    if (bytes > asset.size)
                        throw new InvalidDataException("The download is larger than expected.");
                    await output.WriteAsync(buffer, 0, count, cancel).ConfigureAwait(false);
                    hash.TransformBlock(buffer, 0, count, buffer, 0);
                    int progress = (int)(100.0 * bytes / asset.size);
                    if (progress != last)
                        percent(last = progress);
                }
                hash.TransformFinalBlock(buffer, 0, 0);
                string actual = "sha256:" + BitConverter.ToString(hash.Hash).Replace("-", "");
                if (bytes != asset.size || !String.Equals(actual, asset.digest, StringComparison.OrdinalIgnoreCase))
                    throw new InvalidDataException("The download failed its integrity check.");
            }
        }

        public void Dispose() { client.Dispose(); }
    }
}
