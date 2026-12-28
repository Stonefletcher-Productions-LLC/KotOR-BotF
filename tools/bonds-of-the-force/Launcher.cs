// Windows desktop launcher. The game and launcher always run as the player.
// Only the Windows firewall utility can request elevation, after a host opts in.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Windows.Forms;
using System.Reflection;

[assembly: AssemblyVersion("0.2.26.0")]
[assembly: AssemblyTitle("Bonds of the Force Launcher")]
[assembly: AssemblyCompany("Stonefletcher Productions LLC")]

internal static class Launcher
{
    internal const int DefaultPort = 27015;
    static readonly string UI = AppDomain.CurrentDomain.BaseDirectory;
    static PlayerInstance instance;
    static string root;
    static string Engine { get { return Path.Combine(root, "engine.exe"); } }
    static string Title = "KotOR: Bonds of the Force";

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct DEVMODE
    {
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string dmDeviceName;
        public short dmSpecVersion, dmDriverVersion, dmSize, dmDriverExtra;
        public int dmFields, dmPositionX, dmPositionY, dmDisplayOrientation, dmDisplayFixedOutput;
        public short dmColor, dmDuplex, dmYResolution, dmTTOption, dmCollate;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string dmFormName;
        public short dmLogPixels;
        public int dmBitsPerPel, dmPelsWidth, dmPelsHeight, dmDisplayFlags, dmDisplayFrequency;
        public int dmICMMethod, dmICMIntent, dmMediaType, dmDitherType, dmReserved1, dmReserved2, dmPanningWidth, dmPanningHeight;
    }

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern bool EnumDisplaySettings(string device, int mode, ref DEVMODE dm);

    internal static Size DisplayResolution()
    {
        var dm = new DEVMODE { dmSize = (short)Marshal.SizeOf(typeof(DEVMODE)) };
        if (EnumDisplaySettings(null, -1, ref dm) && dm.dmPelsWidth > 0 && dm.dmPelsHeight > 0)
            return new Size(dm.dmPelsWidth, dm.dmPelsHeight);
        return Screen.PrimaryScreen.Bounds.Size;
    }

    internal static string FormatReleaseTitle(string raw)
    {
        string text = (raw ?? "").Trim();
        text = Regex.Replace(text, @"^(?:release|build)\s+", "", RegexOptions.IgnoreCase);
        return text.Length == 0 ? Title : Title + " - " + text;
    }

    static Form Window(string title, int width, int height)
    {
        var form = new Form {
            Text = title, StartPosition = FormStartPosition.CenterScreen,
            Font = new Font("Segoe UI", 10), ClientSize = new Size(width, height),
            FormBorderStyle = FormBorderStyle.FixedDialog, MaximizeBox = false,
            BackColor = Color.FromArgb(16, 23, 33), ForeColor = Color.WhiteSmoke
        };
        try {
            var icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
            if (icon != null) form.Icon = icon;
        } catch { }
        return form;
    }

    static Button ActionButton(Form form, string text, int x, int y, int width, Action action)
    {
        var button = new Button { Text = text, Left = x, Top = y, Width = width, Height = 36,
            FlatStyle = FlatStyle.Flat, BackColor = Color.FromArgb(39, 52, 67) };
        button.Click += delegate {
            try { action(); }
            catch (Exception error) { MessageBox.Show(form, error.Message, Title, MessageBoxButtons.OK, MessageBoxIcon.Warning); }
        };
        form.Controls.Add(button);
        return button;
    }

    static void Label(Form form, string text, int x, int y, int width, int height)
    {
        form.Controls.Add(new Label { Text = text, Left = x, Top = y, Width = width,
            Height = height, UseMnemonic = false });
    }

    internal static ProcessStartInfo FirewallRequest(string exe, int port, string profile)
    {
        if (port < 1 || port > 65535 || !new[] {"private", "public", "domain"}.Contains(profile))
            throw new ArgumentException("Invalid host port or network profile.");
        string name = "Bonds of the Force host UDP " + port + " " + profile;
        return new ProcessStartInfo(Path.Combine(Environment.SystemDirectory, "netsh.exe"),
            "advfirewall firewall add rule name=\"" + name + "\" dir=in action=allow program=\"" +
            Path.GetFullPath(exe) + "\" protocol=UDP localport=" + port + " profile=" + profile) {
            UseShellExecute = true, Verb = "runas", WorkingDirectory = Environment.SystemDirectory
        };
    }

    internal static bool Matches(dynamic rule, string exe, int port, int profile)
    {
        return rule.Enabled && rule.Direction == 1 && rule.Action == 1 && rule.Protocol == 17 &&
            rule.Profiles == profile && rule.LocalPorts == port.ToString() &&
            String.Equals(rule.ApplicationName, exe, StringComparison.OrdinalIgnoreCase) &&
            rule.RemoteAddresses == "*" && rule.LocalAddresses == "*" && rule.RemotePorts == "*" &&
            rule.InterfaceTypes == "All" && String.IsNullOrEmpty(rule.ServiceName);
    }

