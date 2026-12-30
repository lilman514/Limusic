using System;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Net;
using System.Net.Http;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Threading;
using System.Threading.Tasks;
using System.Web.Script.Serialization;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Markup;
using System.Windows.Threading;

namespace LimusicLauncher
{
    internal sealed class LauncherTests : HttpMessageHandler
    {
        private const string Repo = "LauncherTest/Player";
        private const string Asset = "Limusic-Windows-x64.zip";
        private const string Api = "https://api.github.com/repos/" + Repo + "/releases/latest";
        private const string Cdn = "https://release-assets.githubusercontent.com/asset";
        private static readonly string Root = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "test-install");
        private static readonly Installation Install = new Installation(Root);
        private static readonly CancellationToken None = CancellationToken.None;
        private static readonly Version Bundle = new Version(1, 9, 9);
        private static readonly Version Update = new Version(1, 10, 0);
        private byte[] payload = File.ReadAllBytes(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, Asset));
        private string tag = "limusic-v1.10.0";
        private string location = Cdn;
        private bool offline, stall, cancelled, badDigest;
        private int requests, assets;

        [STAThread]
        private static int Main()
        {
            try
            {
                Check(ServicePointManager.SecurityProtocol == SecurityProtocolType.SystemDefault, "system TLS policy");
                Check(ReleaseFeed.ParseVersion("limusic-v1.10.0") == Update
                    && ReleaseFeed.ParseVersion("limusic-v1.10.0-beta") == null
                    && ReleaseFeed.ParseVersion("limusic-v01.10.0") == null, "release tag format");
                TestInstall().GetAwaiter().GetResult();
                TestLaunch();
                TestSkip();
                return 0;
            }
            catch (Exception ex)
            {
                Console.Error.WriteLine(ex);
                return 1;
            }
        }

        private static void Check(bool condition, string name)
        {
            if (!condition)
                throw new InvalidOperationException(name);
            Console.WriteLine("PASS " + name);
        }

        protected override async Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancel)
        {
            ++requests;
            string url = request.RequestUri.AbsoluteUri;
            if (url == Api)
            {
                if (stall)
                {
                    try { await Task.Delay(Timeout.Infinite, cancel).ConfigureAwait(false); }
                    finally { cancelled = cancel.IsCancellationRequested; }
                }
                if (offline)
                    return new HttpResponseMessage(HttpStatusCode.NotFound);
                string digest;
                using (var sha = SHA256.Create())
                    digest = "sha256:" + BitConverter.ToString(sha.ComputeHash(payload)).Replace("-", "").ToLowerInvariant();
                var metadata = new
                {
                    tag_name = tag,
                    assets = new[] { new { name = Asset, size = payload.Length,
                        digest = badDigest ? "sha256:" + new string('0', 64) : digest } }
                };
                return new HttpResponseMessage(HttpStatusCode.OK)
                    { Content = new StringContent(new JavaScriptSerializer().Serialize(metadata)) };
            }
            if (url == "https://github.com/" + Repo + "/releases/download/" + tag + "/" + Asset)
            {
                ++assets;
                var redirect = new HttpResponseMessage(HttpStatusCode.Redirect);
                redirect.Headers.Location = new Uri(location);
                return redirect;
            }
            if (url == Cdn)
                return new HttpResponseMessage(HttpStatusCode.OK) { Content = new ByteArrayContent(payload) };
            throw new InvalidOperationException("Unexpected request: " + url);
        }

        private async Task UpdateFromFeed(Action stage = null, CancellationToken cancel = default(CancellationToken))
        {
            using (var feed = new ReleaseFeed(this))
            {
                var release = await feed.FetchLatest(cancel);
                await Install.Install(feed, release, _ => { }, stage ?? (() => { }), cancel);
            }
        }

        private async Task ExpectRejection(string name)
        {
            try { await UpdateFromFeed(); }
            catch (InvalidDataException)
            {
                Check(Install.Current() == Bundle, name);
                return;
            }
            throw new InvalidOperationException(name);
        }

        private static async Task TestInstall()
        {
            Check(!Program.OpenInstalled(Install, ReleaseFeed.ReadBundle(), _ => { }),
                "a fresh download needs installation");
            var offline = new LauncherTests { offline = true };
            using (var feed = new ReleaseFeed(offline))
            {
                var release = await feed.Latest(None);
                await Install.Install(feed, release, _ => { }, () => { }, None);
            }
            Check(offline.requests == 0 && Install.Current() == Bundle, "offline embedded install without any request");
            Version launched = null;
            Check(Program.OpenInstalled(Install, ReleaseFeed.ReadBundle(), v => launched = v) && launched == Bundle,
                "installed bundle opens without a setup window");
            Check(!Program.OpenInstalled(Install, new ReleaseFeed.Release { tag_name = "limusic-v1.10.0" }, _ => { }),
                "a newer embedded package needs installation");
            await new LauncherTests { location = "https://example.org/asset" }.ExpectRejection("unexpected redirect");
            await new LauncherTests { badDigest = true }.ExpectRejection("incorrect digest");
            using (var stream = new MemoryStream())
            {
                using (var zip = new ZipArchive(stream, ZipArchiveMode.Create, true))
                    zip.CreateEntry("../escape");
                await new LauncherTests { payload = stream.ToArray() }.ExpectRejection("unsafe archive path");
            }
            using (var skip = new CancellationTokenSource())
            {
                try
                {
                    await new LauncherTests().UpdateFromFeed(skip.Cancel, skip.Token);
                    throw new InvalidOperationException("Update was not cancelled");
                }
                catch (OperationCanceledException)
                {
                    Check(Install.Current() == Bundle
                        && Directory.GetDirectories(Path.Combine(Root, "versions"), ".staging-*").Length == 0,
                        "cancellation keeps the installed version and discards staging");
                }
            }
            var latest = new LauncherTests();
            await latest.UpdateFromFeed();
            Check(latest.assets == 1 && Install.Current() == Update, "public GitHub update from 1.9.9 to 1.10.0");
            var current = new LauncherTests();
            await current.UpdateFromFeed();
            Check(current.assets == 0, "no repeated download");
            File.Delete(Path.Combine(Root, "versions", "limusic-v1.10.0", "Qt6Core.dll"));
            Check(Install.Current() == Bundle, "skip incomplete installation");
            await new LauncherTests().UpdateFromFeed();
            Check(Install.Current() == Update, "repair missing runtime");
            var older = new LauncherTests { tag = "limusic-v1.8.0" };
            await older.UpdateFromFeed();
            Check(older.assets == 0 && Install.Current() == Update, "no downgrade");
            Check(Program.OpenInstalled(Install, ReleaseFeed.ReadBundle(), v => launched = v) && launched == Update,
                "old download directly opens the newest complete installation");
            Check(!Program.OpenInstalled(Install, null, _ => { }), "unbundled build uses the feed");
        }

        [DllImport("shell32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
        private static extern IntPtr CommandLineToArgvW(string commandLine, out int count);

        [DllImport("kernel32.dll")]
        private static extern IntPtr LocalFree(IntPtr value);

        private static void TestLaunch()
        {
            string versions = Path.Combine(Root, "versions");
            string directory = Path.Combine(versions, "limusic-v1.10.0");
            var args = new[] { "orchard://watch?v=123&list=456", "", "Música", @"C:\A path\", "a\\\"b", "tail\\\\" };
            var info = Install.Player(Update, args);
            Check(info.FileName == Path.Combine(directory, "Limusic.exe") && info.WorkingDirectory == directory
                && !info.UseShellExecute, "direct player target and working directory");
            int count;
            var words = CommandLineToArgvW("\"" + info.FileName + "\" " + info.Arguments, out count);
            if (words == IntPtr.Zero) throw new InvalidOperationException("Could not parse command line");
            try
            {
                var decoded = Enumerable.Range(1, count - 1)
                    .Select(i => Marshal.PtrToStringUni(Marshal.ReadIntPtr(words, i * IntPtr.Size)));
                Check(decoded.SequenceEqual(args), "Windows argument round trip including links and quotes");
            }
            finally { LocalFree(words); }

            const string old = @"C:\Music Apps\LimusicLauncher.exe";
            Check(StartMenu.Owned(versions, old, "", "Open Limusic and check for updates")
                && StartMenu.Owned(versions, info.FileName, "", "Open Limusic"), "owned shortcuts");
            Check(!StartMenu.Owned(versions, old, "", "Other")
                && !StartMenu.Owned(versions, info.FileName, "--custom", "")
                && !StartMenu.Owned(versions, @"C:\Music Apps\Limusic.exe", "", "")
                && !StartMenu.Owned(versions, Path.Combine(versions, "custom", "Limusic.exe"), "", ""),
                "preserve unrelated shortcuts and custom arguments");
        }

        private static void TestPrepare()
        {
            var clean = new Installation(Path.Combine(Root, "fresh"));
            var network = new LauncherTests { offline = true };
            var frame = new DispatcherFrame();
            int calls = 0;
            Version started = null;
            Window window;
            using (var layout = typeof(Program).Assembly.GetManifestResourceStream("Launcher.xaml"))
                window = (Window)XamlReader.Load(layout);
            new Program(window, clean, () => new ReleaseFeed(network), v => { ++calls; started = v; },
                ReleaseFeed.ReadBundle());
            window.Closed += (_, args) => frame.Continue = false;
            var timer = new DispatcherTimer { Interval = TimeSpan.FromSeconds(10) };
            timer.Tick += (_, args) => frame.Continue = false;
            timer.Start();
            window.Dispatcher.BeginInvoke(new Action(() =>
                window.RaiseEvent(new RoutedEventArgs(FrameworkElement.LoadedEvent))));
            Dispatcher.PushFrame(frame);
            timer.Stop();
            Check(network.requests == 0 && calls == 1 && started == Bundle && clean.Current() == Bundle,
                "first-run UI installs and opens the embedded player once without a feed request");
        }

        private static void TestSkip()
        {
            var app = new Application { ShutdownMode = ShutdownMode.OnExplicitShutdown };
            TestPrepare();
            Window window;
            using (var layout = typeof(Program).Assembly.GetManifestResourceStream("Launcher.xaml"))
                window = (Window)XamlReader.Load(layout);
            var request = new LauncherTests { stall = true };
            int calls = 0;
            Version launched = null;
            new Program(window, Install, () => new ReleaseFeed(request), version => { launched = version; ++calls; });
            var frame = new DispatcherFrame();
            bool closed = false;
            window.Closed += (_, args) => { closed = true; frame.Continue = false; };
            var timer = new DispatcherTimer { Interval = TimeSpan.FromSeconds(5) };
            timer.Tick += (_, args) => frame.Continue = false;
            timer.Start();
            window.RaiseEvent(new RoutedEventArgs(FrameworkElement.LoadedEvent));
            var button = (Button)window.FindName("Open");
            Check(button.Visibility == Visibility.Visible && (string)button.Content == "Skip update", "Skip button");
            button.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
            Dispatcher.PushFrame(frame);
            timer.Stop();
            Check(closed && request.cancelled && calls == 1 && launched == Update && request.assets == 0,
                "Skip cancels the active check and opens the installed player once");
            app.Shutdown();
        }
    }
}
