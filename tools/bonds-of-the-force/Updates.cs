// Shared by the installed shortcut and the setup kit. Only an explicit click
// contacts GitHub. The verified installer owns migration, backup and rollback.
using System;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Net;
using System.Runtime.Serialization;
using System.Runtime.Serialization.Json;
using System.Security.Cryptography;
using System.Text.RegularExpressions;
using System.Windows.Forms;

internal static class Updates
{
    const string Repo = "Stonefletcher-Productions-LLC/KotOR-BotF";
    const string Installer = "Bonds of the Force Installer";
    const long Limit = 512L * 1024 * 1024;

    [DataContract]
    internal sealed class Release {
        [DataMember] public string tag_name { get; set; }
        [DataMember] public bool draft { get; set; }
        [DataMember] public bool prerelease { get; set; }
        [DataMember] public Asset[] assets { get; set; }
    }

    [DataContract]
    internal sealed class Asset {
        [DataMember] public string name { get; set; }
        [DataMember] public string digest { get; set; }
        [DataMember] public long size { get; set; }
    }

    internal static Version Number(string tag)
    {
        Version version;
        if (tag == null || !Regex.IsMatch(tag, @"\Ainstaller-v[0-9]+\.[0-9]+\.[0-9]+\z") ||
            !Version.TryParse(tag.Substring("installer-v".Length), out version)) return null;
        return version;
    }

    internal static Release Newest(Stream stream, Version current)
    {
        var releases = (Release[])new DataContractJsonSerializer(typeof(Release[])).ReadObject(stream);
        return releases.Where(r => r != null && !r.draft && Number(r.tag_name) != null && Number(r.tag_name) > current)
            .OrderByDescending(r => Number(r.tag_name)).FirstOrDefault();
    }

    internal static Asset Package(Release release)
    {
        string name = "Bonds-of-the-Force-Installer-Windows-v" + Number(release.tag_name) + ".zip";
        var asset = (release.assets ?? new Asset[0]).SingleOrDefault(a => a.name == name);
        if (asset == null || asset.size <= 0 || asset.size > Limit ||
            !Regex.IsMatch(asset.digest ?? "", @"\Asha256:[a-fA-F0-9]{64}\z"))
            throw new InvalidDataException("This release has no verifiable Windows installer. Try again later.");
        return asset;
    }

    static WebResponse Open(string url)
    {
        var request = (HttpWebRequest)WebRequest.Create(url);
        request.UserAgent = "BondsOfTheForceLauncher/" + typeof(Updates).Assembly.GetName().Version;
        request.Timeout = 30000;
        request.ReadWriteTimeout = 60000;
        var response = request.GetResponse();
        if (response.ResponseUri.Scheme != Uri.UriSchemeHttps) {
            response.Dispose();
            throw new IOException("An insecure update redirect was refused.");
        }
        return response;
    }

    internal static Release Check(Version current)
    {
        ServicePointManager.SecurityProtocol |= SecurityProtocolType.Tls12;
        using (var response = Open("https://api.github.com/repos/" + Repo + "/releases?per_page=30"))
        using (var stream = response.GetResponseStream()) return Newest(stream, current);
    }

    internal static void Verify(Stream data, Asset asset)
    {
        using (var sha = SHA256.Create()) {
            string hash = BitConverter.ToString(sha.ComputeHash(data)).Replace("-", "");
            if (data.Length != asset.size || !String.Equals("sha256:" + hash, asset.digest, StringComparison.OrdinalIgnoreCase))
                throw new InvalidDataException("The installer download failed verification. Your setup was left alone.");
        }
    }

