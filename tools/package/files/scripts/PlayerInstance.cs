// One interactive session across the installer, shortcuts, settings and game.
// Creation is atomic. The last handle closes even if the program crashes.
using System;
using System.ComponentModel;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Threading;
using Microsoft.Win32.SafeHandles;

public sealed class PlayerInstance : IDisposable
{
    public const string Name = @"Local\Stonefletcher.BondsOfTheForce";
    public const string AlreadyOpen = "Bonds of the Force is already open. Switch to the existing installer, launcher or game.";
    const string HandleKey = "BOTF_INSTANCE_HANDLE";
    readonly Mutex instance;

    [DllImport("kernelbase.dll")]
    static extern bool CompareObjectHandles(IntPtr a, IntPtr b);

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool SetHandleInformation(IntPtr handle, uint mask, uint flags);

    public PlayerInstance() : this(Name) {}

    internal PlayerInstance(string name)
    {
        long inherited;
        bool passed = long.TryParse(Environment.GetEnvironmentVariable(HandleKey), out inherited);
        Environment.SetEnvironmentVariable(HandleKey, null);
        bool created;
        instance = new Mutex(false, name, out created);
        if (created) return;

        // The handle must refer to this exact mutex. A stale environment
        // variable or a coincidentally reused handle cannot admit a second UI.
        IntPtr own = instance.SafeWaitHandle.DangerousGetHandle();
        if (!passed || (IntPtr)inherited == own || !CompareObjectHandles((IntPtr)inherited, own)) {
            instance.Dispose();
            throw new InvalidOperationException(AlreadyOpen);
        }
        new SafeWaitHandle((IntPtr)inherited, true).Dispose();
    }

    public Process Start(ProcessStartInfo start)
    {
        // Only the intended child inherits it. No unlock/relock window at
        // startup, and opening a support link cannot keep the session alive.
        IntPtr handle = instance.SafeWaitHandle.DangerousGetHandle();
        start.EnvironmentVariables[HandleKey] = handle.ToInt64().ToString();
        if (!SetHandleInformation(handle, 1, 1)) throw new Win32Exception();
        try {
            return Process.Start(start);
        } finally {
            if (!SetHandleInformation(handle, 1, 0)) throw new Win32Exception();
        }
    }

    public void Dispose() { instance.Dispose(); }
}
