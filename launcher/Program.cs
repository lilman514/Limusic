using System;
using System.ComponentModel;
using System.Threading;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Markup;
using System.Windows.Media;
using System.Windows.Media.Imaging;

[assembly: System.Reflection.AssemblyTitle("Limusic")]
[assembly: System.Reflection.AssemblyProduct("Limusic")]

namespace LimusicLauncher
{
    internal sealed class Program
    {
        private readonly Window window;
        private readonly Installation install;
        private readonly Func<ReleaseFeed> createFeed;
        private readonly ReleaseFeed.Release bundle;
        private readonly Action<Version> start;
        private readonly TextBlock headline, detail, percent;
        private readonly ProgressBar progress;
        private readonly Button open, retry;
        private CancellationTokenSource active;
        private Version installed;

        [STAThread]
        private static void Main(string[] args)
        {
            try
            {
                var installation = new Installation();
                var package = ReleaseFeed.ReadBundle();
                Action<Version> launch = version => installation.Launch(version, args);
                if (OpenInstalled(installation, package, launch))
                    return;

                var app = new Application();
                var assembly = typeof(Program).Assembly;
                using (var layout = assembly.GetManifestResourceStream("Launcher.xaml"))
                using (var artwork = assembly.GetManifestResourceStream("Limusic.png"))
                {
                    var window = (Window)XamlReader.Load(layout);
                    var logo = new BitmapImage();
                    logo.BeginInit();
                    logo.StreamSource = artwork;
                    logo.CacheOption = BitmapCacheOption.OnLoad;
                    logo.EndInit();
                    ((Image)window.FindName("Logo")).Source = logo;
                    var font = new FontFamily(new Uri("pack://application:,,,/"), "./fonts/#Space Grotesk");
                    window.FontFamily = font;
                    new Program(window, installation, () => new ReleaseFeed(), launch, package);
                    app.Run(window);
                }
            }
            catch (Exception ex)
            {
                MessageBox.Show(ex.Message, "Limusic", MessageBoxButton.OK, MessageBoxImage.Error);
            }
        }

        internal static bool OpenInstalled(Installation installation, ReleaseFeed.Release bundle, Action<Version> start)
        {
            if (bundle == null)
                return false;
            var current = installation.Current();
            if (current == null || current < bundle.Version)
                return false;
            start(current);
            return true;
        }

        internal Program(Window window, Installation installation, Func<ReleaseFeed> createFeed, Action<Version> start,
            ReleaseFeed.Release bundle = null)
        {
            this.window = window;
            this.install = installation;
            this.createFeed = createFeed;
            this.bundle = bundle;
            this.start = start;
            headline = Find<TextBlock>("Headline");
            detail = Find<TextBlock>("Detail");
            percent = Find<TextBlock>("Percent");
            progress = Find<ProgressBar>("Progress");
            open = Find<Button>("Open");
            retry = Find<Button>("Retry");
            open.Click += (_, args) => Launch(installed);
            retry.Click += Check;
            window.Loaded += Check;
            window.Closing += Closing;
            var artwork = new MeshArtwork();
            var image = Find<Image>("Artwork");
            image.Source = artwork.Image;
            image.Visibility = SystemParameters.HighContrast ? Visibility.Collapsed : Visibility.Visible;
            window.IsVisibleChanged += (_, args) => artwork.SetAnimating(window.IsVisible && window.WindowState != WindowState.Minimized);
            window.StateChanged += (_, args) => artwork.SetAnimating(window.IsVisible && window.WindowState != WindowState.Minimized);
            window.Closed += (_, args) => artwork.SetAnimating(false);
            Find<Button>("Minimize").Click += (_, args) => window.WindowState = WindowState.Minimized;
            Find<Button>("Close").Click += (_, args) => window.Close();
        }

        private T Find<T>(string name) where T : class { return (T)window.FindName(name); }

        private async void Check(object sender, RoutedEventArgs args)
        {
            if (active != null)
                return;
            using (var cancel = new CancellationTokenSource())
            using (var feed = createFeed())
            {
                active = cancel;
                retry.Visibility = Visibility.Collapsed;
                try
                {
                    installed = install.Current();
                    open.Visibility = installed == null || bundle != null ? Visibility.Collapsed : Visibility.Visible;
                    if (bundle == null)
                        State("Checking for updates", installed == null ? "Looking for the Windows release on GitHub."
                            : "Installed version " + installed);
                    open.Content = "Skip update";
                    var release = bundle ?? await feed.FetchLatest(cancel.Token);
                    if (installed == null || release.Version > installed)
                    {
                        string title = release.Bundled ? "Preparing Limusic"
                            : installed != null ? "Updating Limusic" : "Downloading Limusic";
                        State(title, "Version " + release.Version, 0);
                        var report = new Progress<int>(value =>
                        {
                            if (active == cancel && !cancel.IsCancellationRequested)
                                State(title, "Version " + release.Version, value);
                        });
                        await install.Install(feed, release, ((IProgress<int>)report).Report, () =>
                            window.Dispatcher.InvokeAsync(() =>
                            {
                                if (active == cancel && !cancel.IsCancellationRequested)
                                    State("Installing Limusic", "Preparing version " + release.Version);
                            }), cancel.Token);
                    }
                    if (!cancel.IsCancellationRequested)
                    {
                        active = null;
                        installed = install.Current();
                        Launch(installed);
                    }
                }
                catch (Exception ex)
                {
                    if (!cancel.IsCancellationRequested)
                        Failed(ex is OperationCanceledException ? "The connection timed out. Try again." : ex.Message);
                }
                finally
                {
                    active = null;
                    if (cancel.IsCancellationRequested)
                        window.Close();
                }
            }
        }

        private void State(string title, string description, int? value = null, bool busy = true)
        {
            headline.Text = title;
            detail.Text = description;
            progress.Visibility = busy ? Visibility.Visible : Visibility.Hidden;
            progress.IsIndeterminate = busy && !value.HasValue && SystemParameters.ClientAreaAnimation;
            progress.Value = value.GetValueOrDefault();
            percent.Text = value.HasValue ? value.Value + "%" : "";
        }

        private void Failed(string message)
        {
            State("Limusic couldn't continue", message, busy: false);
            retry.Visibility = Visibility.Visible;
            open.Content = "Open installed version";
            open.Visibility = installed == null ? Visibility.Collapsed : Visibility.Visible;
        }

        private void Launch(Version version)
        {
            try
            {
                if (version == null)
                    throw new InvalidOperationException("No installed version was found.");
                start(version);
                window.Close();
            }
            catch (Exception ex)
            {
                Failed(ex.Message);
            }
        }

        private void Closing(object sender, CancelEventArgs args)
        {
            if (active == null)
                return;
            args.Cancel = true;
            window.Hide();
            active.Cancel();
        }
    }
}
