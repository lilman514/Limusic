// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.IO;
using System.Reflection;
using System.Security.Cryptography;
using System.Threading;
using System.Threading.Tasks;

[assembly: System.Runtime.Versioning.TargetFramework(".NETFramework,Version=v4.8")]

namespace LimusicLauncher
{
    // Exercise the built EXE without opening the player or touching the real installation.
    internal static class PublishedRelease
    {
        static object Call(object target, string method, params object[] args)
        {
            var result = target.GetType().GetMethod(method, BindingFlags.Instance | BindingFlags.NonPublic)
                .Invoke(target, args);
            var task = result as Task;
            if (task == null) return result;
            task.GetAwaiter().GetResult();
            var value = task.GetType().GetProperty("Result");
            return value == null ? null : value.GetValue(task);
        }

        static object Instance(Assembly app, string type, params object[] args)
        {
            return Activator.CreateInstance(app.GetType("LimusicLauncher." + type, true),
                BindingFlags.Instance | BindingFlags.NonPublic, null, args, null);
        }

        static string Digest(Stream source)
        {
            using (source)
            using (var sha = SHA256.Create())
                return BitConverter.ToString(sha.ComputeHash(source));
        }

        static void Main(string[] args)
        {
            var app = Assembly.LoadFile(Path.GetFullPath(args[0]));
            var expected = Version.Parse(args[1]);
            var root = Path.Combine(Path.GetFullPath(args[2]), Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(root);
            var installation = Instance(app, "Installation", root);
            var old = Path.Combine(root, "versions", "limusic-v1.0.0");
            Directory.CreateDirectory(Path.Combine(old, "platforms"));
            foreach (string name in new[] { "Limusic.exe", "Qt6Core.dll", "platforms/qwindows.dll" })
                File.WriteAllText(Path.Combine(old, name), "test fixture");
            var current = (Version)Call(installation, "Current");
            if (current != new Version("1.0.0") || current >= expected) throw new Exception("Invalid upgrade fixture");
            using (var feed = (IDisposable)Instance(app, "ReleaseFeed", (object)null))
            {
                var release = Call(feed, "Latest", CancellationToken.None);
                var version = (Version)release.GetType().GetProperty("Version",
                    BindingFlags.Instance | BindingFlags.NonPublic).GetValue(release);
                bool bundled = (bool)release.GetType().GetField("Bundled",
                    BindingFlags.Instance | BindingFlags.NonPublic).GetValue(release);
                Console.WriteLine("Version {0} via {1}", version, bundled ? "bundle" : "GitHub");
                if (version != expected || (args[3] == "online") == bundled)
                    throw new Exception("Unexpected update feed");
                Call(installation, "Install", feed, release, new Action<int>(n => { }),
                    new Action(() => Console.WriteLine("Checksum verified")), CancellationToken.None);
                if ((Version)Call(installation, "Current") != expected) throw new Exception("Install failed");
                string folder = Path.Combine(root, "versions", "limusic-v" + version);
                foreach (var file in new[] { "Limusic.exe", "limusic-mix-preview.exe" })
                    if (Digest(File.OpenRead(Path.Combine(folder, file))) != Digest(File.OpenRead(Path.Combine(args[4], file))))
                        throw new Exception("Unexpected player build");
                Console.WriteLine("Verified installation at " + folder);
            }
        }
    }
}