    static bool HasRule(string profile, int port)
    {
        int mask = profile == "private" ? 2 : profile == "public" ? 4 : 1;
        dynamic policy = Activator.CreateInstance(Type.GetTypeFromProgID("HNetCfg.FwPolicy2", true));
        foreach (dynamic rule in policy.Rules)
            if (Matches(rule, Engine, port, mask)) return true;
        return false;
    }

    static void AllowHost(string profile, int port)
    {
        if (HasRule(profile, port)) return;
        using (var process = Process.Start(FirewallRequest(Engine, port, profile))) {
            process.WaitForExit();
            if (process.ExitCode != 0 || !HasRule(profile, port))
                throw new InvalidOperationException("Could not verify the rule. Check Windows Firewall before retrying.");
        }
    }

    static bool Host()
    {
        using (var dialog = Window("Host co-op", 570, 310)) {
            Label(dialog, "Host UDP port", 22, 23, 142, 28);
            var port = new NumericUpDown { Left = 170, Top = 20, Minimum = 1, Maximum = 65535, Value = DefaultPort };
            dialog.Controls.Add(port);
            Label(dialog, "Windows Firewall", 22, 69, 144, 28);
            var network = new ComboBox { Left = 170, Top = 65, Width = 365, DropDownStyle = ComboBoxStyle.DropDownList };
            network.Items.AddRange(new object[] { "Leave unchanged", "Allow on Private networks",
                "Allow on Public networks", "Allow on Domain networks" });
            network.SelectedIndex = 0;
            dialog.Controls.Add(network);
            Label(dialog, "Optional. Allowing a network requests administrator approval for a persistent inbound rule on this port for the game below. Existing rules stay in place. A block rule may still prevent connections.", 22, 112, 526, 70);
            var path = new TextBox { Text = Engine, ReadOnly = true, Left = 22, Top = 190, Width = 526 };
            dialog.Controls.Add(path);
            dialog.CancelButton = ActionButton(dialog, "Cancel", 240, 250, 110, dialog.Close);
            var start = ActionButton(dialog, "Host game", 362, 250, 186, delegate {
                int selected = network.SelectedIndex;
                int udp = (int)port.Value;
                if (selected > 0) {
                    string profile = new[] { "", "private", "public", "domain" }[selected];
                    network.SelectedIndex = 0;
                    AllowHost(profile, udp);
                }
                Play("host", udp, null);
                dialog.DialogResult = DialogResult.OK;
            });
            dialog.AcceptButton = start;
            network.SelectedIndexChanged += delegate { start.Text = network.SelectedIndex > 0 ? "Allow and host" : "Host game"; };
            return dialog.ShowDialog() == DialogResult.OK;
        }
    }

    internal static string Arguments(string role, int port, string address, string record)
    {
        string args;
        if (role == "join") {
            if (String.IsNullOrEmpty(address) || !Regex.IsMatch(address, @"\A(?:[A-Za-z0-9][A-Za-z0-9,.:\[\]-]*|\[[0-9a-fA-F:]+\](?::[0-9]+)?)\z"))
                throw new ArgumentException("Enter a host IP, invite or join code.");
            args = "--join " + address;
        } else {
            args = "--coop-mode paired";
            if (role == "host") args += " --host " + port;
        }
        return args + " --coop-record \"" + record + "\"";
    }

    static void Play(string role, int port, string address)
    {
        string record = Path.Combine("logs", role + DateTime.Now.ToString("_yyyyMMdd_HHmmss") + ".jsonl");
        string args = Arguments(role, port, address, record);
        PrepareConfig(root);
        var logs = Directory.CreateDirectory(Path.Combine(root, "logs"));
        foreach (var file in logs.GetFiles("*.jsonl").OrderByDescending(f => f.LastWriteTimeUtc).Skip(20))
            try { file.Delete(); } catch (IOException) { }
        instance.Start(new ProcessStartInfo(Engine, args) {
            WorkingDirectory = root, UseShellExecute = false, CreateNoWindow = true
        }).Dispose();
    }

