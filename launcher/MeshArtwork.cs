using System;
using System.Diagnostics;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;

namespace LimusicLauncher
{
    public sealed class MeshArtwork
    {
        private const int Width = 200;
        private const int Height = 150;
        private readonly byte[] pixels = new byte[Width * Height * 4];
        private readonly WriteableBitmap bitmap = new WriteableBitmap(Width, Height, 96, 96, PixelFormats.Bgra32, null);
        private readonly Stopwatch clock = new Stopwatch();
        private readonly DispatcherTimer timer = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(42) };

        public MeshArtwork()
        {
            timer.Tick += (_, args) => Render(clock.Elapsed.TotalSeconds);
            Render(0);
        }

        public ImageSource Image { get { return bitmap; } }

        internal void SetAnimating(bool animate)
        {
            if (animate && SystemParameters.ClientAreaAnimation && !SystemParameters.HighContrast)
            {
                clock.Start();
                timer.Start();
            }
            else
            {
                timer.Stop();
                clock.Stop();
            }
        }

        private static double Wash(double dx, double dy, double size)
        {
            double gradient = Math.Max(0, 1 - (dx * dx + dy * dy) / size);
            return gradient * gradient * (3 - 2 * gradient);
        }

        private static byte Channel(double value) { return (byte)Math.Min(255, Math.Max(0, value)); }

        public void Render(double seconds)
        {
            var phase = seconds * 0.34;
            var violetX = 0.12 + 0.16 * Math.Sin(phase);
            var pinkY = 0.26 + 0.13 * Math.Sin(phase * 0.76);
            var mintX = 0.61 + 0.16 * Math.Cos(phase * 0.71);
            var limeY = 0.07 + 0.14 * Math.Cos(phase * 0.92);
            for (int y = 0; y < Height; y++)
            {
                double v = (double)y / Height;
                double bend = 0.11 * Math.Sin(v * 6.3 - phase * 0.8);
                for (int x = 0; x < Width; x++)
                {
                    double u = (double)x / Width;
                    double warped = u + bend;
                    double lift = v + 0.11 * Math.Sin(u * 6.0 + phase);
                    double violet = Wash((warped - violetX) * 1.1, lift - 0.22, 0.37);
                    double pink = Wash(warped - 0.53, lift - pinkY, 0.12);
                    double mint = Wash(warped - mintX, lift - 0.51, 0.29);
                    double lime = Wash(warped - 0.96, lift - limeY, 0.28);
                    double blue = Wash(warped - 0.28, lift - 0.76, 0.29);
                    double rolloff = 1 - 0.37 * v * v;
                    int pixel = (y * Width + x) * 4;
                    uint noise = unchecked((uint)(pixel + 1) * 0x9E3779B9u);
                    noise = unchecked((noise ^ (noise >> 16)) * 0x85EBCA6Bu);
                    int grain = (int)(noise >> 30) - 2;
                    pixels[pixel] = Channel(rolloff * (18 + 117 * violet + 55 * pink + 87 * mint + 28 * lime + 81 * blue) + grain);
                    pixels[pixel + 1] = Channel(rolloff * (13 + 30 * violet + 15 * pink + 111 * mint + 106 * lime + 39 * blue) + grain);
                    pixels[pixel + 2] = Channel(rolloff * (12 + 78 * violet + 117 * pink + 13 * mint + 87 * lime + 18 * blue) + grain);
                    pixels[pixel + 3] = 255;
                }
            }
            bitmap.WritePixels(new Int32Rect(0, 0, Width, Height), pixels, Width * 4, 0);
        }
    }
}