    internal static string Download(Release release, string staging, Action<int> progress)
    {
        var asset = Package(release);
        Directory.CreateDirectory(staging);
        string zip = Path.Combine(staging, "update.zip");
        using (var file = new FileStream(zip, FileMode.CreateNew, FileAccess.ReadWrite, FileShare.None, 81920, FileOptions.DeleteOnClose)) {
            using (var response = Open("https://github.com/" + Repo + "/releases/download/" + release.tag_name + "/" + asset.name))
            using (var stream = response.GetResponseStream()) {
                var buffer = new byte[81920];
                int count, last = -1;
                while ((count = stream.Read(buffer, 0, buffer.Length)) != 0) {
                    if (file.Length + count > asset.size) throw new InvalidDataException("Unexpected installer download size.");
                    file.Write(buffer, 0, count);
                    int percent = (int)(file.Length * 100 / asset.size);
                    if (percent != last) progress(last = percent);
                }
            }
            file.Position = 0;
            Verify(file, asset);
            file.Position = 0;
            using (var archive = new ZipArchive(file, ZipArchiveMode.Read)) {
                long total = 0;
                foreach (var entry in archive.Entries) {
                    string path = entry.FullName.Replace('/', '\\');
                    if (!path.StartsWith(Installer + "\\", StringComparison.Ordinal) || path.Contains(":") ||
                        path.Split('\\').Any(s => s == ".." || s == ".") || entry.Length > 4 * Limit - total)
                        throw new InvalidDataException("Unexpected installer archive contents.");
                    total += entry.Length;
                }
                archive.ExtractToDirectory(staging);
            }
        }
        var exe = Path.Combine(staging, Installer, Installer + ".exe");
        if (!File.Exists(exe) || FileVersionInfo.GetVersionInfo(exe).ProductVersion != Number(release.tag_name).ToString())
            throw new InvalidDataException("The downloaded installer version did not match the release.");
        return exe;
    }

    internal static bool Run(string home, string engine)
    {
        Version current = new Version(typeof(Updates).Assembly.GetName().Version.ToString(3));
        string marker = Path.Combine(engine, "INSTALLER-RELEASE.txt");
        if (File.Exists(marker)) {
            var installed = Number(File.ReadAllText(marker).Trim().Replace("release v", "installer-v"));
            if (installed != null && installed > current) current = installed;
        }
        using (var dialog = new Form { Text = "Bonds of the Force updates", Width = 460, Height = 146,
            FormBorderStyle = FormBorderStyle.FixedDialog, ControlBox = false, StartPosition = FormStartPosition.CenterScreen })
        using (var worker = new BackgroundWorker { WorkerReportsProgress = true }) {
            var label = new Label { Left = 20, Top = 20, Width = 414, Text = "Checking for updates to v" + current + "..." };
            var bar = new ProgressBar { Left = 20, Top = 54, Width = 408, Style = ProgressBarStyle.Marquee };
            dialog.Controls.AddRange(new Control[] {label, bar});
            bool started = false;
            worker.DoWork += delegate(object sender, DoWorkEventArgs e) {
                var release = Check(current);
                if (release == null) { e.Result = ""; return; }
                var version = Number(release.tag_name);
                Package(release);
                if (release.prerelease && !(bool)dialog.Invoke(new Func<bool>(() =>
                    MessageBox.Show(dialog, "Version " + version + " is a playtest build. Install it?",
                                    dialog.Text, MessageBoxButtons.YesNo, MessageBoxIcon.Question) == DialogResult.Yes))) return;
                var staging = Path.Combine(Path.GetTempPath(), "BotF-" + Guid.NewGuid().ToString("N"));
                try {
                    e.Result = Download(release, staging, n => worker.ReportProgress(n, version));
                } catch {
                    try { if (Directory.Exists(staging)) Directory.Delete(staging, true); } catch (IOException) {}
                    throw;
                }
            };
            worker.ProgressChanged += delegate(object sender, ProgressChangedEventArgs e) {
                bar.Style = ProgressBarStyle.Continuous;
                bar.Value = e.ProgressPercentage;
                label.Text = bar.Value == 100 ? "Verifying and unpacking the update..." :
                    "Downloading v" + e.UserState + " (" + bar.Value + "%)";
            };
            worker.RunWorkerCompleted += delegate(object sender, RunWorkerCompletedEventArgs e) {
                try {
                    if (e.Error != null) throw e.Error;
                    if (e.Result == null) return;
                    var exe = (string)e.Result;
                    if (exe.Length == 0) {
                        MessageBox.Show(dialog, "You're up to date (v" + current + ").", dialog.Text);
                        return;
                    }
                    Process.Start(new ProcessStartInfo(exe, "--apply-update \"" + Path.GetFullPath(home) + "\"") {
                        UseShellExecute = false, WorkingDirectory = Path.GetDirectoryName(exe)
                    }).Dispose();
                    started = true;
                } catch (Exception error) {
                    MessageBox.Show(dialog, "Update failed. " + error.Message, dialog.Text, MessageBoxButtons.OK, MessageBoxIcon.Warning);
                } finally { dialog.Close(); }
            };
            dialog.Shown += delegate { worker.RunWorkerAsync(); };
            dialog.ShowDialog();
            return started;
        }
    }
}
