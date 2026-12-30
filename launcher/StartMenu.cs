// SPDX-License-Identifier: AGPL-3.0-or-later
using System;
using System.Diagnostics;
using System.IO;

namespace LimusicLauncher
{
    internal static class StartMenu
    {
        internal static bool Owned(string versions, string target, string arguments, string description)
        {
            if (String.IsNullOrEmpty(target) || !String.IsNullOrEmpty(arguments) || !Path.IsPathRooted(target))
                return false;
            const StringComparison comparison = StringComparison.OrdinalIgnoreCase;
            string file = Path.GetFileName(target);
            if (String.Equals(file, "LimusicLauncher.exe", comparison))
                return description == "Open Limusic and check for updates";
            if (!String.Equals(file, "Limusic.exe", comparison))
                return false;
            var folder = new DirectoryInfo(Path.GetDirectoryName(target));
            return folder.Parent != null && String.Equals(folder.Parent.FullName, versions, comparison)
                && ReleaseFeed.ParseVersion(folder.Name) != null;
        }

        internal static void Ensure(string versions, string player)
        {
            try
            {
                string programs = Environment.GetFolderPath(Environment.SpecialFolder.Programs);
                if (String.IsNullOrEmpty(programs))
                    return;
                string path = Path.Combine(programs, "Limusic.lnk");
                var type = Type.GetTypeFromProgID("WScript.Shell");
                if (type == null)
                    return;
                dynamic shell = Activator.CreateInstance(type);
                dynamic shortcut = shell.CreateShortcut(path);
                if (File.Exists(path))
                {
                    string target = shortcut.TargetPath;
                    if (String.Equals(target, player, StringComparison.OrdinalIgnoreCase)
                        || !Owned(versions, target, shortcut.Arguments, shortcut.Description))
                        return;
                }
                shortcut.TargetPath = player;
                shortcut.WorkingDirectory = Path.GetDirectoryName(player);
                shortcut.IconLocation = player + ",0";
                shortcut.Description = "Open Limusic";
                shortcut.Save();
            }
            catch (Exception ex)
            {
                // A locked Start menu or disabled Windows Script Host must not block playback.
                Trace.TraceWarning("Could not create the Limusic shortcut: " + ex.Message);
            }
        }
    }
}