    // Installed games already have a verified game path. Keep section settings
    // intact and supply missing first-run values without overwriting preferences.
    internal static void PrepareConfig(string directory)
    {
        string path = Path.Combine(directory, "reone.cfg");
        var lines = File.ReadAllLines(path, Encoding.Default).ToList();
        int top = lines.FindIndex(s => s.TrimStart().StartsWith("["));
        if (top < 0) top = lines.Count;
        var keys = new Dictionary<string,string>(StringComparer.OrdinalIgnoreCase);
        foreach (string line in lines.Take(top)) {
            int eq = line.IndexOf('=');
            if (eq > 0) keys[line.Substring(0, eq).Trim()] = line.Substring(eq+1).Trim();
        }
        if (!keys.ContainsKey("game") || !File.Exists(Path.Combine(keys["game"], "chitin.key")))
            throw new IOException("Verify your game folder in the installer before playing.");
        var additions = new List<string>();
        if (!keys.ContainsKey("coop-name")) {
            string name = Regex.Replace(Environment.UserName, @"[^\w .-]", "").Trim();
            additions.Add("coop-name=" + (name.Length == 0 ? "Player" : name.Substring(0, Math.Min(name.Length, 24))));
        }
        if (!keys.ContainsKey("borderless") && !keys.ContainsKey("fullscreen")) {
            additions.Add("borderless=1");
            additions.Add("fullscreen=0");
        }
        var desktop = DisplayResolution();
        if (!keys.ContainsKey("width")) additions.Add("width=" + desktop.Width);
        if (!keys.ContainsKey("height")) additions.Add("height=" + desktop.Height);
        if (additions.Count == 0) return;
        lines.InsertRange(top, additions);
        string temp = path + "." + Guid.NewGuid().ToString("N");
        try {
            File.WriteAllLines(temp, lines, Encoding.Default);
            File.Replace(temp, path, null);
        } finally { File.Delete(temp); }
    }

    static void Settings()
    {
        string shell = Path.Combine(Environment.SystemDirectory, @"WindowsPowerShell\v1.0\powershell.exe");
        string script = Path.Combine(UI, "launcher.ps1");
        using (var settings = instance.Start(new ProcessStartInfo(shell,
            "-NoProfile -NonInteractive -ExecutionPolicy RemoteSigned -File \"" + script +
            "\" -RuntimeRoot \"" + root + "\" -LaunchAction Settings") {
                WorkingDirectory = root, UseShellExecute = false, CreateNoWindow = true
            })) {
            settings.WaitForExit();
            if (settings.ExitCode != 0)
                throw new IOException("Windows could not open game settings. Check launcher.log and your script policy.");
        }
    }

    internal static Bitmap LoadBanner(string path)
    {
        using (var source = Image.FromFile(path)) return new Bitmap(source);
    }

    static void Home()
    {
        using (var form = Window(Title, 720, 402))
        using (var banner = LoadBanner(Path.Combine(UI, "orbital-dock.jpg"))) {
            form.Controls.Add(new PictureBox { Image = banner, SizeMode = PictureBoxSizeMode.StretchImage,
                Width = 720, Height = 195, AccessibleName = "Bonds of the Force" });
            Label(form, "Join a friend with a host IP or invite", 250, 205, 420, 24);
            var address = new TextBox { Left = 250, Top = 237, Width = 350, AccessibleName = "Host IP or invite" };
            form.Controls.Add(address);
            var host = ActionButton(form, "Host co-op", 20, 231, 208, delegate { if (Host()) form.Close(); });
            host.BackColor = Color.Coral;
            host.ForeColor = Color.Black;
            form.AcceptButton = ActionButton(form, "Join", 612, 231, 88, delegate {
                Play("join", 0, address.Text.Trim()); form.Close();
            });
            ActionButton(form, "Settings and support", 20, 292, 208, Settings);
            ActionButton(form, "Play solo", 250, 292, 130, delegate { Play("solo", 0, null); form.Close(); });
            ActionButton(form, "Stonefletcher", 418, 292, 148, delegate { Process.Start("https://stonefletcher.com"); });
            ActionButton(form, "GitHub", 580, 292, 120, delegate {
                Process.Start("https://github.com/Stonefletcher-Productions-LLC/KotOR-BotF");
            });
            ActionButton(form, "Check for updates", 20, 344, 208, delegate {
                if (Updates.Run(Directory.GetParent(UI.TrimEnd(Path.DirectorySeparatorChar)).FullName, root))
                    form.Close();
            });
            form.ShowDialog();
        }
    }

    [STAThread]
    public static int Main(string[] args)
    {
        Application.EnableVisualStyles();
        try {
            instance = new PlayerInstance();
            root = Path.GetFullPath(args[0]);
            if (!File.Exists(Engine)) throw new IOException("Verify the game in the installer first.");
            string release = Path.Combine(root, "INSTALLER-RELEASE.txt");
            if (File.Exists(release)) Title = FormatReleaseTitle(File.ReadAllText(release));
            switch (args[1]) {
                case "Host": return Host() ? 0 : 2;
                case "Join": Play("join", 0, args[2]); break;
                case "Settings": Settings(); break;
                case "Update": return Updates.Run(args[2], root) ? 0 : 3;
                case "Home": Home(); break;
                default: throw new ArgumentException("Unknown launcher action.");
            }
            return 0;
        } catch (Exception error) {
            MessageBox.Show(error.Message, Title, MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return 1;
        } finally {
            if (instance != null) instance.Dispose();
        }
    }
}
