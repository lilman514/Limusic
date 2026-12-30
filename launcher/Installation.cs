using System;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Text;
using System.Threading;
using System.Threading.Tasks;

namespace LimusicLauncher
{
    internal sealed class Installation
    {
        private static readonly string[] Required = { "Limusic.exe", "Qt6Core.dll", "platforms/qwindows.dll" };
        private readonly string root;
        private readonly bool userInstall;
        private string Versions { get { return Path.Combine(root, "versions"); } }

        internal Installation(string root = null)
        {
            userInstall = root == null;
            this.root = root ?? Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
                "Limusic", "Launcher");
        }

        internal Version Current()
        {
            if (!Directory.Exists(Versions))
                return null;
            return Directory.EnumerateDirectories(Versions)
                .Where(dir => Required.All(file => File.Exists(Path.Combine(dir, file))))
                .Select(dir => ReleaseFeed.ParseVersion(Path.GetFileName(dir)))
                .Where(version => version != null)
                .OrderByDescending(version => version)
                .FirstOrDefault();
        }

        // .NET Framework accepts a single Windows command line. Escape literal quotes
        // and any backslashes immediately preceding a closing quote.
        private static string Quote(string value)
        {
            var result = new StringBuilder("\"");
            int slashes = 0;
            foreach (char ch in value)
            {
                if (ch == '\\')
                {
                    ++slashes;
                    continue;
                }
                result.Append('\\', ch == '"' ? 2 * slashes + 1 : slashes);
                result.Append(ch);
                slashes = 0;
            }
            return result.Append('\\', 2 * slashes).Append('"').ToString();
        }

        internal ProcessStartInfo Player(Version version, string[] arguments)
        {
            string directory = VersionDirectory(version);
            return new ProcessStartInfo(Path.Combine(directory, "Limusic.exe"))
            {
                Arguments = String.Join(" ", arguments.Select(Quote)),
                WorkingDirectory = directory,
                UseShellExecute = false
            };
        }

        internal void Launch(Version version, string[] arguments)
        {
            var player = Player(version, arguments);
            if (String.Equals(player.FileName, typeof(Installation).Assembly.Location, StringComparison.OrdinalIgnoreCase))
                throw new InvalidOperationException("Open this download outside the installed player folder.");
            using (Process.Start(player)) { }
            if (userInstall)
                StartMenu.Ensure(Versions, player.FileName);
        }

        internal async Task Install(ReleaseFeed feed, ReleaseFeed.Release release, Action<int> percent, Action staging,
            CancellationToken cancel)
        {
            cancel.ThrowIfCancellationRequested();
            Directory.CreateDirectory(Versions);
            using (new FileStream(Path.Combine(root, "update.lock"), FileMode.OpenOrCreate,
                FileAccess.ReadWrite, FileShare.None))
            {
                Version current = Current();
                if (current != null && current >= release.Version)
                    return;
                foreach (string abandoned in Directory.EnumerateDirectories(Versions, ".staging-*"))
                    TryRemove(abandoned);

                // Leave room for the longest Qt image names on Windows' legacy file APIs.
                string stage = Path.Combine(Versions, ".staging-" + Path.GetRandomFileName());
                string archive = Path.Combine(stage, "app.zip");
                string payload = Path.Combine(stage, "app");
                Directory.CreateDirectory(stage);
                try
                {
                    await feed.Download(release, archive, percent, cancel).ConfigureAwait(false);
                    staging();
                    await Task.Run(() => Extract(archive, payload, cancel), cancel).ConfigureAwait(false);
                    cancel.ThrowIfCancellationRequested();
                    string target = VersionDirectory(release.Version);
                    // Preserve an incomplete installation if a required runtime file went missing.
                    if (Directory.Exists(target))
                        Directory.Move(target, target + ".incomplete-" + Guid.NewGuid().ToString("N"));
                    Directory.Move(payload, target);
                }
                finally
                {
                    TryRemove(stage);
                }
            }
        }

        private string VersionDirectory(Version version)
        {
            return Path.Combine(Versions, "limusic-v" + version.ToString(3));
        }

        private static void Extract(string archive, string directory, CancellationToken cancel)
        {
            string prefix = Path.GetFullPath(directory) + Path.DirectorySeparatorChar;
            using (var zip = ZipFile.OpenRead(archive))
            {
                foreach (var entry in zip.Entries)
                {
                    cancel.ThrowIfCancellationRequested();
                    string output = Path.GetFullPath(Path.Combine(directory, entry.FullName));
                    if (!output.StartsWith(prefix, StringComparison.OrdinalIgnoreCase) || entry.FullName.Contains(":"))
                        throw new InvalidDataException("The release archive contains an invalid path.");
                    if (entry.Name.Length == 0)
                        Directory.CreateDirectory(output);
                    else
                    {
                        Directory.CreateDirectory(Path.GetDirectoryName(output));
                        entry.ExtractToFile(output);
                    }
                }
            }
            foreach (string file in Required)
                if (!File.Exists(Path.Combine(directory, file)))
                    throw new InvalidDataException("The release archive is missing " + file + ".");
        }

        private static void TryRemove(string path)
        {
            try { Directory.Delete(path, true); }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
        }
    }
}
